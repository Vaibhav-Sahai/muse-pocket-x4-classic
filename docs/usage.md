# Display, settings and Muse commands

Muse Pocket is a companion screen. It receives a character image and caption
through the Muse Gadget SDK's paired connection; it does not expose a public web
API or poll a separate activity feed.

## Settings and controls

Press **Right** on the main screen to open Settings, then press Right to move
through the rows. Press **Power** to change the selected setting.

| Setting | Choices |
| --- | --- |
| Brightness | Frontlight percentage |
| Warmth | Cool/warm balance |
| Refresh | 2, 5, 15 or 30 seconds |
| Orientation | Normal or flipped |
| Sleep | Preserve the ink and stop live updates |
| Return to CrossPoint | Hold Power for 3 seconds to return |
| Back to Muse | Return to the companion screen |

Brightness, warmth, refresh and orientation are saved in the separate
`muse_pocket` settings area. The X4 Classic has no frontlight, so its Settings
menu omits the Brightness and Warmth rows, and `pocket.set_frontlight` saves
values without driving any pins.

On the X4 Classic, **Confirm opens a mini-app launcher** — the Classic is
button-only, so functionality lives in small apps instead of touch targets.
Bottom Left/Right (or Side Right) move through the Apps menu, Confirm or
Power opens the highlighted app, Back exits. The app registry
(`esp32/main/pocket_apps.h`) is a plain list, so future mini-apps slot in
with one entry plus a launch case.

| Mini-app | What it does |
| --- | --- |
| Status | Sends your Muse a chat request; it replies by pushing its current activity as the caption |
| Quotes | Shows a cute/ironic reading quote from a built-in list (local, offline, no repeats back-to-back) |
| Weather | Asks your Muse to push the current weather + forecast as the caption (Celsius) |
| Brief | Asks your Muse to push a short brief (calendar highlights, urgent items, one suggestion) |
| History | Cycles back through the last 5 captions Muse sent |
| Pomodoro | 25/5 focus timer; minute-resolution e-ink updates, runs in the background, toasts on completion |
| Info | Battery %, connection state, Muse name, caption freshness, recovery state |
| Settings | The existing settings menu (refresh cadence lives here now) |

Quotes also has a **dedicated button**: Bottom Right on the main screen
shows a quote immediately, no launcher needed — it's the most-pressed
delight button, so it earns the easiest reach. Bottom Left on the main
screen cycles past captions. Confirm held for 3 seconds on the main
screen asks Muse for status *and* a character redraw. Power tap does a
clean refresh plus an info toast (battery, connection, caption age).

In Settings, Side Right and Bottom Right select the next row, Bottom
Left selects the previous row, Confirm and Power change the selected
setting, and Back exits. In Pomodoro, Confirm starts/pauses/advances,
Bottom Right cycles the focus length while ready (5–60 min), Bottom Left
resets, Back returns to Apps (the timer keeps running). Back on the main
screen opens Settings on the Return to CrossPoint row — hold Back for
3 seconds to return directly, subject to the same verified-recovery
check. Side Left keeps its pairing/setup role on both readers.

Status/Weather/Brief requests are rate-limited (one per 15 seconds) and
sent over the same `/chat/stream` path as the setup request; if the
reader is not connected, the screen says so instead of queueing.

Power wakes a sleeping reader. On the main screen,
Power performs a clean refresh; holding it for 3 seconds sleeps the device.
Side Left confirms pairing or retries setup; after setup it has no other
job, and pressing it shows a toast saying so. Holding Side Left for
5 seconds resets Muse setup and forgets its Wi-Fi credentials.

## On-screen button guidance (X4 Classic)

Every Classic screen carries a footer hint bar naming what to press,
designed after Apple's Human Interface Guidelines, adapted to a
button-only e-ink device:

- **Clarity** — the primary action and its button are named in plain
  verbs (`CONFIRM Apps`, `BACK Exit`), never cryptic abbreviations.
  Buttons are always called by their physical names: SIDE L/R,
  BOTTOM L/R, CONFIRM, BACK, POWER.
- **Discoverability** — long-press actions are hinted where they exist
  (`Hold BACK CrossPoint`) and are never the only path: the same result
  is reachable by tapping through Settings or the Apps launcher.
- **Consistency** — the same button means the same thing on every
  screen: BACK always goes back or exits, CONFIRM always opens or
  confirms, the bottom pair always moves previous/next in lists.
- **Feedback** — every press produces a visible change or a toast in
  the footer's primary slot; there are no silent or dead presses.
- **Deference** — hints stay in the small footer, below the character
  and caption, so content stays primary.

| Screen | Footer primary | Footer secondary |
| --- | --- | --- |
| Main (connected) | `CONFIRM Apps   BOTTOM R Quote` | `BACK Settings - BOTTOM L History - Hold BACK CrossPoint` |
| Main (setup/pairing) | Connection instruction, e.g. `Press SIDE L to confirm` | Same as above |
| Apps launcher | `CONFIRM Open   BACK Exit` | `BOTTOM L/R Move - SIDE R Next - POWER Open` |
| Info | `CONFIRM Ask Muse   BACK Apps` | `BOTTOM R Quote - BOTTOM L History - POWER Ask Muse` |
| Pomodoro | `CONFIRM Start/Pause/Resume/Next   BACK Apps` | `BOTTOM R Focus length - BOTTOM L Reset - POWER Start` (ready) |
| Settings | `CONFIRM Change   BACK Exit` (row-aware: Sleep / Back to Muse / `Hold POWER Return to CrossPoint`) | `BOTTOM L/R Move - SIDE R Next - POWER Change` |
| Sleeping | `Press POWER to wake` | — |

![X4 Classic button flow](images/x4-classic-button-flow.png)

Captions are batched according to the refresh setting. Image changes use a full
refresh; the display also performs a full refresh after ten incremental updates.

## Commands your Muse can call

| Command | Parameters | Result |
| --- | --- | --- |
| `display.draw_url` | `url`, optional `row` | Draw an image; keep the caption |
| `pocket.set_status` | `text`, up to 240 UTF-8 bytes | Set the caption below the character |
| `pocket.set_frontlight` | `brightness`, `warmth`, both 0–100 | Change and save the frontlight |
| `display.show_animation` | None | Return to the neutral placeholder icon |

Use a **baseline JPEG** prepared for the **480×480 character canvas**, or
big-endian RGB565 data. Gray is converted to black and white with dithering.
An incomplete image download leaves the previous character visible.
Captions show up to four lines of 35 ASCII characters each. Longer text can be
accepted up to the byte limit, but only the visible lines are drawn. Keep status
updates short and use plain ASCII; accented letters and emoji become `?`.

Example command parameters:

```json
{"text": "Reading your notes.\nNext: drafting a reply."}
```

```json
{"brightness": 25, "warmth": 50}
```

## Automatic character and status setup

After the paired session registers, the firmware sends one message to the Muse's
main chat, using the SDK's `/chat/stream` protocol. It asks the Muse to send its
own character through `display.draw_url` and update `pocket.set_status` when its
activity changes. A successfully accepted request is remembered for that boot
and Muse, so ordinary reconnects do not repeat it. Restarting asks again because
the current character is held in memory.

This is a request to the Muse, not a guaranteed activity subscription. The Muse
must execute the display commands and decide when its activity has changed.

## Troubleshooting

- **Connected, but no character:** ask your Muse to send its own character as a
  480×480 baseline JPEG using `display.draw_url`, then set the current activity
  with `pocket.set_status`. Ask it to tell you if either command fails.
- **Name still says Muse Pocket:** the paired identity request has not returned.
  Check the Muse connection and wait for reconnect.
- **Caption stopped changing:** the Muse must send a new status command. It is
  not a timer that invents new activities.
- **Reconnecting:** check the chosen Wi-Fi network and the Muse service. Your
  previous image and caption remain visible during ordinary reconnects.
- **CrossPoint not verified:** follow the [recovery guide](install.md); do not
  weaken the pinned-image check to make the warning disappear.
- **Screen is blank or stuck:** the driver stops after an inconclusive panel
  probe or a busy timeout. Try the held-Right startup recovery path. Do not
  blindly flash a different model's pin map or partition table.

For a bug report, include your reader model (X4 Pro or X4 Classic) and panel
variant if known, source version, what
you pressed and a photo of the screen. Review logs before sharing. Never attach
a private `.bin`, SDK token, device token, Wi-Fi password or generated `sdkconfig`.
