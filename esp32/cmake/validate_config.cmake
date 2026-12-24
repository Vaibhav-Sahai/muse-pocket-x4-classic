# Modified by Muse Pocket: X4 Classic companion support and preserved recovery.
# Copyright (c) Meta Platforms, Inc. and affiliates.
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

# Shared build-profile checks. Include after project().
set(GADGET_CONFIG_REGEN_HINT
    "Generated sdkconfig values override newer defaults; regenerate the active isolated profile configuration.")

if(NOT CONFIG_CJSON_NESTING_LIMIT EQUAL 16)
    message(FATAL_ERROR
        "ESP32 Device SDK requires cJSON nesting limit 16. ${GADGET_CONFIG_REGEN_HINT}")
endif()

# Old generated profiles retain 64 KiB TCP buffers and can exhaust the DMA heap
# during tunnel bursts even when sdkconfig.defaults has been updated.
if(NOT CONFIG_LWIP_TCP_SND_BUF_DEFAULT EQUAL 16384 OR
   NOT CONFIG_LWIP_TCP_WND_DEFAULT EQUAL 16384)
    message(FATAL_ERROR
        "ESP32 Device SDK requires TCP send buffer and receive window 16384 for DMA headroom. ${GADGET_CONFIG_REGEN_HINT}")
endif()

# Muse Pocket supports one board: the X4 Classic's ESP32-S3 with PSRAM. The
# display code allocates its frame buffers from PSRAM and assumes this wiring.
if(NOT CONFIG_IDF_TARGET_ESP32S3 OR NOT CONFIG_SPIRAM)
    message(FATAL_ERROR
        "Muse Pocket builds only for the Xteink X4 Classic (ESP32-S3 with PSRAM). "
        "Build with esp32/tools/pocket/build-classic.sh. ${GADGET_CONFIG_REGEN_HINT}")
endif()
