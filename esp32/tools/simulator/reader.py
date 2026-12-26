"""Builds the simulator and runs a simulated reader. run.py and the tests use this.

    with Reader() as reader:
        reader.run(5)                       # five simulated seconds
        reader.press("confirm")
        reader.screenshot("apps.png")
"""
import json
import os
from concurrent.futures import ThreadPoolExecutor
import fcntl
from pathlib import Path
import queue
import re
import struct
import subprocess
import tempfile
import threading
import time
import zlib

HERE = Path(__file__).resolve().parent
ESP32 = HERE.parents[1]
MAIN = ESP32 / "main"
EPD = ESP32 / "components" / "xteink_epd"

PANELS = ("ssd1677", "uc8179", "uc8279")
BUTTONS = {"side_left": 0, "side_right": 7, "power": 3, "bottom_left": 5, "bottom_right": 2,
           "confirm": 8, "back": 9}
WIDTH, HEIGHT = 480, 800

# The firmware's own files, compiled as they are.
FIRMWARE = [
    *(MAIN / "pocket" / name for name in (
        "pocket_status.cpp", "pocket_buttons.cpp", "pocket_actions.cpp", "pocket_screens.cpp",
        "pocket_draw.cpp", "pocket_render.cpp")),
    MAIN / "pixel_font.c",
    MAIN / "button.c",
    ESP32 / "avatar" / "happy_anim.c",
    EPD / "src" / "bus" / "EpdBus.cpp",
    EPD / "src" / "probe.cpp",
    *(EPD / "src" / "driver" / name for name in (
        "Ssd1677Driver.cpp", "Uc8179Driver.cpp", "Uc8279X4Driver.cpp")),
]
SIMULATOR = [HERE / name for name in (
    "main.cpp", "kernel.cpp", "devices.cpp", "panel.cpp", "recovery.c")]
IDF_HEADERS = """
    sdkconfig.h esp_err.h esp_log.h esp_timer.h esp_rom_sys.h esp_heap_caps.h esp_random.h
    esp_sleep.h esp_system.h esp_ota_ops.h esp_partition.h nvs.h psa/crypto.h driver/gpio.h
    driver/i2c_master.h driver/spi_master.h freertos/FreeRTOS.h freertos/task.h
    freertos/semphr.h""".split()


class BuildError(Exception):
    pass


def write_if_changed(path, text):
    if not path.exists() or path.read_text() != text:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)


def ask_gap():
    """The shortest time between two requests to Muse, which only noise_control.cpp knows."""
    source = (MAIN / "noise_control.cpp").read_text()
    found = re.search(r"POCKET_ASK_MIN_GAP_US = (\d+);", source)
    if not found:
        raise BuildError("POCKET_ASK_MIN_GAP_US is no longer in noise_control.cpp")
    return found[1]


def newest_input(depfile):
    names = depfile.read_text().split(":", 1)[1].replace("\\\n", " ").split()
    return max(os.stat(name).st_mtime_ns for name in names)


def build(sanitize=False):
    """Compile what changed and return the program's path."""
    out = HERE / "build" / ("sanitize" if sanitize else "normal")
    out.mkdir(parents=True, exist_ok=True)
    with open(out / "lock", "w") as lock: # the live page and the tests may build at once
        fcntl.flock(lock, fcntl.LOCK_EX)
        return build_in(out, sanitize)


def build_in(out, sanitize):
    headers = out / "idf"
    for name in IDF_HEADERS:
        write_if_changed(headers / name, '#include "fake_idf.h"\n')
    flags = ["-O1", "-g", "-pthread", "-Wall", "-Wextra", "-Wno-unused-parameter",
             "-Wno-missing-field-initializers",
             "-DFREEINK_DEVICE_X4CLASSIC=1", "-DBOARD_HAS_PSRAM=1",
             f"-DPOCKET_ASK_MIN_GAP_US={ask_gap()}",
             *(f"-I{path}" for path in (
                 HERE, headers, MAIN, MAIN / "pocket", ESP32 / "avatar", EPD / "include",
                 EPD / "compat", EPD / "src"))]
    if sanitize:
        flags += ["-fsanitize=address,undefined", "-fno-sanitize-recover=undefined"]
    write_if_changed(out / "flags.txt", "\n".join(flags))
    flags_changed = (out / "flags.txt").stat().st_mtime_ns

    def compile_one(source):
        target = out / (source.stem + ".o")
        depfile = target.with_suffix(".d")
        try:
            built = target.stat().st_mtime_ns
            if built > max(newest_input(depfile), flags_changed):
                return target, ""
        except (OSError, ValueError, IndexError):
            pass
        compiler = ["cc", "-std=gnu17"] if source.suffix == ".c" else ["c++", "-std=gnu++20"]
        started = time.time_ns()
        result = subprocess.run([*compiler, *flags, "-MMD", "-c", str(source), "-o", str(target)],
                                capture_output=True, text=True)
        if result.returncode:
            target.unlink(missing_ok=True)
            return target, result.stderr
        # As old as what it was made from: a file saved meanwhile must count as newer.
        os.utime(target, ns=(started, started))
        return target, ""

    with ThreadPoolExecutor(os.cpu_count()) as pool:
        results = list(pool.map(compile_one, FIRMWARE + SIMULATOR))
    errors = "\n".join(error for _, error in results if error)
    if errors:
        raise BuildError(errors)
    program = out / "reader"
    objects = [target for target, _ in results]
    if not program.exists() or program.stat().st_mtime_ns < max(
            target.stat().st_mtime_ns for target in objects):
        # Link beside it and rename, so a running simulator keeps its own copy.
        fresh = out / "reader.new"
        linker = ["c++", "-pthread"] + (["-fsanitize=address,undefined"] if sanitize else [])
        result = subprocess.run([*linker, *map(str, objects), "-o", str(fresh)],
                                capture_output=True, text=True)
        if result.returncode:
            raise BuildError(result.stderr)
        fresh.replace(program)
    return program


def watched_files():
    """Every file whose change means the simulator should be rebuilt."""
    return [path for folder in (MAIN, HERE, ESP32 / "avatar", EPD) for path in folder.rglob("*")
            if path.suffix in (".c", ".cpp", ".h") and "build" not in path.parts]


def png(width, height, gray):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(
            ">I", zlib.crc32(kind + data))
    rows = b"".join(b"\0" + gray[y * width:(y + 1) * width] for y in range(height))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0,
                                                              0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


class Crash(Exception):
    pass


class Reader:
    """A reader you can press. Time stands still between calls unless `live` is set.

    Every boot of the firmware is a new process. This class carries what outlives a
    boot: the saved settings, the ink, latched pins and the outside world.
    """

    def __init__(self, panel="ssd1677", program=None, state_dir=None, live=None, on_log=None,
                 seed=1):
        self.panel, self.program, self.live = panel, program or build(), live
        self.log, self.on_log = [], on_log
        self.boots, self.warnings, self.in_crosspoint = 0, 0, False
        self.last_reset = None
        self.held = set()
        self.world = {"battery": "80", "gauge": "running", "charging": "0", "verified": "1",
                      "autoreply": "0", "link": "online"}
        self.name = "Muse"
        self._seed = seed
        self._clock = 0 # the reader's own clock when this boot began, in microseconds
        self._boot_warnings = 0
        self._own_dir = None
        if state_dir is None:
            self._own_dir = tempfile.TemporaryDirectory(prefix="muse-simulator-")
            state_dir = self._own_dir.name
        self.state_dir = str(state_dir)
        self._lock = threading.RLock()
        self._process = None
        self._remember_start()
        self._start(0)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def close(self):
        with self._lock:
            self._stop()
            if self._own_dir:
                self._own_dir.cleanup()

    # --- one process per boot ---

    def _remember_start(self):
        """Keep what rewind() needs."""
        self._ended = 0 # microseconds spent in earlier boots since this start
        self._first = {"boots": self.boots, "warnings": self.warnings, "held": set(self.held),
                       "world": dict(self.world), "name": self.name, "clock": self._clock}
        self._first_files = {path.name: path.read_bytes()
                             for path in Path(self.state_dir).iterdir()}

    def _start(self, held_pins):
        self.in_crosspoint = False
        self.boots += 1
        self._messages = queue.Queue()
        self._process = subprocess.Popen(
            [str(self.program), self.panel, self.state_dir, str(self._seed + self.boots)],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        for work in (self._read_messages, self._read_errors):
            threading.Thread(target=work, args=(self._process, self._messages),
                             daemon=True).start()
        for name, value in self.world.items():
            self._ask(f"{name} {value}")
        self._ask("name", self.name.encode())
        self._ask(f"clock {self._clock}")
        for button in self.held:
            self._ask(f"pin {BUTTONS[button]} 1")
        self._ask(f"boot {held_pins}")
        if self.live:
            self._ask(f"live {self.live}")

    def _stop(self):
        process, self._process = self._process, None
        if process:
            try:
                process.stdin.close() # it saves the ink and leaves
                process.wait(10)
            except BrokenPipeError:
                process.wait()
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()

    def _read_messages(self, process, messages):
        while len(head := process.stdout.read(5)) == 5:
            kind, size = head[:1].decode(), struct.unpack("<I", head[1:])[0]
            data = process.stdout.read(size)
            if kind == "L":
                self._add_log(data.decode(errors="replace"))
            else:
                messages.put((kind, data))
        process.stdout.close()
        messages.put(("end", b""))

    def _read_errors(self, process, _):
        for line in process.stderr:
            self._add_log(line.decode(errors="replace").rstrip())
        process.stderr.close()

    def _add_log(self, line):
        self.log.append(line)
        del self.log[:-2000]
        if self.on_log:
            self.on_log(line)

    def _ask(self, line, data=b""):
        """Send one command. Returns its answer, or None if the reader restarted instead."""
        message = line.encode() + b"\n" + data
        try:
            self._process.stdin.write(struct.pack("<I", len(message)) + message)
            self._process.stdin.flush()
        except (BrokenPipeError, ValueError):
            pass # it is gone; the messages it left say why
        try:
            kind, answer = self._messages.get(timeout=60)
        except queue.Empty:
            self._process.kill()
            raise Crash("the simulated firmware stopped answering:\n"
                        + "\n".join(self.log[-40:])) from None
        if kind == "R":
            state = json.loads(answer.decode(errors="replace"))
            self.world["link"] = state["link"]
            self._boot_warnings = state["warnings"]
            return state
        if kind == "G":
            return answer
        if kind == "X":
            self._restarted(json.loads(answer))
            return None
        self._messages.put((kind, answer)) # and the same for the next question
        self._process.wait()
        raise Crash("the simulated firmware crashed:\n" + "\n".join(self.log[-40:]))

    def _restarted(self, reset):
        self._process.wait()
        try:
            self._process.stdin.close()
        except BrokenPipeError:
            pass # a command it did not get to read
        self._process = None
        self.last_reset = reset
        self._ended += reset["time"]
        self._clock += reset["time"] # it runs on through sleep and restarts
        self.warnings += reset["warnings"]
        self._boot_warnings = 0
        self.world["link"] = reset["link"]
        self._add_log(f"--- {reset['reason']} ---")
        if reset["reason"] == "crosspoint":
            self.in_crosspoint = True # not simulated; restart() comes back
        else:
            self._start(reset["held"])

    def _command(self, line, data=b""):
        with self._lock:
            if self.in_crosspoint:
                return None
            return self._ask(line, data)

    # --- what you can do with it ---

    def run(self, seconds):
        """Let simulated time pass, through restarts if there are any."""
        with self._lock:
            left = round(seconds * 1_000_000)
            while not self.in_crosspoint and self._ask(f"run {left}") is None:
                left = self.last_reset["left"]

    def hold(self, button):
        self.held.add(button)
        self._command(f"pin {BUTTONS[button]} 1")

    def release(self, button):
        self.held.discard(button)
        self._command(f"pin {BUTTONS[button]} 0")

    def press(self, button, seconds=0.15, wait=5): # longer than any refresh
        self.hold(button)
        self.run(seconds)
        self.release(button)
        self.run(wait)

    def set(self, name, value):
        """name: battery (-1 for no gauge), charging, verified, autoreply, link, or gauge:
        running, asleep, stuck (starting for ever) or silent."""
        self.world[name] = str(value)
        self._command(f"{name} {value}")

    def set_name(self, name):
        self.name = name
        self._command("name", name.encode())

    def caption(self, text):
        self._command("caption", text.encode())

    def ask(self, text):
        """Muse asks a yes or no question. Empty takes it back."""
        self._command("ask", text.encode())

    def picture(self, rgb565):
        """480 x 480 RGB565, high byte first. Empty brings the usual character back."""
        self._command("picture", rgb565)

    def phone(self):
        """A phone finds the unpaired reader and asks to pair."""
        self._command("phone")

    def network(self, name):
        """The phone, on the reader's own Wi-Fi, sends the name of a network to add."""
        return self._command("network", name.encode())

    def set_live(self, speed, skip_refreshes=False):
        self.live = f"{speed} {int(skip_refreshes)}"
        self._command(f"live {self.live}")

    def _clock_now(self):
        """The reader's own clock, in microseconds. It stands still while CrossPoint runs."""
        try:
            state = self.state()
        except Crash:
            state = None
        return self._clock + (state["time"] if state else 0)

    def set_clock(self, seconds):
        """Set the reader's own clock, as other firmware can. Nothing else sees time pass."""
        with self._lock:
            now = round(seconds * 1_000_000)
            self._clock += now - self._clock_now()
            self._command(f"clock {now}")

    def skip(self, seconds):
        """The reader's own clock moves on by that much at once, as in a long sleep."""
        with self._lock:
            self.set_clock(self._clock_now() / 1_000_000 + seconds)

    def cut_power(self):
        """The battery was empty for a moment: a cold start, and the clock is at zero again."""
        with self._lock:
            state = self.state()
            self._ended += state["time"] if state else 0
            self._stop()
            self.warnings, self._boot_warnings = self.all_warnings(), 0
            self._clock = 0
            self._start(0)

    def restart(self, program=None):
        with self._lock:
            self._clock = self._clock_now()
            self._stop()
            self.warnings, self._boot_warnings = self.all_warnings(), 0
            self.program = program or self.program
            self._remember_start()
            self._start(0)

    def rewind(self, program):
        """Back to how things were at the last restart(), but with this program and not live."""
        with self._lock:
            self._stop()
            for path in Path(self.state_dir).iterdir():
                path.unlink()
            for name, data in self._first_files.items():
                Path(self.state_dir, name).write_bytes(data)
            self.boots, self.warnings = self._first["boots"], self._first["warnings"]
            self.held, self.world = set(self._first["held"]), dict(self._first["world"])
            self.name, self._clock = self._first["name"], self._first["clock"]
            self.program, self.live, self._ended, self._boot_warnings = program, None, 0, 0
            self._start(0)

    def clock(self):
        """Simulated seconds since the last restart(), through any reboots."""
        with self._lock:
            state = self.state()
            return (self._ended + (state["time"] if state else 0)) / 1e6

    def state(self):
        """None while CrossPoint runs."""
        with self._lock:
            state = None
            while not self.in_crosspoint and state is None:
                state = self._ask("state")
            return state

    def all_warnings(self):
        return self.warnings + self._boot_warnings

    def glass(self):
        """The ink as it looks now: 480 x 800 bytes, 0 black to 255 white."""
        with self._lock:
            picture = None
            while not self.in_crosspoint and picture is None:
                picture = self._ask("glass")
            return picture

    def frame(self):
        """The last picture the firmware sent, as glass() would show it without any ghosting."""
        sent = self._command("frame")
        return sent and bytes(
            255 if sent[(WIDTH - 1 - x) * 100 + y // 8] & (0x80 >> y % 8) else 0
            for y in range(HEIGHT) for x in range(WIDTH))

    def screenshot(self, path, ghosting=True):
        Path(path).write_bytes(png(WIDTH, HEIGHT, self.glass() if ghosting else self.frame()))
