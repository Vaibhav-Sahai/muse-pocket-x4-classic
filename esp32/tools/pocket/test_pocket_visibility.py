"""Host tests for the X4 Classic mini-app pure logic headers.

Compiles a small C harness against the header-only logic (quote rotation,
caption history, app navigation, pomodoro state machine, the plushie) and runs it.
"""
import subprocess
import tempfile
import unittest
from pathlib import Path

POCKET = Path(__file__).resolve().parents[2] / "main" / "pocket"

HARNESS = r"""
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "pocket_quotes.h"
#include "pocket_caption_history.h"
#include "pocket_apps.h"
#include "pocket_pomodoro.h"
#include "pocket_app_graphics.h"
#include "pocket_plushie.h"

// Two poses that the screen would show as the same picture.
static int same_picture(const pocket_plushie_pose_t *a, const pocket_plushie_pose_t *b) {
    return a->eyes_closed == b->eyes_closed && a->up == b->up && a->right == b->right &&
           a->hand == b->hand && a->hearts == b->hearts && a->cookie == b->cookie &&
           a->zs == b->zs && a->cloud == b->cloud;
}

int main(void) {
    // Quotes: count, ASCII, caption fit, no immediate repeats.
    assert(pocket_quote_count >= 30);
    for (size_t i = 0; i < pocket_quote_count; i++) {
        const char *q = pocket_quotes[i];
        assert(strlen(q) > 0 && strlen(q) <= 140);
        for (const char *c = q; *c; c++) assert(*c >= 32 && *c <= 126);
    }
    int current = -1;
    for (uint32_t r = 0; r < 5000; r++) {
        int next = pocket_quote_next(current, r * 2654435761u);
        assert(next >= 0 && next < (int)pocket_quote_count);
        assert(next != current);
        current = next;
    }

    // Caption history: push, dedupe, ring wrap, age lookup.
    pocket_caption_history_t h;
    pocket_caption_history_init(&h);
    assert(pocket_caption_history_get(&h, 0) == NULL);
    pocket_caption_history_push(&h, "one");
    pocket_caption_history_push(&h, "one"); // duplicate ignored
    pocket_caption_history_push(&h, "two");
    assert(h.count == 2);
    assert(strcmp(pocket_caption_history_get(&h, 0), "two") == 0);
    assert(strcmp(pocket_caption_history_get(&h, 1), "one") == 0);
    assert(pocket_caption_history_get(&h, 2) == NULL);
    char buf[16];
    for (int i = 3; i <= 8; i++) {
        snprintf(buf, sizeof(buf), "cap%d", i);
        pocket_caption_history_push(&h, buf);
    }
    assert(h.count == POCKET_CAPTION_HISTORY_SIZE);
    assert(strcmp(pocket_caption_history_get(&h, 0), "cap8") == 0);
    assert(strcmp(pocket_caption_history_get(&h, 4), "cap4") == 0);

    // App navigation wraps both ways.
    assert(pocket_app_count == 9);
    assert(pocket_app_nav(0, -1) == (int)pocket_app_count - 1);
    assert(pocket_app_nav((int)pocket_app_count - 1, +1) == 0);
    assert(pocket_app_nav(3, +1) == 4);
    assert(pocket_app_nav(3, -1) == 2);

    // Pomodoro: adjust, start, pause/resume, complete, break, reset.
    pocket_pomodoro_t p;
    pocket_pomodoro_init(&p);
    assert(p.phase == POCKET_POMO_IDLE && p.focus_minutes == 25);
    pocket_pomodoro_adjust(&p, 1);
    assert(p.focus_minutes == 30);
    pocket_pomodoro_adjust(&p, -1);
    assert(p.focus_minutes == 25);
    for (int i = 0; i < 4; i++) pocket_pomodoro_adjust(&p, -1);
    assert(p.focus_minutes == 5);
    pocket_pomodoro_adjust(&p, -1); // wraps both ways
    assert(p.focus_minutes == 60);
    pocket_pomodoro_adjust(&p, 1);
    assert(p.focus_minutes == 5);
    for (int i = 0; i < 5; i++) pocket_pomodoro_adjust(&p, 1);
    assert(p.focus_minutes == 30);
    pocket_pomodoro_reset(&p);
    assert(p.focus_minutes == 30); // reset keeps the chosen length
    for (int i = 0; i < 20; i++) pocket_pomodoro_adjust(&p, 1);
    assert(p.focus_minutes >= 5 && p.focus_minutes <= 60);
    pocket_pomodoro_init(&p);
    pocket_pomodoro_confirm(&p, 0); // start focus at t=0
    assert(p.phase == POCKET_POMO_FOCUS);
    assert(pocket_pomodoro_display_minutes(&p, 0) == 25);
    assert(pocket_pomodoro_display_minutes(&p, 61000) == 24);
    assert(pocket_pomodoro_tick(&p, 60000) == 0);
    pocket_pomodoro_confirm(&p, 60000); // pause with 24m left
    assert(p.phase == POCKET_POMO_PAUSED);
    assert(pocket_pomodoro_tick(&p, 99999999) == 0); // paused never completes
    pocket_pomodoro_confirm(&p, 100000); // resume
    assert(p.phase == POCKET_POMO_FOCUS);
    int64_t end = 100000 + 24 * 60000;
    assert(pocket_pomodoro_tick(&p, end - 1) == 0);
    assert(pocket_pomodoro_tick(&p, end) == 1); // completes exactly once
    assert(p.phase == POCKET_POMO_DONE);
    assert(pocket_pomodoro_tick(&p, end + 1000) == 0);
    pocket_pomodoro_confirm(&p, end); // start break
    assert(p.phase == POCKET_POMO_BREAK);
    assert(pocket_pomodoro_display_minutes(&p, end) == 5);
    assert(pocket_pomodoro_tick(&p, end + 5 * 60000) == 1);
    pocket_pomodoro_confirm(&p, end + 5 * 60000); // back to idle
    assert(p.phase == POCKET_POMO_IDLE);
    pocket_pomodoro_confirm(&p, 0);
    pocket_pomodoro_reset(&p);
    assert(p.phase == POCKET_POMO_IDLE);

    // App graphics: every app maps to a distinct embedded bitmap,
    // plus the launcher; bitmaps are 480x480 1bpp and non-blank.
    // Plushie has none: it draws the character itself.
    assert(POCKET_ART_COUNT == 9);
    assert(POCKET_APP_ART_BYTES == 480 * 480 / 8);
    int seen[POCKET_ART_COUNT] = {0};
    for (size_t i = 0; i < pocket_app_count; i++) {
        pocket_art_id_t art = pocket_art_for_app(pocket_apps[i].id);
        if (pocket_apps[i].id == POCKET_APP_PLUSHIE) {
            assert(art == POCKET_ART_LAUNCHER);
            continue;
        }
        assert(art >= 0 && art < POCKET_ART_COUNT);
        assert(!seen[art]); // distinct graphic per app
        seen[art] = 1;
    }
    assert(!seen[POCKET_ART_LAUNCHER]);
    for (int a = 0; a < POCKET_ART_COUNT; a++) {
        long black = 0;
        for (int i = 0; i < POCKET_APP_ART_BYTES; i++) {
            uint8_t b = pocket_app_art[a][i];
            for (int bit = 0; bit < 8; bit++) if (!(b & (0x80 >> bit))) black++;
        }
        // Bold line art: present but mostly white (not a filled blob).
        assert(black > 3000 && black < 480 * 480 / 3);
    }
    // Main-layout apps keep graphic + caption; full-screen views scale it.
    assert(pocket_app_uses_main_layout(POCKET_APP_STATUS));
    assert(pocket_app_uses_main_layout(POCKET_APP_QUOTES));
    assert(pocket_app_uses_main_layout(POCKET_APP_WEATHER));
    assert(pocket_app_uses_main_layout(POCKET_APP_BRIEF));
    assert(pocket_app_uses_main_layout(POCKET_APP_HISTORY));
    assert(!pocket_app_uses_main_layout(POCKET_APP_POMODORO));
    assert(!pocket_app_uses_main_layout(POCKET_APP_PLUSHIE));
    assert(!pocket_app_uses_main_layout(POCKET_APP_INFO));
    assert(!pocket_app_uses_main_layout(POCKET_APP_SETTINGS));

    // Wave on caption: now on character screen, pending inside an
    // app/view, never while sleeping.
    assert(pocket_wave_on_caption(0, 1, 0) == POCKET_WAVE_NOW);
    assert(pocket_wave_on_caption(0, 1, 1) == POCKET_WAVE_PENDING);
    assert(pocket_wave_on_caption(0, 0, 0) == POCKET_WAVE_PENDING);
    assert(pocket_wave_on_caption(1, 1, 0) == POCKET_WAVE_NONE);
    assert(pocket_wave_on_caption(1, 0, 1) == POCKET_WAVE_NONE);

    // Plushie: new until the first pat or snack, and it does not age before that.
    pocket_plushie_t pet = {0};
    assert(!pocket_plushie_tick(&pet, 5000));
    assert(!pocket_plushie_tick(&pet, 5000 + 10 * 86400));
    assert(pet.age_s == 0 && pocket_plushie_mood(&pet) == POCKET_PLUSHIE_NEW);
    assert(pocket_plushie_day(&pet) == 0 && pocket_plushie_days_alone(&pet) == 0);
    // Hungry until it has eaten, and 8 hours after; it eats only when hungry.
    uint32_t met = 900000, fed = met + 60;
    assert(!pocket_plushie_pat(&pet, met));
    assert(pet.pats == 1 && pet.age_s == 0 && pocket_plushie_day(&pet) == 1);
    assert(pocket_plushie_mood(&pet) == POCKET_PLUSHIE_HUNGRY);
    assert(pocket_plushie_feed(&pet, fed));
    assert(pet.snacks == 1 && pocket_plushie_mood(&pet) == POCKET_PLUSHIE_HAPPY);
    assert(!pocket_plushie_feed(&pet, fed + 60) && pet.snacks == 1);
    pocket_plushie_tick(&pet, fed + POCKET_PLUSHIE_HUNGRY_S - 1);
    assert(pocket_plushie_mood(&pet) == POCKET_PLUSHIE_HAPPY);
    pocket_plushie_tick(&pet, fed + POCKET_PLUSHIE_HUNGRY_S);
    assert(pocket_plushie_mood(&pet) == POCKET_PLUSHIE_HUNGRY);
    // Lonely 2 days after the last pat or snack, which comes before hungry.
    pocket_plushie_tick(&pet, fed + POCKET_PLUSHIE_LONELY_S - 1);
    assert(pocket_plushie_mood(&pet) == POCKET_PLUSHIE_HUNGRY);
    assert(pocket_plushie_days_alone(&pet) == 1);
    pocket_plushie_tick(&pet, fed + POCKET_PLUSHIE_LONELY_S);
    assert(pocket_plushie_mood(&pet) == POCKET_PLUSHIE_LONELY);
    assert(pocket_plushie_days_alone(&pet) == 2 && pocket_plushie_day(&pet) == 3);
    // A nap hides the rest. A pat ends it, and says that it had been lonely.
    pocket_plushie_nap(&pet);
    assert(pocket_plushie_mood(&pet) == POCKET_PLUSHIE_NAPPING);
    assert(pocket_plushie_pat(&pet, fed + POCKET_PLUSHIE_LONELY_S));
    assert(!pet.napping && pet.pats == 2 && pocket_plushie_days_alone(&pet) == 0);
    assert(pocket_plushie_mood(&pet) == POCKET_PLUSHIE_HUNGRY);
    assert(pocket_plushie_feed(&pet, fed + POCKET_PLUSHIE_LONELY_S));
    assert(pet.snacks == 2 && pocket_plushie_mood(&pet) == POCKET_PLUSHIE_HAPPY);
    // A clock that starts again or is set adds no time, and says so, to be saved.
    uint32_t age = pet.age_s;
    assert(pocket_plushie_tick(&pet, 7) && pet.age_s == age && pet.clock_s == 7);
    assert(!pocket_plushie_tick(&pet, 107) && pet.age_s == age + 100);
    assert(pocket_plushie_tick(&pet, 1800000000u) && pet.age_s == age + 100);
    assert(!pocket_plushie_tick(&pet, 1800000000u + POCKET_PLUSHIE_CLOCK_SET_S));
    assert(pet.age_s == age + 100 + POCKET_PLUSHIE_CLOCK_SET_S);
    assert(pocket_plushie_tick(&pet, 1800000000u + 2 * POCKET_PLUSHIE_CLOCK_SET_S + 1));
    assert(pet.age_s == age + 100 + POCKET_PLUSHIE_CLOCK_SET_S);

    // What it does about a press: two or three poses, each up for long enough to be seen
    // and unlike the one before, or the screen would not change. Calm has none.
    assert(!pocket_plushie_pose(POCKET_PLUSHIE_CALM, 0));
    assert(!pocket_plushie_pose(POCKET_PLUSHIE_REACTIONS, 0));
    for (int reaction = POCKET_PLUSHIE_PATTED; reaction < POCKET_PLUSHIE_REACTIONS; reaction++) {
        assert(!pocket_plushie_pose(reaction, -1));
        assert(!pocket_plushie_pose(reaction, POCKET_PLUSHIE_POSES));
        int poses = 0;
        while (pocket_plushie_pose(reaction, poses)) {
            const pocket_plushie_pose_t *pose = pocket_plushie_pose(reaction, poses);
            assert(pose->ms >= 200 && pose->ms <= 2000);
            assert(pose->hearts <= 3 && pose->zs <= 2);
            assert(pose->hand <= POCKET_PLUSHIE_HAND_LIFTED);
            assert(pose->cookie <= POCKET_PLUSHIE_COOKIE_CRUMBS);
            assert(poses == 0 || !same_picture(pose, pocket_plushie_pose(reaction, poses - 1)));
            poses++;
        }
        assert(poses >= 2);
    }
    // A pat: pressed down under the hand with its eyes closed, a hop as the hand lifts, then
    // standing with hearts. After being lonely the same, with its cloud first and more hearts.
    for (int reaction = POCKET_PLUSHIE_PATTED; reaction <= POCKET_PLUSHIE_GLAD; reaction++) {
        const pocket_plushie_pose_t *pat = pocket_plushie_pose(reaction, 0);
        const pocket_plushie_pose_t *hop = pocket_plushie_pose(reaction, 1);
        const pocket_plushie_pose_t *last = pocket_plushie_pose(reaction, 2);
        assert(pat->hand == POCKET_PLUSHIE_HAND_ON_HEAD && pat->eyes_closed && pat->up < 0);
        assert(hop->hand == POCKET_PLUSHIE_HAND_LIFTED && !hop->eyes_closed && hop->up > 0);
        assert(last->hand == POCKET_PLUSHIE_HAND_AWAY && last->up == 0 && last->right == 0);
        assert(pat->hearts < hop->hearts && hop->hearts < last->hearts);
        assert(pat->cloud == (reaction == POCKET_PLUSHIE_GLAD) && !hop->cloud && !last->cloud);
    }
    assert(pocket_plushie_pose(POCKET_PLUSHIE_GLAD, 2)->hearts >
           pocket_plushie_pose(POCKET_PLUSHIE_PATTED, 2)->hearts);
    // A snack goes bite by bite; one it does not want stays whole, and it turns both ways.
    assert(pocket_plushie_pose(POCKET_PLUSHIE_ATE, 0)->cookie == POCKET_PLUSHIE_COOKIE_BITTEN);
    assert(pocket_plushie_pose(POCKET_PLUSHIE_ATE, 1)->cookie == POCKET_PLUSHIE_COOKIE_HALF);
    assert(pocket_plushie_pose(POCKET_PLUSHIE_ATE, 2)->cookie == POCKET_PLUSHIE_COOKIE_CRUMBS);
    assert(pocket_plushie_pose(POCKET_PLUSHIE_FULL, 0)->cookie == POCKET_PLUSHIE_COOKIE_OFFERED);
    assert(pocket_plushie_pose(POCKET_PLUSHIE_FULL, 1)->cookie == POCKET_PLUSHIE_COOKIE_OFFERED);
    assert(pocket_plushie_pose(POCKET_PLUSHIE_FULL, 0)->right < 0);
    assert(pocket_plushie_pose(POCKET_PLUSHIE_FULL, 1)->right > 0);
    assert(!pocket_plushie_pose(POCKET_PLUSHIE_FULL, 2));
    // Tucked in, its eyes stay closed and it has one Z more each time. The third comes
    // with the picture of it napping.
    assert(pocket_plushie_pose(POCKET_PLUSHIE_TUCKED, 0)->eyes_closed);
    assert(pocket_plushie_pose(POCKET_PLUSHIE_TUCKED, 0)->zs == 1);
    assert(pocket_plushie_pose(POCKET_PLUSHIE_TUCKED, 1)->eyes_closed);
    assert(pocket_plushie_pose(POCKET_PLUSHIE_TUCKED, 1)->zs == 2);
    assert(!pocket_plushie_pose(POCKET_PLUSHIE_TUCKED, 2));

    printf("all pocket visibility logic tests passed\n");
    return 0;
}
"""


class PocketVisibilityLogicTest(unittest.TestCase):
    def test_pure_logic_headers(self):
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "harness.c"
            exe = Path(tmp) / "harness"
            src.write_text(HARNESS)
            subprocess.run(
                ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                 f"-I{POCKET}", str(src), "-o", str(exe)],
                check=True, capture_output=True, text=True,
            )
            result = subprocess.run(
                [str(exe)], check=True, capture_output=True, text=True)
            self.assertIn("passed", result.stdout)


if __name__ == "__main__":
    unittest.main()
