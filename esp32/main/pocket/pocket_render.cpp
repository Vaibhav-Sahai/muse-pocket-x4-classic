// Turns the canvas into a panel frame and shows it; also puts the reader to sleep.
#include "pocket_ui.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include <algorithm>
#include <cstring>

namespace pocket_ui {
namespace {
constexpr uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
int refreshes = 0;
uint32_t requested_frame = 0, finished_frame = 0;
} // namespace

void notify() {
    if (renderer) {
        xTaskNotifyGive(renderer);
    }
}

uint32_t request_frame() {
    uint32_t ticket = locked([&] { return ++requested_frame; });
    notify();
    return ticket;
}

bool await_frame(uint32_t ticket) {
    int64_t deadline = esp_timer_get_time() + FRAME_TIMEOUT_US;
    while (esp_timer_get_time() < deadline) {
        bool done = locked([&] { return finished_frame >= ticket; });
        if (done) {
            return bus.healthy();
        }
        xSemaphoreTake(image_done, pdMS_TO_TICKS(100));
    }
    return false;
}

namespace {
void encode() {
    memset(frame, 255, FRAME);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            int px = y, py = W - 1 - x;
            uint8_t g = canvas[y * W + x];
            if (g < int(bayer[y % 4][x % 4]) * 16 + 8) {
                frame[py * 100 + px / 8] &= ~(0x80 >> (px % 8));
            }
        }
    }
}
} // namespace

void render_task(void *) {
    TickType_t wait = portMAX_DELAY;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, wait);
        wait = portMAX_DELAY;
        xSemaphoreTake(lock_, portMAX_DELAY);
        int64_t now = esp_timer_get_time();
        bool immediate =
            settings_open || sleeping || force_full || requested_frame > finished_frame;
        immediate = immediate || current_view != VIEW_MAIN || active_app >= 0 || question[0] ||
                    now < wave_until_us || // wave frames bypass caption cadence
                    toast[0];              // and so does the answer to a press
        if (!immediate && last_status_us > last_draw_us &&
            now - last_draw_us < cadence * SECOND_US) {
            wait = pdMS_TO_TICKS(
                std::max<int64_t>(1, (cadence * SECOND_US - (now - last_draw_us)) / 1000));
            xSemaphoreGive(lock_);
            continue;
        }
        compose();
        encode();
        bool changed = memcmp(frame, shown, FRAME) != 0;
        // Fast refreshes leave traces, so every tenth is a full one. That flash waits for
        // the plushie to finish what it is doing: it would hide most of it.
        int pose = plushie_pose_composed; // the pose of the plushie in this frame, if any
        bool clean_up = refreshes >= 10 && !pose;
        // New words may not be on this screen; do not flash it for nothing.
        bool full = force_full || clean_up || (new_words && changed);
        bool go_to_sleep = sleeping;
        int asked = question[0] && !sleeping ? question_number : 0; // the question in this frame
        uint32_t ticket = requested_frame;
        force_full = new_words = false;
        xSemaphoreGive(lock_);
        if ((changed || full) && bus.healthy()) {
            panel->display(bus, frame, shown,
                           full ? freeink::RefreshMode::Full : freeink::RefreshMode::Fast, true);
            if (bus.healthy()) {
                memcpy(shown, frame, FRAME);
                locked([&] {
                    refreshes = full ? 0 : refreshes + 1;
                    last_draw_us = now;
                    go_to_sleep = go_to_sleep && sleeping; // sleep_now() may have given up
                    if (asked && asked != question_drawn) {
                        question_drawn = asked;
                        question_drawn_us = esp_timer_get_time();
                    }
                });
            }
        }
        go_to_sleep = go_to_sleep && bus.healthy(); // a failed frame means staying awake
        if (go_to_sleep) {
            panel->deepSleep(bus);
            // GPIO6 is the SD card's active-low power enable: HIGH powers it
            // down. GPIO2/GPIO5 are buttons on this board; never drive them.
            pinMode(PIN_SD_POWER, OUTPUT);
            digitalWrite(PIN_SD_POWER, HIGH);
        }
        locked([&] {
            finished_frame = ticket;
            if (pose && pose != plushie_pose_drawn) {
                plushie_pose_drawn = pose;
                plushie_pose_drawn_us = esp_timer_get_time();
            }
        });
        xSemaphoreGive(image_done);
        if (go_to_sleep) {
            vTaskSuspend(nullptr);
        }
    }
}

void sleep_now() {
    // One step, so a render pass that sees `sleeping` also finishes this ticket.
    uint32_t ticket = locked([&] {
        sleeping = true;
        force_full = true;
        return ++requested_frame;
    });
    notify();
    if (!await_frame(ticket)) {
        ESP_LOGE(TAG, "sleep screen or panel power-down failed; leaving recovery buttons active");
        locked([&] {
            sleeping = false;
            force_full = true;
        });
        show_toast("Could not sleep");
        return;
    }
    gpio_hold_en(GPIO_NUM_10); // EPD RST on Classic (GPIO14 is EPD DC)
    gpio_hold_en(GPIO_NUM_1);  // peripheral power latch
    gpio_deep_sleep_hold_en();
    esp_sleep_enable_ext1_wakeup_io(1ULL << BUTTON_POWER, ESP_EXT1_WAKEUP_ANY_LOW);
    while (digitalRead(BUTTON_POWER) == LOW) {
        delay(30);
    }
    esp_deep_sleep_start();
}
} // namespace pocket_ui
