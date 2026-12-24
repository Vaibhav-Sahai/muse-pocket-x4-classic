// Muse Pocket: Pomodoro state machine for the X4 Classic mini-app.
// Pure logic with caller-supplied time (milliseconds), host-testable.
// Display updates are minute-resolution; the UI polls tick() and only
// redraws when the shown minute or phase changes.
#pragma once
#include <stdint.h>

typedef enum {
    POCKET_POMO_IDLE = 0, // set up, not started (focus length adjustable)
    POCKET_POMO_FOCUS,    // focus countdown running
    POCKET_POMO_BREAK,    // break countdown running
    POCKET_POMO_PAUSED,   // paused mid-phase (resume_phase remembers which)
    POCKET_POMO_DONE,     // a phase just finished; waiting for the user
} pocket_pomo_phase_t;

typedef struct {
    pocket_pomo_phase_t phase;
    pocket_pomo_phase_t resume_phase; // FOCUS or BREAK while PAUSED
    int focus_minutes;                // adjustable 5..60 in IDLE
    int break_minutes;                // fixed 5
    int64_t ends_at_ms;               // deadline while running
    int64_t remaining_ms;             // remaining while PAUSED/DONE display
} pocket_pomodoro_t;

static inline void pocket_pomodoro_init(pocket_pomodoro_t *p) {
    p->phase = POCKET_POMO_IDLE;
    p->resume_phase = POCKET_POMO_FOCUS;
    p->focus_minutes = 25;
    p->break_minutes = 5;
    p->ends_at_ms = 0;
    p->remaining_ms = 25 * 60000;
}

// The main action: start / pause / resume / advance after DONE.
static inline void pocket_pomodoro_confirm(pocket_pomodoro_t *p, int64_t now_ms) {
    switch (p->phase) {
    case POCKET_POMO_IDLE:
        p->phase = POCKET_POMO_FOCUS;
        p->ends_at_ms = now_ms + (int64_t)p->focus_minutes * 60000;
        break;
    case POCKET_POMO_FOCUS:
    case POCKET_POMO_BREAK:
        p->resume_phase = p->phase;
        p->remaining_ms = p->ends_at_ms - now_ms;
        if (p->remaining_ms < 0) {
            p->remaining_ms = 0;
        }
        p->phase = POCKET_POMO_PAUSED;
        break;
    case POCKET_POMO_PAUSED:
        p->phase = p->resume_phase;
        p->ends_at_ms = now_ms + p->remaining_ms;
        break;
    case POCKET_POMO_DONE:
        // Focus done -> start break; break done -> back to idle setup.
        if (p->resume_phase == POCKET_POMO_FOCUS) {
            p->phase = POCKET_POMO_BREAK;
            p->ends_at_ms = now_ms + (int64_t)p->break_minutes * 60000;
        } else {
            p->phase = POCKET_POMO_IDLE;
            p->remaining_ms = (int64_t)p->focus_minutes * 60000;
        }
        break;
    }
}

// Reset to idle setup from anywhere.
static inline void pocket_pomodoro_reset(pocket_pomodoro_t *p) {
    p->phase = POCKET_POMO_IDLE;
    p->resume_phase = POCKET_POMO_FOCUS;
    p->remaining_ms = (int64_t)p->focus_minutes * 60000;
}

// In IDLE: focus length 5..60 in 5-minute steps, wrapping; step is +1 or -1.
static inline void pocket_pomodoro_adjust(pocket_pomodoro_t *p, int step) {
    if (p->phase != POCKET_POMO_IDLE) {
        return;
    }
    p->focus_minutes += step * 5;
    if (p->focus_minutes > 60) {
        p->focus_minutes = 5;
    } else if (p->focus_minutes < 5) {
        p->focus_minutes = 60;
    }
    p->remaining_ms = (int64_t)p->focus_minutes * 60000;
}

// Advance time; returns 1 exactly once when a phase completes.
static inline int pocket_pomodoro_tick(pocket_pomodoro_t *p, int64_t now_ms) {
    if ((p->phase == POCKET_POMO_FOCUS || p->phase == POCKET_POMO_BREAK) &&
        now_ms >= p->ends_at_ms) {
        p->resume_phase = p->phase;
        p->remaining_ms = 0;
        p->phase = POCKET_POMO_DONE;
        return 1;
    }
    return 0;
}

// Whole minutes to show (ceil, so 24:30 remaining reads 25).
static inline int pocket_pomodoro_display_minutes(const pocket_pomodoro_t *p, int64_t now_ms) {
    int64_t remaining;
    if (p->phase == POCKET_POMO_FOCUS || p->phase == POCKET_POMO_BREAK) {
        remaining = p->ends_at_ms - now_ms;
    } else {
        remaining = p->remaining_ms;
    }
    if (remaining <= 0) {
        return 0;
    }
    return (int)((remaining + 59999) / 60000);
}
