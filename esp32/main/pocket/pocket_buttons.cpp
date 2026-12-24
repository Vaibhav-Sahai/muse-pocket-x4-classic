// Reads the buttons and the battery gauge, and decides what each press does.
#include "pocket_ui.h"
#include "pocket.h"

namespace pocket_ui {
namespace {
int pomodoro_shown_minutes = -1;

bool i2c_read(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *data, size_t n) {
    if (!dev) {
        return false;
    }
    return i2c_master_transmit_receive(dev, &reg, 1, data, n, 50) == ESP_OK;
}

// A tap on one of the four bottom buttons. Holds are handled by the caller.
// Classic bottom cluster: Left GPIO5, Right GPIO2, Confirm GPIO8, Back GPIO9
// (active-low; FreeInk XTEINK_X4_CLASSIC and PapyriX kX4ClassicProfile agree).
// Side Left GPIO0 stays with the SDK setup button.
void on_bottom_tap(bool in_menu, int button) {
    if (in_menu) {
        if (button == BUTTON_BOTTOM_RIGHT) {
            update([&] { selected_row = (selected_row + 1) % MENU_ROWS; });
        } else if (button == BUTTON_BOTTOM_LEFT) {
            update([&] { selected_row = (selected_row + MENU_ROWS - 1) % MENU_ROWS; });
        } else if (button == BUTTON_CONFIRM) {
            activate_settings_row();
        } else if (button == BUTTON_BACK) {
            locked([&] { settings_open = false; });
            exit_to_main();
        }
        return;
    }
    view_t view = locked([&] { return current_view; });
    if (view == VIEW_APPS) {
        if (button == BUTTON_BOTTOM_RIGHT) {
            update([&] { selected_app = pocket_app_nav(selected_app, +1); });
        } else if (button == BUTTON_BOTTOM_LEFT) {
            update([&] { selected_app = pocket_app_nav(selected_app, -1); });
        } else if (button == BUTTON_CONFIRM) {
            int app = locked([&] { return selected_app; });
            launch_app(pocket_apps[app].id);
        } else if (button == BUTTON_BACK) {
            exit_to_main();
        }
    } else if (view == VIEW_INFO) {
        if (button == BUTTON_BACK) {
            update([&] { current_view = VIEW_APPS; });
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
        update([&] {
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
        });
        if (feedback) {
            show_toast(feedback);
        }
    } else { // main screen
        if (button == BUTTON_BOTTOM_RIGHT) {
            show_quote();
        } else if (button == BUTTON_BOTTOM_LEFT) {
            show_older_caption();
        } else if (button == BUTTON_CONFIRM) { // Confirm opens the mini-app launcher
            update([&] {
                current_view = VIEW_APPS;
                active_app = -1;
                force_full = true;
            });
        } else if (button == BUTTON_BACK) {
            bool in_app = locked([&] { return active_app >= 0; });
            if (in_app) {
                exit_to_main(); // BACK: app graphic -> character
            } else {            // open Settings on the recovery row; hold to actually return
                update([&] {
                    settings_open = true;
                    force_full = true;
                    selected_row = ROW_RECOVERY;
                });
            }
        }
    }
}
} // namespace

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
            update([&] {
                if (settings_open) {
                    selected_row = (selected_row + 1) % MENU_ROWS;
                } else if (current_view == VIEW_APPS) {
                    selected_app = pocket_app_nav(selected_app, +1);
                } else if (current_view != VIEW_MAIN) {
                    current_view = VIEW_APPS;
                } else {
                    settings_open = true;
                    force_full = true;
                    selected_row = 0;
                    active_app = -1;
                }
            });
        }
        if (power && !was_power) {
            power_down = now;
            fired = false;
        }
        if (power && !fired && now - power_down >= HOLD_US) {
            fired = true;
            bool restore =
                locked([&] { return settings_open && selected_row == ROW_RECOVERY && recovery; });
            if (restore) {
                pocket_return_to_crosspoint();
            } else {
                sleep_now();
            }
        }
        if (!power && was_power && !fired && now - power_down >= TAP_MIN_US) {
            bool in_menu = locked([&] { return settings_open; });
            if (in_menu) {
                activate_settings_row();
            } else {
                view_t view;
                int app;
                {
                    Locked hold;
                    view = current_view;
                    app = selected_app;
                }
                if (view == VIEW_APPS) {
                    launch_app(pocket_apps[app].id);
                } else if (view == VIEW_POMO) {
                    on_bottom_tap(false, BUTTON_CONFIRM);
                } else if (view == VIEW_INFO) {
                    on_bottom_tap(false, BUTTON_CONFIRM);
                } else {
                    update([&] { force_full = true; });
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
                    bool restore = locked([&] {
                        return !settings_open && current_view == VIEW_MAIN && active_app < 0 &&
                               recovery;
                    });
                    if (restore) {
                        pocket_return_to_crosspoint();
                    } else {
                        bool in_menu;
                        view_t view;
                        {
                            Locked hold;
                            in_menu = settings_open;
                            view = current_view;
                        }
                        bool in_app = locked([&] { return active_app >= 0; });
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
                    bool main_view = locked([&] {
                        return !settings_open && current_view == VIEW_MAIN && active_app < 0;
                    });
                    if (main_view) {
                        ask_muse(POCKET_ASK_STATUS_AND_CHARACTER);
                    } else {
                        show_toast("Hold CONFIRM: status, on main screen");
                    }
                }
                if (!down && was_key[k] && now - key_down[k] >= TAP_MIN_US && !hold_fired[k]) {
                    bool in_menu = locked([&] { return settings_open; });
                    on_bottom_tap(in_menu, keys[k]);
                }
                was_key[k] = down;
            }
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
                    show_toast(focus_done ? "Focus done! Confirm: break"
                                          : "Break done! Confirm: reset");
                } else if (in_pomo && mins != pomodoro_shown_minutes) {
                    pomodoro_shown_minutes = mins;
                    notify();
                }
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
        }
        if (now - last_battery >= BATTERY_POLL_US || !last_battery) {
            uint8_t soc = 0;
            if (i2c_read(gauge, GAUGE_REG_PERCENT, &soc, 1) && soc <= 100) {
                update([&] { battery = soc; });
            }
            last_battery = now;
        }
        was_right = right;
        was_power = power;
        delay(30);
    }
}
} // namespace pocket_ui
