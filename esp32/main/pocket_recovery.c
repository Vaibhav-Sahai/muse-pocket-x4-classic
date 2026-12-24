// Local recovery trusts only the exact official CrossPoint image for the
// X4 Classic: 2.0.0 x4c.
#include "sdkconfig.h"
#include "pocket.h"
#include <string.h>
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "psa/crypto.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Official crosspoint-2.0.0-x4c.bin release asset (5364592 bytes). Verified
// by downloading the release asset and hashing it.
static const uint32_t crosspoint_bytes_classic = 5364592;
static const uint8_t crosspoint_sha_classic[32] = {
    0x4e, 0x33, 0xec, 0x8f, 0xa1, 0x61, 0xf4, 0x37, 0x15, 0xd4, 0x20, 0xec, 0x76, 0xbf, 0x5a, 0xac,
    0x9b, 0x5e, 0x65, 0x60, 0xbd, 0x23, 0x39, 0xa1, 0xc4, 0x8c, 0xa8, 0x8f, 0xb1, 0x57, 0xa8, 0x16};
static const esp_partition_t *s_recovery;
static bool s_checked;

bool pocket_recovery_available(void) {
    if (s_checked) {
        return s_recovery != NULL;
    }
    s_checked = true;
    const uint32_t pinned_bytes = crosspoint_bytes_classic;
    const uint8_t *pinned_sha = crosspoint_sha_classic;
    const esp_partition_t *candidate = esp_ota_get_next_update_partition(NULL);
    if (!candidate || candidate->size < pinned_bytes) {
        return false;
    }
    // Hash the original file length, including its board tag; generic Arduino
    // app descriptors do not identify CrossPoint or the correct physical board.
    if (psa_crypto_init() != PSA_SUCCESS) {
        return false;
    }
    psa_hash_operation_t sha = PSA_HASH_OPERATION_INIT;
    uint8_t buffer[2048], digest[32];
    int result = psa_hash_setup(&sha, PSA_ALG_SHA_256);
    for (uint32_t pos = 0; !result && pos < pinned_bytes; pos += sizeof(buffer)) {
        uint32_t n = pinned_bytes - pos;
        if (n > sizeof(buffer)) {
            n = sizeof(buffer);
        }
        if (esp_partition_read(candidate, pos, buffer, n) != ESP_OK) {
            result = -1;
            break;
        }
        result = psa_hash_update(&sha, buffer, n);
    }
    size_t digest_size = 0;
    if (!result) {
        result = psa_hash_finish(&sha, digest, sizeof(digest), &digest_size);
    }
    psa_hash_abort(&sha);
    if (result || memcmp(digest, pinned_sha, sizeof(digest))) {
        return false;
    }
    s_recovery = candidate;
    return true;
}

bool pocket_return_to_crosspoint(void) {
    if (!pocket_recovery_available()) {
        return false;
    }
    if (esp_ota_set_boot_partition(s_recovery) != ESP_OK) {
        return false;
    }
    esp_restart();
    return true;
}

void pocket_boot_guard(void) {
    // The reader's peripheral latch must remain on, including after sleep.
    gpio_hold_dis(GPIO_NUM_1);
    gpio_set_direction(GPIO_NUM_1, GPIO_MODE_OUTPUT);
    gpio_set_level(GPIO_NUM_1, 1);
    gpio_set_direction(GPIO_NUM_7, GPIO_MODE_INPUT);
    gpio_set_pull_mode(GPIO_NUM_7, GPIO_PULLUP_ONLY);
    // Holding RIGHT while starting bypasses all Muse display/storage/network code.
    if (gpio_get_level(GPIO_NUM_7) == 0) {
        vTaskDelay(pdMS_TO_TICKS(1200));
        if (gpio_get_level(GPIO_NUM_7) == 0 && !pocket_return_to_crosspoint()) {
            ESP_LOGW("link.pocket.recovery", "verified CrossPoint slot unavailable");
        }
    }
}
