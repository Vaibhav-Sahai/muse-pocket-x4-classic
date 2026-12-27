# Code map

Where things live in this repo, and which file to open for a given change.
Functions are named as `file: function`. Search for the name; line numbers move.

Rules for touching a real reader are in [AGENTS.md](../AGENTS.md).
Building is in [build.md](build.md). What each button does is in [usage.md](usage.md).

## What is whose

"SDK" is Meta's Muse Gadget SDK, copied in and modified.

| Area | What it is | Edit it? |
| --- | --- | --- |
| `esp32/main/pocket/` | Pocket code: screen, buttons, mini-apps, recovery, token slot | Yes, this is the main place |
| Rest of `esp32/main` | SDK code: Bluetooth setup, Wi-Fi, Muse connection. Pocket additions sit inside `app.c`, `noise_control.cpp` and `image_fetch.c` | Only when needed; run the SDK host tests |
| `esp32/components/noise_core` | SDK encryption for the Muse connection | No |
| `esp32/components/product_info` | SDK product details | Rarely |
| `esp32/components/xteink_epd` | E-paper drivers copied from FreeInk, plus a small compatibility layer. See its `UPSTREAM.md` | Only for panel problems |
| `esp32/avatar` | The default character, which is Meta's Jollybot, and a neutral icon. `esp32/tools/gen_plushie.py` adds your own | See [Change the plushie](build.md#change-the-plushie) and [NOTICE](../NOTICE) |
| `esp32/sdkconfig.defaults` | The one build settings file | Yes |
| `build.sh` | The one command that builds the firmware and adds your token | Yes |
| `esp32/tools/pocket` | Firmware build step, private packager, art generator, Pocket tests | Yes |
| `esp32/tools/simulator` | Runs the Pocket code on your computer. See [simulator.md](simulator.md) | When the hardware or an ESP-IDF call it uses changes |
| `esp32/tests` | SDK host tests | When SDK code changes |
| `tools/check_public_tree.py` | Looks for secrets and build output in files and Git history | Rarely |
| `.github/workflows/pocket.yml` | CI: checks, tests and the firmware build | Rarely |

## File by file: `esp32/main`

Line counts are approximate and include the header where there is one.
The compiled list is in `esp32/main/CMakeLists.txt`; a new `.c` or `.cpp` file must be added there.
Files named `pocket…` are in `esp32/main/pocket/`; the rest are directly in `esp32/main`.

### Startup

| File | Lines | Job |
| --- | --- | --- |
| `main.c` | 27 | Entry point: recovery check, then the app |
| `app.c`, `.h` | 2505 | Start order, setup flow, saved Wi-Fi, running the commands Muse calls (`on_ws_command`), boot confirmation |
| `stack_monitor.c`, `.h` | 80 | Logs how much stack each task has left |

### Setup and pairing over Bluetooth

| File | Lines | Job |
| --- | --- | --- |
| `ble_server.c`, `.h` | 1029 | Bluetooth service; receives the phone's messages and sends replies |
| `link_pairing.c`, `.h` | 938 | Pairing handshake, session keys, button confirmation |
| `pairing_transcript.c`, `.h` | 113 | Builds the pairing transcript both sides must agree on |
| `identity.c`, `.h` | 98 | Device id, Bluetooth name, SDK token lookup |
| `pocket_token.c` | 13 | Empty token slot that the packager fills in |
| `factory_test.c`, `.h` | 168 | SDK factory-test Bluetooth service |

### Wi-Fi

| File | Lines | Job |
| --- | --- | --- |
| `wifi_mgr.c`, `.h` | 625 | Scan, join, reconnect |
| `wifi_known.c`, `.h` | 356 | Remembers up to 8 networks |
| `wifi_setup.c`, `.h` | 321 | The reader's own Wi-Fi and the phone page that adds a network |
| `wifi_setup_page.c`, `.h` | 163 | Reads that page's form and answers its name lookups. No ESP-IDF calls, so it is tested on a computer |
| `wifi_watch.h` | 35 | When to look for a saved network while there is no Wi-Fi |

### Connection to Muse, commands and images

| File | Lines | Job |
| --- | --- | --- |
| `noise_control.cpp`, `.h` | 2133 | The live connection: connect, register commands, receive calls, send caption requests and answers |
| `vm_api.c`, `.h` | 600 | HTTPS calls: device tokens and the list of Muse VMs |
| `vm_connect.h` | 79 | Builds the connection parameters |
| `noise_upgrade.h` | 157 | WebSocket upgrade helper |
| `image_fetch.c`, `.h` | 504 | Downloads and decodes one image at a time |

### Screen and buttons

| File | Lines | Job |
| --- | --- | --- |
| `pocket_ui.h` | 263 | Shared by the six files below: constants, state, lock helpers |
| `pocket_status.cpp` | 450 | Shared state, saved settings, screen start-up, the API other files call |
| `pocket_buttons.cpp` | 570 | Reads the buttons and decides what each press does on the screen |
| `pocket_actions.cpp` | 459 | What the presses do: toasts, quotes, captions, opening apps |
| `pocket_screens.cpp` | 447 | What each screen shows |
| `pocket_draw.cpp` | 295 | Drawing helpers: text, rectangles, art, icons, the battery, the button bar |
| `pocket_render.cpp` | 151 | Sends each frame to the panel; goes to sleep |
| `button.c`, `.h` | 135 | Side Left once more, for pairing and setup: tap, double tap, 5-second hold |
| `led_status.h` | 60 | SDK display API, implemented in `pocket_status.cpp` |
| `pocket.h` | 92 | Functions Pocket files and SDK files call on each other |
| `pocket_apps.h` | 45 | Mini-app list and menu movement |
| `pocket_icons.h` | 554 | The icons, drawn as text |
| `pocket_app_graphics.h` | 66 | Which art each app uses; when a caption triggers the wave |
| `pocket_app_art.h` | 10862 | Generated art. Do not edit; change `gen_app_art.py` |
| `pocket_quotes.h` | 54 | The quotes and the picker |
| `pocket_caption_history.h` | 52 | The last 5 captions |
| `pocket_pomodoro.h` | 112 | Timer logic |
| `pocket_plushie.h` | 195 | The plushie as a pet: when it is hungry or lonely, how it counts time, and the poses of what it does about a press |
| `pixel_font.c`, `.h` | 157 | The bitmap font |
| `esp32/avatar/happy_anim.c`, `.h` | 142 | Picks the default character: your own, else `plushie.inc`, else a neutral icon. Awake and asleep, shown until Muse sends a character and on the Sleeping screen |

### Storage and recovery

| File | Lines | Job |
| --- | --- | --- |
| `config_store.c`, `.h` | 245 | Saved setup: Wi-Fi, device tokens, Muse address |
| `pocket_recovery.c` | 91 | Startup path with Side Right held; checks and boots CrossPoint |

Refresh rate and hand are saved separately, by `load_settings` and `save_settings` in `pocket_status.cpp`.

Build files in `esp32/main`: `CMakeLists.txt` (source list), `Kconfig.projbuild` (the project's own settings), `idf_component.yml` (external library versions).

### Inside the screen code

Names shared between these files are declared in `pocket_ui.h`, inside `namespace pocket_ui`.

| Job | File | Functions |
| --- | --- | --- |
| Drawing helpers | `pocket_draw.cpp` | `rect`, `text`, `centred`, `wrapped`, `luma`, `draw_icon`, `draw_controls`, `draw_notice`, `draw_edge_arrow`, `draw_battery`, `draw_app_art`, `draw_wave_overlay`, `draw_question_mark`, `default_character`, `draw_plushie`, `plushie_head_top`, `draw_zs`, `disc` |
| The screens | `pocket_screens.cpp` | `compose` draws every screen; `connection` picks the connection text |
| Render task | `pocket_render.cpp` | `render_task`, `encode`, `notify`, `request_frame`, `await_frame`, `sleep_now` |
| Actions | `pocket_actions.cpp` | `open_settings`, `open_apps`, `open_quotes`, `open_history`, `show_quote`, `show_caption`, `ask_muse`, `ask_again`, `show_toast`, `show_info_toast`, `show_app`, `launch_app`, `go_back`, `leave_muse`, `activate_settings_row`, `answer_question`, `dismiss_question`, `close_question` |
| Button handling | `pocket_buttons.cpp` | `current_controls` says what each button does on the current screen; `input_task`, `read_controls`, `control_for`; `read_battery` reads the battery gauge, and `restart_gauge` restarts it if it stopped |
| Settings and hardware | `pocket_status.cpp` | `load_settings`, `save_settings`, `peripherals_init` |
| API other files call | `pocket_status.cpp` | `led_status_*`, `pocket_set_status`, `pocket_question`, `pocket_toast`, `pocket_image_begin`, `pocket_image_complete`, `pocket_image_abort`, `pocket_local_boot_ready` |

## Four traces

### Power-on to first screen

1. `main.c: app_main` calls the next two steps in order.
2. `pocket_recovery.c: pocket_boot_guard`: if Side Right is held, go back to CrossPoint.
3. `app.c: app_run`: load saved settings, known networks and identity.
4. `pocket_status.cpp: led_status_init`: detect the panel, load screen settings, check the CrossPoint image, start the two screen tasks.
5. `pocket_render.cpp: render_task` → `pocket_screens.cpp: compose` → `pocket_render.cpp: encode` → panel driver: first screen.
6. Meanwhile `app_run` starts Wi-Fi, the Muse connection code and the Side Left button.
7. `app.c: ota_verify_task` waits for `pocket_local_boot_ready`, then keeps the new firmware. After five minutes without it, a newly installed image rolls back.

If the reader is already set up, `app_run` joins saved Wi-Fi (`join_saved_networks`) and connects (`connect_preferred_vm_with_gate_held`).

### First-time setup

1. `app.c: open_setup_window` → `ble_server.c: ble_server_start`: start advertising.
2. `ble_server.c: gap_event_cb` → `app.c: on_client_connected`: the phone is connected.
3. `ble_server.c: dispatch_command_ex` → `link_pairing.c: link_pairing_handle_client_hello`: handshake starts.
4. `link_pairing.c: link_pairing_handle_client_finished` → `app.c: on_pairing_client_finished`: screen asks for Side Left.
5. `button.c: button_task` → `app.c: on_button_short_press` → `link_pairing.c: link_pairing_confirm_active_session`: you confirm.
6. `app.c: on_wifi_scan`: send the network list to the phone, encrypted.
7. `app.c: on_provision` → `wifi_mgr.c: wifi_mgr_connect`: join the chosen network.
8. `app.c: accept_pairing_credentials`: store what the phone sent.
9. `app.c: connect_vm_target` → `noise_control.cpp: noise_ctrl_connect`: ask for a connection.
10. `app.c: complete_setup_and_stop_ble`: setup is over, Bluetooth stops.
11. `noise_control.cpp: noise_ctrl_task` → `run_session`: connect and register commands.
12. `app.c: on_ws_control_status` → `led_status_set_state`: state becomes "Connected to Muse".

The Info screen shows that text. The main screen shows the connection only until it is connected.

### Muse sends a caption or an image

Both start the same way:

1. `noise_control.cpp: build_register_json` told Muse which commands exist, when the session opened.
2. `noise_control.cpp: process_inbound_body_chunk` → `handle_invoke_request`: a call arrives.
3. `app.c: on_ws_command`: pick the branch by command name.

Caption, `pocket.set_status`:

4. `pocket_status.cpp: pocket_set_status`: store the text, add it to history, start or queue the wave.
5. `pocket_render.cpp: notify` → `render_task` → `pocket_screens.cpp: compose`: draw it.

Image, `display.draw_url`:

4. `image_fetch.c: image_fetch_start` → `fetch_task`: download on its own task.
5. `pocket_status.cpp: pocket_image_begin`, then `led_status_draw_rect`: write into a spare buffer.
6. `pocket_status.cpp: pocket_image_complete`: swap the new character in and wait for the frame. On failure, `pocket_image_abort` keeps the old one.
7. `app.c: draw_url_done` → `noise_control.cpp: noise_ctrl_send_command_result`: tell Muse how it went.

### Bottom Right to a new quote

1. `pocket_buttons.cpp: input_task` → `read_controls`: sees the button released.
2. `pocket_buttons.cpp: control_for` → `current_controls`: on the main screen, Bottom Right means `open_quotes`.
3. `pocket_actions.cpp: open_quotes` → `pocket_quotes.h: pocket_quote_next`: pick one.
4. `pocket_render.cpp: notify` → `render_task` → `pocket_screens.cpp: compose` → `pocket_render.cpp: encode` → panel driver.

### Settings > Wi-Fi to a new network

1. `pocket_buttons.cpp: wifi_controls` → `pocket_actions.cpp: ask_wifi` → `app.c: pocket_wifi_request`: starts `wifi_request_task`.
2. `app.c: add_wifi_with_gate_held`: disconnect from Muse and look for networks nearby.
3. `wifi_setup.c: wifi_setup_run`: open the reader's own Wi-Fi, serve the page, wait for the phone.
4. `wifi_known.c: wifi_known_remember`: save what the phone sent.
5. `app.c: switch_wifi_with_gate_held` → `join_when_nearby`: join it, or go back to a saved network.
6. At each step, `pocket_status.cpp: pocket_wifi_show` takes a copy of the list and the state, and redraws.

## I want to change X

| Change | Where |
| --- | --- |
| Text or layout of a screen | `pocket_screens.cpp: compose` |
| Connection wording ("Connected to Muse") | `pocket_screens.cpp: connection` |
| What a button does | All but Power, taps and holds: `pocket_buttons.cpp: current_controls`, which also sets their icons. The long press that is Confirm: `keep_pressing`, same file. Power: `input_task`, same file. Pairing and setup with Side Left: `app.c: on_button_short_press` and `on_button_long_press` |
| An icon | The picture: `pocket_icons.h`. Where it sits: `BACK_X` and its neighbours in `pocket_ui.h` |
| What a settings row does | `pocket_actions.cpp: activate_settings_row` |
| The Wi-Fi screen | `pocket_screens.cpp: compose_wifi` and `compose_setup_wifi`. What it does: `app.c: wifi_request_task` |
| The phone page for a new network | `wifi_setup.c: send_form` |
| How often it looks for Wi-Fi after a drop | `wifi_watch.h`. What it does then: `app.c: look_for_wifi` |
| A question from Muse (`pocket.ask`) | The command: `app.c: on_ws_command`, and its description in `noise_control.cpp: build_register_json`. The screen: the `question` branch of `pocket_screens.cpp: compose`. The buttons: `pocket_buttons.cpp: current_controls`. The answer: `pocket_actions.cpp: answer_question`, sent by `noise_control.cpp: pocket_answer` and `run_session`. How long it must be up first: `QUESTION_READ_US` in `pocket_ui.h` |
| The battery and the charging bolt | Drawing: `pocket_draw.cpp: draw_battery`. Reading the percentage: `pocket_buttons.cpp: read_battery`. Reading the charger: `input_task`, same file, with `PIN_CHARGING` and `CHARGING_SETTLE_US` in `pocket_ui.h` |
| When it goes to sleep by itself | `IDLE_SLEEP_US` in `pocket_ui.h`. What keeps it awake: `pocket_buttons.cpp: idle_too_long` |
| Refresh rate choices | `cadences` in `pocket_ui.h` |
| Quotes | `pocket_quotes.h`. Tests require ASCII and at most 140 characters |
| Pomodoro lengths | `pocket_pomodoro.h` |
| The Plushie app | When it is hungry or lonely, and how it counts time: `pocket_plushie.h`. Its presses: `pat_plushie`, `feed_plushie` and `nap_plushie` in `pocket_actions.cpp`. Its screen: `pocket_screens.cpp: compose_plushie`. What it does about a press: the poses in `pocket_plushie.h`, which `compose_plushie` and the `draw_plushie_…` functions beside it draw. `pocket_actions.cpp: plushie_moves_on` goes from one pose to the next, once `pocket_render.cpp: render_task` has put it on the screen. Its moods over time, and when it is saved: the plushie part of `pocket_buttons.cpp: input_task`, with `PLUSHIE_SAVE_US` in `pocket_ui.h`. What is saved: `pocket_status.cpp: save_settings`. The clock it lives by: `app.c: pocket_clock_seconds` |
| App art | `esp32/tools/pocket/gen_app_art.py`, then run it to rewrite `pocket_app_art.h` |
| Add a mini-app | See below |
| Add a command Muse can call | `add_command` line in `noise_control.cpp: build_register_json`, and a branch in `app.c: on_ws_command` |
| Text sent to Muse by Status, Weather, Brief | Strings in `noise_control.cpp: run_session` |
| First message sent after connecting | `noise_control.cpp: pocket_intro_request` |
| Wi-Fi retries | Joining: `WIFI_JOIN_TRIES` in `app.c`, `MAX_INITIAL_RETRY` in `wifi_mgr.c`. After a drop: `RECONNECT_BACKOFF_MIN_MS` and `RECONNECT_BACKOFF_MAX_MS` in `wifi_mgr.c` |
| Muse reconnect timing | `reconnect_delay` in `noise_control.cpp` |
| A build setting | `esp32/sdkconfig.defaults`. `esp32/cmake/validate_config.cmake` stops the build on some wrong values |
| The recovery check | `pocket_recovery.c`, `test_recovery_pin.py` and [install.md](install.md) hold the same size and digest. Read [AGENTS.md](../AGENTS.md) first |
| A Pocket test | `esp32/tools/pocket/test_*.py` |

### Adding a mini-app

1. `pocket_apps.h`: add the enum value and the list entry, in the same order. The entry names an icon from `pocket_icons.h`; to draw a new one, add its enum value and picture there, also in the same order.
2. `gen_app_art.py`: add the art and regenerate `pocket_app_art.h`.
3. `pocket_app_graphics.h`: add a case to `pocket_art_for_app`. Add it to `pocket_app_uses_main_layout` if it shows a graphic and caption. An app that draws its own picture, as Plushie does, skips step 2, and its case only breaks.
4. `pocket_actions.cpp`: add a case to `launch_app`.
5. `pocket_buttons.cpp`: add a case to `current_controls`. An app that only asks Muse something needs none; add its question to `question_for` in `pocket_actions.cpp` instead.
6. `test_pocket_visibility.py`: update the app and art counts. `test_simulator.py`: add it to `APPS`, and its icons to `ButtonBar.SCREENS`.

The Apps menu fits 9 rows, and there are 9 now. A tenth would run into the message line and the icons, so shrink the picture above the rows or change their spacing in `pocket_screens.cpp: compose` too.

## Threads and the one lock

| Who | What it does on screen |
| --- | --- |
| `render_task` | Draws. After startup, only this task talks to the panel |
| `input_task` | Every 30 ms: reads buttons, runs the Pomodoro, plushie, wave, toast, battery and sleep timers, and watches the charger |
| Main task (`app_run`) and the phone setup tasks | Set connection state. The main task also updates the Wi-Fi screen after joining a network by itself |
| Wi-Fi request task (`wifi_request_task`), one at a time | Shows the Wi-Fi screen's list and progress, and sets connection state |
| Muse connection task (`noise_ctrl_task`) | Sets connection state, name and caption |
| Image task (`fetch_task`) | Delivers a new character |
| Side Left task (`button_task`) | Shows a toast |

**What the lock covers.** `lock_` protects the shared state in `pocket_ui.h` that changes after start-up, and the canvas and character buffers. `render_task` holds it while drawing into memory, then lets go before the slow panel update.

**How to take it.** Use the helpers in `pocket_ui.h`:

| Helper | Use it to |
| --- | --- |
| `update([&] { ... });` | Change state, then redraw |
| `locked([&] { ... });` | Read or change state with no redraw. It returns what the body returns |
| `Locked hold;` | Hold the lock until the end of the enclosing block |

**Never call something that takes the lock from inside a locked block.** The lock is not recursive, so the task would wait for itself forever. These take it: `update` and `locked` themselves, everything in `pocket_actions.cpp` except `close_question` (call that one with the lock held), `request_frame`, `await_frame`, `sleep_now`, and the API calls that touch screen state, such as `pocket_set_status`, `pocket_toast` and `led_status_set_state`. So does `save_settings`.

`notify` does not take it. `current_controls` does not either: call it with the lock held. To change state and then call something that takes the lock, finish the locked block first, as `activate_settings_row` does.

Do not update the panel from a locked block or from another task. That is `render_task`'s job.
`input_task` reads `pomodoro_ready` without the lock. Do not copy that.

## Checking a change without a reader

| Check | What it catches | What it misses |
| --- | --- | --- |
| Pocket tests | Broken packager, quotes, history, menu movement, Pomodoro, the plushie's moods and clock, art choice, a changed recovery pin | Never compiles the screen code |
| [Simulator](simulator.md) | Layout, ghosting, buttons, sleep and wake, wrong panel commands | Exact timing and greys, Bluetooth, Wi-Fi, memory limits, the real Muse service |
| SDK host tests | Broken Wi-Fi memory, pairing, tokens, image download, Muse connection | Hardware and the real Muse service |
| CI | Compile errors, leaked secrets, all three test sets. Also shows which screens a pull request changes | Anything you can only see on the panel |

From the repo root:

```sh
python3 -m unittest discover -s esp32/tools/pocket -p 'test_*.py'
python3 -m unittest discover -s esp32/tools/simulator -p 'test_*.py'
cd esp32 && python3 -m unittest discover -s tests -p 'test_*.py'
```

**Skipped is not passed.** Some SDK tests skip when something is missing:

- The pairing handshake test needs `IDF_PATH` or `MBEDTLS_SOURCE_DIR`. With either set, it also needs `cmake`, as does `test_link_noise_control_tx.py`.
- The pairing transcript vectors need Python's `cryptography` package.
- The known-networks test needs the cJSON source, which a firmware build downloads.
- The encryption core test needs a host Mbed TLS library, found through `pkg-config`.

**Renames can fail SDK tests.** Several of them search the SDK source for exact function names. No test looks for names inside the Pocket screen code.

**CI is the only place that builds the real firmware automatically.** It runs on pull requests and on pushes to `main`. In the log, the build step prints the firmware size, and "Resolved build settings" prints a "Settings fingerprint". If it changes and you did not mean to change a setting, find out why.

None of this replaces trying the change on a reader. The simulator shows layout, ghosting and sleep as an estimate; how they really look, button feel and Bluetooth pairing only show up on the reader.
