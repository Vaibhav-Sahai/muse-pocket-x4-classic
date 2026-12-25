# Working on Muse Pocket

Muse Pocket is firmware for the **Xteink X4 Classic (ESP32-S3)**. Its
e-paper screen shows the user's paired Muse, a character image and a short
activity caption. The Muse Gadget SDK's code for other boards has been removed;
the only supported product here is the X4 Classic. Use the Pocket build and
SD-update route; never install this image on another reader.

Read [README.md](README.md), then the guide relevant to the task:

- [Build and private packaging](docs/build.md).
- [Installation and recovery](docs/install.md).
- [Commands and behavior](docs/usage.md).
- [Simulator](docs/simulator.md), to try screen changes without a reader.
- [Contributing and verification](CONTRIBUTING.md).
- [Reusable agent skill](skills/muse-pocket/SKILL.md).

## Source map

| Path | Purpose |
| --- | --- |
| `esp32/main/pocket/pocket_status.cpp` | UI state, saved settings, start-up and the API other files call |
| `esp32/main/pocket/pocket_ui.h` | Internal header shared by the UI files: constants, state, lock helpers |
| `esp32/main/pocket/pocket_buttons.cpp` | Button reading and what each press does on each screen |
| `esp32/main/pocket/pocket_actions.cpp` | Toasts, quotes, caption history, settings rows, opening apps |
| `esp32/main/pocket/pocket_screens.cpp` | What each screen shows |
| `esp32/main/pocket/pocket_draw.cpp` | Text, caption wrapping, graphics, icons and button bar drawing |
| `esp32/main/pocket/pocket_icons.h` | The icon pictures |
| `esp32/main/pocket/pocket_render.cpp` | Panel refresh task and sleep |
| `esp32/main/pocket/pocket_recovery.c` | Check and boot the preserved CrossPoint image |
| `esp32/main/pocket/pocket_token.c` | Reserved token field patched only in private output |
| `esp32/main/app.c` | Startup, boot confirmation and custom command handlers |
| `esp32/main/wifi_setup.c` | The reader's own Wi-Fi and phone page for adding a network |
| `esp32/main/noise_control.cpp` | Paired Muse protocol, command registration, identity and setup request |
| `esp32/main/image_fetch.c` | Image download and staged completion |
| `esp32/components/xteink_epd` | Native ESP-IDF compatibility and FreeInk panel drivers |
| `esp32/sdkconfig.defaults` | X4 Classic build settings |
| `build.sh` | The one command for users: build in Docker or ESP-IDF, then add the token |
| `esp32/tools/pocket` | Build helper, private packager and focused tests |
| `esp32/tools/simulator` | Runs the Pocket code on a computer; its results are not evidence about a real panel |

## Boundaries that matter

- Build with **ESP-IDF 6.0.1**, target **esp32s3**, and the settings in
  `esp32/sdkconfig.defaults`, using `./build.sh`, or `esp32/tools/pocket/build-classic.sh`,
  which it runs. A plain `idf.py build` without that script is not a supported build. The
  [build guide](docs/build.md#the-two-steps-separately) says why.
- Do not put SDK or paired-device tokens, Wi-Fi passwords, user names or network
  addresses into source, docs, logs or command arguments. Let the user enter
  their own SDK token through the packager's hidden prompt or trusted stdin. It saves
  the token in the ignored `.env` only if the user says yes; do not read or print that file.
- Packaged `.bin` files contain credentials. Keep them local. Source and normal
  builds stay uncredentialed; do not publish generated config or build folders.
- **Never use `idf.py flash`, a merged image or full-flash arguments on this
  reader.** Use CrossPoint's app-only SD updater. Leave the bootloader, partition
  table, eFuses, stock calibration and pairing storage alone.
- Keep the exact pinned CrossPoint image (2.0.0 x4c) in the other firmware
  slot. Boot confirmation requires
  controls, a completed panel refresh and that image's pinned digest. Do not
  weaken the check or confirm boot merely because Muse connected. Remote Muse
  OTA stays disabled.
- The renderer owns the panel bus. Finish or fail an image transfer without
  corrupting the previous displayed character; wait for a completed frame before
  claiming success or sleeping.
- Do not reset pairing to fix a display or caption problem. Establish the actual
  connection, image-fetch and command result first.

## Device operations

Before transferring, confirm the user's actual reader and the URL displayed by
its File Transfer screen. `GET /api/status` should identify the x4c board and
CrossPoint `2.0.0`. Do not assume an IP, hostname, SSID, computer or account.

CrossPoint's APIs for this version are:

- `GET /api/files?path=/`: check whether the exact filename already exists.
- `POST /upload?path=/`: multipart form with the private image as field `file`.
- `GET /download?path=/FILENAME`: read the uploaded file back in full.

Compare the readback's length and SHA256 with the local private image. Do not
print binary contents or unrelated SD filenames. Reuse an existing exact match;
stop on a different existing file rather than overwriting it. The reader's SD
update selection requires a physical action; an upload is not a successful flash.

After an authorized update, check the physical recovery row, paired name,
character, caption and settings. Distinguish a successful build, a verified
transfer, a user-confirmed device result and a separately observed recovery test.
Do not claim the panel variant or physical behavior from compilation alone.

## Verification

Run `./build.sh --no-token` and the focused tests described in
[CONTRIBUTING.md](CONTRIBUTING.md). Changes to shared SDK protocol or display
code also need relevant SDK host tests. `tools/check_public_tree.py` scans tracked
files and Git history for credential and artifact hazards without printing
matches. Review its result before publishing, along with `git status` and the
actual staged file list. Passing this check does not make a private binary public.

Preserve upstream license headers and the modification notices. Do not add
generated user avatars, or more of the SDK's license-excluded Jollybot art, to this
repository. The one exception is `esp32/avatar/plushie.inc`: keep its credit to
Meta there and in `NOTICE`.
