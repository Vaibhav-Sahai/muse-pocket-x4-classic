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
        return "Press left side button";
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

namespace {
// The last thing on every screen: one line above the buttons. Pairing waits for a button, so
// it is asked for wherever you are.
void finish(const char *message) {
    if (state == LED_STATE_PAIRING_CONFIRM_REQUIRED) {
        message = connection(state);
        draw_edge_arrow(false, SIDE_Y);
    }
    draw_notice(message);
}

// The lines around the selected row of a menu. They leave the edges to the side buttons.
void draw_selection(int y, int height) {
    rect(40, y, W - 80, 3, 0);
    rect(40, y + height, W - 80, 3, 0);
}

// A network's name in the letters the font has. Each other character becomes one question
// mark, except the curly apostrophe that iPhones put in "Ana's iPhone". Names too long for the
// row end in dots.
void network_name(const char *name, char *out, size_t size) {
    size_t n = 0;
    for (; *name && n + 1 < size; ++name) {
        unsigned char ch = *name;
        if (strncmp(name, "\xe2\x80\x98", 3) == 0 || strncmp(name, "\xe2\x80\x99", 3) == 0) {
            ch = '\'';
        }
        if ((ch & 0xc0) != 0x80) { // not the rest of a character already counted
            out[n++] = ch < 127 ? ch : '?';
        }
    }
    out[n] = 0;
    if (*name && n >= 2) {
        memcpy(out + n - 2, "..", 2);
    }
}

// Muse's own picture, or the plushie until it sends one.
void draw_character() {
    if (custom_avatar) {
        memcpy(canvas + AVATAR_Y * W, avatar, AVATAR * W);
    } else {
        default_character();
    }
}

void compose_setup_wifi() {
    centred("Add network", 52, 4);
    text("1. On your phone, join this Wi-Fi", 36, 130, 2);
    centred(POCKET_WIFI_SETUP_NAME, 166, 4);
    text("with this password", 72, 220, 2);
    centred(wifi.password, 256, 4);
    text("2. A page opens. If not, go to", 36, 340, 2);
    centred(POCKET_WIFI_SETUP_ADDRESS, 376, 4);
    text("3. Enter the new network there", 36, 460, 2);
    text("For this phone's own hotspot:", 36, 540, 2);
    text("enter it there first, then turn", 36, 570, 2);
    text("the hotspot on. On an iPhone, turn", 36, 600, 2);
    text("on Maximize Compatibility too.", 36, 630, 2);
    finish(nullptr);
}

void compose_wifi() {
    char name[27], line[64];
    centred("Wi-Fi", 52, 4);
    if (wifi.line[0]) {
        network_name(wifi.line, line, sizeof(line));
    } else if (wifi.current[0]) {
        network_name(wifi.current, name, sizeof(name));
        snprintf(line, sizeof(line), "Joined: %s", name);
    } else {
        snprintf(line, sizeof(line), "Not connected");
    }
    centred(line, 104, 2);
    for (int i = 0; i <= wifi.count; ++i) {
        int y = 146 + i * 62;
        bool add = i == wifi.count;
        if (i == selected_network) {
            draw_selection(y, 48);
            text(">", 48, y + 13, 3);
        }
        if (add) {
            draw_icon(POCKET_ICON_PLUS, 78, y + 11, 2);
            text("Add a network", 122, y + 17, 2);
            continue;
        }
        if (strcmp(wifi.names[i], wifi.current) == 0) {
            draw_icon(POCKET_ICON_WIFI, 78, y + 11, 2);
        }
        network_name(wifi.names[i], name, sizeof(name));
        text(name, 122, y + 17, 2);
    }
    finish(wifi.stage == POCKET_WIFI_CAN_STOP                                    ? "Phone hotspot? Keep its screen open"
           : wifi.stage == POCKET_WIFI_IDLE && selected_network < wifi.count ? "Hold to forget it"
                                                                                 : nullptr);
}

// What is around the plushie in a pose: the hand that pats it, hearts, its snack. Drawn over
// it, never into it.
void draw_plushie_hand(const pocket_plushie_pose_t &pose) {
    constexpr int scale = 5, size = POCKET_ICON_SIZE * scale;
    if (pose.hand == POCKET_PLUSHIE_HAND_AWAY) {
        return;
    }
    int head = plushie_head_top(pose.eyes_closed) - pose.up;
    int gap = pose.hand == POCKET_PLUSHIE_HAND_ON_HEAD ? -4 : 24; // its fingers rest on the head
    draw_icon(POCKET_ICON_HAND, (W - size) / 2 + pose.right, head - gap - size, scale, true);
}

// One rises beside its head; then the big one is there, and little ones around it.
void draw_plushie_hearts(int hearts) {
    if (hearts == 1) {
        draw_icon(POCKET_ICON_HEART, 398, AVATAR_Y + 80, 3);
    }
    if (hearts >= 2) {
        draw_icon(POCKET_ICON_HEART, 376, AVATAR_Y + 16, 5);
        draw_icon(POCKET_ICON_HEART, 436, AVATAR_Y + 96, 2);
    }
    if (hearts >= 3) {
        draw_icon(POCKET_ICON_HEART, 40, AVATAR_Y + 30, 3);
        draw_icon(POCKET_ICON_HEART, 84, AVATAR_Y + 84, 2);
    }
}

void draw_crumb(int x, int y) {
    rect(x - 2, y - 2, 9, 9, 255);
    rect(x, y, 5, 5, 0);
}

// Held out to it, or at its mouth with the bites it has taken out of the side nearest.
void draw_plushie_snack(const pocket_plushie_pose_t &pose) {
    constexpr int scale = 4, half = POCKET_ICON_SIZE * scale / 2, bite = 13;
    if (pose.cookie == POCKET_PLUSHIE_COOKIE_NONE) {
        return;
    }
    bool offered = pose.cookie == POCKET_PLUSHIE_COOKIE_OFFERED;
    int cx = offered ? 420 : W / 2 + 40 + pose.right;
    int cy = AVATAR_Y + (offered ? 214 : 238) - pose.up;
    if (pose.cookie != POCKET_PLUSHIE_COOKIE_CRUMBS) {
        disc(cx, cy, half + 4, 255); // clear of its face
        draw_icon(POCKET_ICON_COOKIE, cx - half, cy - half, scale);
    }
    if (pose.cookie == POCKET_PLUSHIE_COOKIE_BITTEN || pose.cookie == POCKET_PLUSHIE_COOKIE_HALF) {
        disc(cx - 22, cy - 18, bite, 255);
    }
    if (pose.cookie == POCKET_PLUSHIE_COOKIE_HALF) {
        disc(cx - 28, cy + 6, bite, 255);
        disc(cx - 2, cy - 28, bite, 255);
        draw_crumb(cx - 40, cy + 34);
        draw_crumb(cx - 20, cy + 46);
    }
    if (pose.cookie == POCKET_PLUSHIE_COOKIE_CRUMBS) {
        draw_crumb(cx - 34, cy + 4);
        draw_crumb(cx - 6, cy + 16);
        draw_crumb(cx - 44, cy + 36);
        draw_crumb(cx - 18, cy + 46);
        draw_crumb(cx + 10, cy + 40);
    }
}

// What the Plushie screen says while it is doing something about a press.
const char *plushie_says(const pocket_plushie_pose_t &pose) {
    switch (plushie_reaction) {
    case POCKET_PLUSHIE_PATTED:
        return "Pat pat!";
    case POCKET_PLUSHIE_GLAD:
        return "So glad you are back!";
    case POCKET_PLUSHIE_ATE:
        return pose.cookie == POCKET_PLUSHIE_COOKIE_CRUMBS ? "Yum!" : "Nom nom";
    case POCKET_PLUSHIE_FULL:
        return "No, thank you";
    case POCKET_PLUSHIE_TUCKED:
        return "Getting sleepy";
    default:
        return "";
    }
}

// The Plushie app: the plushie, how it feels or what it is doing, and what it remembers.
void compose_plushie() {
    constexpr int icon_scale = 5, icon_size = POCKET_ICON_SIZE * icon_scale;
    constexpr int icon_x = 376, icon_y = AVATAR_Y + 16; // beside its head, where a wave would be
    centred("Plushie", 60, 4);
    pocket_plushie_mood_t mood = pocket_plushie_mood(&plushie);
    // As it stands or sleeps, or the pose of what it is doing about a press.
    const pocket_plushie_pose_t *doing = pocket_plushie_pose(plushie_reaction, plushie_pose);
    pocket_plushie_pose_t pose = {};
    pose.eyes_closed = mood == POCKET_PLUSHIE_NAPPING;
    pose.zs = pose.eyes_closed ? 3 : 0;
    if (doing) {
        pose = *doing;
        plushie_pose_composed = plushie_pose_number;
    }
    draw_plushie(pose.eyes_closed, pose.right, pose.up);
    draw_zs(pose.zs);
    draw_plushie_hand(pose);
    draw_plushie_hearts(pose.hearts);
    draw_plushie_snack(pose);
    if (pose.cloud) {
        draw_icon(POCKET_ICON_RAIN, 402, AVATAR_Y + 4, 3); // smaller, and off to the side
    }
    char feeling[40] = "", second[40] = "", third[48] = "";
    if (doing) {
        snprintf(feeling, sizeof(feeling), "%s", plushie_says(pose));
    } else if (mood == POCKET_PLUSHIE_NAPPING) {
        snprintf(feeling, sizeof(feeling), "Napping");
    } else if (mood == POCKET_PLUSHIE_NEW) {
        snprintf(feeling, sizeof(feeling), "Say hello with a pat");
    } else if (mood == POCKET_PLUSHIE_LONELY) {
        snprintf(feeling, sizeof(feeling), "It missed you");
        snprintf(second, sizeof(second), "%d days without you",
                 pocket_plushie_days_alone(&plushie));
        draw_icon(POCKET_ICON_RAIN, (W - icon_size) / 2, icon_y, icon_scale); // over its head
    } else if (mood == POCKET_PLUSHIE_HUNGRY) {
        snprintf(feeling, sizeof(feeling), "It is hungry");
        draw_icon(POCKET_ICON_COOKIE, icon_x, icon_y, icon_scale);
        text("?", icon_x + icon_size + 6, icon_y + 16, 4); // it has none yet
    } else {
        snprintf(feeling, sizeof(feeling), "It is happy");
    }
    if (mood == POCKET_PLUSHIE_NAPPING) {
        snprintf(second, sizeof(second), "A pat wakes it");
    }
    if (pocket_plushie_met(&plushie)) {
        if (!second[0]) {
            snprintf(second, sizeof(second), "Day %d together", pocket_plushie_day(&plushie));
        }
        snprintf(third, sizeof(third), "%lu %s, %lu %s", (unsigned long)plushie.pats,
                 plushie.pats == 1 ? "pat" : "pats", (unsigned long)plushie.snacks,
                 plushie.snacks == 1 ? "snack" : "snacks");
    }
    centred(feeling, 500, 3);
    centred(second, 560, 2);
    centred(third, 592, 2);
    finish(nullptr);
}
} // namespace

void compose() {
    memset(canvas, 255, W * H);
    plushie_pose_composed = 0; // until compose_plushie() draws one
    text("MUSE POCKET", 24, 20, 2);
    draw_battery();
    if (sleeping) {
        centred("Sleeping", 62, 4);
        default_character();
        // This screen stays up for as long as the reader sleeps, so it keeps what Muse last
        // said, one line lower than the main screen has it.
        bool said = caption_history.count > 0 && status[0];
        if (said) {
            rect(24, 594, W - 48, 2, 0);
            text("Last from Muse:", 30, 609, 2);
            wrapped(status, 641);
        }
        centred("Press power to wake", said ? 772 : 650, 2);
        draw_edge_arrow(true, POWER_Y);
        return;
    }
    draw_controls(current_controls());
    if (question[0]) { // over whatever was open, which comes back when it is answered
        centred(title, 60, 4);
        draw_character();
        draw_question_mark();
        rect(24, 594, W - 48, 2, 0);
        wrapped(question, 609);
        char line[48];
        snprintf(line, sizeof(line), "%.24s is asking", title);
        finish(line);
        return;
    }
    if (current_view == VIEW_APPS) {
        centred("Apps", 52, 4);
        draw_app_art(POCKET_ART_LAUNCHER, (W - 174) / 2, 92, 174);
        const char *hint = pocket_apps[selected_app].hint;
        if (pocket_apps[selected_app].id == POCKET_APP_PLUSHIE &&
            pocket_plushie_lonely(&plushie)) {
            hint = "It misses you";
        }
        centred(hint, 276, 2);
        for (size_t i = 0; i < pocket_app_count; ++i) {
            int y = 310 + (int)i * 46; // nine rows end where the message line begins
            if ((int)i == selected_app) {
                draw_selection(y, 38);
                text(">", 48, y + 8, 3);
            }
            draw_icon(pocket_apps[i].icon, 78, y + 7, 2);
            text(pocket_apps[i].name, 122, y + 12, 2);
        }
        finish(nullptr);
        return;
    }
    if (current_view == VIEW_INFO) {
        centred("Info", 52, 4);
        draw_app_art(POCKET_ART_INFO, (W - 190) / 2, 92, 190);
        char line[64];
        const char *power = charging ? ", charging" : "";
        if (battery >= 0) {
            snprintf(line, sizeof(line), "Battery: %d%%%s", battery, power);
        } else {
            snprintf(line, sizeof(line), "Battery: --%%%s", power);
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
        finish(nullptr);
        return;
    }
    if (current_view == VIEW_PLUSHIE) {
        compose_plushie();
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
        finish(nullptr);
        return;
    }
    if (settings_open && wifi_open) {
        if (wifi.password[0]) {
            compose_setup_wifi();
        } else {
            compose_wifi();
        }
        return;
    }
    if (settings_open) {
        centred("Settings", 52, 4);
        draw_app_art(POCKET_ART_SETTINGS, (W - 190) / 2, 92, 190);
        char rows[MENU_ROWS][64];
        snprintf(rows[ROW_REFRESH], 64, "Refresh: every %ds", cadence);
        snprintf(rows[ROW_HAND], 64, "Hand: %s", left_handed ? "left" : "right");
        snprintf(rows[ROW_WIFI], 64, "Wi-Fi");
        snprintf(rows[ROW_SLEEP], 64, "Sleep");
        snprintf(rows[ROW_AUTO_SLEEP], 64, "Auto sleep: %s", auto_sleep ? "on" : "off");
        snprintf(rows[ROW_RECOVERY], 64, "%s",
                 recovery ? "Return to CrossPoint" : "CrossPoint not verified");
        const pocket_icon_t icons[MENU_ROWS] = {POCKET_ICON_AGAIN, POCKET_ICON_HAND,
                                                POCKET_ICON_WIFI, POCKET_ICON_MOON,
                                                POCKET_ICON_CLOCK, POCKET_ICON_LEAVE};
        for (int i = 0; i < MENU_ROWS; ++i) {
            int y = 306 + i * 72; // below the Settings graphic
            if (i == selected_row) {
                draw_selection(y, 54);
                text(">", 48, y + 16, 3);
            }
            draw_icon(icons[i], 78, y + 14, 2);
            text(rows[i], 122, y + 20, 2);
        }
        finish(selected_row == ROW_RECOVERY && recovery ? "Hold to return to CrossPoint" : nullptr);
        return;
    }
    if (active_app >= 0) {
        centred(pocket_apps[active_app].name, 60, 4);
    } else {
        centred(title, 60, 4);
    }
    if (active_app >= 0) {
        draw_app_art(pocket_art_for_app(pocket_apps[active_app].id), 0, AVATAR_Y, AVATAR);
    } else {
        draw_character();
    }
    if (active_app < 0 && esp_timer_get_time() < wave_until_us) {
        draw_wave_overlay();
    }
    rect(24, 594, W - 48, 2, 0);
    wrapped(app_text[0] ? app_text : status, 609);
    char line[48];
    const char *message = nullptr;
    if (active_app == POCKET_APP_HISTORY) {
        snprintf(line, sizeof(line), "Caption %d of %d", caption_history.count - history_age,
                 caption_history.count);
        message = line;
    } else if (active_app < 0 && state != LED_STATE_WS_CONNECTED) {
        message = connection(state);
    }
    finish(message);
}
} // namespace pocket_ui
