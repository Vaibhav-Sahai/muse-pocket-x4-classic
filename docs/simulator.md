# Simulator

Runs Muse Pocket on your computer, on a pretend X4 Classic. Use it to try a screen
or button change in seconds. It needs Python 3.9 and a C++ compiler (on a Mac,
`xcode-select --install`). It does not need ESP-IDF, a reader or a token.

```sh
esp32/tools/simulator/run.py
```

This opens a page with the reader on it. Press its buttons with the mouse or keyboard,
send captions, a question and a character, change the battery, start charging, or drop the
connection.
**Save a source file and the page shows the new code within about a second, on the screen
you were on.** It rebuilds, then repeats everything you did since the last restart. If your
change makes those presses lead somewhere else, press **Restart** to start afresh. Compiler
errors show in the page.

Refreshes take as long as on the reader. To stop waiting for them, set **Speed** to
"Real time, no waiting for refreshes".

The plushie in Apps lives by the reader's own clock, which runs on while the reader
sleeps. **A day passes** and **3 days pass**, under World, move that clock on at once, so
you can see it hungry or lonely without waiting.

To save a picture of every screen, for example before and after a redesign:

```sh
esp32/tools/simulator/run.py screens esp32/tools/simulator/build/before
```

Add `--ghosting` at the end to keep the leftover ink in the pictures.

To see which screens differ between two such folders:

```sh
cd esp32/tools/simulator
./run.py compare build/before build/after build/changes.html
```

CI does this for every pull request. Open the `screen-changes` check, then **Summary**:
it names the screens that changed and links to the pictures. You need to be signed in
to GitHub to open them.

Readers come with one of three panels, and the simulator uses `ssd1677` unless told
otherwise. Yours is named in the reader's boot log, after `controller`. To use another,
put `--panel uc8179` or `--panel uc8279` straight after `run.py`.

## What is real and what is not

| Part | In the simulator |
| --- | --- |
| Everything in `esp32/main/pocket` except the token slot, the font, the Side Left button, the default character | The real code, unchanged |
| Panel drivers | The real code, unchanged. The simulated panel receives their commands |
| Panel | Keeps ink between refreshes, ghosts, flashes, and keeps its picture without power |
| Buttons, battery gauge, charger, saved settings, sleep, wake, restart | Simulated at the pin or ESP-IDF call |
| The reader's own clock, which runs on through sleep and restarts | A stand-in for `app.c: pocket_clock_seconds`, which asks ESP-IDF. Not compared with the chip |
| CrossPoint | Only whether it is there. Returning to it stops the simulator |
| Wi-Fi, its phone page, Bluetooth, pairing, Muse | Stand-ins. They set the states the screen code sees, with guessed delays |
| Rest of `esp32/main` | Not run |

It also warns, in the log, about a panel command it does not know, sleep without the pins
latched, and a button without its pull-up.

**These are estimates, not measurements:**

- How strong ghosting is, how grey it looks and how a refresh flashes.
- How long starting, Wi-Fi and Muse take.

**Refresh times are other people's measurements.** They come from X4 and X4 Pro readers with
the same controllers and drivers, at room temperature. Nobody has published any for an
X4 Classic, and a cold panel is slower.

| Panel | Full | Fast | Power on, off | Measured by |
|---|---|---|---|---|
| SSD1677 | 3800 ms | 500 ms | 84, 139 ms | [eenk](https://github.com/t0mg/eenk/pull/7) (full, one reading; the [datasheet](https://www.laskakit.cz/user/related_files/gdeq0426t82.pdf) says 4 s), [explorink](https://explorink.com/hardware/xteink-x4/) (fast), [GxEPD2](https://github.com/ZinggJM/GxEPD2/blob/master/src/gdeq/GxEPD2_426_GDEQ0426T82.h) (power, same panel in another device) |
| UC8179 | 1500 ms | 560 ms | 127, 82 ms | [berean-os](https://github.com/victorstein/berean-os/blob/cafe00fd2c99902a102baecb8c18d748ee07724e/docs/superpowers/notes/responsiveness-baseline.md), [CrossInk](https://github.com/uxjulia/CrossInk/issues/651) (refreshes), [x4prosim](https://github.com/prokrypt/x4prosim/pull/23) (power) |
| UC8279 | 1327 ms | 483 ms | 40, 77 ms | [x4pro-emu](https://github.com/kycube/x4pro-emu/blob/7df1a46360e16ab9b1165f883572020dbf84b7c9/docs/log.md), [eink-qemu](https://github.com/serialx/eink-qemu/blob/841a6622e5ce070e90ac19a948fce59999be62d4/eink-qemu/x4pro-calibration-design.md) (refreshes, power on), [agentlink](https://github.com/mrg327/agentlink/issues/30) (power off) |

**These are not simulated:** processor speed, two cores running at once, memory and
stack limits, power use. Code can work here and still be too slow or too big for the reader.

The side buttons and Power are at the heights measured for the firmware, to about 5 pixels.
The rest of the reader's outline is a sketch. Nothing here has been compared with a
physical reader yet, so check a change on one before relying on it.

## Tests

```sh
python3 -m unittest discover -s esp32/tools/simulator -p 'test_*.py'
```

Put `SANITIZE=1` in front to also look for memory errors. CI runs the tests both ways for
every pull request; the `simulator` check is the one with `SANITIZE=1`. To script the reader yourself:

```python
from reader import Reader # from esp32/tools/simulator

with Reader() as reader:
    reader.run(20)            # simulated seconds; takes a moment
    reader.press("confirm")
    print(reader.state()["screen"])
    reader.screenshot("apps.png")
```

`reader.skip(seconds)` moves the reader's own clock on without running anything,
`reader.set_clock(seconds)` sets it, and `reader.cut_power()` is a cold start with the
clock at zero.

## Files

| File | Job |
| --- | --- |
| `run.py`, `page.html` | The live page and `screens` |
| `compare.py` | The page made by `compare` |
| `reader.py` | Builds the program, and is the reader you press from Python |
| `panel.cpp`, `.h` | The three panel controllers and the ink. **Timing and ghosting numbers are here** |
| `devices.cpp` | Pins, buttons, battery gauge, charger, saved settings, sleep, restart |
| `kernel.cpp` | FreeRTOS tasks and simulated time |
| `recovery.c` | Runs the real recovery check against a pretend CrossPoint |
| `main.cpp` | Stands in for the SDK, and takes commands from `reader.py` |
| `fake_idf.h`, `simulator.h` | The ESP-IDF names the firmware uses, and what the files above share |

A change that calls something new from ESP-IDF will not compile here until that call is
added to `fake_idf.h`. A new source file goes in the `FIRMWARE` list in `reader.py`.
