# Muse Pocket

![Muse Pocket displaying a Muse character and status, handheld and attached to an orange iPhone](docs/images/muse-pocket-hero.jpg)

Turn an **Xteink X4 Classic** e-reader into a small e-paper companion for your Muse. It
shows your Muse's character, name and what it is up to, and has a few mini-apps: quotes,
weather, a daily brief, past captions and a Pomodoro timer.

| Apps | Quotes | Pomodoro |
| --- | --- | --- |
| ![List of mini-apps](docs/images/screen-apps.png) | ![A quote](docs/images/screen-quote.png) | ![A running Pomodoro timer](docs/images/screen-pomodoro.png) |

This is a community project built on the
[Muse Gadget SDK](https://github.com/facebookincubator/muse-gadget-sdk).
It is not an official Xteink or Meta product.

## What you need

- An **Xteink X4 Classic** (the X4 V2) with **CrossPoint 2.0.0 x4c** installed, from the
  [official installer](https://crosspointreader.com). Both must match exactly.
  **Never install this on an X4 Pro, ordinary X4, X3 or any other reader:** the hardware
  is different.
- A microSD card for the reader, and a Wi-Fi network it can join.
- The Muse app with Developer mode on, and your own
  [Muse SDK token](https://gadgets.muse.ai/settings/sdk-tokens).
- A Mac or Linux computer, or Windows with WSL, with
  [Docker](https://docs.docker.com/get-started/get-docker/) running and Python 3.9 or later.

You do not need the reader's magnetic USB adapter.

## Get started

**1. Build it.** This asks for your token and writes a `.bin` file into `artifacts`. The
first run also downloads several GB of build tools.

```sh
git clone https://github.com/Vaibhav-Sahai/muse-pocket-x4-classic.git
cd muse-pocket-x4-classic
./build.sh
```

**2. Copy the `.bin` file to the microSD card,** directly or with CrossPoint's File
Transfer.

**3. Install it from the reader.** In CrossPoint, open **Settings → System → SD Card
Firmware Update** and choose the file. Never use `idf.py flash`.

**4. Pair it.** In the Muse app, choose **Add gadget** and follow the steps. Press **Side
Left** on the reader when it asks.

The [install guide](docs/install.md) has the details, including how to check that the file
copied correctly.

> **The `.bin` file contains your token.** Keep it private, and never attach it to an issue
> or release.

![Muse app screenshots showing access confirmation, Wi-Fi selection and a request to update the Muse Pocket character and status](docs/images/muse-pocket-pairing-and-updates.jpg)

## Using it

A small icon on the screen beside each button shows what it does. On the main screen:

| Button | Press | Hold for 3 seconds |
| --- | --- | --- |
| Back | Settings | Return to CrossPoint |
| Confirm | Apps | Ask Muse for its status and character |
| Bottom Left | Past captions | |
| Bottom Right | A quote | |
| Power | Refresh the screen, show battery and connection | Sleep |

Everywhere else, Back is one step back. The side buttons move up and down in menus, and a
long press of Side Right is Confirm. You can swap them for left-handed use in Settings.

Your Muse sends the character and the captions, so ask it in chat to draw itself or update
its status. Until it does, you see the default character. The
[usage guide](docs/usage.md) lists every button, setting and command, and what to do when
[something is missing](docs/usage.md#troubleshooting).

## Going back to CrossPoint

CrossPoint stays on the reader beside Muse Pocket. Hold **Back** for 3 seconds on the main
screen to return to it. If Muse Pocket does not start, hold **Side Right** while turning
the reader on. To update Muse Pocket, go back to CrossPoint and install the new file the
same way.

Muse Pocket only returns to the exact CrossPoint version above, so
[read this](docs/install.md#return-to-crosspoint) before you update CrossPoint.

## Change it

Try changes on your computer first. The simulator needs no reader, token or Docker, only
Python and a C++ compiler:

```sh
esp32/tools/simulator/run.py
```

It opens a page with a working reader on it, and shows your change about a second after
you save a file. Then run `./build.sh` to put it on a real one.

- [Code map](docs/code-map.md): which file to open for which change
- [Simulator](docs/simulator.md): what it does and does not simulate
- [Build guide](docs/build.md): your own plushie, remembering your token, building without Docker
- [Contributing](CONTRIBUTING.md): the checks to run before a pull request
- [AGENTS.md](AGENTS.md) and the [muse-pocket skill](skills/muse-pocket/SKILL.md): for coding agents

## What has been tested

One physical X4 Classic, installed through CrossPoint 2.0.0 x4c: starting, pairing, the
character and captions, and the battery level. The reader comes with one of three display
panels (SSD1677, UC8179 or UC8279). All three have drivers here, but we do not know which
one that reader had, so none is confirmed.

Images are black and white and captions are plain ASCII. Updates over the air are turned
off, because they would overwrite CrossPoint.

## License

[Apache-2.0](LICENSE), except for the parts listed in [NOTICE](NOTICE). The display drivers
come from [FreeInk](https://github.com/Free-Ink/freeink-sdk) under MIT, and the font keeps
its original license.

The default character is Jollybot. Meta owns the rights to it, and the Apache License does
not cover it. Muse Pocket is not made or endorsed by Meta. See [NOTICE](NOTICE) before you
reuse it. Pairing with Muse also requires accepting the
[Gadget SDK Terms](https://gadgets.muse.ai/sdk-terms).
