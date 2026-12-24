#!/usr/bin/env python3
"""The reader's firmware, run on the simulated hardware, does what docs/usage.md says."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
from compare import compare
from run import Live
import reader
from reader import PANELS, Crash, Reader, build, png

APPS = ("Status", "Quotes", "Weather", "Brief", "History", "Pomodoro", "Info", "Settings")


def setUpModule():
    global program
    # SANITIZE=1 also finds memory errors and undefined behaviour. It is slower to build.
    program = build(sanitize=os.environ.get("SANITIZE") == "1")


class Simulated(unittest.TestCase):
    def reader(self, panel="ssd1677", **options):
        reader = Reader(panel, program=program, **options)
        self.addCleanup(reader.close)
        return reader

    def ready(self, panel="ssd1677", **options):
        reader = self.reader(panel, **options)
        reader.run(20)
        self.assertEqual(reader.state()["connection"], "Connected to Muse")
        return reader

    def assert_clean(self, reader):
        self.assertEqual(reader.all_warnings(), 0, "\n".join(reader.log[-40:]))


class EveryPanel(Simulated):
    def test_starts_draws_and_opens_every_app(self):
        for panel in PANELS:
            with self.subTest(panel=panel):
                reader = self.ready(panel)
                state = reader.state()
                self.assertEqual(state["screen"], "main")
                self.assertTrue(state["boot_confirmed"])
                self.assertGreaterEqual(state["full_refreshes"], 1)
                seen = set()
                for row, title in enumerate(APPS):
                    reader.press("confirm")
                    self.assertEqual(reader.state()["screen"], "apps")
                    while reader.state()["row"] != row:
                        reader.press("bottom_right", wait=1)
                    reader.press("confirm")
                    self.assertNotEqual(reader.state()["screen"], "apps", title)
                    seen.add(reader.frame())
                    for _ in range(3):
                        if reader.state()["screen"] == "main":
                            break
                        reader.press("back")
                    self.assertEqual(reader.state()["screen"], "main", title)
                self.assertEqual(len(seen), len(APPS))
                self.assert_clean(reader)

    def test_glass_shows_the_picture_that_was_sent(self):
        # The firmware's frame and the ink on the glass travel separate ways: through the
        # real driver's commands, and through what each panel does with them.
        for panel in PANELS:
            with self.subTest(panel=panel):
                reader = self.ready(panel)
                reader.press("power", wait=12) # a full redraw, then the toast goes again
                ink = bytes(255 if level > 127 else 0 for level in reader.glass())
                self.assertIn(0, ink)
                self.assertEqual(ink, reader.frame())


class Glass(Simulated):
    def ghosting(self, reader):
        return sum(abs(a - b) for a, b in zip(reader.glass(), reader.frame()))

    def test_fast_refreshes_ghost_and_a_full_one_clears(self):
        reader = self.ready()
        reader.press("confirm")
        before = reader.state()
        clean = self.ghosting(reader)
        for _ in range(4):
            reader.press("bottom_right")
        after = reader.state()
        self.assertEqual(after["full_refreshes"], before["full_refreshes"])
        self.assertGreater(after["fast_refreshes"], before["fast_refreshes"])
        ghosted = self.ghosting(reader)
        self.assertGreater(ghosted, clean)
        reader.press("back", wait=5) # leaving the list redraws everything
        self.assertLess(self.ghosting(reader), ghosted)

    def test_opening_an_app_redraws_the_whole_screen_once(self):
        def full_redraws(button):
            before = reader.state()["full_refreshes"]
            reader.press(button, wait=6)
            return reader.state()["full_refreshes"] - before

        reader = self.ready()
        for text in ("An older caption.", "The newest caption."): # so History has something
            reader.caption(text)
            reader.run(12)
        for row, title in enumerate(APPS):
            with self.subTest(app=title):
                reader.press("confirm", wait=6)
                while reader.state()["row"] != row:
                    reader.press("bottom_right", wait=2)
                self.assertEqual(full_redraws("confirm"), 1)
                if title == "Info": # its bottom buttons open Quotes and History
                    self.assertEqual(full_redraws("bottom_right"), 1)
                while reader.state()["screen"] != "main":
                    reader.press("back", wait=6)

    def test_old_words_and_screens_do_not_show_through(self):
        reader = self.ready()
        clean = self.ghosting(reader) # connecting replaced the title and the status
        reader.press("confirm")
        self.assertEqual(clean, self.ghosting(reader))
        for button in ("back", "side_right"): # both open Settings
            with self.subTest(settings_from=button):
                while reader.state()["screen"] != "main":
                    reader.press("back")
                reader.press(button)
                self.assertEqual(reader.state()["screen"], "settings")
                self.assertEqual(self.ghosting(reader), clean)
        while reader.state()["screen"] != "main":
            reader.press("back")
        reader.press("bottom_right")
        reader.run(10)
        reader.caption("It arrived while an app was open.")
        reader.run(10)
        self.assertEqual(self.ghosting(reader), clean)

    def test_reconnecting_does_not_flash_the_screen(self):
        reader = self.ready()
        before = reader.state()
        for link in ("offline", "online"):
            reader.set("link", link)
            reader.run(20)
        after = reader.state()
        self.assertEqual(after["connection"], "Connected to Muse")
        self.assertEqual(after["full_refreshes"], before["full_refreshes"])
        self.assertGreater(after["fast_refreshes"], before["fast_refreshes"])

    def test_glass_keeps_its_picture_without_power(self):
        with tempfile.TemporaryDirectory() as state_dir:
            reader = self.ready(state_dir=state_dir)
            glass = reader.glass()
            reader.close()
            # Right after reset nothing has been refreshed yet.
            self.assertEqual(self.reader(state_dir=state_dir).glass(), glass)


class Buttons(Simulated):
    def test_short_taps_are_ignored(self):
        reader = self.ready()
        reader.press("confirm", seconds=0.01)
        self.assertEqual(reader.state()["screen"], "main")
        reader.press("confirm")
        self.assertEqual(reader.state()["screen"], "apps")

    def test_sleep_and_wake(self):
        reader = self.ready()
        reader.press("power", seconds=3.5, wait=6)
        self.assertTrue(reader.state()["asleep"])
        reader.run(3600)
        self.assertEqual(reader.boots, 1)
        reader.press("power", wait=20)
        self.assertEqual(reader.boots, 2)
        self.assertFalse(reader.state()["asleep"])
        self.assertEqual(reader.state()["connection"], "Connected to Muse")
        self.assert_clean(reader)

    def test_hold_back_returns_to_crosspoint(self):
        reader = self.ready()
        reader.press("back", seconds=3.5)
        self.assertTrue(reader.in_crosspoint)
        self.assertIsNone(reader.state())
        reader.restart()
        reader.run(20)
        self.assertEqual(reader.state()["screen"], "main")

    def test_stays_when_crosspoint_is_not_verified(self):
        reader = self.reader()
        reader.set("verified", 0)
        reader.restart()
        reader.run(20)
        self.assertFalse(reader.state()["crosspoint_ready"])
        reader.press("back", seconds=3.5)
        self.assertFalse(reader.in_crosspoint)

    def test_side_right_held_at_start_returns_to_crosspoint(self):
        reader = self.ready()
        reader.press("power", seconds=3.5, wait=6)
        reader.hold("side_right")
        reader.press("power", wait=5)
        self.assertTrue(reader.in_crosspoint)

    def test_holding_power_on_the_return_row_returns_to_crosspoint(self):
        reader = self.ready()
        reader.press("back") # opens Settings on that row
        reader.press("confirm", wait=1) # a tap only explains
        self.assertIn("Hold POWER", reader.state()["toast"])
        reader.press("power", seconds=3.5)
        self.assertTrue(reader.in_crosspoint)

    def test_power_tap_shows_the_battery(self):
        reader = self.ready()
        reader.press("power", wait=1)
        self.assertIn("Battery 80%", reader.state()["toast"])
        reader.set("battery", -1) # no gauge
        reader.restart()
        reader.run(20)
        reader.press("power", wait=1)
        self.assertIn("Battery --%", reader.state()["toast"])


class Apps(Simulated):
    def open(self, reader, title):
        reader.press("confirm")
        while reader.state()["row"] != APPS.index(title):
            reader.press("bottom_right", wait=1)
        reader.press("confirm", wait=1)

    def test_pomodoro_runs_in_the_background(self):
        reader = self.ready()
        self.open(reader, "Pomodoro")
        self.assertEqual(reader.state()["screen"], "pomodoro")
        reader.press("confirm") # start: 25 minutes
        reader.press("back")
        reader.press("back")
        self.assertEqual(reader.state()["screen"], "main")
        reader.run(24 * 60)
        self.assertEqual(reader.state()["toast"], "")
        toasts = set()
        for _ in range(60):
            reader.run(2)
            toasts.add(reader.state()["toast"])
        self.assertIn("Focus done! Confirm: break", toasts)
        self.assert_clean(reader)

    def test_pomodoro_pauses(self):
        reader = self.ready()
        self.open(reader, "Pomodoro")
        reader.press("confirm") # start
        reader.press("confirm", wait=6) # pause
        paused = reader.frame()
        reader.run(30 * 60)
        self.assertEqual(reader.frame(), paused)
        reader.press("confirm", wait=6) # resume
        self.assertNotEqual(reader.frame(), paused)

    def test_quotes_do_not_repeat_back_to_back(self):
        reader = self.ready()
        shown = []
        for _ in range(12):
            reader.press("bottom_right")
            shown.append(reader.state()["status"])
        self.assertEqual(reader.state()["screen"], "Quotes")
        for first, second in zip(shown, shown[1:]):
            self.assertNotEqual(first, second)

    def test_history_goes_back_through_the_captions(self):
        reader = self.ready()
        reader.press("bottom_left", wait=1)
        self.assertEqual(reader.state()["toast"], "No captions yet")
        for number in range(1, 8): # it keeps the last 5
            reader.caption(f"Caption {number}.")
            reader.run(5)
        shown = []
        for _ in range(5):
            reader.press("bottom_left")
            shown.append(reader.state()["status"])
        self.assertEqual(shown, [f"Caption {number}." for number in (6, 5, 4, 3, 7)])


class Muse(Simulated):
    def test_caption_is_drawn(self):
        reader = self.ready()
        before = reader.frame()
        reader.caption("Something new to read.")
        reader.run(10)
        self.assertEqual(reader.state()["status"], "Something new to read.")
        self.assertNotEqual(reader.frame(), before)

    def test_answer_arrives(self):
        reader = self.ready()
        reader.set("autoreply", 1)
        reader.press("confirm")
        reader.press("confirm", wait=15) # Status is the first app
        self.assertEqual(reader.state()["asks"], 1)
        self.assertIn("Sample status", reader.state()["status"])

    def test_a_caption_waves_and_then_leaves_a_clean_screen(self):
        # Not on the SSD1677: there the redraw before the wave outlasts the wave.
        reader = self.ready("uc8179")
        before = reader.state()
        reader.caption("Hello there.")
        reader.run(1.5)
        waving = reader.frame()
        reader.run(10)
        after = reader.state()
        self.assertNotEqual(reader.frame(), waving)
        self.assertGreater(after["fast_refreshes"], before["fast_refreshes"]) # the wave
        self.assertEqual(after["full_refreshes"] - before["full_refreshes"], 2) # before and after

    def test_a_caption_does_not_close_an_app(self):
        reader = self.ready()
        reader.press("bottom_right")
        reader.caption("While you were reading.")
        reader.run(10)
        self.assertEqual(reader.state()["screen"], "Quotes")
        self.assertEqual(reader.state()["status"], "While you were reading.")

    def test_character_picture_is_drawn_and_kept(self):
        def character(frame): # the canvas below the name
            return frame[104 * 480:(104 + 480) * 480]

        reader = self.ready()
        usual = character(reader.frame())
        # Top half black, bottom half white.
        reader.picture(b"\0\0" * (480 * 240) + b"\xff\xff" * (480 * 240))
        reader.run(10)
        sent = bytes(480 * 240) + b"\xff" * (480 * 240)
        self.assertEqual(character(reader.frame()), sent)
        reader.press("confirm") # Apps draws over it
        reader.press("back", wait=6)
        self.assertEqual(character(reader.frame()), sent)
        reader.picture(b"")
        reader.run(10)
        self.assertEqual(character(reader.frame()), usual)
        self.assert_clean(reader)

    def test_offline_says_so_and_recovers(self):
        reader = self.ready()
        reader.caption("Still here.")
        reader.run(10)
        reader.set("link", "offline")
        reader.run(10)
        self.assertNotEqual(reader.state()["connection"], "Connected to Muse")
        self.assertEqual(reader.state()["status"], "Still here.")
        reader.press("confirm")
        reader.press("confirm", wait=1) # Status
        self.assertEqual(reader.state()["toast"], "Not connected to Muse yet")
        self.assertEqual(reader.state()["asks"], 0)
        reader.set("link", "online")
        reader.run(20)
        self.assertEqual(reader.state()["connection"], "Connected to Muse")

    def test_requests_are_spaced_out(self):
        reader = self.ready()
        reader.press("confirm", seconds=3.5, wait=1) # hold: status and character
        self.assertEqual(reader.state()["toast"], "Asking Muse...")
        reader.press("confirm", seconds=3.5, wait=1)
        self.assertEqual(reader.state()["toast"], "Already asked - give it a moment")
        self.assertEqual(reader.state()["asks"], 1)
        reader.run(15)
        reader.press("confirm", seconds=3.5, wait=1)
        self.assertEqual(reader.state()["asks"], 2)

    def test_pairing(self):
        reader = self.ready()
        reader.press("side_left", seconds=5.5, wait=8)
        self.assertEqual(reader.state()["link"], "unpaired")
        reader.phone()
        reader.run(5)
        self.assertNotEqual(reader.state()["link"], "online")
        reader.press("side_left", wait=20)
        self.assertEqual(reader.state()["connection"], "Connected to Muse")
        self.assert_clean(reader)

    def test_settings_survive_a_restart(self):
        reader = self.ready()
        reader.press("side_right")
        self.assertEqual(reader.state()["screen"], "settings")
        before = reader.state()["cadence"]
        reader.press("confirm")
        changed = reader.state()["cadence"]
        self.assertNotEqual(changed, before)
        reader.restart()
        reader.run(20)
        self.assertEqual(reader.state()["cadence"], changed)

    def test_flipped_orientation_turns_the_picture_around(self):
        reader = self.ready()
        normal = reader.frame()
        reader.press("side_right")
        reader.press("side_right") # Orientation
        reader.press("confirm")
        self.assertTrue(reader.state()["flipped"])
        reader.press("back", wait=6)
        self.assertEqual(reader.frame(), normal[::-1])
        reader.restart()
        reader.run(20)
        self.assertEqual(reader.frame(), normal[::-1])


class Comparing(unittest.TestCase):
    def test_names_what_changed(self):
        with tempfile.TemporaryDirectory() as folder:
            before, after, page = (Path(folder, name) for name in ("before", "after", "page.html"))
            black, white = png(1, 1, b"\0"), png(1, 1, b"\xff")
            for where, screens in ((before, {"01-main": black, "02-apps": black, "03-old": black}),
                                   (after, {"01-main": black, "02-new": black, "03-apps": white})):
                where.mkdir()
                for name, data in screens.items():
                    (where / f"{name}.png").write_bytes(data)
            self.assertEqual(compare(before, before, page), "None of the 3 screens changed.")
            self.assertNotIn("<img", page.read_text())
            self.assertEqual(compare(before, after, page), "Changed: apps. New: new. Gone: old.")
            self.assertEqual(page.read_text().count("<img"), 6) # apps 4, new 1, old 1
            with self.assertRaises(ValueError):
                compare(before, Path(folder, "missing"), page)


class Simulator(Simulated):
    def test_same_run_gives_the_same_picture(self):
        def play():
            reader = self.ready(seed=7)
            reader.press("bottom_right")
            return reader.state()["time"], reader.glass()
        self.assertEqual(play(), play())

    def test_a_crash_is_reported_every_time(self):
        reader = self.ready()
        reader._process.kill()
        for _ in range(2):
            with self.assertRaises(Crash):
                reader.state()
        reader.restart()
        reader.run(20)
        self.assertEqual(reader.state()["screen"], "main")

    def test_live_time_follows_the_clock(self):
        reader = self.reader(live=4)
        time.sleep(0.2)
        first, started = reader.state()["time"], time.monotonic()
        time.sleep(1)
        passed = (reader.state()["time"] - first) / 1e6 / (time.monotonic() - started)
        self.assertGreater(passed, 2) # a busy machine may fall behind
        self.assertLess(passed, 4.5)

    def test_skipping_refreshes_waits_for_nothing_but_a_held_button(self):
        def seconds_for_a_redraw(): # simulated and real
            time.sleep(0.1)
            before, started = reader.state(), time.monotonic()
            reader.caption("Hello there.")
            while True:
                state = reader.state()
                if state["full_refreshes"] > before["full_refreshes"] and not state["refreshing"]:
                    return (state["time"] - before["time"]) / 1e6, time.monotonic() - started
                self.assertLess(time.monotonic() - started, 20)
                time.sleep(0.01)

        reader = self.ready("uc8279")
        reader.set_live(1, skip_refreshes=True)
        simulated, real = seconds_for_a_redraw()
        self.assertGreater(simulated, 1.3)
        self.assertLess(real, 1)
        reader = self.ready("uc8279")
        reader.hold("side_right")
        reader.set_live(1, skip_refreshes=True)
        simulated, real = seconds_for_a_redraw()
        self.assertGreater(real, 1.2)


class Building(unittest.TestCase):
    def test_a_file_saved_while_it_compiles_is_compiled_again(self):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "small.c"
            source.write_text("int main(void) { return 1; }\n")
            compiled, run = [], subprocess.run

            def save_meanwhile(command, **options):
                result = run(command, **options)
                if "-c" in command:
                    compiled.append(command)
                    if len(compiled) == 1:
                        source.write_text("int main(void) { return 2; }\n")
                        os.utime(command[-1]) # the compiler had read it, but writes last
                return result

            with mock.patch.multiple(reader, FIRMWARE=[source], SIMULATOR=[]), \
                    mock.patch.object(subprocess, "run", save_meanwhile):
                for _ in range(3):
                    program = reader.build_in(Path(folder), False)
            self.assertEqual(run([str(program)]).returncode, 2)
            self.assertEqual(len(compiled), 2)


class Replaying(Simulated):
    def live(self):
        live = Live("ssd1677", program)
        self.addCleanup(live.reader.close)
        live.reader.run(20)
        return live

    def press(self, live, button):
        live.do("hold", button)
        live.reader.run(0.15)
        live.do("release", button)
        live.reader.run(5)

    def test_new_code_ends_up_on_the_same_screen(self):
        live = self.live()
        self.press(live, "side_right")
        self.press(live, "confirm") # a saved setting, which must not change twice
        self.press(live, "back")
        self.press(live, "bottom_right") # a quote, picked at random
        live.do("caption", body=b"While you were reading.")
        live.reader.run(8)
        before, picture = live.reader.state(), live.reader.frame()
        for _ in range(2):
            live.replay(program)
            after = live.reader.state()
            for name in ("screen", "cadence", "status", "full_refreshes", "fast_refreshes"):
                self.assertEqual(after[name], before[name], name)
            self.assertEqual(live.reader.frame(), picture)
            self.assertEqual(len(live.history), 9)

    def test_replays_through_sleep_and_waking(self):
        live = self.live()
        live.do("hold", "power")
        live.reader.run(3.5)
        live.do("release", "power")
        live.reader.run(10)
        self.assertTrue(live.reader.state()["asleep"])
        self.press(live, "power")
        live.reader.run(20)
        self.press(live, "confirm")
        boots = live.reader.boots
        self.assertEqual(live.reader.state()["screen"], "apps")
        live.replay(program)
        self.assertEqual(live.reader.state()["screen"], "apps")
        self.assertEqual(live.reader.boots, boots)

    def test_restarting_forgets_and_a_crash_does_not(self):
        live = self.live()
        self.press(live, "confirm")
        live.reader._process.kill()
        self.assertIsNone(live.update(0)["state"])
        live.replay(program)
        self.assertEqual(live.reader.state()["screen"], "apps")
        live.do("restart")
        live.replay(program)
        self.assertEqual(live.reader.state()["screen"], "main")
        self.assertEqual(live.history, [])


if __name__ == "__main__":
    unittest.main()
