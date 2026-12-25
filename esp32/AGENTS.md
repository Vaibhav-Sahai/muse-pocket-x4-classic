<!--
Copyright (c) Meta Platforms, Inc. and affiliates.

Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

    http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
-->

<!-- Modified by Muse Pocket: X4 Classic-specific build and installation guidance. -->
# X4 Classic firmware work

Read [the root agent guide](../AGENTS.md) first; it lists the other guides. The
[Muse Pocket skill](../skills/muse-pocket/SKILL.md) covers common tasks. The only
supported product is the **Xteink X4 Classic**, target **esp32s3**; never install
this image on another reader.

Build from the repository root with `./build.sh --no-token`, as the
[build guide](../docs/build.md) describes. The user runs `./build.sh` themselves to add
their own SDK token; never put it in `sdkconfig`. Install only
the private application image, as the [install guide](../docs/install.md) describes.

## Hard rules

Copied word for word from [the root agent guide](../AGENTS.md#boundaries-that-matter),
which has the detail. Change them there first.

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

Preserve upstream license headers and the modification notices; see
[Upstream and licenses](../CONTRIBUTING.md#upstream-and-licenses).
