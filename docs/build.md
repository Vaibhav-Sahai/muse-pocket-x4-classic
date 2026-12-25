# Build your own firmware

One script builds the firmware, asks for your token and writes a file ready to
install. It works on macOS and Linux, and on Windows inside WSL. It never touches
the reader.

## What you need

- **[Docker](https://docs.docker.com/get-started/get-docker/)**, running. The build
  uses Espressif's own image, `espressif/idf:v6.0.1`, which is several GB. It is
  downloaded once.
- **Python 3.9** or later.
- Your own token from [Muse SDK tokens](https://gadgets.muse.ai/settings/sdk-tokens).

Prefer not to use Docker? Install
[ESP-IDF 6.0.1](https://docs.espressif.com/projects/esp-idf/en/v6.0.1/esp32s3/get-started/index.html)
and its ESP32-S3 tools outside this repository, and activate it with
`source /path/to/esp-idf/export.sh`. The script uses it when it is active in your
terminal. Only version 6.0.1 is supported.

## Build

```sh
git clone https://github.com/Vaibhav-Sahai/muse-pocket-x4-classic.git
cd muse-pocket-x4-classic
./build.sh
```

After the build, paste your token at the prompt. Nothing appears as you paste. The
result is `artifacts/muse-pocket-DATE-TIME.bin`, with a new name every time. The script
prints its size and SHA256, which you compare after copying it to the reader.

**That file contains your token. Never publish it or attach it to an issue.**

Now [install it](install.md). If you changed any code, run the
[local checks](../CONTRIBUTING.md#local-checks) first.

To see only whether a change compiles, use `./build.sh --no-token`.

### Remember the token

The script offers to remember your token, so that later builds do not ask. If you say
yes, it goes into `.env` in this folder, unencrypted. Git ignores that file and only
your user account can read it. To use another token or stop remembering it, edit or
delete `.env`.

## Or download the build

GitHub builds the firmware after every change to `main`. This saves you Docker and the
build, but you still add your token on your own computer:

1. Open the [latest runs on main](https://github.com/Vaibhav-Sahai/muse-pocket-x4-classic/actions/workflows/pocket.yml?query=branch%3Amain+is%3Asuccess),
   choose the top one and follow **Download the firmware** in its summary. You need to be
   signed in to GitHub. Downloads disappear after 90 days.
2. In your copy of this repository, add your token to it. Use the name of the file you
   downloaded:

   ```sh
   python3 esp32/tools/pocket/package_private.py \
     ~/Downloads/muse-pocket-COMMIT-no-token.bin artifacts/muse-pocket-COMMIT.bin
   ```

The new file contains your token, so keep it private. The download shows a neutral icon
instead of Jollybot until Muse sends its character, because Jollybot is Meta's. Pull
requests get a download too: install one only if you trust its code.

## Change the plushie

Until Muse sends its character, the reader shows a plushie, and the same one asleep
on the Sleeping screen. It is Meta's Jollybot: Meta owns the rights to it, and this
project's license does not cover it. To build with a neutral icon instead, delete
`esp32/avatar/plushie.inc`.

Your own build can also show your own plushie, made from a GIF of pixel art that you
supply. It needs [Pillow](https://pypi.org/project/pillow/):

```sh
python3 esp32/tools/gen_plushie.py /path/to/your-own.gif 0 12
```

The numbers are the frames to use when awake and asleep, counted from 0. Then
run `./build.sh` again. The start of the script says what the GIF has to look like.

The result stays in `esp32/avatar/private`, which Git ignores. Delete that folder
to go back. If your picture is someone else's character, keep
the result, and any firmware built with it, to yourself. See [NOTICE](../NOTICE).

## The two steps separately

`build.sh` runs these for you. Use them for automation, or to keep the token somewhere
else.

1. `esp32/tools/pocket/build-classic.sh`, with ESP-IDF 6.0.1 active, writes
   `esp32/build-xteink-classic-s3/muse-gadget.bin`. That file has an empty space for the
   token and cannot pair. A plain `idf.py build` is not supported: it skips the version
   check, the X4 Classic settings and the separate build folder.
2. `package_private.py` puts the token into a private copy, and updates the image's
   checksum and SHA256. It never replaces an existing file, and it refuses an image that
   is corrupted, made for another chip or already has a token.

With `--token-stdin`, step 2 reads the token from a pipe, for example from a password
manager:

```sh
your-password-manager-command | python3 esp32/tools/pocket/package_private.py --token-stdin \
  esp32/build-xteink-classic-s3/muse-gadget.bin artifacts/my-build.bin
```

Do not type the token itself into a command: it would stay in your shell history. Do not
put it into source or `sdkconfig` either.

## Troubleshooting a build

- **Docker is not answering:** start Docker Desktop, or the Docker service on Linux.
- **"Not a whole Muse SDK token":** copy it again. It is `mgst_` and 43 more characters.
- **Errors after switching between Docker and your own ESP-IDF, or after changing
  `sdkconfig.defaults`:** delete `esp32/build-xteink-classic-s3` and build again. It holds
  only generated files.
- **A private terminal is required:** run the script in an ordinary terminal, or use
  `--token-stdin`.

**Never run the `idf.py flash` command that the build output suggests.** It writes the
bootloader and partition table. Never use a merged image or full-flash arguments either.
Leave the bootloader, partition table, eFuses, stock calibration and pairing storage
alone. Muse Pocket uses the app-only SD update.

Do not share raw device logs: paste only the lines that matter, after checking them for
credentials and network details
([the full rule](../CONTRIBUTING.md#before-opening-an-issue-or-pull-request)).
