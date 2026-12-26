// What the button presses do: toasts, quotes, captions, settings rows, opening apps.
#include "pocket_ui.h"
#include "pocket.h"
#include "esp_random.h"
#include <cstdio>
#include <cstring>
extern "C" {
#include "pocket_quotes.h"
}

namespace pocket_ui {
namespace {
int quote_index = -1; // last quote shown, -1 = none yet
} // namespace

// Which of the refresh choices is set. Call it with the lock held.
int refresh_choice() {
    for (int i = 0; i < CADENCES; ++i) {
        if (cadence == cadences[i]) {
            return i;
        }
    }
    return 0;
}

// The next longer or shorter refresh time; it stops at both ends.
void step_refresh(int step) {
    update([&] {
        int choice = refresh_choice() + step;
        if (choice >= 0 && choice < CADENCES) {
            cadence = cadences[choice];
        }
    });
    save_settings(); // after the unlock: a flash write is slow
}

void activate_settings_row() {
    bool go_to_sleep = false, settings_changed = false, show_wifi = false;
    {
        Locked hold;
        switch (selected_row) {
        case ROW_REFRESH:
            cadence = cadences[(refresh_choice() + 1) % CADENCES];
            settings_changed = true;
            break;
        case ROW_HAND:
            left_handed = !left_handed;
            settings_changed = true;
            break;
        case ROW_WIFI:
            show_wifi = true;
            break;
        case ROW_SLEEP:
            go_to_sleep = true;
            break;
        case ROW_AUTO_SLEEP:
            auto_sleep = !auto_sleep;
            settings_changed = true;
            break;
        case ROW_RECOVERY: // Recovery requires a deliberate hold, never a tap.
            snprintf(toast, sizeof(toast), "Hold for 3 seconds to return");
            toast_until_us = esp_timer_get_time() + TOAST_US;
            break;
        }
    }
    if (go_to_sleep) {
        sleep_now();
        return;
    }
    if (show_wifi) {
        open_wifi();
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

// What to ask Muse for in the apps that show its answer; -1 for the other apps.
static int question_for(int app) {
    switch (app) {
    case POCKET_APP_STATUS:
        return POCKET_ASK_STATUS;
    case POCKET_APP_WEATHER:
        return POCKET_ASK_WEATHER;
    case POCKET_APP_BRIEF:
        return POCKET_ASK_BRIEF;
    default:
        return -1;
    }
}

void ask_again() {
    int question = question_for(locked([&] { return active_app; }));
    if (question >= 0) {
        ask_muse(question);
    }
}

// Local, offline: a cute/ironic reading quote in place of the caption.
// step is +1 or -1 for the one after or before, 0 for any.
void show_quote(int step) {
    update([&] {
        int count = (int)pocket_quote_count;
        if (step == 0 || quote_index < 0) {
            quote_index = pocket_quote_next(quote_index, esp_random());
        } else {
            quote_index = (quote_index + step + count) % count;
        }
        snprintf(app_text, sizeof(app_text), "%s", pocket_quotes[quote_index]);
        force_full = true;
    });
}

// The caption that many before the newest, in History.
void show_caption(int age) {
    update([&] {
        const char *caption = pocket_caption_history_get(&caption_history, age);
        if (!caption) {
            return;
        }
        history_age = age;
        snprintf(app_text, sizeof(app_text), "%s", caption);
        force_full = true;
    });
}

// The next four open a screen from the main one, so Back returns there.
void open_quotes() {
    show_app(POCKET_APP_QUOTES);
    show_quote(0);
}

void open_history() { // at the caption before the one on the main screen
    int count = locked([&] { return caption_history.count; });
    if (count < 2) {
        show_toast(count == 0 ? "No captions yet" : "No older captions yet");
        return;
    }
    show_app(POCKET_APP_HISTORY);
    show_caption(1);
}

void open_settings() {
    update([&] {
        settings_open = true;
        selected_row = 0;
        force_full = true;
    });
}

void open_wifi() {
    if (pocket_wifi_request(POCKET_WIFI_LIST, nullptr) == POCKET_WIFI_NOT_PAIRED) {
        show_toast("Pair with Muse first");
        return;
    }
    update([&] {
        wifi_open = true;
        selected_network = 0;
        force_full = true;
    });
}

void close_wifi() { // back to Settings; what was started goes on
    update([&] {
        wifi_open = false;
        force_full = true;
    });
}

void stop_wifi() {
    pocket_wifi_stop();
    update([&] {
        wifi.stage = POCKET_WIFI_WORKING;
        snprintf(wifi.line, sizeof(wifi.line), "Stopping");
        if (wifi.password[0]) {
            wifi.password[0] = 0;
            force_full = true;
        }
    });
}

// Join or forget the highlighted network, or add one.
void ask_wifi(int request) {
    char name[sizeof(wifi.names[0])] = "";
    locked([&] {
        if (selected_network < wifi.count) {
            snprintf(name, sizeof(name), "%s", wifi.names[selected_network]);
        }
    });
    if (pocket_wifi_request(request, name) != POCKET_WIFI_OK) {
        show_toast("Busy - try again in a moment");
    }
}

void open_apps() {
    update([&] {
        current_view = VIEW_APPS;
        force_full = true;
    });
}

// Battery and connection. At most 37 characters, or it is drawn very small.
void show_info_toast() {
    int bat;
    led_state_t s;
    {
        Locked hold;
        bat = battery;
        s = state;
    }
    char msg[64];
    if (bat >= 0) {
        snprintf(msg, sizeof(msg), "Battery %d%%, %s", bat, connection(s));
    } else {
        snprintf(msg, sizeof(msg), "Battery --%%, %s", connection(s));
    }
    show_toast(msg);
}

// Show a main-layout app: its graphic fills the character canvas until
// Back. Caption updates keep the graphic.
// Does not ask for a redraw: the caller sets the text or toast next, and that does.
// Asking here too would draw the whole screen once with the old text.
void show_app(pocket_app_id_t id) {
    locked([&] {
        current_view = VIEW_MAIN;
        active_app = id;
        force_full = true;
    });
}

// One step back: to the Apps menu if this app was opened there, otherwise to the character.
// Back at the character, wave once if a caption arrived in the meantime.
void go_back() {
    update([&] {
        bool to_apps = back_to_apps;
        back_to_apps = false;
        settings_open = false;
        wifi_open = false;
        current_view = to_apps ? VIEW_APPS : VIEW_MAIN;
        active_app = -1;
        app_text[0] = 0;
        history_age = 0;
        force_full = true;
        if (!to_apps && pending_wave && !sleeping) {
            pending_wave = false;
            wave_until_us = esp_timer_get_time() + WAVE_US;
            wave_phase = 0;
            wave_phase_us = esp_timer_get_time();
        }
    });
}

// Takes Muse's question off the screen, back to what was under it. If a caption arrived
// meanwhile and that is the character, it waves now. Call it with the lock held.
void close_question() {
    question[0] = 0;
    question_answerable = false;
    force_full = true;
    bool main_screen = !settings_open && current_view == VIEW_MAIN && active_app < 0;
    if (main_screen && pending_wave && !sleeping) {
        pending_wave = false;
        wave_until_us = esp_timer_get_time() + WAVE_US;
        wave_phase = 0;
        wave_phase_us = esp_timer_get_time();
    }
}

// Yes or no to Muse's question. It stays up if Muse cannot be told now.
void answer_question(bool yes) {
    char asked[sizeof(question)];
    int number = locked([&] {
        memcpy(asked, question, sizeof(asked));
        return question_number;
    });
    if (!asked[0]) {
        return;
    }
    int result = pocket_answer(yes, asked);
    if (result != POCKET_ASK_QUEUED) {
        show_toast(result == POCKET_ASK_NOT_CONNECTED ? "Not connected to Muse yet"
                                                      : "Busy - try again in a moment");
        return;
    }
    update([&] {
        if (number == question_number) { // not if Muse has asked the next one already
            close_question();
        }
        snprintf(toast, sizeof(toast), "Told Muse: %s", yes ? "yes" : "no");
        toast_until_us = esp_timer_get_time() + TOAST_US;
    });
}

// Back, on a question: Muse is told nothing.
void dismiss_question() {
    update([&] {
        close_question();
        snprintf(toast, sizeof(toast), "Not answered");
        toast_until_us = esp_timer_get_time() + TOAST_US;
    });
}

// To CrossPoint, if its image passed the check at start-up.
void leave_muse() {
    if (!locked([&] { return recovery; })) {
        show_toast("CrossPoint is not verified");
    } else if (!pocket_return_to_crosspoint()) { // it restarts the reader, so this is a failure
        show_toast("Could not switch to CrossPoint");
    }
}

// Opens an app from the Apps menu.
void launch_app(pocket_app_id_t id) {
    if (id == POCKET_APP_HISTORY && locked([&] { return caption_history.count; }) == 0) {
        show_toast("No captions yet");
        return;
    }
    locked([&] { back_to_apps = true; });
    switch (id) {
    case POCKET_APP_STATUS:
    case POCKET_APP_WEATHER:
    case POCKET_APP_BRIEF:
        show_app(id);
        ask_again();
        break;
    case POCKET_APP_QUOTES:
        show_app(id);
        show_quote(0);
        break;
    case POCKET_APP_HISTORY:
        show_app(id);
        show_caption(0);
        break;
    case POCKET_APP_POMODORO:
        update([&] {
            if (!pomodoro_ready) {
                pocket_pomodoro_init(&pomodoro);
                pomodoro_ready = true;
            }
            current_view = VIEW_POMO;
            force_full = true;
        });
        break;
    case POCKET_APP_PLUSHIE:
        update([&] {
            current_view = VIEW_PLUSHIE;
            force_full = true;
        });
        break;
    case POCKET_APP_INFO:
        update([&] {
            current_view = VIEW_INFO;
            force_full = true;
        });
        break;
    case POCKET_APP_SETTINGS:
        locked([&] { current_view = VIEW_MAIN; });
        open_settings();
        break;
    }
}

// The Plushie app. What it does about each press shows for as long as a message, and
// input_task saves it a little after the last one. Call it with the lock held.
static void plushie_reacts(plushie_reaction_t reaction) {
    plushie_reaction = reaction;
    plushie_reaction_until_us = esp_timer_get_time() + TOAST_US;
    plushie_save_at_us = esp_timer_get_time() + PLUSHIE_SAVE_US;
}

void pat_plushie() {
    uint32_t clock_s = pocket_clock_seconds();
    update([&] {
        force_full = force_full || plushie.napping; // its eyes open: a different picture
        bool missed_you = pocket_plushie_pat(&plushie, clock_s);
        plushie_reacts(missed_you ? PLUSHIE_GLAD : PLUSHIE_PATTED);
    });
}

void feed_plushie() {
    uint32_t clock_s = pocket_clock_seconds();
    bool ate = locked([&] {
        if (!pocket_plushie_feed(&plushie, clock_s)) {
            return false;
        }
        plushie_reacts(PLUSHIE_ATE);
        return true;
    });
    if (ate) {
        notify();
    } else {
        show_toast("It is not hungry");
    }
}

// Until a pat. Nothing is saved: after a restart it is awake.
void nap_plushie() {
    update([&] {
        pocket_plushie_nap(&plushie);
        plushie_reaction = PLUSHIE_CALM;
        force_full = true;
    });
}
} // namespace pocket_ui
