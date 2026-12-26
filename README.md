# Muse Pocket

**Your Muse, on a pocket e-paper screen.** Muse Pocket turns an Xteink X4 Classic e-reader
into a small companion that shows your Muse's character and what it is doing right now.

<p align="center">
  <img src="docs/images/x4-classic-apps.jpg" width="49%" alt="Muse Pocket on an X4 Classic held in a hand, showing the list of mini-apps">
  <img src="docs/images/x4-classic-sleeping.jpg" width="49%" alt="Muse Pocket asleep on an X4 Classic, showing a dozing character and Press power to wake">
</p>

## TL;DR

- **See what your Muse is up to** without picking up your phone. It draws itself and writes its own status.
- **Ask it from the reader** for a status, the weather or a brief of your day.
- **Let it ask you.** Your Muse puts a yes or no question on the reader and you answer with one press.
- **Take it out with you.** Save your home Wi-Fi and your phone's hotspot, and it switches when one drops.
- **Use it offline too:** reading quotes, a Pomodoro timer and a plushie to look after.
- **Keep your reader.** CrossPoint stays installed; hold Back for 3 seconds to return to it.
- **Hack on it without a reader.** The simulator runs the real screen code in your browser.

```sh
git clone https://github.com/Vaibhav-Sahai/muse-pocket-x4-classic.git
cd muse-pocket-x4-classic

# Try it in your browser. No reader, token or Docker needed.
esp32/tools/simulator/run.py

# Or build it for your reader. Needs Docker and a Muse SDK token.
./build.sh
```

| Quotes | Pomodoro |
| --- | --- |
| <img src="docs/images/screen-quote.png" width="260" alt="A quote"> | <img src="docs/images/screen-pomodoro.png" width="260" alt="A running Pomodoro timer"> |

**Jump to:** [Simulator](#try-it-in-the-simulator) ·
[Install](#put-it-on-your-reader) ·
[Buttons](#buttons) ·
[Wi-Fi and sleep](#wi-fi-and-sleep) ·
[Develop](#change-the-code) ·
[Tested on](#what-has-been-tested) ·
[Legal](#legal)

## Try it in the simulator

You need Python 3.9 or later and a C++ compiler (on a Mac, `xcode-select --install`).

```sh
esp32/tools/simulator/run.py
```

![The simulator: a reader with working buttons, beside controls for captions, connection and battery](docs/images/simulator.png)

Press the buttons, send a caption, drain the battery, start charging or drop the
connection. Save a source file and the page shows your change about a second later.

The screens, buttons and display drivers are the real firmware code. Wi-Fi, Bluetooth and
Muse are stand-ins, and refresh times are estimates.
[What is real and what is not](docs/simulator.md#what-is-real-and-what-is-not)

## Put it on your reader

> [!WARNING]
> Only for the **Xteink X4 Classic** (the X4 V2) with **CrossPoint 2.0.0 x4c**. Both must
> match exactly. Never install it on an X4 Pro, ordinary X4, X3 or any other reader: the
> hardware is different.

**You need**

- The reader with [CrossPoint](https://crosspointreader.com) installed, a microSD card and Wi-Fi
- The Muse app with Developer mode on, and your own [Muse SDK token](https://gadgets.muse.ai/settings/sdk-tokens)
- macOS, Linux or Windows with WSL, with Python 3.9 or later and [Docker](https://docs.docker.com/get-started/get-docker/) running

**Steps**

1. **Build:** run `./build.sh` and paste your token when it asks. The first run downloads
   several GB of build tools. The result is a `.bin` file in `artifacts`.
2. **Copy** the `.bin` file to the microSD card, directly or with CrossPoint's File Transfer.
3. **Install** from the reader: **Settings → System → SD Card Firmware Update**, then choose the file.
4. **Pair:** in the Muse app choose **Add gadget**, and press **Side Left** on the reader when it asks.

The [install guide](docs/install.md) covers each step, updating, and going back to CrossPoint.

> [!CAUTION]
> - **The `.bin` file contains your token.** Never share it or attach it to an issue or release.
> - **Never use `idf.py flash`,** even if the build output suggests it. Install only from the SD card.
> - **Pairing gives the reader full access to your Muse.** The Muse app warns you about this.
>   Pair only firmware you trust.

## Buttons

Small icons on the screen show what each button does. On the main screen:

| Button | Press | Hold for 3 seconds |
| --- | --- | --- |
| Back | Settings | Return to CrossPoint |
| Confirm | Apps | Ask Muse for its status and character |
| Bottom Left | Past captions | |
| Bottom Right | A quote | |
| Power | Refresh the screen, show battery and connection | Sleep |

In menus, the side buttons move up and down and Back is one step back. If Muse Pocket does
not start, hold **Side Right** while turning the reader on to return to CrossPoint. The
[usage guide](docs/usage.md) has every button, setting and Muse command, and
[troubleshooting](docs/usage.md#troubleshooting).

## Wi-Fi and sleep

Press **Back** on the main screen for Settings.

- **Add a network or hotspot:** once the reader is paired, choose **Wi-Fi → Add a network**.
  The reader shows a Wi-Fi name and password. Join it with your phone and enter the new
  network on the page that opens. For your phone's own hotspot, turn the hotspot on after that.
- **Switching is automatic:** when the Wi-Fi drops, the reader looks for the other saved
  networks. It holds up to 8, on 2.4 GHz only.
- **It sleeps after 5 minutes** without a button press or anything new from Muse, even while
  charging. Tap **Power** to wake it. While it sleeps, new captions do not show.
- **To keep it on,** for example on your desk, set **Auto sleep** to off.

More about [Wi-Fi and hotspots](docs/usage.md#wi-fi-and-phone-hotspots) and
[sleep](docs/usage.md#sleep).

## Change the code

The firmware is C and C++ on ESP-IDF 6.0.1, for the reader's ESP32-S3.

| Folder | What is in it |
| --- | --- |
| `esp32/main/pocket` | Screens, buttons and mini-apps. **Start here** |
| Rest of `esp32/main` | Bluetooth setup, Wi-Fi and the Muse connection, from the Muse Gadget SDK |
| `esp32/components/xteink_epd` | Display drivers, from FreeInk |
| `esp32/tools/simulator` | The simulator |

Try a change in the simulator, check that it compiles with `./build.sh --no-token`, then run
the [local checks](CONTRIBUTING.md#local-checks) before you open a pull request.

| Guide | Read it to |
| --- | --- |
| [Code map](docs/code-map.md) | Find the file for a change, or [add a mini-app](docs/code-map.md#adding-a-mini-app) |
| [Simulator](docs/simulator.md) | Compare screens before and after, or script the reader from Python |
| [Build](docs/build.md) | Use your own plushie, save your token, or build without Docker |
| [Contributing](CONTRIBUTING.md) | Open a pull request |
| [AGENTS.md](AGENTS.md) | Work on this with a coding agent |

## What has been tested

One physical X4 Classic, installed through CrossPoint 2.0.0 x4c: starting, pairing, the
character and captions, and the battery level. Adding and switching Wi-Fi networks and auto
sleep are newer, and have only been tested in the simulator and automated tests so far.
Questions from Muse are newer still: the reader's side is tested in the simulator, and no
Muse has asked one yet.

The reader comes with one of three display panels (SSD1677, UC8179 or UC8279). All three
have drivers here, but we do not know which one that reader had, so none is confirmed.
Images are black and white, and captions are plain ASCII. Updates over the air are turned
off, because they would overwrite CrossPoint. The charging bolt and the Plushie app have
only been tried in the simulator.

## Legal

This is a community project. It is not made or endorsed by Meta or Xteink.

- **License:** [Apache-2.0](LICENSE), except for the parts listed in [NOTICE](NOTICE).
- **Built on:** [viticci's Muse Pocket](https://github.com/viticci/muse-pocket) and Meta's
  [Muse Gadget SDK](https://github.com/facebookincubator/muse-gadget-sdk) (both Apache-2.0),
  and display drivers from [FreeInk](https://github.com/Free-Ink/freeink-sdk) (MIT).
- **Default character:** Jollybot belongs to Meta, and this project's license does not cover
  it. Read [NOTICE](NOTICE) before you reuse it, or
  [build without it](docs/build.md#change-the-plushie).
- **Muse service:** pairing requires accepting the
  [Gadget SDK Terms](https://gadgets.muse.ai/sdk-terms).
