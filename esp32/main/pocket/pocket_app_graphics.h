// Muse Pocket: per-app graphic selection + Jolly wave-on-update logic.
// Pure state decisions, host-testable; bitmaps live in pocket_app_art.h,
// drawing in pocket_draw.cpp.
//
// Behavior: while a mini-app is active its own graphic fills the
// character canvas (offline, embedded in firmware). Returning to the
// main screen brings back the Muse-pushed character (Jolly). A caption
// arriving on the main screen makes the character wave (overlay
// animation); a caption arriving inside an app queues one wave for the
// return to main. Caption updates never replace the app graphic.
#pragma once
#include <stdbool.h>
#include "pocket_apps.h"
#include "pocket_app_art.h"

// Graphic for a mini-app, in registry order. Every app has one but Plushie, which draws
// the character itself.
static inline pocket_art_id_t pocket_art_for_app(pocket_app_id_t app) {
    switch (app) {
    case POCKET_APP_STATUS:
        return POCKET_ART_STATUS;
    case POCKET_APP_QUOTES:
        return POCKET_ART_QUOTES;
    case POCKET_APP_WEATHER:
        return POCKET_ART_WEATHER;
    case POCKET_APP_BRIEF:
        return POCKET_ART_BRIEF;
    case POCKET_APP_HISTORY:
        return POCKET_ART_HISTORY;
    case POCKET_APP_POMODORO:
        return POCKET_ART_POMODORO;
    case POCKET_APP_PLUSHIE:
        break;
    case POCKET_APP_INFO:
        return POCKET_ART_INFO;
    case POCKET_APP_SETTINGS:
        return POCKET_ART_SETTINGS;
    }
    return POCKET_ART_LAUNCHER;
}

// Apps that keep the main-screen layout (graphic + caption) while active.
// Pomodoro/Plushie/Info/Settings/launcher are full-screen views that show their
// graphic scaled above their content instead.
static inline bool pocket_app_uses_main_layout(pocket_app_id_t app) {
    return app == POCKET_APP_STATUS || app == POCKET_APP_QUOTES || app == POCKET_APP_WEATHER ||
           app == POCKET_APP_BRIEF || app == POCKET_APP_HISTORY;
}

typedef enum {
    POCKET_WAVE_NONE = 0, // no wave (sleeping)
    POCKET_WAVE_NOW,      // wave on the main screen right away
    POCKET_WAVE_PENDING,  // queue one wave for the return to main
} pocket_wave_t;

// Decide what a newly arrived Muse caption does about waving.
static inline pocket_wave_t pocket_wave_on_caption(bool sleeping, bool on_main_screen,
                                                   bool app_active) {
    if (sleeping) {
        return POCKET_WAVE_NONE;
    }
    if (on_main_screen && !app_active) {
        return POCKET_WAVE_NOW;
    }
    return POCKET_WAVE_PENDING;
}
