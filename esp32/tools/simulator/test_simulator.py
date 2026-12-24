#!/usr/bin/env python3
"""The reader's firmware, run on the simulated hardware, does what docs/usage.md says."""
import os
from pathlib import Path
import sys
import tempfile
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from compare import compare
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
                # Settings only needs a fast refresh.
                self.assertEqual(full_redraws("confirm"), 0 if title == "Settings" else 1)
                if title == "Info": # its bottom buttons open Quotes and History
                    self.assertEqual(full_redraws("bottom_right"), 1)
                while reader.state()["screen"] != "main":
                    reader.press("back", wait=6)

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


if __name__ == "__main__":
    unittest.main()
