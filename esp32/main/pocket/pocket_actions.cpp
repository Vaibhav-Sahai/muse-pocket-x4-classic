// What the button presses do: toasts, quotes, captions, settings rows, opening apps.
#include "pocket_ui.h"
#include "pocket.h"
#include "esp_random.h"
#include <cstdio>
extern "C" {
#include "pocket_quotes.h"
}

namespace pocket_ui {
namespace {
int quote_index = -1; // last quote shown, -1 = none yet
const int cadences[] = {2, 5, 15, 30};
} // namespace

void activate_settings_row() {
    bool go_to_sleep = false, settings_changed = false;
    {
        Locked hold;
        switch (selected_row) {
        case ROW_REFRESH:
            for (int i = 0; i < 4; ++i) {
                if (cadence == cadences[i]) {
                    cadence = cadences[(i + 1) % 4];
                    break;
                }
            }
            settings_changed = true;
            break;
        case ROW_ORIENTATION:
            flipped = !flipped;
            force_full = true;
            settings_changed = true;
            break;
        case ROW_SLEEP:
            go_to_sleep = true;
            break;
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
    }
    if (go_to_sleep) {
        sleep_now();
        return;
    }
    if (settings_changed) {
        save_settings(); // after the unlock: a flash write is slow
    }
    notify();
}

void show_toast(const char *msg) {
    update([&] {
        snprintf(toast, sizeof(toast), "%s", msg);
        toast_until_us = esp_timer_get_time() + TOAST_US;
    });
}

void ask_muse(int kind) { // one of POCKET_ASK_STATUS ... POCKET_ASK_BRIEF
    int result = pocket_request_caption(kind);
    show_toast(result == POCKET_ASK_QUEUED          ? "Asking Muse..."
               : result == POCKET_ASK_NOT_CONNECTED ? "Not connected to Muse yet"
                                                    : "Already asked - give it a moment");
}

void show_quote() { // local, offline: cute/ironic reading quote as caption
    update([&] {
        active_app = POCKET_APP_QUOTES;
        force_full = true;
        quote_index = pocket_quote_next(quote_index, esp_random());
        snprintf(status, sizeof(status), "%s", pocket_quotes[quote_index]);
        history_age = 0; // Bottom Left still starts from the newest Muse caption
        last_status_us = esp_timer_get_time();
    });
}

void show_older_caption() { // cycle newest -> older -> newest ...
    int count, age = 0;
    {
        Locked hold;
        count = caption_history.count;
        if (count > 0) {
            active_app = POCKET_APP_HISTORY;
            force_full = true;
            history_age = (history_age + 1) % count;
            age = history_age;
            const char *older = pocket_caption_history_get(&caption_history, age);
            snprintf(status, sizeof(status), "%s", older ? older : "");
            last_status_us = esp_timer_get_time();
        }
    }
    if (count == 0) {
        show_toast("No captions yet");
        return;
    }
    char msg[48];
    if (age == 0) {
        snprintf(msg, sizeof(msg), "Latest caption");
    } else {
        snprintf(msg, sizeof(msg), "Caption %d of %d (older)", age + 1, count);
    }
    show_toast(msg);
}

void show_info_toast() { // battery, connection, caption freshness
    int bat;
    led_state_t s;
    int64_t updated;
    {
        Locked hold;
        bat = battery;
        s = state;
        updated = caption_updated_us;
    }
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
// Does not ask for a redraw: the caller sets the text or toast next, and that does.
// Asking here too would draw the whole screen once with the old text.
void show_app(pocket_app_id_t id) {
    locked([&] {
        current_view = VIEW_MAIN;
        active_app = id;
        force_full = true;
    });
}

// Back to the character on the main screen; wave once if a caption
// arrived while an app/view was up.
void exit_to_main() {
    update([&] {
        current_view = VIEW_MAIN;
        active_app = -1;
        force_full = true;
        if (pending_wave && !sleeping) {
            pending_wave = false;
            wave_until_us = esp_timer_get_time() + WAVE_US;
            wave_phase = 0;
            wave_phase_us = esp_timer_get_time();
        }
    });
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
        update([&] {
            if (!pomodoro_ready) {
                pocket_pomodoro_init(&pomodoro);
                pomodoro_ready = true;
            }
            current_view = VIEW_POMO;
            active_app = -1;
            force_full = true;
        });
        break;
    case POCKET_APP_INFO:
        update([&] {
            current_view = VIEW_INFO;
            active_app = -1;
            force_full = true;
        });
        break;
    case POCKET_APP_SETTINGS:
        update([&] {
            current_view = VIEW_MAIN;
            active_app = -1;
            settings_open = true;
            force_full = true;
            selected_row = 0;
        });
        break;
    }
}
} // namespace pocket_ui
