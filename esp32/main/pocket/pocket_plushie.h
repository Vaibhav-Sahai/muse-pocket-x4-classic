// Muse Pocket: the plushie as a pet, for the Plushie mini-app.
// Pure logic with caller-supplied time (seconds), host-testable.
//
// It counts its own age instead of keeping dates, because the reader's clock is no
// calendar. That clock runs on through sleep and restarts, but it starts again from zero
// when the battery has been empty, and other firmware may set it to the real date. Across
// such a step the plushie does not age at all: it can miss time, but it never makes any up.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define POCKET_PLUSHIE_HUNGRY_S (8u * 3600u)       // this long since it ate: hungry
#define POCKET_PLUSHIE_LONELY_S (2u * 86400u)      // this long since a pat or a snack: lonely
#define POCKET_PLUSHIE_CLOCK_SET_S (400u * 86400u) // a longer step is the clock being set

typedef enum {
    POCKET_PLUSHIE_NEW = 0, // never patted or fed
    POCKET_PLUSHIE_HAPPY,
    POCKET_PLUSHIE_HUNGRY,
    POCKET_PLUSHIE_LONELY,
    POCKET_PLUSHIE_NAPPING,
} pocket_plushie_mood_t;

typedef struct {
    uint32_t age_s;   // seconds since the first pat or snack, as far as the reader could count
    uint32_t clock_s; // the reader's clock when age_s was last brought up to date
    uint32_t fed_s;   // its age when it last ate
    uint32_t cared_s; // its age at the last pat or snack
    uint32_t pats;
    uint32_t snacks;
    bool napping; // until a pat; not saved
} pocket_plushie_t;

static inline bool pocket_plushie_met(const pocket_plushie_t *p) {
    return p->pats > 0 || p->snacks > 0;
}

// Brings its age up to date. Returns true if the clock was set or started again, which the
// caller must save: the old starting point means nothing on the new clock.
static inline bool pocket_plushie_tick(pocket_plushie_t *p, uint32_t clock_s) {
    bool ran_on = clock_s >= p->clock_s && clock_s - p->clock_s <= POCKET_PLUSHIE_CLOCK_SET_S;
    if (ran_on && pocket_plushie_met(p)) {
        p->age_s += clock_s - p->clock_s;
    }
    p->clock_s = clock_s;
    return !ran_on && pocket_plushie_met(p);
}

// Whole days since the last pat or snack.
static inline int pocket_plushie_days_alone(const pocket_plushie_t *p) {
    return pocket_plushie_met(p) ? (int)((p->age_s - p->cared_s) / 86400) : 0;
}

static inline bool pocket_plushie_lonely(const pocket_plushie_t *p) {
    return pocket_plushie_met(p) && p->age_s - p->cared_s >= POCKET_PLUSHIE_LONELY_S;
}

// One that has never eaten is hungry too.
static inline bool pocket_plushie_hungry(const pocket_plushie_t *p) {
    return p->snacks == 0 || p->age_s - p->fed_s >= POCKET_PLUSHIE_HUNGRY_S;
}

// What to show. Lonely comes before hungry: company first, then food.
static inline pocket_plushie_mood_t pocket_plushie_mood(const pocket_plushie_t *p) {
    if (p->napping) {
        return POCKET_PLUSHIE_NAPPING;
    }
    if (!pocket_plushie_met(p)) {
        return POCKET_PLUSHIE_NEW;
    }
    if (pocket_plushie_lonely(p)) {
        return POCKET_PLUSHIE_LONELY;
    }
    return pocket_plushie_hungry(p) ? POCKET_PLUSHIE_HUNGRY : POCKET_PLUSHIE_HAPPY;
}

// The day of your time together, counting from 1; 0 before the first pat or snack.
static inline int pocket_plushie_day(const pocket_plushie_t *p) {
    return pocket_plushie_met(p) ? (int)(p->age_s / 86400) + 1 : 0;
}

// A pat, which also wakes it. Returns whether it had been lonely.
static inline bool pocket_plushie_pat(pocket_plushie_t *p, uint32_t clock_s) {
    pocket_plushie_tick(p, clock_s);
    bool was_lonely = pocket_plushie_lonely(p);
    p->napping = false;
    p->pats++;
    p->cared_s = p->age_s;
    return was_lonely;
}

// A snack. Returns false, and changes nothing, if it is not hungry.
static inline bool pocket_plushie_feed(pocket_plushie_t *p, uint32_t clock_s) {
    pocket_plushie_tick(p, clock_s);
    if (!pocket_plushie_hungry(p)) {
        return false;
    }
    p->snacks++;
    p->fed_s = p->age_s;
    p->cared_s = p->age_s;
    return true;
}

static inline void pocket_plushie_nap(pocket_plushie_t *p) {
    p->napping = true;
}
