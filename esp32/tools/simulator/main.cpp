// One boot of the reader. reader.py starts this program, sends it commands on stdin and
// reads messages from stdout.
//
// It also stands in for the SDK half of the firmware (app.c and noise_control.cpp): same
// start-up order, same states, same answers to the side Left button, but no real network.
#include "panel.h"
#include "pocket.h"
#include "pocket_ui.h"
#include "simulator.h"
extern "C" {
#include "button.h"
#include "led_status.h"
#include "stack_monitor.h"
}
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <sstream>
#include <unistd.h>

namespace sim {
extern std::unique_ptr<Panel> panel;
uint64_t held_pins();
} // namespace sim

namespace {
// --- messages ---

bool read_all(void *data, size_t size) {
    auto *at = static_cast<char *>(data);
    while (size) {
        ssize_t got = read(STDIN_FILENO, at, size);
        if (got <= 0) {
            return false;
        }
        at += got;
        size -= size_t(got);
    }
    return true;
}

void write_all(const void *data, size_t size) {
    auto *at = static_cast<const char *>(data);
    while (size) {
        ssize_t put = write(STDOUT_FILENO, at, size);
        if (put <= 0) {
            _exit(1); // reader.py is gone
        }
        at += put;
        size -= size_t(put);
    }
}

std::string quoted(const char *text) {
    std::string out = "\"";
    for (; *text; ++text) {
        if (*text == '"' || *text == '\\') {
            out += '\\';
            out += *text;
        } else if (uint8_t(*text) < 0x20) {
            char code[8];
            snprintf(code, sizeof(code), "\\u%04x", *text);
            out += code;
        } else {
            out += *text;
        }
    }
    return out + "\"";
}

std::string ink_path() {
    return sim::world.state_dir + "/ink.raw";
}

void save_ink() {
    auto &glass = sim::panel->glass;
    glass.settle(sim::now());
    std::ofstream(ink_path(), std::ios::binary)
        .write(reinterpret_cast<const char *>(glass.ink.data()),
               std::streamsize(glass.ink.size() * sizeof(float)));
}

void load_ink() {
    std::vector<float> ink(sim::GLASS_PIXELS);
    std::ifstream file(ink_path(), std::ios::binary);
    if (file.read(reinterpret_cast<char *>(ink.data()),
                  std::streamsize(ink.size() * sizeof(float)))) {
        sim::panel->glass.ink = ink;
    }
}

// --- the SDK's side ---

enum Link { ONLINE, OFFLINE, UNPAIRED };
const char *const link_names[] = {"online", "offline", "unpaired"};
Link link_state = ONLINE;
// The reader's own clock when this boot began, in microseconds. reader.py carries it from
// one boot to the next, as the chip's RTC timer does through sleep and restarts.
int64_t clock_at_boot = 0;
bool phone_connected = false, confirm_wanted = false, session_up = false;
bool auto_reply = false;
std::string agent_name = "Muse";
int last_ask = 0, asks = 0, setups_opened = 0;
int answers = 0;
std::string last_answer; // "yes: " or "no: ", then the question
TaskHandle_t reply_task;
SemaphoreHandle_t sdk_wake;
std::deque<std::function<void()>> sdk_work;

void on_sdk_task(std::function<void()> work) {
    sdk_work.push_back(std::move(work));
    xSemaphoreGive(sdk_wake);
}

// app.c's view of the Wi-Fi screen, with made-up networks.
pocket_wifi_t wifi_view = {POCKET_WIFI_IDLE, 2, {"Home", "Office"}, "", "", ""};

// How long each step takes is a guess. The order is app.c's.
void connect() {
    session_up = false;
    if (link_state == UNPAIRED) {
        led_status_set_title(nullptr);
        led_status_set_state(LED_STATE_BLE_ADVERTISING);
        return;
    }
    led_status_set_state(LED_STATE_WIFI_CONNECTING);
    vTaskDelay(pdMS_TO_TICKS(1500));
    if (link_state != ONLINE || !wifi_view.count) {
        led_status_set_state(LED_STATE_ERROR);
        return;
    }
    led_status_set_state(LED_STATE_WIFI_CONNECTED);
    vTaskDelay(pdMS_TO_TICKS(300));
    led_status_set_state(LED_STATE_AUTH_OK);
    led_status_set_state(LED_STATE_VM_SWITCHING);
    vTaskDelay(pdMS_TO_TICKS(500));
    led_status_set_state(LED_STATE_VM_OK);
    vTaskDelay(pdMS_TO_TICKS(400));
    session_up = true;
    led_status_set_state(LED_STATE_WS_CONNECTED);
    led_status_set_title(agent_name.c_str());
}

void set_link(Link link) {
    bool was_online = session_up;
    link_state = link;
    phone_connected = confirm_wanted = false;
    if (link == OFFLINE && was_online) {
        session_up = false;
        led_status_set_state(LED_STATE_WS_DISCONNECTED);
    } else {
        connect();
    }
}

// The three side Left actions, as in app.c.
void on_button_short_press() {
    if (confirm_wanted) {
        if (!phone_connected) {
            pocket_toast("No phone connected yet");
            return;
        }
        on_sdk_task([] { set_link(ONLINE); });
        return;
    }
    if (link_state == UNPAIRED && !pocket_uses_side_left()) {
        ++setups_opened;
        led_status_set_state(LED_STATE_BLE_ADVERTISING);
    }
}

void on_button_double_press() {
}

void on_button_long_press() {
    if (pocket_uses_side_left()) {
        return;
    }
    on_sdk_task([] { set_link(UNPAIRED); });
}

// app.c's Wi-Fi requests, without a radio. How long each takes is a guess.
bool wifi_busy = false, wifi_stop = false;
std::string phone_network; // what the phone typed into the setup page

void show_wifi(pocket_wifi_stage_t stage, const std::string &line) {
    wifi_view.stage = stage;
    snprintf(wifi_view.line, sizeof(wifi_view.line), "%s", line.c_str());
    snprintf(wifi_view.current, sizeof(wifi_view.current), "%s",
             session_up && wifi_view.count ? wifi_view.names[0] : "");
    pocket_wifi_show(&wifi_view);
}

void remove_network(const std::string &name) {
    int kept = 0;
    for (int i = 0; i < wifi_view.count; ++i) {
        if (name != wifi_view.names[i]) {
            memmove(wifi_view.names[kept++], wifi_view.names[i], sizeof(wifi_view.names[0]));
        }
    }
    memset(wifi_view.names[kept], 0, (POCKET_WIFI_MAX - kept) * sizeof(wifi_view.names[0]));
    wifi_view.count = kept;
}

void put_network_first(const std::string &name) {
    remove_network(name);
    int kept = std::min(wifi_view.count, POCKET_WIFI_MAX - 1);
    memmove(wifi_view.names[1], wifi_view.names[0], kept * sizeof(wifi_view.names[0]));
    memset(wifi_view.names[0], 0, sizeof(wifi_view.names[0]));
    snprintf(wifi_view.names[0], sizeof(wifi_view.names[0]), "%s", name.c_str());
    wifi_view.count = kept + 1;
}

void go_offline() {
    session_up = false;
    led_status_set_state(LED_STATE_WS_DISCONNECTED);
}

void join_network(const std::string &name) {
    go_offline();
    show_wifi(POCKET_WIFI_CAN_STOP, "Joining " + name);
    for (int i = 0; i < 20 && !wifi_stop; ++i) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (!wifi_stop && link_state == ONLINE) {
        put_network_first(name);
    }
    show_wifi(POCKET_WIFI_WORKING, "Connecting");
    connect();
    show_wifi(POCKET_WIFI_IDLE, wifi_stop || session_up ? "" : "Could not join " + name);
}

void add_network() {
    go_offline();
    phone_network.clear();
    snprintf(wifi_view.password, sizeof(wifi_view.password), "sample2345");
    show_wifi(POCKET_WIFI_CAN_STOP, "");
    for (int i = 0; i < 3000 && !wifi_stop && phone_network.empty(); ++i) { // 5 minutes
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    wifi_view.password[0] = 0;
    if (phone_network.empty()) {
        show_wifi(POCKET_WIFI_WORKING, "Connecting");
        connect();
        show_wifi(POCKET_WIFI_IDLE, "");
        return;
    }
    put_network_first(phone_network);
    join_network(phone_network);
}

void forget_network(const std::string &name) {
    bool current = name == wifi_view.current;
    remove_network(name);
    if (current) {
        go_offline();
        show_wifi(POCKET_WIFI_WORKING, "Connecting");
        connect();
    }
    show_wifi(POCKET_WIFI_IDLE, "");
}

void reply_loop(void *) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        vTaskDelay(pdMS_TO_TICKS(2000));
        const char *text = last_ask == POCKET_ASK_WEATHER ? "Sample weather: 18 and clear, rain later."
                           : last_ask == POCKET_ASK_BRIEF
                               ? "Sample brief: two meetings, one deadline, and a free evening."
                               : "Sample status: reading through your notes.";
        pocket_set_status(text);
    }
}

void main_task(void *) {
    pocket_boot_guard();
    if (!led_status_init()) {
        ESP_LOGW("sim", "led_status_init() failed; the firmware carries on without a screen");
    }
    led_status_set_state(LED_STATE_BOOT);
    button_init(on_button_short_press, on_button_double_press, on_button_long_press);
    connect();
    for (;;) {
        xSemaphoreTake(sdk_wake, portMAX_DELAY);
        while (!sdk_work.empty()) {
            auto work = std::move(sdk_work.front());
            sdk_work.pop_front();
            work();
        }
    }
}

// --- commands ---

const char *screen_name() {
    using namespace pocket_ui;
    if (question[0]) {
        return "question";
    }
    if (settings_open) {
        return !wifi_open ? "settings" : wifi.password[0] ? "wifi setup" : "wifi";
    }
    switch (current_view) {
    case VIEW_APPS:
        return "apps";
    case VIEW_INFO:
        return "info";
    case VIEW_POMO:
        return "pomodoro";
    case VIEW_PLUSHIE:
        return "plushie";
    case VIEW_MAIN:
        break;
    }
    return active_app >= 0 ? pocket_apps[active_app].name : "main";
}

const char *const plushie_moods[] = {"new", "happy", "hungry", "lonely", "napping"};
const char *const plushie_reactions[] = {"calm", "patted", "glad", "ate", "full", "tucked"};

std::string state_json() {
    using namespace pocket_ui;
    auto &glass = sim::panel->glass;
    glass.settle(sim::now());
    std::ostringstream out;
    auto flag = [](bool value) { return value ? "true" : "false"; };
    out << "{\"time\": " << sim::now() << ", \"refreshing\": " << flag(glass.moving())
        << ", \"full_refreshes\": " << glass.cleared << ", \"fast_refreshes\": " << glass.changed
        << ", \"asleep\": " << flag(sim::asleep()) << ", \"screen\": " << quoted(screen_name())
        << ", \"row\": " << (!settings_open ? selected_app
                               : wifi_open  ? selected_network
                                            : selected_row)
        << ", \"networks\": " << wifi.count << ", \"network\": " << quoted(wifi.current)
        << ", \"wifi_line\": " << quoted(wifi.line) << ", \"title\": " << quoted(title) << ", \"status\": " << quoted(app_text[0] ? app_text : status)
        << ", \"toast\": " << quoted(esp_timer_get_time() < toast_until_us ? toast : "")
        << ", \"connection\": " << quoted(connection(state))
        << ", \"link\": " << quoted(link_names[link_state]) << ", \"battery\": " << battery
        << ", \"charging\": " << flag(charging)
        << ", \"clock\": " << pocket_clock_seconds()
        << ", \"plushie\": " << quoted(plushie_moods[pocket_plushie_mood(&plushie)])
        << ", \"reaction\": " << quoted(plushie_reactions[plushie_reaction])
        << ", \"pose\": " << plushie_pose
        << ", \"pats\": " << plushie.pats << ", \"snacks\": " << plushie.snacks
        << ", \"plushie_day\": " << pocket_plushie_day(&plushie)
        << ", \"days_alone\": " << pocket_plushie_days_alone(&plushie)
        << ", \"crosspoint_ready\": " << flag(recovery) << ", \"cadence\": " << cadence
        << ", \"left_handed\": " << flag(left_handed)
        << ", \"auto_sleep\": " << flag(auto_sleep) << ", \"asks\": " << asks
        << ", \"setups_opened\": " << setups_opened
        << ", \"question\": " << quoted(question) << ", \"answers\": " << answers
        << ", \"last_answer\": " << quoted(last_answer.c_str())
        << ", \"last_ask\": " << last_ask << ", \"boot_confirmed\": "
        << flag(pocket_local_boot_ready()) << ", \"warnings\": " << sim::warnings << "}";
    return out.str();
}

void send_glass() {
    auto &glass = sim::panel->glass;
    glass.settle(sim::now());
    std::vector<uint8_t> picture(sim::GLASS_PIXELS);
    // As held: upright, buttons at the bottom.
    for (int y = 0; y < pocket_ui::H; ++y) {
        for (int x = 0; x < pocket_ui::W; ++x) {
            float ink = glass.ink[(sim::GLASS_H - 1 - x) * sim::GLASS_W + y];
            picture[y * pocket_ui::W + x] = uint8_t(ink * 255 + 0.5f);
        }
    }
    sim::send('G', picture.data(), picture.size());
}

// As the SDK does it: a few rows at a time, then one refresh.
void show_picture(const std::string &rgb565) {
    constexpr int SIDE = pocket_ui::AVATAR, ROWS = 23;
    if (rgb565.size() != size_t(SIDE * SIDE * 2)) {
        ESP_LOGW("sim", "a picture must be %d x %d RGB565", SIDE, SIDE);
        return;
    }
    pocket_image_begin();
    for (int y = 0; y < SIDE; y += ROWS) {
        auto *row = reinterpret_cast<const uint16_t *>(rgb565.data() + y * SIDE * 2);
        led_status_draw_rect(0, y, SIDE, std::min(ROWS, SIDE - y), row);
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    pocket_image_complete();
}

bool run_command(const std::string &line, const std::string &data) {
    std::istringstream words(line);
    std::string command, rest;
    words >> command;
    if (command == "battery") {
        words >> sim::world.battery;
    } else if (command == "gauge") {
        words >> rest;
        sim::set_gauge(rest);
    } else if (command == "charging") {
        words >> sim::world.charging;
    } else if (command == "clock") { // what the reader's own clock says now
        int64_t us = 0;
        words >> us;
        clock_at_boot = us - sim::now();
    } else if (command == "verified") {
        words >> sim::world.crosspoint_verified;
    } else if (command == "autoreply") {
        words >> auto_reply;
    } else if (command == "name") {
        agent_name = data;
        if (session_up) {
            on_sdk_task([] { led_status_set_title(agent_name.c_str()); });
        }
    } else if (command == "link") {
        words >> rest;
        Link link = rest == "online" ? ONLINE : rest == "offline" ? OFFLINE : UNPAIRED;
        if (sdk_wake) {
            on_sdk_task([=] { set_link(link); });
        } else {
            link_state = link; // before boot
        }
    } else if (command == "phone") { // a phone found the reader and wants to pair
        on_sdk_task([] {
            if (link_state == UNPAIRED) {
                phone_connected = true;
                led_status_set_state(LED_STATE_BLE_CONNECTED);
                vTaskDelay(pdMS_TO_TICKS(1000));
                confirm_wanted = true;
                led_status_set_state(LED_STATE_PAIRING_CONFIRM_REQUIRED);
            }
        });
    } else if (command == "network") { // the phone sends the reader's Wi-Fi page
        if (wifi_view.password[0]) {
            phone_network = data;
        }
    } else if (command == "caption") {
        on_sdk_task([=] { pocket_set_status(data.c_str()); });
    } else if (command == "ask") { // Muse's pocket.ask, which needs the connection
        on_sdk_task([=] {
            if (session_up) {
                pocket_question(data.c_str());
            }
        });
    } else if (command == "picture") {
        on_sdk_task([=] { data.empty() ? led_status_show_animation() : show_picture(data); });
    } else if (command == "pin") {
        int gpio = 0, pressed = 0;
        words >> gpio >> pressed;
        sim::set_button(gpio, pressed);
    } else if (command == "boot") {
        uint64_t held = 0;
        words >> held;
        sim::set_held_pins(held);
        sdk_wake = xSemaphoreCreateBinary();
        xTaskCreate(reply_loop, "reply", 0, nullptr, 1, &reply_task);
        xTaskCreate(main_task, "main", 0, nullptr, 1, nullptr);
    } else if (command == "run") {
        int64_t us = 0;
        words >> us;
        sim::run_for(us);
    } else if (command == "live") {
        double speed = 1;
        bool skip_refreshes = false;
        words >> speed >> skip_refreshes;
        sim::run_live(speed, skip_refreshes);
    } else if (command == "glass") {
        send_glass();
        return true;
    } else if (command == "frame") {
        sim::send('G', pocket_ui::shown, pocket_ui::FRAME);
        return true;
    } else if (command != "state") {
        return false;
    }
    if (sdk_wake) {
        sim::run_for(0); // let the firmware notice
    }
    std::string reply = state_json();
    sim::send('R', reply.data(), reply.size());
    return true;
}
} // namespace

namespace sim {
void send(char type, const void *data, size_t size) {
    uint32_t length = uint32_t(size);
    char head[5] = {type};
    memcpy(head + 1, &length, 4);
    write_all(head, 5);
    write_all(data, size);
}

void reboot(const char *reason) {
    save_ink();
    std::ostringstream out;
    out << "{\"reason\": \"" << reason << "\", \"time\": " << now()
        << ", \"left\": " << time_left() << ", \"held\": " << held_pins()
        << ", \"link\": \"" << link_names[link_state] << "\", \"warnings\": " << warnings << "}";
    std::string text = out.str();
    send('X', text.data(), text.size());
    _exit(0);
}
} // namespace sim

extern "C" {
void sim_log(char level, const char *tag, const char *format, ...) {
    char text[512];
    int start = snprintf(text, sizeof(text), "%c (%lld) %s: ", level,
                         static_cast<long long>(sim::now() / 1000), tag);
    va_list args;
    va_start(args, format);
    vsnprintf(text + start, sizeof(text) - size_t(start), format, args);
    va_end(args);
    sim::send('L', text, strlen(text));
}

bool sim_crosspoint_verified(void) {
    return sim::world.crosspoint_verified;
}

void stack_monitor_poll(stack_monitor_t *) {}

int pocket_wifi_request(int request, const char *name) {
    if (link_state == UNPAIRED) {
        return POCKET_WIFI_NOT_PAIRED;
    }
    if (wifi_busy) {
        return request == POCKET_WIFI_LIST ? POCKET_WIFI_OK : POCKET_WIFI_BUSY;
    }
    if (request == POCKET_WIFI_LIST) {
        show_wifi(POCKET_WIFI_IDLE, "");
        return POCKET_WIFI_OK;
    }
    wifi_busy = true;
    wifi_stop = false;
    std::string network = name ? name : "";
    on_sdk_task([=] {
        if (request == POCKET_WIFI_JOIN) {
            join_network(network);
        } else if (request == POCKET_WIFI_FORGET) {
            forget_network(network);
        } else {
            add_network();
        }
        wifi_busy = false;
    });
    return POCKET_WIFI_OK;
}

void pocket_wifi_stop(void) {
    wifi_stop = true;
}

// app.c's, on the simulated clock.
uint32_t pocket_clock_seconds(void) {
    return uint32_t((clock_at_boot + sim::now()) / 1000000);
}

// noise_control.cpp's answers. reader.py reads the minimum gap out of that file.
int pocket_request_caption(int kind) {
    static int64_t last_us = 0;
    if (kind < POCKET_ASK_STATUS || kind > POCKET_ASK_BRIEF) {
        return POCKET_ASK_BUSY;
    }
    if (!session_up) {
        return POCKET_ASK_NOT_CONNECTED;
    }
    int64_t now = esp_timer_get_time();
    if (now - last_us < POCKET_ASK_MIN_GAP_US) {
        return POCKET_ASK_BUSY;
    }
    last_us = now;
    last_ask = kind;
    ++asks;
    if (auto_reply) {
        xTaskNotifyGive(reply_task);
    }
    return POCKET_ASK_QUEUED;
}

int pocket_answer(bool yes, const char *question) {
    if (!session_up) {
        return POCKET_ASK_NOT_CONNECTED;
    }
    ++answers;
    last_answer = std::string(yes ? "yes: " : "no: ") + question;
    return POCKET_ASK_QUEUED;
}
}

int main(int argc, char **argv) {
    if (argc != 4 || !(sim::panel = sim::make_panel(argv[1]))) {
        fprintf(stderr, "usage: %s ssd1677|uc8179|uc8279 STATE_DIR SEED\n", argv[0]);
        return 2;
    }
    sim::world.state_dir = argv[2];
    sim::seed_random(uint32_t(strtoul(argv[3], nullptr, 10)));
    sim::lock();
    sim::load_storage();
    load_ink();
    for (;;) {
        uint32_t length = 0;
        std::string message;
        sim::unlock();
        bool more = read_all(&length, 4);
        if (more) {
            message.resize(length);
            more = read_all(message.data(), length);
        }
        sim::lock();
        if (!more) {
            save_ink();
            _exit(0);
        }
        size_t end = message.find('\n');
        std::string line = message.substr(0, end);
        std::string data = end == std::string::npos ? "" : message.substr(end + 1);
        if (!run_command(line, data)) {
            fprintf(stderr, "unknown command: %s\n", line.c_str());
            _exit(2);
        }
    }
}
