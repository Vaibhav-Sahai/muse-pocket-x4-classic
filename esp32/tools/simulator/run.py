#!/usr/bin/env python3
"""Run Muse Pocket on this computer, on a simulated X4 Classic. See docs/simulator.md.

    run.py                    open a live reader in the browser
    run.py screens FOLDER     save a picture of every screen
    run.py compare BEFORE AFTER PAGE
                              put two such folders side by side in a web page
"""
import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import sys
import threading
import time
import webbrowser

from compare import compare
from reader import BUTTONS, HERE, PANELS, BuildError, Crash, Reader, build, watched_files


def save_screens(panel, folder, ghosting):
    folder.mkdir(parents=True, exist_ok=True)
    count = 0
    with Reader(panel) as reader:
        def save(name):
            nonlocal count
            count += 1
            reader.screenshot(folder / f"{count:02}-{name}.png", ghosting)

        def until_redrawn(action, *values):
            # Some pictures are only up for a moment, and how soon depends on the panel.
            before = reader.frame()
            action(*values)
            for _ in range(200):
                if reader.frame() != before:
                    return
                reader.run(0.05)
            raise RuntimeError("the screen did not change")

        def poses(button, name):
            """A picture of each pose the plushie strikes about a press, until it is calm."""
            until_redrawn(reader.press, button, 0.15, 0)
            pose = 1
            while reader.state()["reaction"] != "calm":
                save(f"{name}-{pose}")
                until_redrawn(reader.run, 0.05)
                pose += 1
            reader.run(8)

        def open_app(row):
            reader.press("confirm")
            while reader.state()["row"] != row: # Apps opens on the row it was left on
                reader.press("side_right", wait=1)
            until_redrawn(reader.press, "confirm", 0.15, 0)

        reader.run(6)
        save("connecting")
        reader.run(16)
        save("ready")
        reader.set("autoreply", 1)
        until_redrawn(reader.caption,
                      "Reading through your notes and picking out what matters for today.")
        save("wave")
        reader.run(8)
        save("caption")
        reader.ask("Send the draft to Ana?")
        reader.run(5)
        save("question")
        reader.press("back")
        reader.run(5)
        until_redrawn(reader.press, "power", 0.15, 0)
        save("info-toast")
        reader.run(5)
        reader.set("charging", 1)
        reader.run(5)
        save("charging")
        reader.set("charging", 0)
        reader.run(5)
        reader.press("bottom_right")
        save("quote")
        reader.press("back")
        reader.press("confirm")
        save("apps")
        reader.press("back")
        for row, name in enumerate(("status", "quotes", "weather", "brief", "history",
                                    "pomodoro", "plushie", "info", "settings")):
            open_app(row)
            save(f"app-{name}")
            if name == "weather":
                reader.run(10)
                save("app-weather-answered")
            if name == "pomodoro":
                reader.press("confirm")
                save("pomodoro-running")
                reader.press("confirm")
                save("pomodoro-paused")
            if name == "plushie":
                poses("confirm", "plushie-pat")
                save("plushie-hungry")
                poses("bottom_left", "plushie-snack")
                save("plushie-happy")
                poses("bottom_left", "plushie-not-hungry")
                until_redrawn(reader.skip, 3 * 86400)
                reader.run(2)
                save("plushie-lonely")
                poses("confirm", "plushie-glad")
                poses("bottom_right", "plushie-nap")
                save("plushie-napping")
            for _ in range(3): # back to the main screen, from wherever this app left us
                if reader.state()["screen"] == "main":
                    break
                reader.press("back")
            reader.run(20)
        reader.press("back")
        while reader.state()["row"] != 5:
            reader.press("side_right", wait=1)
        save("settings-crosspoint")
        while reader.state()["row"] != 2:
            reader.press("side_left", wait=1)
        reader.press("confirm")
        save("wifi")
        reader.press("side_right")
        reader.press("confirm", wait=1)
        save("wifi-joining")
        reader.run(20)
        reader.press("side_left")
        reader.press("confirm")
        save("wifi-add")
        reader.network("Ana's iPhone")
        reader.run(20)
        save("wifi-added")
        reader.press("back")
        reader.press("back")
        reader.press("bottom_left")
        save("older-caption")
        for button in ("back", "back", "side_right", "confirm"): # which hand
            reader.press(button)
        save("left-handed")
        reader.press("confirm")
        reader.press("back")
        reader.set("link", "offline")
        reader.run(8)
        save("offline")
        reader.set("link", "unpaired")
        reader.run(8)
        save("unpaired")
        reader.phone()
        reader.run(8)
        save("confirm-pairing")
        reader.press("power", seconds=3.5, wait=6)
        save("sleeping")
        warnings = reader.all_warnings()
        problems = [line for line in reader.log if line.startswith(("W", "E"))]
    print(f"{count} pictures in {folder}")
    if warnings:
        print("\n".join(problems))
        return 1
    return 0


SPEEDS = {"0.25": (0.25, False), "1": (1, False), "skip": (1, True), "4": (4, False),
          "20": (20, False)}


class Live:
    """The reader behind the web page.

    When a source file changes it rebuilds, then does everything you did since the last
    restart again, at once, so the new code is on the screen you were looking at.
    """

    def __init__(self, panel, program=None):
        self.log, self.log_start = [], 0
        self.problem = ""
        self.lock = threading.Lock()
        self.speed = "1"
        self.turn = threading.RLock() # nobody presses or looks during a replay
        self.history = [] # (when, action, value, body) since the last restart
        self.seen = 0 # the reader's clock when it last answered
        self.replays = 0
        self.reader = Reader(panel, program, on_log=self.add_log)

    def add_log(self, line):
        with self.lock:
            self.log.append(line)
            if len(self.log) > 1000:
                self.log_start += 500
                del self.log[:500]

    def watch(self):
        def newest():
            stamps = []
            for path in watched_files():
                try:
                    stamps.append(path.stat().st_mtime_ns)
                except FileNotFoundError: # an editor swapping the file
                    pass
            return len(stamps), max(stamps)

        seen = newest()
        while True:
            time.sleep(0.2)
            if (now := newest()) == seen:
                continue
            seen = now
            self.add_log("--- a source file changed, rebuilding ---")
            try:
                program = build()
                self.problem = ""
                self.replay(program)
            except (BuildError, Crash) as error:
                self.problem = str(error)

    def clock(self):
        try:
            self.seen = self.reader.clock()
        except Crash:
            pass
        return self.seen

    def replay(self, program):
        with self.turn:
            history, end, last = self.history, self.clock(), 0
            self.history = []
            self.replays += 1
            try:
                self.reader.rewind(program)
                for when, *action in history:
                    self.reader.run(min(when - last, 3600)) # an hour takes a quarter second
                    last = when
                    self.do(*action)
                # After a crash the end is unknown: allow the last press a second to work.
                self.reader.run(min(max(end - last, 1), 3600))
            except Crash: # the next change replays all of it again
                self.history, self.seen = history, end
                raise
            finally:
                self.reader.set_live(*SPEEDS[self.speed])

    def glass(self):
        with self.turn:
            return self.reader.glass()

    def update(self, since):
        with self.turn:
            try:
                self.clock()
                state = self.reader.state()
            except Crash as error:
                state, self.problem = None, str(error)
        with self.lock:
            lines = self.log[max(0, since - self.log_start):]
            end = self.log_start + len(self.log)
        return {"state": state, "problem": self.problem, "panel": self.reader.panel,
                "crosspoint": self.reader.in_crosspoint, "boots": self.reader.boots,
                "replays": self.replays, "warnings": self.reader.all_warnings(),
                "world": {**self.reader.world, "speed": self.speed},
                "log": lines, "log_end": end}

    def do(self, action, value="", body=b""):
        with self.turn:
            if action == "restart":
                self.problem, self.history = "", []
                self.reader.restart()
                return True
            if action == "speed" and value in SPEEDS:
                self.speed = value
                self.reader.set_live(*SPEEDS[value])
                return True
            # Before doing it, so that a press which crashes the firmware is tried again too.
            self.seen = self.reader.clock()
            self.history.append((self.seen, action, value, body))
            if not self.perform(action, value, body):
                self.history.pop()
                return False
            return True

    def perform(self, action, value, body):
        reader = self.reader
        if action in ("hold", "release") and value in BUTTONS:
            getattr(reader, action)(value)
        elif action in ("battery", "charging", "verified", "autoreply", "link"):
            allowed = ("online", "offline", "unpaired") if action == "link" else map(
                str, range(-1, 101))
            if value not in allowed:
                return False
            reader.set(action, value)
        elif action == "caption":
            reader.caption(body.decode(errors="replace"))
        elif action == "ask":
            reader.ask(body.decode(errors="replace"))
        elif action == "name":
            reader.set_name(body.decode(errors="replace"))
        elif action == "picture" and len(body) in (0, 480 * 480 * 2):
            reader.picture(body)
        elif action == "phone":
            reader.phone()
        elif action == "days" and value in ("1", "3"):
            reader.skip(int(value) * 86400)
        elif action == "network" and 0 < len(body) <= 32:
            reader.network(body.decode(errors="replace"))
        else:
            return False
        return True


def serve(panel, port, open_browser):
    live = Live(panel)
    live.reader.set_live(*SPEEDS[live.speed])
    threading.Thread(target=live.watch, daemon=True).start()

    class Handler(BaseHTTPRequestHandler):
        def allowed(self):
            # Only this computer's own page: no other site's scripts, no rebound host names.
            if self.headers.get("Host") in (f"127.0.0.1:{port}", f"localhost:{port}"):
                return True
            self.send_error(403)
            return False

        def answer(self, kind, data):
            self.send_response(200)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(data)

        def do_GET(self):
            if not self.allowed():
                return
            path, _, query = self.path.partition("?")
            if path == "/":
                self.answer("text/html; charset=utf-8", (HERE / "page.html").read_bytes())
            elif path == "/update":
                since = int(query) if query.isdigit() else 0
                self.answer("application/json", json.dumps(live.update(since)).encode())
            elif path == "/glass":
                try:
                    self.answer("application/octet-stream", live.glass() or b"")
                except Crash:
                    self.send_error(503)
            else:
                self.send_error(404)

        def do_POST(self):
            if not self.allowed():
                return
            size = int(self.headers.get("Content-Length") or 0)
            if self.headers.get("X-Simulator") != "1" or not 0 <= size <= 1 << 20:
                self.send_error(403)
                return
            body = self.rfile.read(size)
            action, _, value = self.path.lstrip("/").partition("/")
            try:
                done = live.do(action, value, body)
            except Crash:
                done = True # the next update shows it
            if done:
                self.answer("text/plain", b"ok")
            else:
                self.send_error(400)

        def log_message(self, *_):
            pass

    server = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    server.daemon_threads = True
    url = f"http://127.0.0.1:{port}/"
    print(f"Muse Pocket on a simulated {panel} panel: {url}\nCtrl-C stops it.", flush=True)
    if open_browser:
        webbrowser.open(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        live.reader.close()
    return 0


def main():
    parser = argparse.ArgumentParser(description="Muse Pocket on a simulated X4 Classic")
    parser.add_argument("--panel", choices=PANELS, default="ssd1677")
    parser.add_argument("--port", type=int, default=8480)
    parser.add_argument("--no-browser", action="store_true", help="only print the address")
    commands = parser.add_subparsers(dest="command")
    screens = commands.add_parser("screens", help="save a picture of every screen")
    screens.add_argument("folder", type=Path)
    screens.add_argument("--ghosting", action="store_true",
                         help="as the glass looks, not as the firmware drew it")
    comparing = commands.add_parser("compare", help="show which screens differ")
    for name in ("before", "after", "page"):
        comparing.add_argument(name, type=Path)
    args = parser.parse_args()
    try:
        if args.command == "compare":
            print(compare(args.before, args.after, args.page))
            return 0
        if args.command == "screens":
            return save_screens(args.panel, args.folder, args.ghosting)
        return serve(args.panel, args.port, not args.no_browser)
    except (BuildError, Crash, ValueError) as error:
        print(error, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
