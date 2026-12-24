// What each screen shows.
#include "pocket_ui.h"
#include <cstdio>
#include <cstring>

namespace pocket_ui {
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
        // The name can be longer than this line has room for, so say how much of it fits.
        snprintf(line, sizeof(line), "Muse: %.*s", (int)(sizeof(line) - sizeof("Muse: ")), title);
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
} // namespace pocket_ui
