#!/usr/bin/env python3
"""The reader's firmware, run on the simulated hardware, does what docs/usage.md says."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time
import unittest
from concurrent.futures import ThreadPoolExecutor
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
from compare import compare
from run import Live
import reader
from reader import MAIN, PANELS, Crash, Reader, build, png

APPS = ("Status", "Quotes", "Weather", "Brief", "History", "Pomodoro", "Plushie", "Info",
        "Settings")
ICONS = {"".join(re.findall('"([.#]{14})"', art)): name for name, art in re.findall(
    r"// ([A-Z]+)\n((?: +\"[.#]{14}\",\n){14})", (MAIN / "pocket" / "pocket_icons.h").read_text())}


def icons_at(reader, places):
    """The icons with their left top corners there, read from the picture. None: no icon."""
    frame, found = reader.frame(), []
    for left, top in places:
        art = "".join("#" if frame[(top + y * 2) * 480 + left + x * 2] == 0 else "."
                      for y in range(14) for x in range(14))
        found.append(None if "#" not in art else ICONS.get(art, "not an icon"))
    return tuple(found)


def button_bar(reader):
    """Beside Back, Confirm, Left and Right."""
    return icons_at(reader, [(middle - 14, 764) for middle in (88, 179, 302, 393)])


def side_icons(reader):
    """Beside Side Left and Side Right."""
    return icons_at(reader, [(4, 228), (448, 228)])


def move_to(reader, row):
    """In a menu, with the side button for down."""
    down = "side_left" if reader.state()["left_handed"] else "side_right"
    while reader.state()["row"] != row:
        reader.press(down, wait=1)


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
                reader.caption("Something for History.")
                reader.run(12)
                seen = set()
                for row, title in enumerate(APPS):
                    reader.press("confirm")
                    self.assertEqual(reader.state()["screen"], "apps")
                    move_to(reader, row)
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
            reader.press("side_right")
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
                move_to(reader, row)
                reader.run(6)
                self.assertEqual(full_redraws("confirm"), 1)
                while reader.state()["screen"] != "main":
                    reader.press("back", wait=6)

    def test_old_words_and_screens_do_not_show_through(self):
        reader = self.ready()
        clean = self.ghosting(reader) # connecting replaced the title and the status
        reader.press("confirm")
        self.assertEqual(clean, self.ghosting(reader))
        reader.press("back")
        reader.press("back") # opens Settings
        self.assertEqual(reader.state()["screen"], "settings")
        self.assertEqual(self.ghosting(reader), clean)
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

    def test_the_sleeping_screen_keeps_the_last_caption(self):
        def rows(frame, top, count=4): # that many lines of a caption
            return frame[top * 480:(top + count * 32) * 480]

        reader = self.ready()
        reader.press("power", seconds=3.5, wait=6)
        blank = bytes([255]) * (800 - 668) * 480
        self.assertEqual(reader.frame()[668 * 480:], blank) # nothing from Muse yet
        reader.press("power", wait=20)
        reader.caption("Reading your notes.\nNext: drafting a reply to Ana, and then the "
                       "long summary you asked for this morning, all four lines of it.")
        reader.run(8)
        awake = reader.frame()
        self.assertNotEqual(rows(awake, 609), bytes([255]) * 4 * 32 * 480)
        reader.press("confirm") # asleep it shows the caption, whatever was open
        reader.press("power", seconds=3.5, wait=6)
        self.assertTrue(reader.state()["asleep"])
        asleep = reader.frame()
        self.assertEqual(rows(asleep, 641), rows(awake, 609))
        self.assertNotEqual(rows(asleep, 609, 1), bytes([255]) * 32 * 480) # "Last from Muse:"
        self.assertNotEqual(rows(asleep, 768, 1), bytes([255]) * 32 * 480) # how to wake it
        self.assert_clean(reader)

    def test_sleeps_when_unused(self):
        reader = self.ready()
        reader.press("confirm")
        reader.run(280)
        self.assertFalse(reader.state()["asleep"])
        reader.press("back") # a press starts the 5 minutes again
        reader.run(280)
        self.assertFalse(reader.state()["asleep"])
        reader.caption("Still here") # and so does Muse
        reader.run(280)
        self.assertFalse(reader.state()["asleep"])
        reader.run(40)
        self.assertTrue(reader.state()["asleep"])
        reader.press("power", wait=20)
        self.assertEqual(reader.state()["connection"], "Connected to Muse")
        self.assert_clean(reader)

    def test_auto_sleep_can_be_turned_off(self):
        reader = self.ready()
        self.assertTrue(reader.state()["auto_sleep"])
        for on in (False, True):
            reader.press("back")
            move_to(reader, 4)
            reader.press("confirm")
            reader.press("back")
            reader.restart() # it is saved
            reader.run(20)
            self.assertEqual(reader.state()["auto_sleep"], on)
            reader.run(400)
            self.assertEqual(reader.state()["asleep"], on)
        self.assert_clean(reader)

    def test_a_running_pomodoro_keeps_it_awake(self):
        reader = self.ready()
        reader.press("confirm")
        move_to(reader, 5)
        reader.press("confirm")
        reader.press("confirm")
        reader.run(24 * 60)
        self.assertFalse(reader.state()["asleep"])
        reader.run(60 + 280) # until it ends, and most of the 5 minutes after that
        self.assertFalse(reader.state()["asleep"])
        reader.run(40)
        self.assertTrue(reader.state()["asleep"])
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
        reader.press("back", seconds=3.5, wait=1)
        self.assertFalse(reader.in_crosspoint)
        self.assertIn("not verified", reader.state()["toast"])
        reader.press("back")
        move_to(reader, 5)
        reader.run(5)
        self.assertEqual(button_bar(reader), ("BACK", None, None, None))
        for button in ("confirm", "side_right"):
            reader.press(button, seconds=3.5)
            self.assertFalse(reader.in_crosspoint)
            self.assertEqual(reader.state()["row"], 5)

    def test_side_right_held_at_start_returns_to_crosspoint(self):
        reader = self.ready()
        reader.press("power", seconds=3.5, wait=6)
        reader.hold("side_right")
        reader.press("power", wait=5)
        self.assertTrue(reader.in_crosspoint)

    def test_holding_confirm_on_the_return_row_returns_to_crosspoint(self):
        for button in ("confirm", "side_right"): # held, that one is Confirm too
            with self.subTest(button=button):
                reader = self.ready()
                reader.press("back") # opens Settings
                reader.press("side_left") # up from the first row is the last one
                self.assertEqual(reader.state()["row"], 5)
                reader.press("confirm", wait=1) # a tap only explains
                self.assertIn("Hold for 3 seconds", reader.state()["toast"])
                reader.press(button, seconds=2)
                self.assertFalse(reader.in_crosspoint)
                reader.press(button, seconds=3.5)
                self.assertTrue(reader.in_crosspoint)

    def test_a_hold_says_what_it_leads_to(self):
        for button, hint, screen in (("back", "Keep holding for CrossPoint", "settings"),
                                     ("confirm", "Keep holding to ask Muse", "apps")):
            with self.subTest(button=button):
                reader = self.ready()
                reader.hold(button)
                reader.run(0.8)
                self.assertEqual(reader.state()["toast"], "")
                reader.run(0.7)
                self.assertEqual(reader.state()["toast"], hint)
                reader.release(button) # too early: it was a tap after all
                reader.run(3)
                self.assertEqual(reader.state()["screen"], screen)
                self.assertEqual(reader.state()["toast"], "")

    def test_an_answer_to_a_press_does_not_wait_for_the_refresh_setting(self):
        reader = self.ready()
        reader.press("back")
        for _ in range(2):
            reader.press("bottom_right") # every 30 seconds
        self.assertEqual(reader.state()["cadence"], 30)
        reader.press("back", wait=40)
        before = reader.frame()
        reader.press("bottom_left", wait=2) # no captions yet
        self.assertNotEqual(reader.frame(), before)

    def test_holding_side_left_erases_the_setup_only_on_the_main_screen(self):
        def held(steps):
            reader = self.ready()
            for button in steps:
                reader.press(button)
            reader.press("side_left", seconds=5.5, wait=8)
            return reader.state()["link"]

        self.assertEqual(held(()), "unpaired")
        for steps in (("confirm",), ("back",), ("bottom_right",),
                      ("back", "side_right", "confirm", "back")): # left-handed: it is Confirm
            with self.subTest(steps=steps):
                self.assertEqual(held(steps), "online")

    def test_a_left_handed_long_press_does_not_open_the_setup(self):
        reader = self.ready()
        for button in ("back", "side_right", "confirm", "back"):
            reader.press(button)
        reader.set("link", "unpaired")
        reader.run(20)
        reader.press("side_left", seconds=0.8)
        self.assertEqual(reader.state()["screen"], "apps")
        reader.press("side_left") # down
        self.assertEqual(reader.state()["setups_opened"], 0)
        reader.press("back")
        reader.press("side_left") # a tap on the main screen does
        self.assertEqual(reader.state()["setups_opened"], 1)

    def test_two_quick_taps_move_two_rows(self):
        reader = self.ready()
        reader.press("confirm")
        for _ in range(2):
            reader.press("side_left", wait=0.15)
        reader.run(3)
        self.assertEqual(reader.state()["row"], len(APPS) - 2)
        self.assertEqual(reader.state()["toast"], "")

    def test_the_refresh_time_stops_at_both_ends(self):
        reader = self.ready()
        reader.press("back")
        for button, times in (("bottom_left", (2, 2)), ("bottom_right", (5, 15, 30, 30))):
            for expected in times:
                reader.press(button)
                self.assertEqual(reader.state()["cadence"], expected)
            self.assertEqual(button_bar(reader), ("BACK", "CHECK", None, "PLUS")
                             if expected == 2 else ("BACK", "CHECK", "MINUS", None))

    def test_power_tap_shows_the_battery(self):
        reader = self.ready()
        reader.press("power", wait=1)
        self.assertIn("Battery 80%", reader.state()["toast"])
        reader.set("battery", -1) # no gauge
        reader.restart()
        reader.run(20)
        reader.press("power", wait=1)
        self.assertIn("Battery --%", reader.state()["toast"])


class Battery(Simulated):
    LEFT, TOP, ROOM = 417, 22, 32 # inside the battery's outline

    def bolt(self, reader, digits=2):
        return icons_at(reader, [(361 - 12 * digits, 14)])[0]

    def fill(self, reader):
        """Black pixels along the middle of the battery."""
        start = (self.TOP + 6) * 480 + self.LEFT
        return reader.frame()[start:start + self.ROOM].count(0)

    def test_the_battery_fills_with_the_charge(self):
        for charge, width in ((-1, 0), (0, 0), (1, 2), (50, 16), (100, 32)):
            with self.subTest(charge=charge):
                reader = self.reader()
                reader.set("battery", charge)
                reader.restart()
                reader.run(20)
                self.assertEqual(self.fill(reader), width)
                self.assert_clean(reader)

    def test_a_sleeping_gauge_is_woken_and_its_old_number_replaced(self):
        reader = self.ready()
        reader.set("gauge", "asleep")
        reader.set("battery", 95)
        reader.run(75)
        self.assertEqual(reader.state()["battery"], 95)
        self.assert_clean(reader)

    def test_a_gauge_asleep_from_the_start_is_woken(self):
        reader = self.reader()
        reader.set("gauge", "asleep")
        reader.restart()
        reader.run(20)
        self.assertEqual(reader.state()["battery"], 80)
        self.assertTrue(any("battery gauge not running" in line for line in reader.log))

    def test_no_percentage_while_the_gauge_does_not_work_and_one_when_it_does(self):
        for condition in ("stuck", "silent"):
            with self.subTest(condition=condition):
                reader = self.ready()
                reader.set("gauge", condition)
                reader.run(80)
                self.assertEqual(reader.state()["battery"], -1)
                reader.set("gauge", "running")
                reader.run(65)
                self.assertEqual(reader.state()["battery"], 80)

    def test_one_failed_reading_keeps_the_percentage(self):
        reader = self.ready()
        reader.set("gauge", "silent")
        while reader.clock() < 62:
            reader.run(1)
        self.assertEqual(reader.state()["battery"], 80)
        reader.set("gauge", "running")
        reader.set("battery", 70)
        reader.run(8)
        self.assertEqual(reader.state()["battery"], 70) # it did fail: an early second reading

    def test_the_bolt_shows_only_while_charging(self):
        reader = self.ready()
        self.assertIsNone(self.bolt(reader))
        reader.set("charging", 1)
        reader.run(5)
        self.assertEqual(self.bolt(reader), "BOLT")
        reader.set("charging", 0)
        reader.run(5)
        self.assertIsNone(self.bolt(reader))
        self.assert_clean(reader)

    def test_the_bolt_is_there_from_the_start_and_beside_100(self):
        reader = self.reader()
        reader.set("battery", 100)
        reader.set("charging", 1)
        reader.restart()
        reader.run(20)
        self.assertEqual(self.bolt(reader, digits=3), "BOLT")

    def test_a_flickering_charger_does_not_redraw_the_screen(self):
        reader = self.ready()
        reader.run(10)
        before = reader.state()
        for i in range(20):
            reader.set("charging", (i + 1) % 2)
            reader.run(0.5)
        after = reader.state()
        for count in ("full_refreshes", "fast_refreshes"):
            self.assertEqual(after[count], before[count])

    def test_the_sleeping_screen_has_no_bolt(self):
        reader = self.ready()
        reader.set("charging", 1)
        reader.run(5)
        self.assertEqual(self.bolt(reader), "BOLT")
        reader.press("power", seconds=3.5, wait=6)
        self.assertTrue(reader.state()["asleep"])
        self.assertIsNone(self.bolt(reader))


BOTTOM = ("back", "confirm", "bottom_left", "bottom_right")
SIDES = ("side_left", "side_right")


class ButtonBar(Simulated):
    """Every button on every screen: an icon if it does something, and none if it does not."""
    APPS_BAR = ("BACK", "CHECK", "CLOCK", "QUOTE")
    ANSWER = ("BACK", "AGAIN", None, None)
    # How to get there from the main screen, and the icons that should be there. A number is a
    # row to move to.
    SCREENS = {
        "main": ((), ("COG", "GRID", "CLOCK", "QUOTE")),
        "apps": (("confirm",), APPS_BAR),
        "status": (("confirm", 0, "confirm"), ANSWER),
        "quotes": (("confirm", 1, "confirm"), ("BACK", None, "PREVIOUS", "NEXT")),
        "weather": (("confirm", 2, "confirm"), ANSWER),
        "brief": (("confirm", 3, "confirm"), ANSWER),
        "newest caption": (("confirm", 4, "confirm"), ("BACK", None, "PREVIOUS", None)),
        "older caption": (("bottom_left",), ("BACK", None, "PREVIOUS", "NEXT")),
        "oldest caption": (("bottom_left", "bottom_left"), ("BACK", None, None, "NEXT")),
        "pomodoro": (("confirm", 5, "confirm"), ("BACK", "PLAY", "MINUS", "PLUS")),
        "pomodoro running": (("confirm", 5, "confirm", "confirm"), ("BACK", "PAUSE", None, None)),
        "pomodoro paused": (("confirm", 5, "confirm", "confirm", "confirm"),
                            ("BACK", "PLAY", "AGAIN", None)),
        "plushie": (("confirm", 6, "confirm"), ("BACK", "HEART", "COOKIE", "MOON")),
        "plushie napping": (("confirm", 6, "confirm", "bottom_right"),
                            ("BACK", "HEART", None, None)),
        "info": (("confirm", 7, "confirm"), ("BACK", None, None, None)),
        "settings, refresh": (("back",), ("BACK", "CHECK", "MINUS", "PLUS")),
        "settings, hand": (("back", 1), ("BACK", "CHECK", None, None)),
        "settings, wifi": (("back", 2), ("BACK", "CHECK", None, None)),
        "settings, sleep": (("back", 3), ("BACK", "MOON", None, None)),
        "settings, auto sleep": (("back", 4), ("BACK", "CHECK", None, None)),
        "settings, return": (("back", 5), ("BACK", "LEAVE", None, None)),
        "wifi, in use": (("back", 2, "confirm"), ("BACK", "CHECK", None, None)),
        "wifi, another": (("back", 2, "confirm", 1), ("BACK", "CHECK", None, None)),
        "wifi, add": (("back", 2, "confirm", 2), ("BACK", "PLUS", None, None)),
        "wifi setup": (("back", 2, "confirm", 2, "confirm"), ("BACK", None, None, None)),
        "question": (("ask",), ("BACK", None, "CROSS", "CHECK")),
    }
    MENUS = {"apps": len(APPS), "settings, refresh": 6, "settings, hand": 6, "settings, wifi": 6,
             "settings, sleep": 6, "settings, auto sleep": 6, "settings, return": 6,
             "wifi, in use": 3, "wifi, another": 3, "wifi, add": 3}

    def at(self, steps, left_handed=False):
        reader = self.ready("uc8279") # the quickest panel
        for number in (1, 2, 3):
            reader.caption(f"Caption {number}.")
            reader.run(4)
        if left_handed:
            for button in ("back", "side_right", "confirm", "side_left", "back"):
                reader.press(button, wait=2)
            self.assertTrue(reader.state()["left_handed"])
        for step in steps:
            if isinstance(step, int):
                move_to(reader, step)
            elif step == "ask":
                reader.ask("Shall I?")
            else:
                reader.press(step, wait=2)
        reader.run(16) # no toast, and Muse may be asked again
        return reader

    def outcome(self, reader, button, seconds=0.15):
        """What a press leads to: everything but how long it took to draw."""
        if button:
            reader.press(button, seconds=seconds, wait=3 - seconds)
        else:
            reader.run(3)
        if reader.state()["screen"] == "plushie":
            reader.run(5) # nor the plushie's poses, which a held button starts later
        state = reader.state()
        if state["asleep"]:
            return "asleep"
        return (reader.frame(), *(state[name] for name in (
            "screen", "row", "status", "toast", "asks", "cadence", "left_handed", "link")))

    def check(self, name, left_handed):
        steps, icons = self.SCREENS[name]
        reader = self.at(steps, left_handed)
        self.assertEqual(button_bar(reader), icons)
        up, down = reversed(SIDES) if left_handed else SIDES
        chevrons = (("DOWN", "UP") if left_handed else ("UP", "DOWN")) if name in self.MENUS \
            else (None, None)
        if name != "main": # there Muse's own picture reaches the edges
            self.assertEqual(side_icons(reader), chevrons)
        row = reader.state()["row"]
        nothing = self.outcome(reader, None)
        after = {button: self.outcome(self.at(steps, left_handed), button)
                 for button in (*BOTTOM, *SIDES)}
        for button, icon in zip(BOTTOM, icons):
            self.assertEqual(after[button] != nothing, icon is not None, button)
        if name in self.MENUS:
            rows = self.MENUS[name]
            self.assertEqual((after[up][2], after[down][2]), ((row - 1) % rows, (row + 1) % rows))
        elif name == "quotes" or name.endswith("caption"): # previous and next, like the bottom two
            self.assertEqual((after[up], after[down]),
                             (after["bottom_left"], after["bottom_right"]))
        else:
            self.assertEqual((after[up], after[down]), (nothing, nothing))
        # Held, the one under the thumb is Confirm, wherever you are. The other one is not.
        self.assertEqual(self.outcome(self.at(steps, left_handed), down, 0.8), after["confirm"])
        self.assertEqual(self.outcome(self.at(steps, left_handed), up, 0.8), after[up])

    def test_right_handed(self):
        self.each_screen(False)

    def test_left_handed(self):
        self.each_screen(True)

    def each_screen(self, left_handed):
        with ThreadPoolExecutor(min(6, os.cpu_count())) as pool:
            checks = {name: pool.submit(self.check, name, left_handed) for name in self.SCREENS}
        for name, check in checks.items():
            with self.subTest(screen=name):
                check.result()

    def test_back_always_leads_to_the_main_screen(self):
        for name, (steps, _) in self.SCREENS.items():
            if name == "main":
                continue
            with self.subTest(screen=name):
                reader = self.at(steps)
                back = 0
                while reader.state()["screen"] != "main":
                    reader.press("back", wait=2)
                    back += 1
                    self.assertLessEqual(back, 3)
                expected = 3 if name == "wifi setup" else 2 if name.startswith("wifi") \
                    or steps[0] == "confirm" and len(steps) > 1 else 1
                self.assertEqual(back, expected)
                self.assertEqual(reader.state()["status"], "Caption 3.")

    def test_a_press_that_began_on_another_screen_does_nothing(self):
        reader = self.ready()
        reader.hold("bottom_right") # a quote
        reader.run(0.1)
        reader.press("confirm") # but first Apps
        row = reader.state()["row"]
        reader.release("bottom_right")
        reader.run(5)
        self.assertEqual(reader.state()["screen"], "apps")
        self.assertEqual(reader.state()["row"], row)

    def test_a_press_does_not_act_on_a_row_chosen_during_it(self):
        reader = self.ready()
        reader.press("back")
        move_to(reader, 2) # Wi-Fi
        reader.hold("confirm")
        reader.run(0.1)
        reader.press("side_right") # but now Sleep
        self.assertEqual(reader.state()["row"], 3)
        reader.release("confirm")
        reader.run(5)
        self.assertFalse(reader.state()["asleep"])
        self.assertEqual(reader.state()["screen"], "settings")


class Asking(Simulated):
    """Muse's pocket.ask: a question over every screen, answered with one press."""
    QUESTION = "Send the draft to Ana?"
    READ = 8 # seconds: a full refresh, a second to read it, and the icons for the answers

    def asked(self, panel="ssd1677"):
        reader = self.ready(panel)
        reader.ask(self.QUESTION)
        reader.run(self.READ)
        self.assertEqual(reader.state()["screen"], "question")
        return reader

    def test_right_says_yes_and_left_says_no(self):
        for button, answer in (("bottom_right", "yes"), ("bottom_left", "no")):
            with self.subTest(answer=answer):
                reader = self.asked()
                self.assertEqual(button_bar(reader), ("BACK", None, "CROSS", "CHECK"))
                self.assertEqual(side_icons(reader), (None, None))
                reader.press(button, wait=1)
                state = reader.state()
                self.assertEqual(state["last_answer"], f"{answer}: {self.QUESTION}")
                self.assertEqual((state["answers"], state["screen"], state["question"]),
                                 (1, "main", ""))
                self.assertEqual(state["toast"], f"Told Muse: {answer}")
                self.assert_clean(reader)

    def test_back_closes_it_and_tells_muse_nothing(self):
        reader = self.asked()
        reader.press("back", wait=1)
        state = reader.state()
        self.assertEqual((state["answers"], state["screen"], state["toast"]),
                         (0, "main", "Not answered"))
        reader.press("back") # and Back is Settings again
        self.assertEqual(reader.state()["screen"], "settings")

    def test_confirm_and_the_side_buttons_do_not_answer(self):
        for left_handed in (False, True):
            with self.subTest(left_handed=left_handed):
                reader = self.ready()
                if left_handed:
                    for button in ("back", "side_right", "confirm", "side_left", "back"):
                        reader.press(button, wait=2)
                    self.assertTrue(reader.state()["left_handed"])
                reader.ask(self.QUESTION)
                reader.run(self.READ)
                before = reader.frame()
                for button, seconds in (("confirm", 0.15), ("side_right", 0.15), ("side_left", 0.15),
                                        ("side_right", 0.8), ("side_left", 0.8), ("confirm", 3.5)):
                    reader.press(button, seconds=seconds, wait=2)
                state = reader.state()
                self.assertEqual((state["answers"], state["screen"], state["toast"]),
                                 (0, "question", ""))
                self.assertEqual(reader.frame(), before)

    def test_a_press_from_before_it_could_be_read_does_not_answer(self):
        reader = self.ready()
        reader.hold("bottom_right") # for a quote
        reader.run(0.1)
        reader.ask(self.QUESTION)
        reader.run(self.READ)
        self.assertEqual(button_bar(reader), ("BACK", None, "CROSS", "CHECK"))
        reader.release("bottom_right")
        reader.run(3)
        state = reader.state()
        self.assertEqual((state["answers"], state["screen"]), (0, "question"))
        reader.press("back", wait=1)
        self.assertEqual(reader.state()["screen"], "main") # and no quote either

        reader.ask(self.QUESTION)
        self.assertEqual(reader.state()["screen"], "question")
        reader.press("bottom_right", seconds=0.1, wait=0) # before it is on the screen
        reader.run(self.READ)
        state = reader.state()
        self.assertEqual((state["answers"], state["screen"]), (0, "question"))
        reader.press("bottom_right", wait=1) # now it has been read
        self.assertEqual(reader.state()["answers"], 1)

    def test_no_icons_until_it_can_be_answered(self):
        reader = self.ready()
        before = reader.frame()
        reader.ask(self.QUESTION)
        for _ in range(200):
            reader.run(0.05)
            if reader.frame() != before: # the question is on the screen
                break
        self.assertEqual(button_bar(reader), (None, None, None, None))
        reader.run(4)
        self.assertEqual(button_bar(reader), ("BACK", None, "CROSS", "CHECK"))

    def test_it_takes_over_any_screen_and_gives_it_back(self):
        reader = self.ready()
        reader.press("back")
        move_to(reader, 3) # Settings, on Sleep
        reader.ask(self.QUESTION)
        reader.run(self.READ)
        self.assertEqual(reader.state()["screen"], "question")
        reader.press("confirm") # which would have put it to sleep
        reader.press("side_right") # and this would have moved to the next row
        self.assertFalse(reader.state()["asleep"])
        reader.press("bottom_left", wait=6)
        state = reader.state()
        self.assertEqual((state["answers"], state["screen"], state["row"]), (1, "settings", 3))
        self.assertEqual(button_bar(reader), ("BACK", "MOON", None, None))
        self.assert_clean(reader)

    def test_it_waits_while_muse_cannot_be_told(self):
        reader = self.asked()
        reader.set("link", "offline")
        reader.run(3)
        reader.press("bottom_right", wait=1)
        state = reader.state()
        self.assertEqual((state["answers"], state["screen"], state["toast"]),
                         (0, "question", "Not connected to Muse yet"))
        reader.set("link", "online")
        reader.run(20)
        reader.press("bottom_right", wait=1)
        state = reader.state()
        self.assertEqual((state["answers"], state["screen"]), (1, "main"))

    def test_a_new_question_replaces_it_and_an_empty_one_takes_it_back(self):
        reader = self.asked()
        reader.ask("And the invoice too?")
        reader.run(self.READ)
        reader.press("bottom_right", wait=6)
        self.assertEqual(reader.state()["last_answer"], "yes: And the invoice too?")
        self.assertEqual(reader.state()["screen"], "main")
        reader.ask("Never mind this one")
        reader.run(self.READ)
        reader.ask("")
        reader.run(5)
        state = reader.state()
        self.assertEqual((state["answers"], state["screen"], state["toast"]), (1, "main", ""))
        reader.ask("") # nothing to take back
        reader.run(5)
        self.assertEqual(reader.state()["screen"], "main")
        self.assert_clean(reader)

    def test_a_long_question_shows_four_lines_and_comes_back_whole(self):
        reader = self.ready()
        long = " ".join(["Shall I send the long draft to Ana now?"] * 6)[:240]
        reader.ask(long)
        reader.run(self.READ)
        reader.press("bottom_left", wait=1)
        self.assertEqual(reader.state()["last_answer"], "no: " + long)
        self.assert_clean(reader)

    def test_sleep_drops_it(self):
        reader = self.asked()
        reader.run(290 - self.READ) # it counts as use, so 5 minutes from when it came
        self.assertFalse(reader.state()["asleep"])
        reader.run(20)
        self.assertTrue(reader.state()["asleep"])
        reader.press("power", wait=20)
        state = reader.state()
        self.assertEqual((state["answers"], state["screen"], state["question"]), (0, "main", ""))
        self.assert_clean(reader)

    def test_a_caption_that_came_meanwhile_waves_afterwards(self):
        # Not on the SSD1677: there the redraw before the wave outlasts the wave.
        for caption in (None, "Hello there."):
            with self.subTest(caption=caption):
                reader = self.asked("uc8179")
                if caption:
                    reader.caption(caption)
                    reader.run(8)
                    self.assertEqual(reader.state()["screen"], "question")
                before = reader.state()
                reader.ask("")
                reader.run(12)
                after = reader.state()
                self.assertEqual(after["screen"], "main")
                waved = after["fast_refreshes"] > before["fast_refreshes"]
                self.assertEqual(waved, bool(caption))


class Apps(Simulated):
    def open(self, reader, title):
        reader.press("confirm")
        move_to(reader, APPS.index(title))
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
        self.assertIn("Focus done! Take a break", toasts)
        self.open(reader, "Pomodoro")
        reader.run(5)
        self.assertEqual(button_bar(reader), ("BACK", "CUP", "AGAIN", None))
        reader.press("confirm")
        self.assertEqual(button_bar(reader), ("BACK", "PAUSE", None, None))
        reader.run(6 * 60)
        self.assertEqual(button_bar(reader), ("BACK", "CHECK", None, None))
        reader.press("confirm")
        self.assertEqual(button_bar(reader), ("BACK", "PLAY", "MINUS", "PLUS"))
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

    def test_pomodoro_length(self):
        reader = self.ready()
        self.open(reader, "Pomodoro")
        reader.run(5)
        ready = reader.frame()
        reader.press("bottom_right")
        self.assertNotEqual(reader.frame(), ready)
        reader.press("bottom_left")
        self.assertEqual(reader.frame(), ready)

    def test_quotes_do_not_repeat_back_to_back(self):
        reader = self.ready()
        shown = []
        for _ in range(12):
            reader.press("bottom_right")
            shown.append(reader.state()["status"])
        self.assertEqual(reader.state()["screen"], "Quotes")
        self.assertEqual(len(set(shown)), 12)
        for quote in shown[-2::-1]: # and Left goes back through them
            reader.press("bottom_left")
            self.assertEqual(reader.state()["status"], quote)

    def test_history_goes_back_through_the_captions(self):
        reader = self.ready()
        reader.press("bottom_left", wait=1)
        self.assertEqual(reader.state()["toast"], "No captions yet")
        self.assertEqual(reader.state()["screen"], "main")
        self.open(reader, "History")
        self.assertEqual(reader.state()["toast"], "No captions yet")
        self.assertEqual(reader.state()["screen"], "apps")
        reader.press("back")
        for number in range(1, 8): # it keeps the last 5
            reader.caption(f"Caption {number}.")
            reader.run(5)
        for button, numbers in (("bottom_left", (6, 5, 4, 3, 3)), ("bottom_right", (4, 5, 6, 7, 7))):
            for number in numbers: # it stops at both ends
                reader.press(button)
                self.assertEqual(reader.state()["status"], f"Caption {number}.")
        reader.press("back")
        self.assertEqual(reader.state()["screen"], "main")
        self.assertEqual(reader.state()["status"], "Caption 7.")


class Plushie(Simulated):
    """Apps > Plushie: a pet that is patted, fed and tucked in, and remembers it."""
    HOUR, DAY = 3600, 86400
    BAR = ("BACK", "HEART", "COOKIE", "MOON")

    def open(self, reader):
        reader.press("confirm")
        move_to(reader, APPS.index("Plushie"))
        reader.press("confirm")
        self.assertEqual(reader.state()["screen"], "plushie")

    def cared_for(self):
        """A reader with the app open, and a plushie that was patted and fed a moment ago."""
        reader = self.ready()
        self.open(reader)
        reader.press("confirm")
        reader.press("bottom_left", wait=8) # it is saved, and has calmed down
        self.assertEqual(self.plushie(reader), ("happy", 1, 1))
        return reader

    def sleep(self, reader, seconds):
        """Asleep for that long, then awake and connected again."""
        reader.press("power", seconds=3.5, wait=6)
        self.assertTrue(reader.state()["asleep"])
        reader.run(seconds)
        reader.press("power", wait=20)
        self.assertFalse(reader.state()["asleep"])

    def plushie(self, reader):
        state = reader.state()
        return state["plushie"], state["pats"], state["snacks"]

    def saved(self, reader):
        """What is in flash, by name."""
        file = Path(reader.state_dir, "settings.txt")
        lines = file.read_text().split("\n") if file.exists() else []
        return {key: int(value) for _, key, value in map(str.split, filter(None, lines))}

    def icon(self, frame, left, top, scale=5, upside_down=False):
        """The icon drawn there at that size, by name. None: no ink there at all."""
        rows = ["".join("#" if frame[(top + y * scale) * 480 + left + x * scale] == 0 else "."
                        for x in range(14)) for y in range(14)]
        art = "".join(reversed(rows) if upside_down else rows)
        return None if "#" not in art else ICONS.get(art, "not an icon")

    def big_icon(self, reader, over_its_head=False):
        """The one beside the plushie's head, or over it."""
        return self.icon(reader.frame(), *((205, 120) if over_its_head else (376, 120)))

    def ink(self, frame, left, top, size):
        """How many black pixels a square of the picture has."""
        return sum(frame[y * 480 + left:y * 480 + left + size].count(0)
                   for y in range(top, top + size))

    def watch(self, reader, button=None, seconds=9):
        """Press, and collect each new picture with what the plushie was doing in it, and how
        many full refreshes there had been by then."""
        seen, last = [], reader.frame()
        if button:
            reader.press(button, wait=0)
        for _ in range(int(seconds / 0.05)):
            reader.run(0.05)
            frame = reader.frame()
            if frame != last:
                state = reader.state()
                seen.append((state["reaction"], state["pose"], frame, state["full_refreshes"]))
                last = frame
        return seen

    def poses(self, seen):
        return [picture[:2] for picture in seen]

    def test_a_new_one_wants_a_pat_and_then_food(self):
        reader = self.ready()
        self.open(reader)
        self.assertEqual(self.plushie(reader), ("new", 0, 0))
        self.assertEqual(reader.state()["plushie_day"], 0)
        self.assertEqual(button_bar(reader), self.BAR)
        self.assertEqual(side_icons(reader), (None, None))
        self.assertIsNone(self.big_icon(reader))
        reader.press("confirm", wait=3.5) # its last pose
        self.assertEqual(self.big_icon(reader), "HEART")
        reader.run(6) # what it did about the pat is over
        self.assertEqual(self.plushie(reader), ("hungry", 1, 0)) # it has never eaten
        self.assertEqual(reader.state()["plushie_day"], 1)
        self.assertEqual(self.big_icon(reader), "COOKIE")
        reader.press("bottom_left", wait=1.5)
        self.assertIsNone(self.big_icon(reader)) # eating it, not thinking of it
        reader.run(8)
        self.assertEqual(self.plushie(reader), ("happy", 1, 1))
        self.assertIsNone(self.big_icon(reader))
        self.assert_clean(reader)

    def test_a_pat_is_a_hand_on_its_head_a_hop_and_a_heart(self):
        reader = self.ready()
        self.open(reader)
        standing = reader.frame()
        seen = self.watch(reader, "confirm")
        self.assertEqual(self.poses(seen),
                         [("patted", 0), ("patted", 1), ("patted", 2), ("calm", 0)])
        pressed, hop, heart, calm = (picture[2] for picture in seen)
        # The hand that pats it, fingers down: on its head, then lifted as it hops.
        self.assertEqual(self.icon(pressed, 205, 169, upside_down=True), "HAND")
        self.assertEqual(self.icon(hop, 205, 103, upside_down=True), "HAND")
        self.assertEqual(self.icon(heart, 376, 120), "HEART")
        self.assertIsNone(self.icon(heart, 205, 103))
        # Its feet leave the ground for the hop, and only then.
        ground = lambda frame: self.ink(frame, 180, 458, 12)
        self.assertEqual((ground(hop), ground(heart) > 0), (0, True))
        self.assertEqual(ground(heart), ground(standing))
        self.assertEqual(self.icon(calm, 376, 120), "COOKIE") # and now it is hungry
        self.assert_clean(reader)

    def test_every_pose_reaches_the_screen_on_every_panel(self):
        for panel in PANELS:
            with self.subTest(panel=panel):
                reader = self.ready(panel)
                self.open(reader)
                seen = self.watch(reader, "confirm")
                self.assertEqual(self.poses(seen),
                                 [("patted", 0), ("patted", 1), ("patted", 2), ("calm", 0)])
                seen = self.watch(reader, "bottom_left")
                self.assertEqual(self.poses(seen),
                                 [("ate", 0), ("ate", 1), ("ate", 2), ("calm", 0)])
                self.assert_clean(reader)

    def test_it_eats_its_snack_bite_by_bite(self):
        reader = self.ready()
        self.open(reader)
        reader.press("confirm", wait=8)
        seen = self.watch(reader, "bottom_left")
        self.assertEqual(self.poses(seen), [("ate", 0), ("ate", 1), ("ate", 2), ("calm", 0)])
        bitten, half, crumbs, calm = (picture[2] for picture in seen)
        # What is left of it, in the square at its mouth where the snack is.
        left = [self.ink(frame, 252, 314 + down, 56) for frame, down in ((bitten, 4), (half, 0))]
        self.assertGreater(left[0], left[1] + 200)
        self.assertGreater(left[1], 400)
        self.assertEqual(self.icon(crumbs, 376, 120), "HEART")
        self.assertIsNone(self.icon(calm, 376, 120))
        self.assertEqual(self.plushie(reader), ("happy", 1, 1))
        self.assert_clean(reader)

    def test_it_does_not_eat_when_it_is_not_hungry(self):
        reader = self.cared_for()
        calm = reader.frame()
        before = self.saved(reader)
        seen = self.watch(reader, "bottom_left")
        self.assertEqual(self.poses(seen)[:2], [("full", 0), ("full", 1)]) # it turns away, twice
        self.assertNotEqual(seen[0][2], seen[1][2])
        self.assertEqual(self.plushie(reader), ("happy", 1, 1))
        self.assertEqual((reader.frame(), self.saved(reader)), (calm, before))
        reader.press("bottom_left", wait=1)
        self.assertEqual(reader.state()["toast"], "It is not hungry")
        self.assertIsNone(self.big_icon(reader))
        self.assert_clean(reader)

    def test_a_press_while_it_is_doing_something_starts_over(self):
        reader = self.ready()
        self.open(reader)
        doing = lambda: (reader.state()["reaction"], reader.state()["pose"])
        pat = [("patted", 0), ("patted", 1), ("patted", 2), ("calm", 0)]
        reader.press("confirm", wait=1.5)
        self.assertEqual(doing(), ("patted", 1))
        reader.press("confirm", wait=0.1)
        self.assertEqual(doing(), ("patted", 0))
        # The picture on its way when the button was pressed comes first, then all of them.
        self.assertEqual(self.poses(self.watch(reader))[-4:], pat)
        self.assertEqual(self.plushie(reader), ("hungry", 2, 0))
        reader.press("bottom_left", wait=1.5)
        self.assertEqual(doing(), ("ate", 1))
        reader.press("confirm", wait=0.1) # a pat in the middle of its snack
        self.assertEqual(doing(), ("patted", 0))
        self.assertEqual(self.poses(self.watch(reader))[-4:], pat)
        self.assertEqual(self.plushie(reader), ("happy", 3, 1))
        self.assert_clean(reader)

    def test_the_screen_is_cleaned_only_when_it_has_calmed_down(self):
        reader = self.ready()
        self.open(reader)
        cleaned = reader.state()["full_refreshes"]
        flashes = 0
        for _ in range(6): # some twenty fast refreshes
            for reaction, _, _, full_refreshes in self.watch(reader, "confirm", seconds=10):
                if full_refreshes > cleaned:
                    self.assertEqual(reaction, "calm")
                    flashes += full_refreshes - cleaned
                    cleaned = full_refreshes
        self.assertGreaterEqual(flashes, 2) # still as often as anywhere else
        self.assertEqual(self.plushie(reader), ("hungry", 6, 0))
        self.assert_clean(reader)

    def test_it_is_calm_again_when_the_app_is_opened(self):
        reader = self.cared_for()
        calm = reader.frame()
        reader.press("confirm", wait=1.5)
        self.assertEqual(reader.state()["reaction"], "patted")
        reader.press("back", wait=0.5)
        reader.press("confirm")
        self.assertEqual((reader.state()["screen"], reader.state()["reaction"]),
                         ("plushie", "calm"))
        reader.run(6)
        self.assertEqual(self.plushie(reader), ("happy", 2, 1))
        self.assertEqual(self.big_icon(reader), self.icon(calm, 376, 120))
        self.assert_clean(reader)

    def test_it_is_hungry_again_after_eight_hours(self):
        reader = self.cared_for()
        self.sleep(reader, 7 * self.HOUR)
        self.assertEqual(self.plushie(reader), ("happy", 1, 1))
        self.sleep(reader, self.HOUR) # asleep or awake, it is all time
        self.assertEqual(self.plushie(reader), ("hungry", 1, 1))
        self.open(reader)
        self.assertEqual(self.big_icon(reader), "COOKIE")
        reader.press("bottom_left", wait=8)
        self.assertEqual(self.plushie(reader), ("happy", 1, 2))
        self.assert_clean(reader)

    def test_it_is_lonely_after_two_days_and_a_pat_mends_it(self):
        reader = self.cared_for()
        self.sleep(reader, 47 * self.HOUR)
        self.assertEqual(self.plushie(reader)[0], "hungry") # not two days yet
        self.sleep(reader, 2 * self.DAY + self.HOUR)
        state = reader.state()
        self.assertEqual((state["plushie"], state["days_alone"], state["plushie_day"]),
                         ("lonely", 4, 5))
        reader.press("confirm")
        move_to(reader, APPS.index("Plushie"))
        misses_you = reader.frame() # Apps says so beside its name
        reader.press("confirm")
        self.assertEqual(self.big_icon(reader, over_its_head=True), "RAIN")
        self.assertEqual(button_bar(reader), self.BAR)
        seen = self.watch(reader, "confirm")
        self.assertEqual(self.poses(seen), [("glad", 0), ("glad", 1), ("glad", 2), ("calm", 0)])
        leaving, _, hearts, _ = (picture[2] for picture in seen)
        # Its cloud is smaller and off to the side, then gone; there are hearts on both sides.
        self.assertEqual(self.icon(leaving, 402, 108, scale=3), "RAIN")
        self.assertEqual(self.icon(leaving, 205, 169, upside_down=True), "HAND") # where it was
        self.assertEqual((self.icon(hearts, 376, 120), self.icon(hearts, 40, 134, scale=3)),
                         ("HEART", "HEART"))
        state = reader.state()
        self.assertEqual((state["plushie"], state["days_alone"], state["pats"]), ("hungry", 0, 2))
        reader.press("back")
        self.assertEqual((reader.state()["screen"], reader.state()["row"]),
                         ("apps", APPS.index("Plushie")))
        self.assertNotEqual(reader.frame(), misses_you)
        self.assert_clean(reader)

    def test_it_falls_asleep_a_z_at_a_time(self):
        reader = self.cared_for()
        reader.press("power", wait=8) # a clean screen, so the tenth fast refresh is far off
        cleaned = reader.state()["full_refreshes"]
        seen = self.watch(reader, "bottom_right")
        self.assertEqual(self.poses(seen), [("tucked", 0), ("tucked", 1), ("calm", 0)])
        self.assertEqual(self.plushie(reader), ("napping", 1, 1))
        # One Z more in each, above and to the right of the last.
        zs = [[self.ink(frame, left, top, size) > 0
               for left, top, size in ((350, 224, 24), (376, 184, 40), (412, 130, 56))]
              for _, _, frame, _ in seen]
        self.assertEqual(zs, [[True, False, False], [True, True, False], [True, True, True]])
        # Only the last is drawn clean: it stays up.
        self.assertEqual([full - cleaned for *_, full in seen], [0, 0, 1])
        self.assert_clean(reader)

    def test_a_pat_wakes_it_without_a_flash(self):
        reader = self.cared_for()
        reader.press("bottom_right", wait=8)
        cleaned = reader.state()["full_refreshes"]
        seen = self.watch(reader, "confirm")
        self.assertEqual(self.poses(seen),
                         [("patted", 0), ("patted", 1), ("patted", 2), ("calm", 0)])
        self.assertEqual(seen[2][3], cleaned)
        # The hand is on its head in the first of them, and the Z are gone.
        self.assertEqual(self.icon(seen[0][2], 205, 169, upside_down=True), "HAND")
        zs = [self.ink(seen[0][2], left, top, size)
              for left, top, size in ((350, 224, 24), (376, 184, 40), (412, 130, 56))]
        self.assertEqual(zs, [0, 0, 0])
        self.assertEqual(self.plushie(reader), ("happy", 2, 1))
        self.assert_clean(reader)

    def test_a_nap_lasts_until_a_pat(self):
        reader = self.cared_for()
        awake = reader.frame()
        reader.press("bottom_right", wait=8)
        self.assertEqual(self.plushie(reader), ("napping", 1, 1))
        self.assertEqual(button_bar(reader), ("BACK", "HEART", None, None))
        asleep = reader.frame()
        for button in ("bottom_left", "bottom_right", "side_left", "side_right"):
            reader.press(button, wait=2)
            self.assertEqual((reader.frame(), self.plushie(reader)), (asleep, ("napping", 1, 1)))
        reader.press("back")
        reader.press("confirm") # Apps is on its row still
        self.assertEqual((reader.state()["screen"], reader.frame()), ("plushie", asleep))
        reader.press("confirm", wait=8)
        self.assertEqual(self.plushie(reader), ("happy", 2, 1))
        self.assertEqual(button_bar(reader), self.BAR)
        self.assertNotEqual(reader.frame(), awake) # two pats now
        self.assert_clean(reader)

    def test_it_is_saved_two_seconds_after_the_last_press(self):
        reader = self.ready()
        self.open(reader)
        for _ in range(3):
            reader.press("confirm", wait=1)
        self.assertEqual(self.plushie(reader)[1], 3)
        self.assertNotIn("pl_pats", self.saved(reader)) # three pats are one write
        reader.run(1.5)
        self.assertEqual(self.saved(reader)["pl_pats"], 3)
        # Sleep takes a 3-second hold, so no pat can be lost to it.
        reader.press("confirm", wait=0)
        reader.press("power", seconds=3.5, wait=6)
        self.assertTrue(reader.state()["asleep"])
        self.assertEqual(self.saved(reader)["pl_pats"], 4)
        reader.press("power", wait=20)
        self.assertEqual(self.plushie(reader), ("hungry", 4, 0))
        reader.restart()
        reader.run(20)
        self.assertEqual(self.plushie(reader), ("hungry", 4, 0))
        self.assert_clean(reader)

    def test_one_that_was_never_touched_is_not_saved(self):
        reader = self.ready()
        self.open(reader)
        reader.press("bottom_right") # a nap is not kept
        reader.press("back", wait=8)
        self.assertNotIn("pl_clock", self.saved(reader))
        reader.restart()
        reader.run(20)
        self.assertEqual(self.plushie(reader), ("new", 0, 0))

    def test_a_clock_that_starts_again_adds_no_time(self):
        reader = self.cared_for()
        self.sleep(reader, 3 * self.HOUR)
        self.assertGreater(self.saved(reader)["pl_clock"], 0)
        reader.cut_power() # the battery was empty: nobody knows for how long
        reader.run(20)
        state = reader.state()
        self.assertLess(state["clock"], 60)
        self.assertEqual((state["plushie"], state["plushie_day"]), ("happy", 1))
        self.assertLess(self.saved(reader)["pl_clock"], 60) # the new starting point
        self.sleep(reader, 3 * self.DAY) # and from there it counts again
        state = reader.state()
        self.assertEqual((state["plushie"], state["days_alone"]), ("lonely", 3))
        self.assert_clean(reader)

    def test_a_clock_that_is_set_adds_no_time(self):
        reader = self.cared_for()
        reader.set_clock(57 * 365 * self.DAY) # other firmware set it to the date
        reader.run(8)
        state = reader.state()
        self.assertEqual((state["plushie"], state["plushie_day"]), ("happy", 1))
        reader.restart()
        reader.run(20)
        self.assertEqual(self.plushie(reader), ("happy", 1, 1))
        reader.skip(self.DAY)
        reader.run(1)
        state = reader.state()
        self.assertEqual((state["plushie"], state["plushie_day"], state["days_alone"]),
                         ("hungry", 2, 1))
        self.assert_clean(reader)

    def test_the_mood_changes_while_you_look(self):
        reader = self.cared_for()
        before = reader.frame()
        reader.skip(9 * self.HOUR)
        reader.run(3)
        self.assertEqual(self.plushie(reader)[0], "hungry")
        self.assertEqual(self.big_icon(reader), "COOKIE")
        self.assertNotEqual(reader.frame(), before)


class Wifi(Simulated):
    def open(self, **options):
        reader = self.ready(**options)
        reader.press("back")
        move_to(reader, 2)
        reader.press("confirm")
        self.assertEqual(reader.state()["screen"], "wifi")
        return reader

    def test_joins_another_network(self):
        reader = self.open()
        self.assertEqual(reader.state()["network"], "Home")
        move_to(reader, 1)
        reader.press("confirm", wait=1)
        self.assertEqual(reader.state()["wifi_line"], "Joining Office")
        self.assertEqual(reader.state()["connection"], "Reconnecting")
        self.assertEqual(button_bar(reader), ("BACK", None, None, None))
        reader.run(15)
        state = reader.state()
        self.assertEqual((state["network"], state["row"], state["networks"]), ("Office", 0, 2))
        self.assertEqual(state["connection"], "Connected to Muse")
        self.assert_clean(reader)

    def test_back_stops_a_join_and_then_leaves(self):
        reader = self.open()
        move_to(reader, 1)
        reader.press("confirm", wait=0.5)
        reader.press("back", wait=15)
        self.assertEqual(reader.state()["screen"], "wifi")
        self.assertEqual(reader.state()["network"], "Home")
        reader.press("back")
        self.assertEqual((reader.state()["screen"], reader.state()["row"]), ("settings", 2))

    def test_adds_a_network_from_the_phone(self):
        reader = self.open()
        move_to(reader, 2)
        reader.press("confirm")
        self.assertEqual(reader.state()["screen"], "wifi setup")
        reader.network("Ana\u2019s iPhone")
        reader.run(20)
        state = reader.state()
        self.assertEqual((state["screen"], state["row"], state["networks"], state["network"]),
                         ("wifi", 0, 3, "Ana\u2019s iPhone"))
        self.assert_clean(reader)

    def test_the_setup_wifi_closes_by_itself(self):
        reader = self.open()
        move_to(reader, 2)
        reader.press("confirm")
        reader.run(320)
        self.assertEqual(reader.state()["screen"], "wifi")
        self.assertEqual(reader.state()["network"], "Home")

    def test_forgets_only_after_a_long_hold(self):
        reader = self.open()
        move_to(reader, 1)
        reader.hold("confirm")
        reader.run(2)
        self.assertIn("Keep holding", reader.state()["toast"])
        self.assertEqual(reader.state()["networks"], 2)
        reader.run(1.5)
        reader.release("confirm")
        reader.run(5)
        self.assertEqual((reader.state()["networks"], reader.state()["network"]), (1, "Home"))

    def test_forgetting_the_network_in_use_joins_another(self):
        reader = self.open()
        reader.press("confirm", seconds=3.5, wait=15)
        self.assertEqual((reader.state()["networks"], reader.state()["network"]), (1, "Office"))
        reader.press("confirm", seconds=3.5, wait=15) # and the last one
        state = reader.state()
        self.assertEqual((state["networks"], state["network"], state["row"]), (0, "", 0))
        self.assertEqual(button_bar(reader), ("BACK", "PLUS", None, None))

    def test_a_long_list_fits(self):
        reader = self.open()
        for number in range(8): # the longest names there can be, and one more than is kept
            while reader.state()["row"] != reader.state()["networks"]:
                reader.press("side_left", wait=1)
            reader.press("confirm")
            reader.network(f"{number}" + "W" * 31)
            reader.run(20)
        self.assertEqual(reader.state()["networks"], 8)
        self.assert_clean(reader)

    def test_needs_pairing_first(self):
        reader = self.reader()
        reader.set("link", "unpaired")
        reader.run(10)
        reader.press("back")
        move_to(reader, 2)
        reader.press("confirm", wait=1)
        self.assertEqual(reader.state()["screen"], "settings")
        self.assertIn("Pair", reader.state()["toast"])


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
        reader.press("back")
        self.assertEqual(reader.state()["screen"], "settings")
        before = reader.state()["cadence"]
        reader.press("confirm")
        changed = reader.state()["cadence"]
        self.assertNotEqual(changed, before)
        reader.restart()
        reader.run(20)
        self.assertEqual(reader.state()["cadence"], changed)

    def test_the_hand_is_kept_and_does_not_move_the_picture(self):
        reader = self.ready()
        right_handed = reader.frame()
        reader.press("back")
        reader.press("side_right")
        reader.press("confirm")
        self.assertTrue(reader.state()["left_handed"])
        self.assertEqual(side_icons(reader), ("DOWN", "UP"))
        reader.press("back", wait=6)
        self.assertEqual(reader.frame(), right_handed)
        reader.restart()
        reader.run(20)
        self.assertTrue(reader.state()["left_handed"])
        self.assertEqual(reader.frame(), right_handed)

    def test_pairing_is_asked_for_on_every_screen(self):
        for steps in ((), ("confirm",), ("back",), ("bottom_right",),
                      ("back", "side_right", "confirm")):
            with self.subTest(steps=steps):
                reader = self.ready()
                for button in steps:
                    reader.press(button)
                reader.set("link", "unpaired")
                reader.run(20)
                before, row = reader.frame(), reader.state()["row"]
                reader.phone()
                reader.run(12)
                self.assertEqual(reader.state()["connection"], "Press left side button")
                self.assertNotEqual(reader.frame(), before)
                reader.press("side_left", wait=20)
                self.assertEqual(reader.state()["link"], "online")
                self.assertEqual(reader.state()["row"], row)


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
        self.press(live, "back")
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
