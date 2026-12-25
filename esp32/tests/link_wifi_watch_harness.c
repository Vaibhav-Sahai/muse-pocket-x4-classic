#include <assert.h>

#include "wifi_watch.h"

#define SECOND 1000000LL

int main(void) {
    wifi_watch_t watch = {0};
    int64_t now = 100 * SECOND;

    // Nothing to do while there is Wi-Fi.
    assert(!wifi_watch_due(&watch, true, now));

    // A drop: wifi_mgr gets 15 seconds first.
    assert(!wifi_watch_due(&watch, false, now));
    assert(!wifi_watch_due(&watch, false, now + 14 * SECOND));
    assert(wifi_watch_due(&watch, false, now + 15 * SECOND));
    // Still due if the look had to be put off.
    assert(wifi_watch_due(&watch, false, now + 20 * SECOND));

    // Then less and less often, counted from the end of each look, but never given up.
    const int waits[] = {30, 60, 120, 120, 120};
    now += 40 * SECOND;
    for (unsigned i = 0; i < sizeof(waits) / sizeof(waits[0]); i++) {
        wifi_watch_looked(&watch, now);
        assert(!wifi_watch_due(&watch, false, now + waits[i] * SECOND - 1));
        now += waits[i] * SECOND;
        assert(wifi_watch_due(&watch, false, now));
    }

    // Wi-Fi came back: the next drop starts from the short wait.
    assert(!wifi_watch_due(&watch, true, now));
    assert(!wifi_watch_due(&watch, false, now));
    assert(wifi_watch_due(&watch, false, now + 15 * SECOND));
    return 0;
}
