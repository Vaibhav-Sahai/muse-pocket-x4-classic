#pragma once

#include <stdbool.h>
#include <stdint.h>

// When to look for a saved network while there is no Wi-Fi. The first look leaves wifi_mgr
// time to get the same network back by itself. The wait then doubles, to save battery, up to
// a limit that still notices a hotspot soon after it is turned on.
#define WIFI_WATCH_FIRST_MS 15000
#define WIFI_WATCH_LAST_MS 120000

typedef struct {
    int64_t next_us; // 0 while there is Wi-Fi
    int wait_ms;
} wifi_watch_t;

// Call it regularly. True: look now, and call wifi_watch_looked() afterwards.
static inline bool wifi_watch_due(wifi_watch_t *watch, bool connected, int64_t now_us) {
    if (connected) {
        watch->next_us = 0;
        return false;
    }
    if (watch->next_us == 0) {
        watch->wait_ms = WIFI_WATCH_FIRST_MS;
        watch->next_us = now_us + watch->wait_ms * 1000LL;
    }
    return now_us >= watch->next_us;
}

// now_us: when the look ended, so that a slow one is not followed by another at once.
static inline void wifi_watch_looked(wifi_watch_t *watch, int64_t now_us) {
    watch->wait_ms = watch->wait_ms * 2 < WIFI_WATCH_LAST_MS ? watch->wait_ms * 2
                                                             : WIFI_WATCH_LAST_MS;
    watch->next_us = now_us + watch->wait_ms * 1000LL;
}
