// Muse Pocket: portrait e-paper UI and physical controls for the X4
// Classic (no touch, no frontlight; seven buttons — side Left GPIO0, side Right GPIO7, Power
// GPIO3, bottom Left GPIO5, bottom Right GPIO2, Confirm GPIO8, Back GPIO9;
// GPIO6 is the SD power enable, EPD DC/RST/BUSY are 14/10/18).
#include "sdkconfig.h"
#include "pocket.h"
#include "BoardConfig.h"
#include "XteinkDetect.h"
#include "driver/Ssd1677Driver.h"
#include "driver/Uc8179Driver.h"
#include "driver/Uc8279X4Driver.h"
#include "driver/i2c_master.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_sleep.h"
#include "nvs.h"
#include "freertos/semphr.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
extern "C" {
#include "led_status.h"
#include "pixel_font.h"
#include "happy_anim.h"
#include "pocket_quotes.h"
#include "pocket_caption_history.h"
#include "pocket_apps.h"
#include "pocket_app_graphics.h"
#include "pocket_pomodoro.h"
}

namespace {
constexpr int W = 480, H = 800, AVATAR = 480, AVATAR_Y = 104;
constexpr size_t FRAME = 800 * 480 / 8;
constexpr uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
const char *TAG = "link.pocket.ui";

// Buttons, by GPIO number. A pressed button reads LOW. The side Left button
// (GPIO0) is not here: it belongs to the SDK's setup code in button.c.
constexpr int BUTTON_SIDE_RIGHT = 7;
constexpr int BUTTON_POWER = 3;
constexpr int BUTTON_BOTTOM_LEFT = 5;
constexpr int BUTTON_BOTTOM_RIGHT = 2;
constexpr int BUTTON_CONFIRM = 8;
constexpr int BUTTON_BACK = 9;

constexpr int PIN_SD_POWER = 6; // active low: HIGH switches the SD card off

// Battery gauge on the shared I2C bus.
constexpr int GAUGE_I2C_ADDRESS = 0x63;
constexpr uint8_t GAUGE_REG_PERCENT = 0x04;

// Durations in microseconds, the unit of esp_timer_get_time().
constexpr int64_t SECOND_US = 1000000;
constexpr int64_t MINUTE_US = 60 * SECOND_US;
constexpr int64_t TAP_MIN_US = 50000;                // anything shorter is contact bounce
constexpr int64_t HOLD_US = 3 * SECOND_US;           // press this long for a "hold" action
constexpr int64_t TOAST_US = 4 * SECOND_US;          // how long a footer message stays up
constexpr int64_t WAVE_US = 2100000;                 // length of the wave animation
constexpr int64_t WAVE_STEP_US = 350000;             // time between its frames
constexpr int64_t BATTERY_POLL_US = MINUTE_US;       // how often the gauge is read
constexpr int64_t FRAME_TIMEOUT_US = 20 * SECOND_US; // longest wait for a requested redraw

freeink::EpdBus bus;
freeink::PanelDriver *panel;
SemaphoreHandle_t lock_, image_done;
TaskHandle_t renderer;
uint8_t *canvas, *avatar, *staging, *frame, *shown;
bool custom_avatar = false, custom_status = false, loading = false, settings_open = false,
     flipped = false, sleeping = false;
bool recovery = false, force_full = true, initialized = false;
int selected_row = 0, cadence = 5, refreshes = 0, battery = -1;
int64_t last_status_us = 0, last_draw_us = 0;
uint32_t requested_frame = 0, finished_frame = 0;
led_state_t state = LED_STATE_BOOT;
char title[64] = "Muse Pocket", status[241] = "Pair with Muse to get started";
char toast[48] = "";
int64_t toast_until_us = 0;                 // transient button feedback line
pocket_caption_history_t caption_history{}; // recent Muse captions
int history_age = 0;                        // 0 = newest caption shown; >0 = browsing older ones
int quote_index = -1;                       // last quote shown, -1 = none yet
int64_t caption_updated_us = 0;             // when the newest Muse caption arrived

enum view_t {
    VIEW_MAIN,
    VIEW_APPS,
    VIEW_INFO,
    VIEW_POMO
};

view_t current_view = VIEW_MAIN;
int selected_app = 0;
int active_app = -1;       // pocket_app_id_t showing its graphic on main layout, -1 = character
bool pending_wave = false; // caption arrived in an app: wave once back on main
int64_t wave_until_us = 0;
int wave_phase = 0;
int64_t wave_phase_us = 0;
pocket_pomodoro_t pomodoro{};
bool pomodoro_ready = false;
int pomodoro_shown_minutes = -1;
i2c_master_bus_handle_t i2c_bus;
i2c_master_dev_handle_t gauge;
const int cadences[] = {2, 5, 15, 30};
constexpr int MENU_ROWS = 5, ROW_REFRESH = 0, ROW_ORIENTATION = 1, ROW_SLEEP = 2, ROW_RECOVERY = 3,
              ROW_BACK = 4;

const char *connection(led_state_t s) {
    switch (s) {
    case LED_STATE_SETUP_IDLE:
    case LED_STATE_BLE_ADVERTISING:
        return "Open Muse > Add gadget";
    case LED_STATE_BLE_CONNECTED:
        return "Phone connected";
    case LED_STATE_PAIRING_CONFIRM_REQUIRED:
        return "Press SIDE L to confirm";
    case LED_STATE_WS_CONNECTED:
        return "Connected to Muse";
    case LED_STATE_WS_DISCONNECTED:
        return "Reconnecting";
    case LED_STATE_UNPAIRED:
        return "Pairing required";
    case LED_STATE_ERROR:
        return "Connection error";
    case LED_STATE_WIFI_CONNECTING:
        return "Joining Wi-Fi";
    default:
        return "Connecting";
    }
}

void notify() {
    if (renderer) {
        xTaskNotifyGive(renderer);
    }
}

uint32_t request_frame() {
    xSemaphoreTake(lock_, portMAX_DELAY);
    uint32_t ticket = ++requested_frame;
    xSemaphoreGive(lock_);
    notify();
    return ticket;
}

bool await_frame(uint32_t ticket) {
    int64_t deadline = esp_timer_get_time() + FRAME_TIMEOUT_US;
    while (esp_timer_get_time() < deadline) {
        xSemaphoreTake(lock_, portMAX_DELAY);
        bool done = finished_frame >= ticket;
        xSemaphoreGive(lock_);
        if (done) {
            return bus.healthy();
        }
        xSemaphoreTake(image_done, pdMS_TO_TICKS(100));
    }
    return false;
}

void save_settings() {
    nvs_handle_t h;
    if (nvs_open("muse_pocket", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_u8(h, "cadence", cadence);
    nvs_set_u8(h, "flip", flipped);
    nvs_commit(h);
    nvs_close(h);
}

void load_settings() {
    nvs_handle_t h;
    uint8_t value;
    if (nvs_open("muse_pocket", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_u8(h, "cadence", &value) == ESP_OK &&
            (value == 2 || value == 5 || value == 15 || value == 30)) {
            cadence = value;
        }
        if (nvs_get_u8(h, "flip", &value) == ESP_OK) {
            flipped = value != 0;
        }
        nvs_close(h);
    }
}

bool i2c_read(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *data, size_t n) {
    if (!dev) {
        return false;
    }
    return i2c_master_transmit_receive(dev, &reg, 1, data, n, 50) == ESP_OK;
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

void rect(int x, int y, int w, int h, uint8_t color) {
    int x0 = std::max(0, x), y0 = std::max(0, y), x1 = std::min(W, x + w), y1 = std::min(H, y + h);
    for (int row = y0; row < y1; ++row) {
        if (x1 > x0) {
            memset(canvas + row * W + x0, color, x1 - x0);
        }
    }
}

void text(const char *str, int x, int y, int scale, int max_chars = 80) {
    for (int i = 0; str[i] && i < max_chars; ++i) {
        unsigned char ch = str[i];
        if (ch < 32 || ch > 126) {
            ch = '?';
        }
        const uint8_t *glyph = pixel_font[ch - 32];
        for (int gx = 0; gx < 5; ++gx) {
            for (int gy = 0; gy < 8; ++gy) {
                if (glyph[gx] & (1 << gy)) {
                    rect(x + (i * 6 + gx) * scale, y + gy * scale, scale, scale, 0);
                }
            }
        }
    }
}

void centred(const char *str, int y, int max_scale) {
    int len = strlen(str), scale = max_scale;
    while (scale > 2 && len * 6 * scale > W - 32) {
        --scale;
    }
    len = std::min(len, (W - 32) / (6 * scale));
    text(str, (W - len * 6 * scale) / 2, y, scale, len);
}

void wrapped(const char *str, int y) {
    // Four readable lines; preserve newlines and prefer word boundaries.
    size_t pos = 0, len = strlen(str);
    for (int line = 0; line < 4 && pos < len; ++line) {
        size_t end = std::min(pos + 35, len), newline = pos;
        while (newline < end && str[newline] != '\n') {
            ++newline;
        }
        if (newline < end) {
            end = newline;
        } else if (end < len) {
            size_t space = end;
            while (space > pos && str[space] != ' ') {
                --space;
            }
            if (space > pos) {
                end = space;
            }
        }
        char row[36] = {};
        memcpy(row, str + pos, end - pos);
        text(row, 30, y + line * 32, 2);
        pos = end;
        while (pos < len && (str[pos] == ' ' || str[pos] == '\n')) {
            ++pos;
        }
    }
}

uint8_t luma(uint16_t rgb) {
    int r = ((rgb >> 11) & 31) * 255 / 31, g = ((rgb >> 5) & 63) * 255 / 63,
        b = (rgb & 31) * 255 / 31;
    return (r * 77 + g * 150 + b * 29) >> 8;
}

void default_character() {
    constexpr int scale = 5, x0 = (W - HAPPY_ANIM_WIDTH * scale) / 2, y0 = AVATAR_Y + 70;
    for (int y = 0; y < HAPPY_ANIM_HEIGHT; ++y) {
        for (int x = 0; x < HAPPY_ANIM_WIDTH; ++x) {
            uint8_t c = happy_anim_frames[0][y * HAPPY_ANIM_WIDTH + x];
            uint16_t be = happy_anim_palette[c];
            rect(x0 + x * scale, y0 + y * scale, scale, scale,
                 c ? luma((be >> 8) | (be << 8)) : 255);
        }
    }
}

// Consistent footer hint bar (Apple HIG, adapted to button-only e-ink):
// Clarity — the primary action and its button are named in plain verbs;
// Discoverability — long-press paths are hinted, never the only path;
// Consistency — BACK always exits, CONFIRM always opens/confirms, the
// bottom pair always moves previous/next in lists; Feedback — a toast
// takes the primary slot so every press visibly answers; Deference —
// hints stay in this small footer, below the character and caption.
// Primary line is scale 2 (<=37 chars), secondary scale 1 (<=74 chars),
// both inside the 480px width with margins.
void draw_footer(const char *primary, const char *secondary) {
    rect(24, 742, W - 48, 2, 0);
    if (toast[0] && esp_timer_get_time() < toast_until_us) {
        int len = strlen(toast);
        if (len <= 37) {
            centred(toast, 752, 2);
        } else {
            text(toast, (W - std::min(len, 74) * 6) / 2, 756, 1, 74);
        }
    } else {
        centred(primary, 752, 2);
    }
    if (secondary) {
        int len = strlen(secondary);
        text(secondary, (W - std::min(len, 74) * 6) / 2, 780, 1, 74);
    }
}

// Embedded per-app graphic (480x480 1bpp, 1=white), nearest-neighbour
// scaled into a square at (x,y). Full size on the main layout; smaller
// above the content of full-screen views. Works offline; the character
// canvas is only replaced while the app is active.
void draw_app_art(pocket_art_id_t art, int x, int y, int size) {
    const uint8_t *bits = pocket_app_art[art];
    for (int row = 0; row < size; ++row) {
        int sy = row * POCKET_APP_ART_SIZE / size;
        for (int col = 0; col < size; ++col) {
            int sx = col * POCKET_APP_ART_SIZE / size;
            bool white = bits[sy * (POCKET_APP_ART_SIZE / 8) + sx / 8] & (0x80 >> (sx % 8));
            if (x + col >= 0 && x + col < W && y + row >= 0 && y + row < H) {
                canvas[(y + row) * W + x + col] = white ? 255 : 0;
            }
        }
    }
}

// Jolly wave: the character pixels are Muse-pushed, so the wave is an
// overlay in the canvas corner — a raised hand with motion arcs,
// alternating tilt. Drawn over a white disc so it stays readable
// whatever the character art is; the character itself is untouched.
void draw_wave_overlay() {
    int cx = 408 + (wave_phase ? 10 : -6), cy = AVATAR_Y + 62;
    for (int row = -58; row <= 58; ++row) {
        for (int col = -58; col <= 58; ++col) {
            if (col * col + row * row <= 58 * 58) {
                int px = cx + col, py = cy + row;
                if (px >= 0 && px < W && py >= 0 && py < H) {
                    canvas[py * W + px] = 255;
                }
            }
        }
    }
    // motion arcs, alternating radius with the phase
    for (int i = 0; i < 2; ++i) {
        int r = 44 + i * 16 + (wave_phase ? 5 : -5);
        for (int a = -70; a <= 30; ++a) {
            double rad = a * 3.14159265 / 180.0;
            int px = cx + int(r * cos(rad)), py = cy + int(r * sin(rad));
            rect(px - 3, py - 3, 7, 7, 0);
        }
    }
    // palm + fingers, tilted by phase
    int tilt = wave_phase ? 8 : -8;
    rect(cx - 17, cy - 6, 34, 40, 0);
    rect(cx - 13, cy + 2, 26, 26, 255);
    for (int f = 0; f < 4; ++f) {
        rect(cx - 16 + f * 9 + tilt * (f - 1) / 2, cy - 38, 7, 34, 0);
    }
    rect(cx + 16 + tilt / 2, cy - 14, 16, 8, 0); // thumb
}

void compose() {
    memset(canvas, 255, W * H);
    char bat[20];
    snprintf(bat, sizeof(bat), battery >= 0 ? "%d%%" : "--%%", battery);
    text("MUSE POCKET", 24, 20, 2);
    text(bat, 390, 20, 2);
    if (sleeping) {
        centred("Sleeping", 62, 4);
        default_character();
        centred("Press POWER to wake", 650, 2);
        return;
    }
    if (current_view == VIEW_APPS) {
        centred("Apps", 52, 4);
        draw_app_art(POCKET_ART_LAUNCHER, (W - 220) / 2, 92, 220);
        centred(pocket_apps[selected_app].hint, 322, 2);
        for (size_t i = 0; i < pocket_app_count; ++i) {
            int y = 356 + (int)i * 46;
            if ((int)i == selected_app) {
                rect(14, y, W - 28, 3, 0);
                rect(14, y + 38, W - 28, 3, 0);
                text(">", 22, y + 8, 3);
            }
            text(pocket_apps[i].name, 48, y + 10, 2);
        }
        draw_footer("CONFIRM Open   BACK Exit", "BOTTOM L/R Move - SIDE R Next - POWER Open");
        return;
    }
    if (current_view == VIEW_INFO) {
        centred("Info", 52, 4);
        draw_app_art(POCKET_ART_INFO, (W - 190) / 2, 92, 190);
        char line[64];
        snprintf(line, sizeof(line), "Battery: %s", battery >= 0 ? "" : "--%");
        if (battery >= 0) {
            snprintf(line, sizeof(line), "Battery: %d%%", battery);
        }
        text(line, 48, 310, 2);
        snprintf(line, sizeof(line), "Connection: %s", connection(state));
        text(line, 48, 362, 2);
        snprintf(line, sizeof(line), "Muse: %s", title);
        text(line, 48, 414, 2);
        if (caption_updated_us > 0) {
            int64_t mins = (esp_timer_get_time() - caption_updated_us) / MINUTE_US;
            if (mins < 1) {
                snprintf(line, sizeof(line), "Caption: just now");
            } else if (mins < 60) {
                snprintf(line, sizeof(line), "Caption: %lldm ago", (long long)mins);
            } else {
                snprintf(line, sizeof(line), "Caption: %lldh ago", (long long)(mins / 60));
            }
        } else {
            snprintf(line, sizeof(line), "Caption: none yet");
        }
        text(line, 48, 466, 2);
        snprintf(line, sizeof(line), "Captions kept: %d", caption_history.count);
        text(line, 48, 518, 2);
        snprintf(line, sizeof(line), "Refresh: every %ds", cadence);
        text(line, 48, 570, 2);
        snprintf(line, sizeof(line), "Recovery: %s",
                 recovery ? "CrossPoint ready" : "not verified");
        text(line, 48, 622, 2);
        draw_footer("CONFIRM Ask Muse   BACK Apps",
                    "BOTTOM R Quote - BOTTOM L History - POWER Ask Muse");
        return;
    }
    if (current_view == VIEW_POMO) {
        centred("Pomodoro", 52, 4);
        draw_app_art(POCKET_ART_POMODORO, (W - 230) / 2, 92, 230);
        const char *phase =
            pomodoro.phase == POCKET_POMO_FOCUS    ? "Focus"
            : pomodoro.phase == POCKET_POMO_BREAK  ? "Break"
            : pomodoro.phase == POCKET_POMO_PAUSED ? "Paused"
            : pomodoro.phase == POCKET_POMO_DONE
                ? (pomodoro.resume_phase == POCKET_POMO_FOCUS ? "Focus done!" : "Break done!")
                : "Ready";
        centred(phase, 340, 3);
        char mins[16];
        snprintf(mins, sizeof(mins), "%d min",
                 pocket_pomodoro_display_minutes(&pomodoro, esp_timer_get_time() / 1000));
        centred(mins, 400, 5);
        char line[64];
        snprintf(line, sizeof(line), "Focus %dm / Break %dm", pomodoro.focus_minutes,
                 pomodoro.break_minutes);
        centred(line, 500, 2);
        const char *primary = pomodoro.phase == POCKET_POMO_IDLE     ? "CONFIRM Start   BACK Apps"
                              : pomodoro.phase == POCKET_POMO_PAUSED ? "CONFIRM Resume   BACK Apps"
                              : pomodoro.phase == POCKET_POMO_DONE   ? "CONFIRM Next   BACK Apps"
                                                                     : "CONFIRM Pause   BACK Apps";
        draw_footer(primary, pomodoro.phase == POCKET_POMO_IDLE
                                 ? "BOTTOM R Focus length - BOTTOM L Reset - POWER Start"
                                 : "BOTTOM L Reset - SIDE R Apps - POWER Pause/Resume");
        return;
    }
    if (settings_open) {
        centred("Settings", 52, 4);
        draw_app_art(POCKET_ART_SETTINGS, (W - 190) / 2, 92, 190);
        char rows[MENU_ROWS][64];
        snprintf(rows[ROW_REFRESH], 64, "Refresh: every %ds", cadence);
        snprintf(rows[ROW_ORIENTATION], 64, "Orientation: %s", flipped ? "flipped" : "normal");
        snprintf(rows[ROW_SLEEP], 64, "Sleep");
        snprintf(rows[ROW_RECOVERY], 64, "%s",
                 recovery ? "Return to CrossPoint" : "CrossPoint not verified");
        snprintf(rows[ROW_BACK], 64, "Back to Muse");
        for (int i = 0; i < MENU_ROWS; ++i) {
            int y = 306 + i * 72; // below the Settings graphic
            if (i == selected_row) {
                rect(14, y, W - 28, 3, 0);
                rect(14, y + 54, W - 28, 3, 0);
                text(">", 22, y + 16, 3);
            }
            text(rows[i], 48, y + 18, 2);
        }
        if (selected_row == ROW_RECOVERY) {
            draw_footer(recovery ? "Hold POWER Return to CrossPoint" : "CrossPoint not verified",
                        "BOTTOM L/R Move - BACK Exit - CONFIRM Details");
        } else if (selected_row == ROW_SLEEP) {
            draw_footer("CONFIRM Sleep   BACK Exit", "BOTTOM L/R Move - SIDE R Next - POWER Sleep");
        } else if (selected_row == ROW_BACK) {
            draw_footer("CONFIRM Back to Muse   BACK Exit",
                        "BOTTOM L/R Move - SIDE R Next - POWER Open");
        } else {
            draw_footer("CONFIRM Change   BACK Exit",
                        "BOTTOM L/R Move - SIDE R Next - POWER Change");
        }
        return;
    }
    if (active_app >= 0) {
        centred(pocket_apps[active_app].name, 60, 4);
    } else {
        centred(title, 60, 4);
    }
    if (active_app >= 0) {
        draw_app_art(pocket_art_for_app(pocket_apps[active_app].id), 0, AVATAR_Y, AVATAR);
    } else if (custom_avatar) {
        memcpy(canvas + AVATAR_Y * W, avatar, AVATAR * W);
    } else {
        default_character();
    }
    if (active_app < 0 && esp_timer_get_time() < wave_until_us) {
        draw_wave_overlay();
    }
    rect(24, 603, W - 48, 2, 0);
    wrapped(status, 625);
    if (active_app >= 0) {
        const char *secondary = pocket_apps[active_app].id == POCKET_APP_QUOTES
                                    ? "BOTTOM R Another quote - BOTTOM L History"
                                : pocket_apps[active_app].id == POCKET_APP_HISTORY
                                    ? "BOTTOM L Older caption - BOTTOM R Quote"
                                    : "BOTTOM R Quote - BOTTOM L History";
        draw_footer("BACK Character   CONFIRM Apps", secondary);
    } else {
        draw_footer(state == LED_STATE_WS_CONNECTED ? "CONFIRM Apps   BOTTOM R Quote"
                                                    : connection(state),
                    "BACK Settings - BOTTOM L History - Hold BACK CrossPoint");
    }
}

void encode() {
    memset(frame, 255, FRAME);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            int px = flipped ? H - 1 - y : y, py = flipped ? x : W - 1 - x;
            uint8_t g = canvas[y * W + x];
            if (g < int(bayer[y % 4][x % 4]) * 16 + 8) {
                frame[py * 100 + px / 8] &= ~(0x80 >> (px % 8));
            }
        }
    }
}

void render_task(void *) {
    TickType_t wait = portMAX_DELAY;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, wait);
        wait = portMAX_DELAY;
        xSemaphoreTake(lock_, portMAX_DELAY);
        int64_t now = esp_timer_get_time();
        bool immediate =
            settings_open || sleeping || force_full || requested_frame > finished_frame;
        immediate = immediate || current_view != VIEW_MAIN || active_app >= 0 ||
                    now < wave_until_us; // wave frames bypass caption cadence
        if (!immediate && last_status_us > last_draw_us &&
            now - last_draw_us < cadence * SECOND_US) {
            wait = pdMS_TO_TICKS(
                std::max<int64_t>(1, (cadence * SECOND_US - (now - last_draw_us)) / 1000));
            xSemaphoreGive(lock_);
            continue;
        }
        compose();
        encode();
        bool changed = memcmp(frame, shown, FRAME) != 0;
        bool full = force_full || refreshes >= 10;
        bool go_to_sleep = sleeping;
        uint32_t ticket = requested_frame;
        force_full = false;
        xSemaphoreGive(lock_);
        if ((changed || full) && bus.healthy()) {
            panel->display(bus, frame, shown,
                           full ? freeink::RefreshMode::Full : freeink::RefreshMode::Fast, true);
            if (bus.healthy()) {
                memcpy(shown, frame, FRAME);
                xSemaphoreTake(lock_, portMAX_DELAY);
                refreshes = full ? 0 : refreshes + 1;
                last_draw_us = now;
                xSemaphoreGive(lock_);
            }
        }
        if (go_to_sleep) {
            if (bus.healthy()) {
                panel->deepSleep(bus);
            }
            // GPIO6 is the SD card's active-low power enable: HIGH powers it
            // down. GPIO2/GPIO5 are buttons on this board; never drive them.
            pinMode(PIN_SD_POWER, OUTPUT);
            digitalWrite(PIN_SD_POWER, HIGH);
        }
        xSemaphoreTake(lock_, portMAX_DELAY);
        finished_frame = ticket;
        xSemaphoreGive(lock_);
        xSemaphoreGive(image_done);
        if (go_to_sleep) {
            vTaskSuspend(nullptr);
        }
    }
}

void sleep_now() {
    xSemaphoreTake(lock_, portMAX_DELAY);
    sleeping = true;
    force_full = true;
    xSemaphoreGive(lock_);
    if (!await_frame(request_frame())) {
        ESP_LOGE(TAG, "sleep screen or panel power-down failed; leaving recovery buttons active");
        return;
    }
    gpio_hold_en(GPIO_NUM_10); // EPD RST on Classic (GPIO14 is EPD DC)
    gpio_hold_en(GPIO_NUM_1);  // peripheral power latch
    gpio_deep_sleep_hold_en();
    esp_sleep_enable_ext1_wakeup_io(1ULL << BUTTON_POWER, ESP_EXT1_WAKEUP_ANY_LOW);
    while (digitalRead(BUTTON_POWER) == LOW) {
        delay(30);
    }
    esp_deep_sleep_start();
}

void activate_settings_row() {
    xSemaphoreTake(lock_, portMAX_DELAY);
    switch (selected_row) {
    case ROW_REFRESH:
        for (int i = 0; i < 4; ++i) {
            if (cadence == cadences[i]) {
                cadence = cadences[(i + 1) % 4];
                break;
            }
        }
        save_settings();
        break;
    case ROW_ORIENTATION:
        flipped = !flipped;
        force_full = true;
        save_settings();
        break;
    case ROW_SLEEP:
        xSemaphoreGive(lock_);
        sleep_now();
        return;
    case ROW_RECOVERY: // Recovery requires a deliberate hold, never a tap.
        snprintf(toast, sizeof(toast), "%s",
                 recovery ? "Hold POWER to return to CrossPoint"
                          : "CrossPoint not verified - cannot return");
        toast_until_us = esp_timer_get_time() + TOAST_US;
        break;
    case ROW_BACK:
        settings_open = false;
        force_full = true;
        if (pending_wave && !sleeping) {
            pending_wave = false;
            wave_until_us = esp_timer_get_time() + WAVE_US;
            wave_phase = 0;
            wave_phase_us = esp_timer_get_time();
        }
        break;
    }
    xSemaphoreGive(lock_);
    notify();
}

// Classic bottom cluster: Left GPIO5, Right GPIO2, Confirm GPIO8, Back GPIO9
// (active-low; FreeInk XTEINK_X4_CLASSIC and PapyriX kX4ClassicProfile agree).
// Side Left GPIO0 stays with the SDK setup button; side Right/Power above.
void show_toast(const char *msg) {
    xSemaphoreTake(lock_, portMAX_DELAY);
    snprintf(toast, sizeof(toast), "%s", msg);
    toast_until_us = esp_timer_get_time() + TOAST_US;
    xSemaphoreGive(lock_);
    notify();
}

void ask_muse(int kind) { // one of POCKET_ASK_STATUS ... POCKET_ASK_BRIEF
    int result = pocket_request_caption(kind);
    show_toast(result == POCKET_ASK_QUEUED          ? "Asking Muse..."
               : result == POCKET_ASK_NOT_CONNECTED ? "Not connected to Muse yet"
                                                    : "Already asked - give it a moment");
}

void show_quote() { // local, offline: cute/ironic reading quote as caption
    xSemaphoreTake(lock_, portMAX_DELAY);
    active_app = POCKET_APP_QUOTES;
    force_full = true;
    quote_index = pocket_quote_next(quote_index, esp_random());
    snprintf(status, sizeof(status), "%s", pocket_quotes[quote_index]);
    history_age = 0; // Bottom Left still starts from the newest Muse caption
    last_status_us = esp_timer_get_time();
    xSemaphoreGive(lock_);
    notify();
}

void show_older_caption() { // cycle newest -> older -> newest ...
    xSemaphoreTake(lock_, portMAX_DELAY);
    int count = caption_history.count;
    if (count == 0) {
        xSemaphoreGive(lock_);
        show_toast("No captions yet");
        return;
    }
    active_app = POCKET_APP_HISTORY;
    force_full = true;
    history_age = (history_age + 1) % count;
    snprintf(status, sizeof(status), "%s",
             pocket_caption_history_get(&caption_history, history_age));
    last_status_us = esp_timer_get_time();
    xSemaphoreGive(lock_);
    char msg[48];
    if (history_age == 0) {
        snprintf(msg, sizeof(msg), "Latest caption");
    } else {
        snprintf(msg, sizeof(msg), "Caption %d of %d (older)", history_age + 1, count);
    }
    show_toast(msg);
}

void show_info_toast() { // battery, connection, caption freshness
    xSemaphoreTake(lock_, portMAX_DELAY);
    int bat = battery;
    led_state_t s = state;
    int64_t updated = caption_updated_us;
    xSemaphoreGive(lock_);
    char msg[64];
    char age[24] = "";
    if (updated > 0) {
        int64_t mins = (esp_timer_get_time() - updated) / MINUTE_US;
        if (mins < 1) {
            snprintf(age, sizeof(age), " - caption just now");
        } else if (mins < 60) {
            snprintf(age, sizeof(age), " - caption %dm ago", (int)mins);
        } else {
            snprintf(age, sizeof(age), " - caption %dh ago", (int)(mins / 60));
        }
    }
    if (bat >= 0) {
        snprintf(msg, sizeof(msg), "Battery %d%% - %s%s", bat, connection(s), age);
    } else {
        snprintf(msg, sizeof(msg), "Battery --%% - %s%s", connection(s), age);
    }
    show_toast(msg);
}

// Show a main-layout app: its graphic fills the character canvas until
// BACK returns to the character. Caption updates keep the graphic.
void show_app(pocket_app_id_t id) {
    xSemaphoreTake(lock_, portMAX_DELAY);
    current_view = VIEW_MAIN;
    active_app = id;
    force_full = true;
    xSemaphoreGive(lock_);
    notify();
}

// Back to the character on the main screen; wave once if a caption
// arrived while an app/view was up.
void exit_to_main() {
    xSemaphoreTake(lock_, portMAX_DELAY);
    current_view = VIEW_MAIN;
    active_app = -1;
    force_full = true;
    if (pending_wave && !sleeping) {
        pending_wave = false;
        wave_until_us = esp_timer_get_time() + WAVE_US;
        wave_phase = 0;
        wave_phase_us = esp_timer_get_time();
    }
    xSemaphoreGive(lock_);
    notify();
}

void launch_app(pocket_app_id_t id) {
    switch (id) {
    case POCKET_APP_STATUS:
        show_app(id);
        ask_muse(POCKET_ASK_STATUS);
        break;
    case POCKET_APP_QUOTES:
        show_app(id);
        show_quote();
        show_toast("BOTTOM R: another quote");
        break;
    case POCKET_APP_WEATHER:
        show_app(id);
        ask_muse(POCKET_ASK_WEATHER);
        break;
    case POCKET_APP_BRIEF:
        show_app(id);
        ask_muse(POCKET_ASK_BRIEF);
        break;
    case POCKET_APP_HISTORY:
        show_app(id);
        show_older_caption();
        break;
    case POCKET_APP_POMODORO:
        xSemaphoreTake(lock_, portMAX_DELAY);
        if (!pomodoro_ready) {
            pocket_pomodoro_init(&pomodoro);
            pomodoro_ready = true;
        }
        current_view = VIEW_POMO;
        active_app = -1;
        force_full = true;
        xSemaphoreGive(lock_);
        notify();
        break;
    case POCKET_APP_INFO:
        xSemaphoreTake(lock_, portMAX_DELAY);
        current_view = VIEW_INFO;
        active_app = -1;
        force_full = true;
        xSemaphoreGive(lock_);
        notify();
        break;
    case POCKET_APP_SETTINGS:
        xSemaphoreTake(lock_, portMAX_DELAY);
        current_view = VIEW_MAIN;
        active_app = -1;
        settings_open = true;
        selected_row = 0;
        xSemaphoreGive(lock_);
        notify();
        break;
    }
}

// A tap on one of the four bottom buttons. Holds are handled by the caller.
void on_bottom_tap(bool in_menu, int button) {
    if (in_menu) {
        if (button == BUTTON_BOTTOM_RIGHT) {
            xSemaphoreTake(lock_, portMAX_DELAY);
            selected_row = (selected_row + 1) % MENU_ROWS;
            xSemaphoreGive(lock_);
            notify();
        } else if (button == BUTTON_BOTTOM_LEFT) {
            xSemaphoreTake(lock_, portMAX_DELAY);
            selected_row = (selected_row + MENU_ROWS - 1) % MENU_ROWS;
            xSemaphoreGive(lock_);
            notify();
        } else if (button == BUTTON_CONFIRM) {
            activate_settings_row();
        } else if (button == BUTTON_BACK) {
            xSemaphoreTake(lock_, portMAX_DELAY);
            settings_open = false;
            xSemaphoreGive(lock_);
            exit_to_main();
        }
        return;
    }
    xSemaphoreTake(lock_, portMAX_DELAY);
    view_t view = current_view;
    xSemaphoreGive(lock_);
    if (view == VIEW_APPS) {
        if (button == BUTTON_BOTTOM_RIGHT) {
            xSemaphoreTake(lock_, portMAX_DELAY);
            selected_app = pocket_app_nav(selected_app, +1);
            xSemaphoreGive(lock_);
            notify();
        } else if (button == BUTTON_BOTTOM_LEFT) {
            xSemaphoreTake(lock_, portMAX_DELAY);
            selected_app = pocket_app_nav(selected_app, -1);
            xSemaphoreGive(lock_);
            notify();
        } else if (button == BUTTON_CONFIRM) {
            launch_app(pocket_apps[selected_app].id);
        } else if (button == BUTTON_BACK) {
            exit_to_main();
        }
    } else if (view == VIEW_INFO) {
        if (button == BUTTON_BACK) {
            xSemaphoreTake(lock_, portMAX_DELAY);
            current_view = VIEW_APPS;
            xSemaphoreGive(lock_);
            notify();
        } else if (button == BUTTON_CONFIRM) {
            launch_app(POCKET_APP_STATUS);
        } else if (button == BUTTON_BOTTOM_RIGHT) {
            show_app(POCKET_APP_QUOTES);
            show_quote();
        } else if (button == BUTTON_BOTTOM_LEFT) {
            show_app(POCKET_APP_HISTORY);
            show_older_caption();
        }
    } else if (view == VIEW_POMO) {
        int64_t now_ms = esp_timer_get_time() / 1000;
        const char *feedback = nullptr;
        xSemaphoreTake(lock_, portMAX_DELAY);
        if (button == BUTTON_CONFIRM) {
            pocket_pomodoro_confirm(&pomodoro, now_ms);
        } else if (button == BUTTON_BOTTOM_LEFT) {
            pocket_pomodoro_reset(&pomodoro);
            feedback = "Timer reset";
        } else if (button == BUTTON_BOTTOM_RIGHT) {
            if (pomodoro.phase == POCKET_POMO_IDLE) {
                pocket_pomodoro_adjust(&pomodoro);
            } else {
                feedback = "Focus length: set while Ready";
            }
        } else if (button == BUTTON_BACK) {
            current_view = VIEW_APPS;
        }
        pomodoro_shown_minutes = -1;
        xSemaphoreGive(lock_);
        notify();
        if (feedback) {
            show_toast(feedback);
        }
    } else { // main screen
        if (button == BUTTON_BOTTOM_RIGHT) {
            show_quote();
        } else if (button == BUTTON_BOTTOM_LEFT) {
            show_older_caption();
        } else if (button == BUTTON_CONFIRM) { // Confirm opens the mini-app launcher
            xSemaphoreTake(lock_, portMAX_DELAY);
            current_view = VIEW_APPS;
            active_app = -1;
            force_full = true;
            xSemaphoreGive(lock_);
            notify();
        } else if (button == BUTTON_BACK) {
            xSemaphoreTake(lock_, portMAX_DELAY);
            bool in_app = active_app >= 0;
            xSemaphoreGive(lock_);
            if (in_app) {
                exit_to_main(); // BACK: app graphic -> character
            } else {            // open Settings on the recovery row; hold to actually return
                xSemaphoreTake(lock_, portMAX_DELAY);
                settings_open = true;
                selected_row = ROW_RECOVERY;
                xSemaphoreGive(lock_);
                notify();
            }
        }
    }
}

void input_task(void *) {
    bool was_right = false, was_power = false, fired = false;
    int64_t right_down = 0, power_down = 0, last_battery = 0;
    for (;;) {
        int64_t now = esp_timer_get_time();
        bool right = digitalRead(BUTTON_SIDE_RIGHT) == LOW,
             power = digitalRead(BUTTON_POWER) == LOW;
        if (right && !was_right) {
            right_down = now;
        }
        if (!right && was_right && now - right_down >= TAP_MIN_US) {
            xSemaphoreTake(lock_, portMAX_DELAY);
            if (settings_open) {
                selected_row = (selected_row + 1) % MENU_ROWS;
            } else if (current_view == VIEW_APPS) {
                selected_app = pocket_app_nav(selected_app, +1);
            } else if (current_view != VIEW_MAIN) {
                current_view = VIEW_APPS;
            } else {
                settings_open = true;
                selected_row = 0;
                active_app = -1;
            }
            xSemaphoreGive(lock_);
            notify();
        }
        if (power && !was_power) {
            power_down = now;
            fired = false;
        }
        if (power && !fired && now - power_down >= HOLD_US) {
            fired = true;
            xSemaphoreTake(lock_, portMAX_DELAY);
            bool restore = settings_open && selected_row == ROW_RECOVERY && recovery;
            xSemaphoreGive(lock_);
            if (restore) {
                pocket_return_to_crosspoint();
            } else {
                sleep_now();
            }
        }
        if (!power && was_power && !fired && now - power_down >= TAP_MIN_US) {
            xSemaphoreTake(lock_, portMAX_DELAY);
            bool in_menu = settings_open;
            xSemaphoreGive(lock_);
            if (in_menu) {
                activate_settings_row();
            } else {
                xSemaphoreTake(lock_, portMAX_DELAY);
                view_t view = current_view;
                int app = selected_app;
                xSemaphoreGive(lock_);
                if (view == VIEW_APPS) {
                    launch_app(pocket_apps[app].id);
                } else if (view == VIEW_POMO) {
                    on_bottom_tap(false, BUTTON_CONFIRM);
                } else if (view == VIEW_INFO) {
                    on_bottom_tap(false, BUTTON_CONFIRM);
                } else {
                    xSemaphoreTake(lock_, portMAX_DELAY);
                    force_full = true;
                    xSemaphoreGive(lock_);
                    notify();
                    show_info_toast();
                }
            }
        }
        {
            static const int keys[4] = {BUTTON_BOTTOM_LEFT, BUTTON_BOTTOM_RIGHT, BUTTON_CONFIRM,
                                        BUTTON_BACK};
            static bool was_key[4] = {};
            static int64_t key_down[4] = {};
            static bool hold_fired[4] = {};
            for (int k = 0; k < 4; ++k) {
                bool down = digitalRead(keys[k]) == LOW;
                if (down && !was_key[k]) {
                    key_down[k] = now;
                    hold_fired[k] = false;
                }
                // Hold Back 3s on the main screen: return to CrossPoint, with
                // the same verified-recovery requirement as the settings row.
                if (keys[k] == BUTTON_BACK && down && !hold_fired[k] &&
                    now - key_down[k] >= HOLD_US) {
                    hold_fired[k] = true;
                    xSemaphoreTake(lock_, portMAX_DELAY);
                    bool restore =
                        !settings_open && current_view == VIEW_MAIN && active_app < 0 && recovery;
                    xSemaphoreGive(lock_);
                    if (restore) {
                        pocket_return_to_crosspoint();
                    } else {
                        xSemaphoreTake(lock_, portMAX_DELAY);
                        bool in_menu = settings_open;
                        view_t view = current_view;
                        xSemaphoreGive(lock_);
                        xSemaphoreTake(lock_, portMAX_DELAY);
                        bool in_app = active_app >= 0;
                        xSemaphoreGive(lock_);
                        show_toast(in_menu             ? "BACK exits Settings"
                                   : in_app            ? "BACK returns to character first"
                                   : view == VIEW_MAIN ? "CrossPoint not verified"
                                                       : "BACK goes to Apps");
                    }
                }
                // Hold Confirm 3s on the main screen: status + character redraw.
                if (keys[k] == BUTTON_CONFIRM && down && !hold_fired[k] &&
                    now - key_down[k] >= HOLD_US) {
                    hold_fired[k] = true;
                    xSemaphoreTake(lock_, portMAX_DELAY);
                    bool main_view = !settings_open && current_view == VIEW_MAIN && active_app < 0;
                    xSemaphoreGive(lock_);
                    if (main_view) {
                        ask_muse(POCKET_ASK_STATUS_AND_CHARACTER);
                    } else {
                        show_toast("Hold CONFIRM: status, on main screen");
                    }
                }
                if (!down && was_key[k] && now - key_down[k] >= TAP_MIN_US && !hold_fired[k]) {
                    xSemaphoreTake(lock_, portMAX_DELAY);
                    bool in_menu = settings_open;
                    xSemaphoreGive(lock_);
                    on_bottom_tap(in_menu, keys[k]);
                }
                was_key[k] = down;
            }
            // Pomodoro runs in the background; redraw only on minute change.
            if (pomodoro_ready) {
                xSemaphoreTake(lock_, portMAX_DELAY);
                int done = pocket_pomodoro_tick(&pomodoro, now / 1000);
                int mins = pocket_pomodoro_display_minutes(&pomodoro, now / 1000);
                bool in_pomo = current_view == VIEW_POMO;
                xSemaphoreGive(lock_);
                if (done) {
                    xSemaphoreTake(lock_, portMAX_DELAY);
                    force_full = true;
                    xSemaphoreGive(lock_);
                    show_toast(pomodoro.resume_phase == POCKET_POMO_FOCUS
                                   ? "Focus done! Confirm: break"
                                   : "Break done! Confirm: reset");
                } else if (in_pomo && mins != pomodoro_shown_minutes) {
                    pomodoro_shown_minutes = mins;
                    notify();
                }
            }
            // Wave animation: alternate the overlay tilt every 350ms
            // for ~2.1s (6 frames), then one clean redraw.
            if (wave_until_us && now < wave_until_us && now - wave_phase_us >= WAVE_STEP_US) {
                xSemaphoreTake(lock_, portMAX_DELAY);
                wave_phase ^= 1;
                wave_phase_us = now;
                xSemaphoreGive(lock_);
                notify();
            } else if (wave_until_us && now >= wave_until_us) {
                xSemaphoreTake(lock_, portMAX_DELAY);
                wave_until_us = 0;
                force_full = true;
                xSemaphoreGive(lock_);
                notify();
            }
            if (toast[0] && now >= toast_until_us) {
                xSemaphoreTake(lock_, portMAX_DELAY);
                toast[0] = 0;
                xSemaphoreGive(lock_);
                notify();
            }
        }
        if (now - last_battery >= BATTERY_POLL_US || !last_battery) {
            uint8_t soc = 0;
            if (i2c_read(gauge, GAUGE_REG_PERCENT, &soc, 1) && soc <= 100) {
                xSemaphoreTake(lock_, portMAX_DELAY);
                battery = soc;
                xSemaphoreGive(lock_);
                notify();
            }
            last_battery = now;
        }
        was_right = right;
        was_power = power;
        delay(30);
    }
}
} // namespace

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
    pinMode(BUTTON_SIDE_RIGHT, INPUT_PULLUP);
    pinMode(BUTTON_POWER, INPUT_PULLUP);
    pinMode(BUTTON_BOTTOM_LEFT, INPUT_PULLUP);
    pinMode(BUTTON_BOTTOM_RIGHT, INPUT_PULLUP);
    pinMode(BUTTON_CONFIRM, INPUT_PULLUP);
    pinMode(BUTTON_BACK, INPUT_PULLUP);
    if (xTaskCreate(render_task, "pocket_display", 6144, nullptr, 3, &renderer) != pdPASS) {
        return false;
    }
    if (xTaskCreate(input_task, "pocket_input", 6144, nullptr, 2, nullptr) != pdPASS) {
        return false;
    }
    xSemaphoreTake(lock_, portMAX_DELAY);
    initialized = true;
    xSemaphoreGive(lock_);
    notify();
    return true;
}

extern "C" bool pocket_local_boot_ready(void) {
    if (!renderer || !lock_) {
        return false;
    }
    xSemaphoreTake(lock_, portMAX_DELAY);
    bool ready = initialized && recovery && last_draw_us > 0 && bus.healthy();
    xSemaphoreGive(lock_);
    return ready;
}

extern "C" void led_status_set_state(led_state_t value) {
    if (!renderer) {
        return;
    }
    xSemaphoreTake(lock_, portMAX_DELAY);
    state = value;
    if (value == LED_STATE_WS_CONNECTED && !custom_status) {
        snprintf(status, sizeof(status), "Ready for your Muse");
    }
    last_status_us = esp_timer_get_time();
    xSemaphoreGive(lock_);
    notify();
}

extern "C" void led_status_set_title(const char *value) {
    if (!renderer) {
        return;
    }
    xSemaphoreTake(lock_, portMAX_DELAY);
    snprintf(title, sizeof(title), "%s", value && *value ? value : "Muse Pocket");
    last_status_us = esp_timer_get_time();
    xSemaphoreGive(lock_);
    notify();
}

extern "C" void pocket_set_status(const char *value) {
    if (!renderer) {
        return;
    }
    xSemaphoreTake(lock_, portMAX_DELAY);
    custom_status = true;
    snprintf(status, sizeof(status), "%s", value ? value : "");
    last_status_us = esp_timer_get_time();
    pocket_caption_history_push(&caption_history, status);
    history_age = 0;
    caption_updated_us = last_status_us;
    // New caption: wave now on the character screen, else queue one
    // wave for the return to main. The app graphic stays up meanwhile.
    switch (pocket_wave_on_caption(sleeping, !settings_open && current_view == VIEW_MAIN,
                                   active_app >= 0)) {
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
    xSemaphoreGive(lock_);
    notify();
}

extern "C" void pocket_toast(const char *value) {
    if (!renderer || !value) {
        return;
    }
    xSemaphoreTake(lock_, portMAX_DELAY);
    snprintf(toast, sizeof(toast), "%s", value);
    toast_until_us = esp_timer_get_time() + TOAST_US;
    xSemaphoreGive(lock_);
    notify();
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
    xSemaphoreTake(lock_, portMAX_DELAY);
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
    xSemaphoreGive(lock_);
    return true;
}

extern "C" void led_status_show_animation(void) {
    if (!renderer) {
        return;
    }
    xSemaphoreTake(lock_, portMAX_DELAY);
    custom_avatar = false;
    loading = false;
    force_full = true;
    xSemaphoreGive(lock_);
    notify();
}

extern "C" void pocket_image_begin(void) {
    if (!renderer) {
        return;
    }
    xSemaphoreTake(lock_, portMAX_DELAY);
    memset(staging, 255, W * AVATAR);
    loading = true;
    xSemaphoreGive(lock_);
}

extern "C" void pocket_image_abort(void) {
    if (!renderer) {
        return;
    }
    xSemaphoreTake(lock_, portMAX_DELAY);
    loading = false;
    xSemaphoreGive(lock_);
}

extern "C" bool pocket_image_complete(void) {
    if (!renderer) {
        return false;
    }
    xSemaphoreTake(lock_, portMAX_DELAY);
    std::swap(avatar, staging);
    custom_avatar = true;
    loading = false;
    force_full = true;
    xSemaphoreGive(lock_);
    return await_frame(request_frame());
}
