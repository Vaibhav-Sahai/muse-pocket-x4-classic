// Muse Pocket: portrait e-paper UI and physical controls for the X4
// Classic (no touch, no frontlight; seven buttons — side Left GPIO0, side Right GPIO7, Power
// GPIO3, bottom Left GPIO5, bottom Right GPIO2, Confirm GPIO8, Back GPIO9;
// GPIO6 is the SD power enable, EPD DC/RST/BUSY are 14/10/18).
//
// This internal header is shared by the files that make up the screen and buttons:
//   pocket_status.cpp   shared state, saved settings, start-up, the API other files call
//   pocket_buttons.cpp  reads the buttons and decides what each press does
//   pocket_actions.cpp  what the presses do: toasts, quotes, captions, opening apps
//   pocket_screens.cpp  what each screen shows
//   pocket_draw.cpp     drawing helpers: text, rectangles, graphics, icons, the button bar
//   pocket_render.cpp   the task that sends each frame to the panel, and going to sleep
#pragma once
#include "sdkconfig.h"
#include "driver/PanelDriver.h" // also brings in pinMode, digitalRead, delay and GPIO names
#include "driver/i2c_master.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <cstddef>
#include <cstdint>
extern "C" {
#include "led_status.h"
#include "pocket.h"
#include "pocket_caption_history.h"
#include "pocket_apps.h"
#include "pocket_app_graphics.h"
#include "pocket_pomodoro.h"
#include "pocket_plushie.h"
}

namespace pocket_ui {
constexpr int W = 480, H = 800, AVATAR = 480, AVATAR_Y = 104;
constexpr size_t FRAME = 800 * 480 / 8;

// Buttons, by GPIO number. A pressed button reads LOW. The SDK's setup code in button.c
// reads Side Left as well, for pairing: see pocket_uses_side_left().
constexpr int BUTTON_SIDE_LEFT = 0;
constexpr int BUTTON_SIDE_RIGHT = 7;
constexpr int BUTTON_POWER = 3;
constexpr int BUTTON_BOTTOM_LEFT = 5;
constexpr int BUTTON_BOTTOM_RIGHT = 2;
constexpr int BUTTON_CONFIRM = 8;
constexpr int BUTTON_BACK = 9;

constexpr int PIN_SD_POWER = 6;  // active low: HIGH switches the SD card off
// The charger's status line: HIGH while it charges, LOW when full or unplugged. FreeInk
// found it on the X4 Pro and lists the same pin for the Classic.
constexpr int PIN_CHARGING = 21;

// Battery gauge, a CW2017, on the shared I2C bus. Registers and values as in FreeInk's driver.
constexpr int GAUGE_I2C_ADDRESS = 0x63;
constexpr uint8_t GAUGE_REG_VERSION = 0x00;
constexpr uint8_t GAUGE_REG_PERCENT = 0x04;
constexpr uint8_t GAUGE_REG_MODE = 0x08;
constexpr uint8_t GAUGE_VERSION_STARTING = 0xA0; // what the version reads until it has started
constexpr uint8_t GAUGE_MODE_SLEEP = 0xF0, GAUGE_MODE_RESTART = 0x30, GAUGE_MODE_RUN = 0x00;
constexpr int GAUGE_MISSES = 3; // this many failed readings in a row: show no percentage

// Durations in microseconds, the unit of esp_timer_get_time().
constexpr int64_t SECOND_US = 1000000;
constexpr int64_t MINUTE_US = 60 * SECOND_US;
constexpr int64_t TAP_MIN_US = 50000;                // anything shorter is contact bounce
constexpr int64_t LONG_PRESS_US = 600000;            // the side button under the thumb becomes Confirm
constexpr int64_t HOLD_US = 3 * SECOND_US;           // press this long for a "hold" action
constexpr int64_t HINT_US = SECOND_US;               // and this long to be told about it
constexpr int64_t TOAST_US = 4 * SECOND_US;          // how long a message stays up
constexpr int64_t QUESTION_READ_US = SECOND_US;      // a question is up this long before a press answers
constexpr int64_t WAVE_US = 2100000;                 // length of the wave animation
constexpr int64_t WAVE_STEP_US = 350000;             // time between its frames
constexpr int64_t BATTERY_POLL_US = MINUTE_US;       // how often the gauge is read
constexpr int64_t GAUGE_RETRY_US = 5 * SECOND_US;    // after a failed reading; it starts in 4
constexpr int64_t CHARGING_SETTLE_US = SECOND_US;    // the charger's line must hold this long
constexpr int64_t IDLE_SLEEP_US = 5 * MINUTE_US;     // unused for this long: sleep
constexpr int64_t PLUSHIE_SAVE_US = 2 * SECOND_US;   // after its last pat or snack: a burst is one write
constexpr int64_t FRAME_TIMEOUT_US = 20 * SECOND_US; // longest wait for a requested redraw

// Where the buttons are, in canvas pixels: the middle of each bottom button from the left
// edge, and of the two on the sides from the top. Measured on a photo, to about 5 pixels.
constexpr int BACK_X = 88, CONFIRM_X = 179, LEFT_X = 302, RIGHT_X = 393;
constexpr int SIDE_Y = 242, POWER_Y = 65;

constexpr int MENU_ROWS = 6, ROW_REFRESH = 0, ROW_HAND = 1, ROW_WIFI = 2, ROW_SLEEP = 3,
              ROW_AUTO_SLEEP = 4, ROW_RECOVERY = 5;

enum view_t {
    VIEW_MAIN,
    VIEW_APPS,
    VIEW_INFO,
    VIEW_POMO,
    VIEW_PLUSHIE
};

// One button on the current screen: the icon beside it and what it does.
// No icon and no tap means the button does nothing here.
struct control_t {
    pocket_icon_t icon;
    void (*tap)();
    void (*hold)();   // after HOLD_US; without one, a long press is a tap
    const char *hint; // what holding on will do, shown after HINT_US
};

// The four at the bottom, and the two on the sides: `down` is the one under the thumb of the
// hand holding the reader, `up` the other.
struct controls_t {
    control_t back, confirm, left, right, up, down;
};

// Shared state, defined in pocket_status.cpp. lock_ protects all of it that changes
// after start-up; take it with update(), locked() or Locked below.
extern const char *TAG;
extern freeink::EpdBus bus;
extern freeink::PanelDriver *panel;
extern SemaphoreHandle_t lock_, image_done;
extern TaskHandle_t renderer;
extern uint8_t *canvas, *avatar, *frame, *shown;
extern bool custom_avatar, settings_open, left_handed, sleeping;
extern bool auto_sleep; // a setting: sleep after IDLE_SLEEP_US
extern bool recovery;
extern bool force_full; // redraw everything now, with a full refresh
extern bool new_words;  // the title or status changed: a fast refresh would leave the old one showing
extern int selected_row, cadence, battery;
extern bool charging;
constexpr int cadences[] = {2, 5, 15, 30}; // the choices for `cadence`, in seconds
constexpr int CADENCES = 4;
extern int64_t last_status_us, last_draw_us;
extern int64_t last_used_us; // the last button press, or caption or picture from Muse
extern led_state_t state;
extern char title[64], status[241], app_text[241];
extern char toast[64];
extern int64_t toast_until_us;
extern char question[241];       // from Muse, over every screen until it is answered; "" for none
extern bool question_answerable; // it has been on the screen for QUESTION_READ_US
extern int question_number;      // counts the questions, to tell them apart
extern int question_drawn;       // the number of the last one that reached the screen
extern int64_t question_drawn_us;
extern pocket_caption_history_t caption_history;
extern int history_age;
extern int64_t caption_updated_us;
extern bool wifi_open;       // the Wi-Fi screen, inside Settings
extern pocket_wifi_t wifi;   // what it shows: the saved networks, then a row to add one
extern int selected_network; // the highlighted row, wifi.count for the one that adds
extern int wifi_changes;     // counts changes of the list, which move its rows
extern view_t current_view;
extern int selected_app;
extern int active_app;
extern bool back_to_apps;
extern bool pending_wave;
extern int64_t wave_until_us;
extern int wave_phase;
extern int64_t wave_phase_us;
extern pocket_pomodoro_t pomodoro;
extern bool pomodoro_ready;
// The Plushie app. What the plushie does about a press is a few poses, one after the other,
// each for its time once the screen shows it.
extern pocket_plushie_t plushie;
extern pocket_plushie_reaction_t plushie_reaction;
extern int plushie_pose;              // the pose of it that it is in, counting from 0
extern int plushie_pose_number;       // counts every pose it strikes, to tell them apart
extern int64_t plushie_pose_us;       // when it struck this one
extern int plushie_pose_composed;     // the number of the one in the last compose(), else 0
extern int plushie_pose_drawn;        // the number of the last one that reached the screen
extern int64_t plushie_pose_drawn_us; // and when
extern int64_t plushie_save_at_us; // when input_task is to save it; 0 once it has
extern i2c_master_dev_handle_t gauge;

// pocket_render.cpp
void notify();
uint32_t request_frame();
bool await_frame(uint32_t ticket);
void render_task(void *);
void sleep_now();

// pocket_draw.cpp
void rect(int x, int y, int w, int h, uint8_t color);
void text(const char *str, int x, int y, int scale, int max_chars = 80);
void centred(const char *str, int y, int max_scale);
void wrapped(const char *str, int y);
uint8_t luma(uint16_t rgb);
void disc(int cx, int cy, int radius, uint8_t color);
void default_character();
void default_character(bool asleep);
void draw_plushie(bool eyes_closed, int right, int up);
int plushie_head_top(bool eyes_closed);
void draw_zs(int count);
void draw_icon(pocket_icon_t icon, int x, int y, int scale, bool upside_down = false);
void draw_controls(const controls_t &controls);
void draw_notice(const char *message);
void draw_edge_arrow(bool right_edge, int y);
void draw_battery();
void draw_app_art(pocket_art_id_t art, int x, int y, int size);
void draw_wave_overlay();
void draw_question_mark();

// pocket_screens.cpp
const char *connection(led_state_t s);
void compose();

// pocket_actions.cpp
void activate_settings_row();
int refresh_choice();
void step_refresh(int step);
void show_toast(const char *msg);
void ask_muse(int kind);
void ask_again();
void show_quote(int step);
void show_caption(int age);
void open_quotes();
void open_history();
void open_settings();
void open_wifi();
void close_wifi();
void stop_wifi();
void ask_wifi(int request);
void open_apps();
void show_info_toast();
void show_app(pocket_app_id_t id);
void go_back();
void close_question();
void answer_question(bool yes);
void dismiss_question();
void leave_muse();
void launch_app(pocket_app_id_t id);
void pat_plushie();
void feed_plushie();
void nap_plushie();
bool plushie_moves_on(int64_t now);

// pocket_buttons.cpp
controls_t current_controls();
void input_task(void *);

// pocket_status.cpp
void save_settings();

// Holds the UI lock until the end of the enclosing block.
struct Locked {
    Locked() {
        xSemaphoreTake(lock_, portMAX_DELAY);
    }

    ~Locked() {
        xSemaphoreGive(lock_);
    }

    Locked(const Locked &) = delete;
    Locked &operator=(const Locked &) = delete;
};

// Run `body` while holding the UI lock and return what it returns.
// The lock is not recursive: `body` must not call anything that takes it.
template <typename Body> auto locked(Body body) {
    Locked hold;
    return body();
}

// Change UI state under the lock, then ask for a redraw.
template <typename Change> void update(Change change) {
    locked(change);
    notify();
}
} // namespace pocket_ui
