// Reads the buttons, the battery gauge and the charger, and decides what each press does.
#include "pocket_ui.h"
#include "esp_log.h"
#include "pocket.h"
#include <algorithm>
#include <cstring>

namespace pocket_ui {
namespace {
int pomodoro_shown_minutes = -1;
const char *const LEAVE_HINT = "Keep holding for CrossPoint";

bool i2c_read(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *data, size_t n) {
    if (!dev) {
        return false;
    }
    return i2c_master_transmit_receive(dev, &reg, 1, data, n, 50) == ESP_OK;
}

// Keeps the battery's profile, which the gauge already holds and needs.
void restart_gauge() {
    for (uint8_t mode : {GAUGE_MODE_SLEEP, GAUGE_MODE_RESTART, GAUGE_MODE_RUN}) {
        const uint8_t message[] = {GAUGE_REG_MODE, mode};
        if (i2c_master_transmit(gauge, message, sizeof(message), 50) != ESP_OK) {
            return; // the next reading finds it stopped and tries again
        }
        delay(20);
    }
}

// Reads the battery, and returns how long to wait before the next reading. A gauge that is
// asleep still answers, with an old percentage, so check that it runs before believing it.
int64_t read_battery() {
    static int misses = 0;
    uint8_t mode = 0, version = 0, percent = 0;
    bool answered = i2c_read(gauge, GAUGE_REG_MODE, &mode, 1) &&
                    i2c_read(gauge, GAUGE_REG_VERSION, &version, 1) &&
                    i2c_read(gauge, GAUGE_REG_PERCENT, &percent, 1);
    if (answered && mode == GAUGE_MODE_RUN && version != GAUGE_VERSION_STARTING &&
        percent <= 100) {
        misses = 0;
        update([&] { battery = percent; });
        return BATTERY_POLL_US;
    }
    misses = std::min(misses + 1, GAUGE_MISSES);
    // One that is starting only needs time, unless it never finishes.
    if (answered && (mode != GAUGE_MODE_RUN || misses == GAUGE_MISSES)) {
        ESP_LOGW(TAG, "battery gauge not running (mode %02x, version %02x); restarting it", mode,
                 version);
        restart_gauge();
    }
    if (misses < GAUGE_MISSES) {
        return GAUGE_RETRY_US;
    }
    if (battery >= 0) { // only this task changes it
        update([&] { battery = -1; });
    }
    return BATTERY_POLL_US;
}

void move_row(int step) {
    update([&] { selected_row = (selected_row + step + MENU_ROWS) % MENU_ROWS; });
}

void move_network(int step) {
    update([&] {
        int rows = wifi.count + 1;
        selected_network = (selected_network + step + rows) % rows;
    });
}

void move_app(int step) {
    update([&] { selected_app = pocket_app_nav(selected_app, step); });
}

void adjust_focus(int step) {
    update([&] { pocket_pomodoro_adjust(&pomodoro, step); });
}

void confirm_pomodoro() {
    update([&] { pocket_pomodoro_confirm(&pomodoro, esp_timer_get_time() / 1000); });
}

void reset_pomodoro() {
    update([&] { pocket_pomodoro_reset(&pomodoro); });
}

// A button that acts on a tap, however long.
control_t tap(pocket_icon_t icon, void (*action)()) {
    return {icon, action, nullptr, nullptr};
}

controls_t pomodoro_controls() {
    const control_t back = tap(POCKET_ICON_BACK, go_back);
    const control_t reset = tap(POCKET_ICON_AGAIN, reset_pomodoro);
    switch (pomodoro.phase) {
    case POCKET_POMO_IDLE:
        return {back,
                tap(POCKET_ICON_PLAY, confirm_pomodoro),
                tap(POCKET_ICON_MINUS, [] { adjust_focus(-1); }),
                tap(POCKET_ICON_PLUS, [] { adjust_focus(+1); }),
                {},
                {}};
    case POCKET_POMO_FOCUS:
    case POCKET_POMO_BREAK: // no reset while it runs: one stray press would lose the timer
        return {back, tap(POCKET_ICON_PAUSE, confirm_pomodoro), {}, {}, {}, {}};
    case POCKET_POMO_PAUSED:
        return {back, tap(POCKET_ICON_PLAY, confirm_pomodoro), reset, {}, {}, {}};
    case POCKET_POMO_DONE:
        if (pomodoro.resume_phase == POCKET_POMO_FOCUS) { // on to the break, or skip it
            return {back, tap(POCKET_ICON_CUP, confirm_pomodoro), reset, {}, {}, {}};
        }
        return {back, tap(POCKET_ICON_CHECK, confirm_pomodoro), {}, {}, {}, {}};
    }
    return {back, {}, {}, {}, {}, {}};
}

// Asleep, a pat wakes it; it does not eat or go to bed again.
controls_t plushie_controls() {
    controls_t controls = {tap(POCKET_ICON_BACK, go_back),
                           tap(POCKET_ICON_HEART, pat_plushie),
                           {},
                           {},
                           {},
                           {}};
    if (!plushie.napping) {
        controls.left = tap(POCKET_ICON_COOKIE, feed_plushie);
        controls.right = tap(POCKET_ICON_MOON, nap_plushie);
    }
    return controls;
}

controls_t settings_controls() {
    controls_t controls = {tap(POCKET_ICON_BACK, go_back),
                           tap(POCKET_ICON_CHECK, activate_settings_row),
                           {},
                           {},
                           tap(POCKET_ICON_UP, [] { move_row(-1); }),
                           tap(POCKET_ICON_DOWN, [] { move_row(+1); })};
    switch (selected_row) {
    case ROW_REFRESH:
        if (refresh_choice() > 0) {
            controls.left = tap(POCKET_ICON_MINUS, [] { step_refresh(-1); });
        }
        if (refresh_choice() + 1 < CADENCES) {
            controls.right = tap(POCKET_ICON_PLUS, [] { step_refresh(+1); });
        }
        break;
    case ROW_SLEEP:
        controls.confirm.icon = POCKET_ICON_MOON;
        break;
    case ROW_RECOVERY:
        controls.confirm = {};
        if (recovery) {
            controls.confirm = {POCKET_ICON_LEAVE, activate_settings_row, leave_muse, LEAVE_HINT};
        }
        break;
    }
    return controls;
}

controls_t wifi_controls() {
    controls_t controls = {tap(POCKET_ICON_BACK, close_wifi), {}, {}, {}, {}, {}};
    if (wifi.stage == POCKET_WIFI_CAN_STOP) {
        controls.back.tap = stop_wifi;
    }
    if (wifi.password[0]) { // the phone has the next step
        return controls;
    }
    controls.up = tap(POCKET_ICON_UP, [] { move_network(-1); });
    controls.down = tap(POCKET_ICON_DOWN, [] { move_network(+1); });
    if (wifi.stage != POCKET_WIFI_IDLE) {
        return controls;
    }
    if (selected_network >= wifi.count) {
        controls.confirm = tap(POCKET_ICON_PLUS, [] { ask_wifi(POCKET_WIFI_ADD); });
        return controls;
    }
    controls.confirm = {POCKET_ICON_CHECK, [] { ask_wifi(POCKET_WIFI_JOIN); },
                        [] { ask_wifi(POCKET_WIFI_FORGET); }, "Keep holding to forget it"};
    if (strcmp(wifi.names[selected_network], wifi.current) == 0) {
        controls.confirm.tap = [] { show_toast("Already connected to it"); };
    }
    return controls;
}

controls_t history_controls() {
    controls_t controls = {tap(POCKET_ICON_BACK, go_back), {}, {}, {}, {}, {}};
    if (history_age + 1 < caption_history.count) {
        controls.left = tap(POCKET_ICON_PREVIOUS,
                            [] { show_caption(locked([&] { return history_age + 1; })); });
    }
    if (history_age > 0) {
        controls.right = tap(POCKET_ICON_NEXT,
                             [] { show_caption(locked([&] { return history_age - 1; })); });
    }
    controls.up = tap(POCKET_ICON_NONE, controls.left.tap);
    controls.down = tap(POCKET_ICON_NONE, controls.right.tap);
    return controls;
}
} // namespace

// What the buttons do on the current screen, and the icons that say so. The icons on the
// screen and the presses both come from here, so they cannot disagree. The rules:
//   Back is one step back. The main screen has none, so there it opens Settings.
//   Confirm is the main action.
//   Left and Right are less and more, or previous and next. On the main screen and in Apps
//   they are two shortcuts, the same ones.
//   The side buttons move: up and down in a menu, previous and next in Quotes and History.
//   A long press of the one for down is Confirm, on every screen. keep_pressing() sees to
//   that by looking up Confirm here, so the two cannot differ.
//   A question from Muse is over every screen: Left is no and Right is yes. Confirm does
//   nothing there, so that a long press of the side button cannot answer by accident, and
//   nothing does until the question has been up long enough to read.
// Call it with the lock held. The functions in it take the lock, so call those without.
controls_t current_controls() {
    const control_t back = tap(POCKET_ICON_BACK, go_back);
    if (question[0]) {
        if (!question_answerable) {
            return {};
        }
        return {tap(POCKET_ICON_BACK, dismiss_question),
                {},
                tap(POCKET_ICON_CROSS, [] { answer_question(false); }),
                tap(POCKET_ICON_CHECK, [] { answer_question(true); }),
                {},
                {}};
    }
    if (settings_open) {
        return wifi_open ? wifi_controls() : settings_controls();
    }
    switch (current_view) {
    case VIEW_APPS:
        return {back,
                tap(POCKET_ICON_CHECK,
                    [] { launch_app(pocket_apps[locked([&] { return selected_app; })].id); }),
                tap(POCKET_ICON_CLOCK, [] { launch_app(POCKET_APP_HISTORY); }),
                tap(POCKET_ICON_QUOTE, [] { launch_app(POCKET_APP_QUOTES); }),
                tap(POCKET_ICON_UP, [] { move_app(-1); }),
                tap(POCKET_ICON_DOWN, [] { move_app(+1); })};
    case VIEW_INFO:
        return {back, {}, {}, {}, {}, {}};
    case VIEW_POMO:
        return pomodoro_controls();
    case VIEW_PLUSHIE:
        return plushie_controls();
    case VIEW_MAIN:
        break;
    }
    switch (active_app) {
    case POCKET_APP_QUOTES:
        return {back,
                {},
                tap(POCKET_ICON_PREVIOUS, [] { show_quote(-1); }),
                tap(POCKET_ICON_NEXT, [] { show_quote(+1); }),
                tap(POCKET_ICON_NONE, [] { show_quote(-1); }),
                tap(POCKET_ICON_NONE, [] { show_quote(+1); })};
    case POCKET_APP_HISTORY:
        return history_controls();
    case -1: // the main screen
        return {{POCKET_ICON_COG, open_settings, leave_muse, LEAVE_HINT},
                {POCKET_ICON_GRID, open_apps, [] { ask_muse(POCKET_ASK_STATUS_AND_CHARACTER); },
                 "Keep holding to ask Muse"},
                tap(POCKET_ICON_CLOCK, open_history),
                tap(POCKET_ICON_QUOTE, open_quotes),
                {},
                {}};
    default: // Status, Weather and Brief
        return {back, tap(POCKET_ICON_AGAIN, ask_again), {}, {}, {}, {}};
    }
}

namespace {
bool side_left_used = false; // the last press of Side Left was for the screen, not for setup

// What a button means right now.
struct meaning_t {
    control_t control;
    int row; // the menu row it would act on

    bool operator==(const meaning_t &other) const {
        return control.icon == other.control.icon && control.tap == other.control.tap &&
               control.hold == other.control.hold && row == other.row;
    }
};

// The hand holding the reader has its thumb on the side button for down, so that one is on the
// left for a left-handed person. The bottom buttons are the same for everybody.
meaning_t meaning_of(int button) {
    Locked hold;
    controls_t controls = current_controls();
    int row = settings_open && wifi_open  ? wifi_changes * (POCKET_WIFI_MAX + 1) + selected_network
              : settings_open             ? selected_row
              : current_view == VIEW_APPS ? selected_app
                                          : 0;
    switch (button) {
    case BUTTON_BACK:
        return {controls.back, row};
    case BUTTON_CONFIRM:
        return {controls.confirm, row};
    case BUTTON_BOTTOM_LEFT:
        return {controls.left, row};
    case BUTTON_BOTTOM_RIGHT:
        return {controls.right, row};
    case BUTTON_SIDE_LEFT:
        if (state == LED_STATE_PAIRING_CONFIRM_REQUIRED) {
            return {{}, row}; // button.c is waiting for it
        }
        return {left_handed ? controls.down : controls.up, row};
    default:
        return {left_handed ? controls.up : controls.down, row};
    }
}

// Whether a long press of it is Confirm.
bool under_the_thumb(int button) {
    Locked hold;
    if (left_handed) {
        return button == BUTTON_SIDE_LEFT && state != LED_STATE_PAIRING_CONFIRM_REQUIRED;
    }
    return button == BUTTON_SIDE_RIGHT;
}

struct press_t {
    int button;
    bool down;
    bool finished; // it has acted, so letting go does nothing
    bool thumb;    // a long press makes it Confirm
    bool hinted;
    int64_t since;
    meaning_t meaning; // when the press began
};

// If another button changed the screen during the press, this one no longer means what its
// icon said, so it does nothing.
bool still_means_it(const press_t &press) {
    return meaning_of(press.button) == press.meaning;
}

void start_press(press_t &press, int button, int64_t now) {
    press = {button, true, false, under_the_thumb(button), false, now, meaning_of(button)};
    if (button == BUTTON_SIDE_LEFT) {
        locked([&] {
            side_left_used = settings_open || current_view != VIEW_MAIN || active_app >= 0 ||
                             question[0];
        });
    }
}

void keep_pressing(press_t &press, int64_t now) {
    int64_t held = now - press.since;
    if (press.thumb && held >= LONG_PRESS_US) {
        // From here on it is a press of Confirm, on every screen, and nothing else.
        if (press.button == BUTTON_SIDE_LEFT) {
            locked([&] { side_left_used = true; });
        }
        bool valid = still_means_it(press);
        press.thumb = false;
        press.finished = true;
        press.button = BUTTON_CONFIRM;
        press.meaning = valid ? meaning_of(BUTTON_CONFIRM) : meaning_t{};
        if (press.meaning.control.tap) {
            press.meaning.control.tap();
        }
    }
    const control_t &control = press.meaning.control;
    if (!control.hold) {
        return;
    }
    if (!press.hinted && held >= HINT_US) {
        press.hinted = true;
        if (still_means_it(press)) {
            show_toast(control.hint);
        }
    }
    if (held >= HOLD_US) {
        press.finished = true;
        void (*action)() = still_means_it(press) ? control.hold : nullptr;
        press.meaning = {}; // once
        if (action) {
            action();
        }
    }
}

void end_press(press_t &press, int64_t now) {
    press.down = false;
    if (press.finished || !press.meaning.control.tap || now - press.since < TAP_MIN_US ||
        !still_means_it(press)) {
        return;
    }
    if (press.hinted) { // let go before the hold: the hint is out of date
        locked([&] { toast[0] = 0; });
    }
    press.meaning.control.tap();
}

// Everything but Power.
// Classic bottom cluster: Left GPIO5, Right GPIO2, Confirm GPIO8, Back GPIO9
// (active-low; FreeInk XTEINK_X4_CLASSIC and PapyriX kX4ClassicProfile agree).
// Returns whether one of them is down.
bool read_controls(int64_t now) {
    bool any = false;
    static const int buttons[] = {BUTTON_BACK,         BUTTON_CONFIRM,   BUTTON_BOTTOM_LEFT,
                                  BUTTON_BOTTOM_RIGHT, BUTTON_SIDE_LEFT, BUTTON_SIDE_RIGHT};
    static press_t presses[sizeof(buttons) / sizeof(buttons[0])] = {};
    for (size_t i = 0; i < sizeof(buttons) / sizeof(buttons[0]); ++i) {
        press_t &press = presses[i];
        bool down = digitalRead(buttons[i]) == LOW;
        any = any || down;
        if (down && !press.down) {
            start_press(press, buttons[i], now);
        } else if (down) {
            keep_pressing(press, now);
        } else if (press.down) {
            end_press(press, now);
        }
    }
    return any;
}

// Whether nobody has used the reader for IDLE_SLEEP_US, if it is set to sleep then. What must not be cut short counts as
// use: a Pomodoro that is running or paused (sleep would lose its time), a phone that is
// pairing, and a change of Wi-Fi.
bool idle_too_long(bool button_down, int64_t now) {
    Locked hold;
    bool busy = pomodoro.phase == POCKET_POMO_FOCUS || pomodoro.phase == POCKET_POMO_BREAK ||
                pomodoro.phase == POCKET_POMO_PAUSED ||
                state == LED_STATE_BLE_CONNECTED || state == LED_STATE_PAIRING_CONFIRM_REQUIRED ||
                wifi.stage != POCKET_WIFI_IDLE;
    if (button_down || busy || !auto_sleep) {
        last_used_us = now;
    }
    return now - last_used_us >= IDLE_SLEEP_US;
}
} // namespace

extern "C" bool pocket_uses_side_left(void) {
    return renderer && locked([&] { return side_left_used; });
}

void input_task(void *) {
    bool was_power = false, fired = false;
    int64_t power_down = 0, next_battery = 0, charging_agreed = 0;
    pocket_plushie_mood_t plushie_mood = POCKET_PLUSHIE_NEW;
    for (;;) {
        int64_t now = esp_timer_get_time();
        // Power is the same on every screen: tap for a clean picture and the battery, hold to
        // sleep.
        bool power = digitalRead(BUTTON_POWER) == LOW;
        if (power && !was_power) {
            power_down = now;
            fired = false;
        }
        if (power && !fired && now - power_down >= HOLD_US) {
            fired = true;
            sleep_now();
        }
        if (!power && was_power && !fired && now - power_down >= TAP_MIN_US) {
            locked([&] { force_full = true; });
            show_info_toast();
        }
        bool button_down = read_controls(now) || power;
        // Pomodoro runs in the background; redraw only on minute change.
        if (pomodoro_ready) {
            int done;
            int mins;
            bool in_pomo, focus_done;
            {
                Locked hold;
                done = pocket_pomodoro_tick(&pomodoro, now / 1000);
                mins = pocket_pomodoro_display_minutes(&pomodoro, now / 1000);
                in_pomo = current_view == VIEW_POMO;
                focus_done = pomodoro.resume_phase == POCKET_POMO_FOCUS;
            }
            if (done) {
                locked([&] { force_full = true; });
                show_toast(focus_done ? "Focus done! Take a break" : "Break done!");
            } else if (in_pomo && mins != pomodoro_shown_minutes) {
                pomodoro_shown_minutes = mins;
                notify();
            }
        }
        // The plushie gets hungry and lonely with the reader's clock, and calms down after
        // what it did about a press. It is saved after the unlock: flash is slow.
        uint32_t clock_s = pocket_clock_seconds();
        bool save_plushie = false;
        bool plushie_changed = locked([&] {
            bool calmed = plushie_reaction != PLUSHIE_CALM && now >= plushie_reaction_until_us;
            if (calmed) {
                plushie_reaction = PLUSHIE_CALM;
            }
            if (pocket_plushie_tick(&plushie, clock_s) && !plushie_save_at_us) {
                plushie_save_at_us = now; // its clock started again
            }
            save_plushie = plushie_save_at_us && now >= plushie_save_at_us;
            if (save_plushie) {
                plushie_save_at_us = 0;
            }
            pocket_plushie_mood_t mood = pocket_plushie_mood(&plushie);
            bool mood_changed = mood != plushie_mood;
            plushie_mood = mood;
            // Apps says so too, beside its name.
            return current_view == VIEW_PLUSHIE ? calmed || mood_changed
                                                : current_view == VIEW_APPS && mood_changed;
        });
        if (save_plushie) {
            save_settings();
        }
        if (plushie_changed) {
            notify();
        }
        // Wave animation: alternate the overlay tilt every 350ms
        // for ~2.1s (6 frames), then one clean redraw.
        bool wave_changed = locked([&] {
            if (wave_until_us && now < wave_until_us && now - wave_phase_us >= WAVE_STEP_US) {
                wave_phase ^= 1;
                wave_phase_us = now;
                return true;
            }
            if (wave_until_us && now >= wave_until_us) {
                wave_until_us = 0;
                force_full = true;
                return true;
            }
            return false;
        });
        if (wave_changed) {
            notify();
        }
        bool toast_ended = locked([&] {
            if (toast[0] && now >= toast_until_us) {
                toast[0] = 0;
                return true;
            }
            return false;
        });
        if (toast_ended) {
            notify();
        }
        if (now >= next_battery) {
            next_battery = now + read_battery();
        }
        // A question can be answered once it has been on the screen long enough to read. A
        // press meant for the screen before it then does nothing: it began as something else.
        bool now_answerable = locked([&] {
            if (!question[0] || question_answerable || question_drawn != question_number ||
                now - question_drawn_us < QUESTION_READ_US) {
                return false;
            }
            question_answerable = true;
            return true;
        });
        if (now_answerable) {
            notify(); // with the icons for the answers
        }
        // Wait for the charger's line to settle: every change redraws the screen.
        bool charging_now = digitalRead(PIN_CHARGING) == HIGH;
        if (charging_now == charging) { // only this task changes it
            charging_agreed = now;
        } else if (now - charging_agreed >= CHARGING_SETTLE_US) {
            update([&] { charging = charging_now; });
        }
        if (idle_too_long(button_down, now)) {
            sleep_now();
            // Still here: it could not sleep. Try again after as long.
            locked([&] { last_used_us = esp_timer_get_time(); });
        }
        was_power = power;
        delay(30);
    }
}
} // namespace pocket_ui
