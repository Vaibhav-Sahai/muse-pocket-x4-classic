// Shared state, saved settings, start-up, and the API the rest of the firmware calls.
// pocket_ui.h says what the other pocket_*.cpp files hold.
#include "pocket_ui.h"
#include "pocket.h"
#include "BoardConfig.h"
#include "XteinkDetect.h"
#include "driver/Ssd1677Driver.h"
#include "driver/Uc8179Driver.h"
#include "driver/Uc8279X4Driver.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "nvs.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

namespace pocket_ui {
const char *TAG = "link.pocket.ui";

freeink::EpdBus bus;
freeink::PanelDriver *panel;
SemaphoreHandle_t lock_, image_done;
TaskHandle_t renderer;
uint8_t *canvas, *avatar, *frame, *shown;
bool custom_avatar = false, settings_open = false, left_handed = false, sleeping = false;
bool auto_sleep = true;
bool recovery = false, force_full = true, new_words = false;
int selected_row = 0, cadence = 5, battery = -1;
bool charging = false;
int64_t last_status_us = 0, last_draw_us = 0, last_used_us = 0;
led_state_t state = LED_STATE_BOOT;
char title[64] = "Muse Pocket", status[241] = "Pair with Muse to get started";
char app_text[241] = ""; // a quote or older caption shown in place of the status, "" = none
char toast[64] = "";
int64_t toast_until_us = 0;                 // transient button feedback line
pocket_caption_history_t caption_history{}; // recent Muse captions
int history_age = 0;                        // 0 = newest caption shown; >0 = browsing older ones
int64_t caption_updated_us = 0;             // when the newest Muse caption arrived
char question[241] = "";
bool question_answerable = false;
int question_number = 0, question_drawn = 0;
int64_t question_drawn_us = 0;

bool wifi_open = false;
pocket_wifi_t wifi{};
int selected_network = 0;
int wifi_changes = 0;

view_t current_view = VIEW_MAIN;
int selected_app = 0;
bool back_to_apps = false; // the open app came from the Apps menu, so Back returns there
int active_app = -1;       // pocket_app_id_t showing its graphic on main layout, -1 = character
bool pending_wave = false; // caption arrived in an app: wave once back on main
int64_t wave_until_us = 0;
int wave_phase = 0;
int64_t wave_phase_us = 0;
pocket_pomodoro_t pomodoro{};
bool pomodoro_ready = false;
pocket_plushie_t plushie{};
pocket_plushie_reaction_t plushie_reaction = POCKET_PLUSHIE_CALM;
int plushie_pose = 0;
int plushie_pose_number = 0;
int64_t plushie_pose_us = 0;
int plushie_pose_composed = 0;
int plushie_pose_drawn = 0;
int64_t plushie_pose_drawn_us = 0;
int64_t plushie_save_at_us = 0;
i2c_master_dev_handle_t gauge;

namespace {
uint8_t *staging;
bool custom_status = false, loading = false;
bool initialized = false;
i2c_master_bus_handle_t i2c_bus;
} // namespace

// Takes the lock itself, so call it without holding the lock.
void save_settings() {
    int cadence_now;
    bool left_now, auto_sleep_now;
    pocket_plushie_t plushie_now;
    {
        Locked hold;
        plushie_now = plushie;
        cadence_now = cadence;
        left_now = left_handed;
        auto_sleep_now = auto_sleep;
    }
    nvs_handle_t h;
    if (nvs_open("muse_pocket", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_u8(h, "cadence", cadence_now);
    nvs_set_u8(h, "left_hand", left_now);
    nvs_set_u8(h, "auto_sleep", auto_sleep_now);
    if (pocket_plushie_met(&plushie_now)) {
        // The clock first. If power fails between the two, the plushie misses the time
        // since the last save; the other way round it would live through it twice.
        nvs_set_u32(h, "pl_clock", plushie_now.clock_s);
        nvs_set_u32(h, "pl_age", plushie_now.age_s);
        nvs_set_u32(h, "pl_fed", plushie_now.fed_s);
        nvs_set_u32(h, "pl_cared", plushie_now.cared_s);
        nvs_set_u32(h, "pl_pats", plushie_now.pats);
        nvs_set_u32(h, "pl_snacks", plushie_now.snacks);
    }
    nvs_commit(h);
    nvs_close(h);
}

namespace {
void load_settings() {
    nvs_handle_t h;
    uint8_t value;
    if (nvs_open("muse_pocket", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_u8(h, "cadence", &value) == ESP_OK) {
            for (int choice : cadences) {
                if (value == choice) {
                    cadence = value;
                }
            }
        }
        if (nvs_get_u8(h, "left_hand", &value) == ESP_OK) {
            left_handed = value != 0;
        }
        if (nvs_get_u8(h, "auto_sleep", &value) == ESP_OK) {
            auto_sleep = value != 0;
        }
        pocket_plushie_t saved{};
        if (nvs_get_u32(h, "pl_clock", &saved.clock_s) == ESP_OK &&
            nvs_get_u32(h, "pl_age", &saved.age_s) == ESP_OK &&
            nvs_get_u32(h, "pl_fed", &saved.fed_s) == ESP_OK &&
            nvs_get_u32(h, "pl_cared", &saved.cared_s) == ESP_OK &&
            nvs_get_u32(h, "pl_pats", &saved.pats) == ESP_OK &&
            nvs_get_u32(h, "pl_snacks", &saved.snacks) == ESP_OK &&
            saved.fed_s <= saved.age_s && saved.cared_s <= saved.age_s) {
            plushie = saved;
        }
        nvs_close(h);
    }
    // The time asleep counts. A clock that started again does not, and is saved.
    if (pocket_plushie_tick(&plushie, pocket_clock_seconds())) {
        plushie_save_at_us = 1; // at once
    }
}

void peripherals_init() {
    // Classic: no GT911. GPIO2 is the bottom Right button, GPIO10 is EPD RST;
    // only the shared I2C bus (CW2017 gauge, BM8563 RTC, QMI8658 IMU) is used.
    i2c_master_bus_config_t cfg = {};
    cfg.i2c_port = I2C_NUM_0;
    cfg.sda_io_num = GPIO_NUM_39;
    cfg.scl_io_num = GPIO_NUM_38;
    cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    cfg.glitch_ignore_cnt = 7;
    cfg.flags.enable_internal_pullup = true;
    if (i2c_new_master_bus(&cfg, &i2c_bus) != ESP_OK) {
        return;
    }
    i2c_device_config_t dev = {};
    dev.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev.scl_speed_hz = 100000;
    dev.device_address = GAUGE_I2C_ADDRESS;
    if (i2c_master_probe(i2c_bus, GAUGE_I2C_ADDRESS, 50) == ESP_OK) {
        i2c_master_bus_add_device(i2c_bus, &dev, &gauge);
    }
}
} // namespace
} // namespace pocket_ui

using namespace pocket_ui;

extern "C" bool led_status_init(void) {
    lock_ = xSemaphoreCreateMutex();
    image_done = xSemaphoreCreateBinary();
    canvas = static_cast<uint8_t *>(heap_caps_malloc(W * H, MALLOC_CAP_SPIRAM));
    avatar = static_cast<uint8_t *>(heap_caps_malloc(W * AVATAR, MALLOC_CAP_SPIRAM));
    staging = static_cast<uint8_t *>(heap_caps_malloc(W * AVATAR, MALLOC_CAP_SPIRAM));
    frame = static_cast<uint8_t *>(heap_caps_malloc(FRAME, MALLOC_CAP_SPIRAM));
    shown = static_cast<uint8_t *>(heap_caps_malloc(FRAME, MALLOC_CAP_SPIRAM));
    if (!lock_ || !image_done || !canvas || !avatar || !staging || !frame || !shown) {
        return false;
    }
    memset(shown, 0, FRAME);
    memset(avatar, 255, W * AVATAR);
    gpio_deep_sleep_hold_dis();
    uint8_t version[5], flags;
    auto verdict = freeink::detectXteinkDisplayController(version, &flags);
    bool uc = verdict == freeink::DisplayControllerVerdict::Uc81xxConfirmed;
    if (verdict == freeink::DisplayControllerVerdict::Inconclusive) {
        ESP_LOGE(TAG, "panel identification inconclusive; recovery remains available");
        return false;
    }
    if (uc) {
        auto v = version[2];
        BoardConfig::ACTIVE.displayControllerVariant = v;
        // Classic stock ID table: 0x01/0x40 UC8179; 0x02/0x68/0x69/0x41/0x42 UC8279.
        bool uc8279 = v == 0x02 || v == 0x68 || v == 0x69 || v == 0x41 || v == 0x42;
        panel = uc8279 ? &freeink::uc8279X4Driver() : &freeink::uc8179Driver();
        ESP_LOGI(TAG, "controller %s variant %02x", uc8279 ? "UC8279" : "UC8179", v);
    } else {
        panel = &freeink::ssd1677Driver();
        ESP_LOGI(TAG, "controller SSD1677");
    }
    const auto &dp = BoardConfig::ACTIVE.display;
    bus.begin({dp.sclk, dp.mosi, dp.cs, dp.dc, dp.rst, dp.busy}, panel->spiHz(),
              panel->busyPolarity());
    panel->begin(bus);
    if (!bus.healthy()) {
        return false;
    }
    load_settings();
    peripherals_init();
    recovery = pocket_recovery_available();
    pinMode(BUTTON_SIDE_LEFT, INPUT_PULLUP);
    pinMode(BUTTON_SIDE_RIGHT, INPUT_PULLUP);
    pinMode(BUTTON_POWER, INPUT_PULLUP);
    pinMode(BUTTON_BOTTOM_LEFT, INPUT_PULLUP);
    pinMode(BUTTON_BOTTOM_RIGHT, INPUT_PULLUP);
    pinMode(BUTTON_CONFIRM, INPUT_PULLUP);
    pinMode(BUTTON_BACK, INPUT_PULLUP);
    pinMode(PIN_CHARGING, INPUT); // the charger drives it; a pull-up could fake charging
    charging = digitalRead(PIN_CHARGING) == HIGH;
    if (xTaskCreate(render_task, "pocket_display", 6144, nullptr, 3, &renderer) != pdPASS) {
        return false;
    }
    if (xTaskCreate(input_task, "pocket_input", 6144, nullptr, 2, nullptr) != pdPASS) {
        return false;
    }
    update([&] { initialized = true; });
    return true;
}

extern "C" bool pocket_local_boot_ready(void) {
    if (!renderer || !lock_) {
        return false;
    }
    bool ready =
        locked([&] { return initialized && recovery && last_draw_us > 0 && bus.healthy(); });
    return ready;
}

extern "C" void led_status_set_state(led_state_t value) {
    if (!renderer) {
        return;
    }
    update([&] {
        state = value;
        if (value == LED_STATE_WS_CONNECTED && !custom_status) {
            new_words = new_words || strcmp(status, "Ready for your Muse") != 0;
            snprintf(status, sizeof(status), "Ready for your Muse");
        }
        last_status_us = esp_timer_get_time();
    });
}

extern "C" void led_status_set_title(const char *value) {
    if (!renderer) {
        return;
    }
    update([&] {
        char old[sizeof(title)];
        memcpy(old, title, sizeof(old));
        snprintf(title, sizeof(title), "%s", value && *value ? value : "Muse Pocket");
        new_words = new_words || strcmp(old, title) != 0;
        last_status_us = esp_timer_get_time();
    });
}

extern "C" void pocket_set_status(const char *value) {
    if (!renderer) {
        return;
    }
    update([&] {
        custom_status = true;
        new_words = true;
        snprintf(status, sizeof(status), "%s", value ? value : "");
        app_text[0] = 0; // new words show at once, also over a quote or an older caption
        last_status_us = last_used_us = esp_timer_get_time();
        pocket_caption_history_push(&caption_history, status);
        history_age = 0;
        caption_updated_us = last_status_us;
        // New caption: wave now on the character screen, else queue one
        // wave for the return to main. The app graphic stays up meanwhile.
        bool main_screen = !settings_open && current_view == VIEW_MAIN && !question[0];
        switch (pocket_wave_on_caption(sleeping, main_screen, active_app >= 0)) {
        case POCKET_WAVE_NOW:
            wave_until_us = last_status_us + WAVE_US;
            wave_phase = 0;
            wave_phase_us = last_status_us;
            force_full = true;
            break;
        case POCKET_WAVE_PENDING:
            pending_wave = true;
            break;
        case POCKET_WAVE_NONE:
            break;
        }
    });
}

extern "C" bool pocket_question(const char *value) {
    if (!renderer) {
        return false;
    }
    bool awake = locked([&] {
        if (sleeping) {
            return false;
        }
        if (!value || !value[0]) {
            if (question[0]) {
                close_question();
            }
            return true;
        }
        snprintf(question, sizeof(question), "%s", value);
        ++question_number;
        question_answerable = false; // input_task says when
        force_full = true;
        last_used_us = esp_timer_get_time();
        return true;
    });
    if (awake) {
        notify();
    }
    return awake;
}

extern "C" void pocket_wifi_show(const pocket_wifi_t *value) {
    if (!renderer) {
        return;
    }
    update([&] {
        bool moved = value->count != wifi.count ||
                     memcmp(value->names, wifi.names, sizeof(wifi.names)) != 0;
        bool grew = value->count > wifi.count;
        bool other_screen = !value->password[0] != !wifi.password[0];
        char chosen[sizeof(wifi.names[0])] = "";
        if (selected_network < wifi.count) {
            memcpy(chosen, wifi.names[selected_network], sizeof(chosen));
        }
        wifi = *value;
        if (moved) {
            ++wifi_changes;
            // A list that grew has the new network first. Otherwise stay on the same network,
            // wherever it went.
            int row = grew ? 0 : std::min(selected_network, wifi.count);
            for (int i = 0; !grew && chosen[0] && i < wifi.count; ++i) {
                if (strcmp(wifi.names[i], chosen) == 0) {
                    row = i;
                }
            }
            selected_network = row;
        }
        if (wifi_open && (moved || other_screen)) {
            force_full = true;
        }
    });
}

extern "C" void pocket_toast(const char *value) {
    if (!renderer || !value) {
        return;
    }
    update([&] {
        snprintf(toast, sizeof(toast), "%s", value);
        toast_until_us = esp_timer_get_time() + TOAST_US;
    });
}

// Display commands target the square character canvas, leaving status visible.
extern "C" bool led_status_display_info(int *width, int *height) {
    if (!renderer) {
        return false;
    }
    if (width) {
        *width = W;
    }
    if (height) {
        *height = AVATAR;
    }
    return true;
}

extern "C" int led_status_display_bits(void) {
    return 1;
}

extern "C" bool led_status_draw_rect(int x, int y, int w, int h, const uint16_t *pixels) {
    if (!renderer || !bus.healthy() || !pixels || w <= 0 || h <= 0 || x < 0 || y < 0 || w > W - x ||
        h > AVATAR - y) {
        return false;
    }
    locked([&] {
        if (!loading) {
            memset(staging, 255, W * AVATAR);
            loading = true;
        }
        const uint8_t *bytes = reinterpret_cast<const uint8_t *>(pixels);
        for (int row = 0; row < h; ++row) {
            for (int col = 0; col < w; ++col) {
                size_t i = (row * w + col) * 2;
                staging[(y + row) * W + x + col] = luma(bytes[i] << 8 | bytes[i + 1]);
            }
        }
    });
    return true;
}

extern "C" void led_status_show_animation(void) {
    if (!renderer) {
        return;
    }
    update([&] {
        custom_avatar = false;
        loading = false;
        force_full = true;
    });
}

extern "C" void pocket_image_begin(void) {
    if (!renderer) {
        return;
    }
    locked([&] {
        memset(staging, 255, W * AVATAR);
        loading = true;
    });
}

extern "C" void pocket_image_abort(void) {
    if (!renderer) {
        return;
    }
    locked([&] { loading = false; });
}

extern "C" bool pocket_image_complete(void) {
    if (!renderer) {
        return false;
    }
    locked([&] {
        std::swap(avatar, staging);
        custom_avatar = true;
        loading = false;
        force_full = true;
        last_used_us = esp_timer_get_time();
    });
    return await_frame(request_frame());
}
