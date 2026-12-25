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

set(GADGET_SRCS
    "main.c"
    "app.c"
    "ble_server.c"
    "wifi_mgr.c"
    "wifi_known.c"
    "wifi_setup.c"
    "wifi_setup_page.c"
    "identity.c"
    "config_store.c"
    "vm_api.c"
    "stack_monitor.c"
    "image_fetch.c"
    "../avatar/happy_anim.c"
    "pixel_font.c"
    "button.c"
    "noise_control.cpp"
    "link_pairing.c"
    "pairing_transcript.c"
    "factory_test.c"
    "pocket/pocket_status.cpp"
    "pocket/pocket_buttons.cpp"
    "pocket/pocket_actions.cpp"
    "pocket/pocket_screens.cpp"
    "pocket/pocket_draw.cpp"
    "pocket/pocket_render.cpp"
    "pocket/pocket_recovery.c"
    "pocket/pocket_token.c"
)

set(GADGET_REQUIRES
    nvs_flash
    xteink_epd
    esp_wifi
    esp_event
    esp_netif
    esp_http_client
    esp_http_server
    app_update
    esp_app_format
    esp-tls
    noise_core
    product_info
    bt
    driver
    esp_driver_gpio
    esp_driver_i2c
    esp_driver_spi
    lwip
    mbedtls
    efuse
)

idf_component_register(
    SRCS ${GADGET_SRCS}
    INCLUDE_DIRS "."
    PRIV_INCLUDE_DIRS "../avatar"
    REQUIRES ${GADGET_REQUIRES}
)
