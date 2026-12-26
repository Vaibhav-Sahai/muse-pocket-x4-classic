// Muse Pocket: X4 Classic mini-app registry. Add an entry here plus a
// launch case in pocket_actions.cpp to slot in a future mini-app.
// Pure data + navigation logic, host-testable.
#pragma once
#include <stddef.h>
#include "pocket_icons.h"

typedef enum {
    POCKET_APP_STATUS = 0, // Ask Muse what it is working on
    POCKET_APP_QUOTES,     // Cute/ironic reading quote (local, offline)
    POCKET_APP_WEATHER,    // Ask Muse for the weather caption
    POCKET_APP_BRIEF,      // Ask Muse for a morning brief caption
    POCKET_APP_HISTORY,    // Cycle previous captions
    POCKET_APP_POMODORO,   // 25/5 focus timer
    POCKET_APP_PLUSHIE,    // Pat, feed and tuck in the plushie (local, offline)
    POCKET_APP_INFO,       // Battery / connection / caption freshness
    POCKET_APP_SETTINGS,   // Existing settings menu
} pocket_app_id_t;

typedef struct {
    pocket_app_id_t id;
    const char *name;
    const char *hint;
    pocket_icon_t icon; // beside its name, and above the buttons that open it
} pocket_app_t;

static const pocket_app_t pocket_apps[] = {
    {POCKET_APP_STATUS, "Status", "What is Muse doing?", POCKET_ICON_BUBBLE},
    {POCKET_APP_QUOTES, "Quotes", "A cute quote, offline", POCKET_ICON_QUOTE},
    {POCKET_APP_WEATHER, "Weather", "Muse pushes the forecast", POCKET_ICON_SUN},
    {POCKET_APP_BRIEF, "Brief", "Muse pushes your brief", POCKET_ICON_LIST},
    {POCKET_APP_HISTORY, "History", "Past captions", POCKET_ICON_CLOCK},
    {POCKET_APP_POMODORO, "Pomodoro", "25/5 focus timer", POCKET_ICON_TOMATO},
    {POCKET_APP_PLUSHIE, "Plushie", "Pat it, feed it, tuck it in", POCKET_ICON_HEART},
    {POCKET_APP_INFO, "Info", "Battery and connection", POCKET_ICON_INFO},
    {POCKET_APP_SETTINGS, "Settings", "Refresh, sleep, recovery", POCKET_ICON_COG},
};
static const size_t pocket_app_count = sizeof(pocket_apps) / sizeof(pocket_apps[0]);

// Wrap-around menu navigation; step is +1 (next) or -1 (previous).
static inline int pocket_app_nav(int selected, int step) {
    int count = (int)pocket_app_count;
    int next = (selected + step) % count;
    return next < 0 ? next + count : next;
}
