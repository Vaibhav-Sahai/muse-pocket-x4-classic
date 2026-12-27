// Muse Pocket: the plushie as a pet, for the Plushie mini-app.
// Pure logic with caller-supplied time (seconds), host-testable.
//
// It counts its own age instead of keeping dates, because the reader's clock is no
// calendar. That clock runs on through sleep and restarts, but it starts again from zero
// when the battery has been empty, and other firmware may set it to the real date. Across
// such a step the plushie does not age at all: it can miss time, but it never makes any up.
#pragma once
#include <stdbool.h>
#include <stddef.h>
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

// What it does about a press: a few pictures, one after the other.
typedef enum {
    POCKET_PLUSHIE_CALM = 0,
    POCKET_PLUSHIE_PATTED,
    POCKET_PLUSHIE_GLAD,   // patted after it had been lonely
    POCKET_PLUSHIE_ATE,
    POCKET_PLUSHIE_FULL,   // offered a snack it did not want
    POCKET_PLUSHIE_TUCKED, // tucked in, and falling asleep
    POCKET_PLUSHIE_REACTIONS,
} pocket_plushie_reaction_t;

// The hand that pats it.
typedef enum {
    POCKET_PLUSHIE_HAND_AWAY = 0,
    POCKET_PLUSHIE_HAND_ON_HEAD,
    POCKET_PLUSHIE_HAND_LIFTED,
} pocket_plushie_hand_t;

// Its snack, as far as it has eaten it.
typedef enum {
    POCKET_PLUSHIE_COOKIE_NONE = 0,
    POCKET_PLUSHIE_COOKIE_OFFERED, // held out to it, whole
    POCKET_PLUSHIE_COOKIE_BITTEN,  // at its mouth, a bite gone
    POCKET_PLUSHIE_COOKIE_HALF,
    POCKET_PLUSHIE_COOKIE_CRUMBS,
} pocket_plushie_cookie_t;

// One picture of it. All zero is the plushie standing still.
typedef struct {
    uint16_t ms;      // how long it stays up, once it is on the screen
    bool eyes_closed; // its other picture: eyes closed, arms down
    int8_t up;        // canvas pixels above where it stands; negative is pressed down
    int8_t right;     // and to the right of it; negative is left
    uint8_t hand;     // a pocket_plushie_hand_t
    uint8_t hearts;   // 0 to 3: more of them, and bigger
    uint8_t cookie;   // a pocket_plushie_cookie_t
    uint8_t zs;       // how many Z it has slept
    bool cloud;       // its rain cloud, drifting off
} pocket_plushie_pose_t;

#define POCKET_PLUSHIE_POSES 3 // the most a reaction has

// The screen takes most of a second to change to each pose, which then stays up for its time.
// After the last pose of a reaction comes the plushie as it then is. One row for each
// reaction after POCKET_PLUSHIE_CALM, in their order.
static const pocket_plushie_pose_t
    pocket_plushie_poses[POCKET_PLUSHIE_REACTIONS - 1][POCKET_PLUSHIE_POSES] = {
    // ms, eyes closed, up, right, hand, hearts, cookie, zs, cloud
    {
        // PATTED: pressed down by the hand, a hop as it lifts, and a big heart
        {250, true, -6, 0, POCKET_PLUSHIE_HAND_ON_HEAD, 0, 0, 0, false},
        {250, false, 12, 0, POCKET_PLUSHIE_HAND_LIFTED, 1, 0, 0, false},
        {1000, false, 0, 0, POCKET_PLUSHIE_HAND_AWAY, 2, 0, 0, false},
    },
    {
        // GLAD: the same while its cloud leaves, and more hearts
        {250, true, -6, 0, POCKET_PLUSHIE_HAND_ON_HEAD, 0, 0, 0, true},
        {250, false, 12, 0, POCKET_PLUSHIE_HAND_LIFTED, 1, 0, 0, false},
        {1500, false, 0, 0, POCKET_PLUSHIE_HAND_AWAY, 3, 0, 0, false},
    },
    {
        // ATE: a bite, another, and the crumbs
        {250, true, -4, 0, POCKET_PLUSHIE_HAND_AWAY, 0, POCKET_PLUSHIE_COOKIE_BITTEN, 0, false},
        {250, false, 0, 0, POCKET_PLUSHIE_HAND_AWAY, 0, POCKET_PLUSHIE_COOKIE_HALF, 0, false},
        {1000, true, 0, 0, POCKET_PLUSHIE_HAND_AWAY, 2, POCKET_PLUSHIE_COOKIE_CRUMBS, 0, false},
    },
    {
        // FULL: it turns away from the snack, one way and the other
        {250, false, 0, -14, POCKET_PLUSHIE_HAND_AWAY, 0, POCKET_PLUSHIE_COOKIE_OFFERED, 0, false},
        {250, false, 0, 14, POCKET_PLUSHIE_HAND_AWAY, 0, POCKET_PLUSHIE_COOKIE_OFFERED, 0, false},
    },
    {
        // TUCKED: its eyes close, and it sleeps deeper
        {250, true, 0, 0, POCKET_PLUSHIE_HAND_AWAY, 0, 0, 1, false},
        {250, true, 0, 0, POCKET_PLUSHIE_HAND_AWAY, 0, 0, 2, false},
    },
};

// A pose of a reaction, counting from 0, or NULL if it has no such pose.
static inline const pocket_plushie_pose_t *pocket_plushie_pose(pocket_plushie_reaction_t reaction,
                                                               int pose) {
    if (reaction <= POCKET_PLUSHIE_CALM || reaction >= POCKET_PLUSHIE_REACTIONS || pose < 0 ||
        pose >= POCKET_PLUSHIE_POSES || pocket_plushie_poses[reaction - 1][pose].ms == 0) {
        return NULL;
    }
    return &pocket_plushie_poses[reaction - 1][pose];
}
