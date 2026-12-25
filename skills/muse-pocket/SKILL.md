---
name: muse-pocket
description: Build, maintain or troubleshoot Muse Pocket companion firmware on an Xteink X4 Classic, including private token packaging, paired character/status commands and CrossPoint SD updates.
---

# Muse Pocket

Use this skill in a Muse Pocket checkout. It is for the **X4 Classic**,
not the X4 Pro, ordinary X4, X3 or a generic ESP32 board. Read the repository's root `AGENTS.md` first.

## Hard rules

Copied word for word from the repository's root `AGENTS.md` ("Boundaries that
matter" and "Device operations"), which has the detail. Change them there first.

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
- Do not reset pairing to fix a display or caption problem. Establish the actual
  connection, image-fetch and command result first.
- If the file name is already on the SD card: Reuse an existing exact match; stop
  on a different existing file rather than overwriting it.
- Never install this image on another reader.

## Build or change the firmware

Read `docs/build.md` for the toolchain, build script and packaging steps. Run the
checks in `CONTRIBUTING.md` before publishing.
Preserve upstream license headers and the recovery digest check.

The default build has no token. The separate private packager reads the user's
own token through a hidden prompt or trusted stdin, then patches a private image.
Do not ask users to paste credentials into chat, put them in shell arguments,
print them, or publish the resulting firmware. Do not assume a password manager,
computer address, Wi-Fi network, paired Muse name or remote-control tool.

## Install or recover

Read `docs/install.md` and the device-operation section of `AGENTS.md`. Establish
the actual reader model, CrossPoint version and URL shown by its File Transfer
screen. Upload only the private application image and verify a full download
readback by size and SHA256. Upload success is not flash success.

Use CrossPoint's **SD Card Firmware Update** into the inactive slot.
Firmware update selection and pairing confirmation require physical button taps;
request those when remote access cannot perform them.

Verify the recovery row, character, caption and settings on the device after an
authorized update. Report what is compiled, transferred, physically observed or
confirmed by the user. Holding Side Right during startup returns to
CrossPoint before Muse setup, but still requires the pinned recovery image.

## Character or status problems

Read `docs/usage.md`. A connected transport does not prove Muse sent an image or
caption. Check the paired identity, the Muse's command results and the image
format. Use `display.draw_url` for a 480×480 baseline JPEG and `pocket.set_status`
for short ASCII text; a previous image must survive a failed download.

Do not reset pairing as a first response to any other UI problem either.
