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

For this repository, follow [the root agent guide](../AGENTS.md) and the
[Muse Pocket skill](../skills/muse-pocket/SKILL.md). The only supported product is
the **Xteink X4 Classic**, target **esp32s3**.

Build from the repository root with
`esp32/tools/pocket/build-classic.sh`. The helper uses ESP-IDF 6.0.1 and
`sdkconfig.defaults`. Add the user's own SDK
token only afterward with the private packager; never put it in `sdkconfig`.

Install through CrossPoint's **Settings → System → SD Card Firmware Update**,
using only the private application image. **Never use `idf.py flash`, a merged image or
full-flash arguments on this reader.** Use CrossPoint's app-only SD updater.
Leave the bootloader, partition table, eFuses, stock calibration and pairing
storage alone.
`idf.py flash` would overwrite the bootloader and partition table. Keep the
pinned CrossPoint 2.0.0 x4c image in the other slot, and leave remote Muse OTA disabled.

Read [build](../docs/build.md), [install/recovery](../docs/install.md) and
[commands](../docs/usage.md) as needed. Preserve third-party licenses. The public placeholder art is original source;
SDK Jollybot assets and generated user characters are not included.
