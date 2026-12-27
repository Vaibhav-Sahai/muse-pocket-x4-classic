# Display, settings and Muse commands

Muse Pocket is a companion screen. It receives a character image and caption
through the Muse Gadget SDK's paired connection; it does not expose a public web
API or poll a separate activity feed.

## What each button does

A small icon on the screen beside a button shows what it does. **No icon beside a bottom
button means it does nothing there.**

| Button | What it does |
| --- | --- |
| Back | One step back. On the main screen it opens Settings; hold 3 seconds there to return to CrossPoint |
| Confirm | The main action: open, change, start, ask again. On the main screen it opens Apps; hold 3 seconds there to ask Muse for its status and character |
| Bottom Left, Bottom Right | Less and more, or previous and next. On the main screen and in Apps, two shortcuts: past captions and a quote |
| Side Left, Side Right | Up and down in a menu, previous and next in Quotes and History |
| **Long press of Side Right** | **Confirm, on every screen.** Where Confirm does nothing, so does this |
| Power | Tap: clean refresh, plus battery and connection. Hold 3 seconds: sleep. A tap wakes a sleeping reader |

The top right corner of every screen shows the battery and its percentage, and a lightning bolt
while it charges. The bolt goes away when the battery is full, even if the cable is still in,
and is never on the Sleeping screen. `--%` means the reader cannot get a reading from its
battery gauge. It keeps trying.

A long press is about half a second. If Confirm has a 3-second hold on that screen, as on
Return to CrossPoint, keep holding Side Right for the same. On the main screen a long press
opens Apps, so asking Muse for its character needs Confirm itself. During a 3-second hold a
message says what it leads to; let go before that and it counts as a tap.

### Left-handed

Set **Hand** to left in Settings and the two side buttons trade jobs: Side Left is down and,
with a long press, Confirm. The picture and the bottom buttons stay as they are.

### Pairing and setup

When pairing needs a confirmation, every screen says so, with an arrow pointing at Side
Left. Press it. Until then it does nothing else.

On the **main screen**, a tap of Side Left retries an unfinished setup, and holding it for 5
seconds resets Muse setup and forgets its Wi-Fi credentials. In menus and apps it does
neither. With Hand set to left a long press is Confirm there too, so set Hand to right
before resetting the setup.

### The icons on each screen

| Screen | Back | Confirm | Left | Right |
| --- | --- | --- | --- | --- |
| Main | Cog: Settings | Grid: Apps | Clock: past captions | Quote mark: a quote |
| Apps | Back | Check: open | Clock: past captions | Quote mark: a quote |
| Settings, Refresh | Back | Check: next choice | Minus: shorter, if any | Plus: longer, if any |
| Settings, Hand | Back | Check: change | — | — |
| Settings, Wi-Fi | Back | Check: open | — | — |
| Wi-Fi, a saved network | Back | Check: join; hold to forget | — | — |
| Wi-Fi, Add a network | Back | Plus: start | — | — |
| Settings, Sleep | Back | Moon: sleep | — | — |
| Settings, Auto sleep | Back | Check: change | — | — |
| Settings, Return to CrossPoint | Back | A way out: hold to leave | — | — |
| Status, Weather, Brief | Back | Circling arrow: ask again | — | — |
| Quotes | Back | — | Previous quote | Next quote |
| History | Back | — | Older caption, if any | Newer caption, if any |
| Pomodoro, ready | Back | Play: start | Minus: shorter | Plus: longer |
| Pomodoro, running | Back | Pause | — | — |
| Pomodoro, paused | Back | Play: resume | Circling arrow: reset | — |
| Pomodoro, focus done | Back | Cup: start the break | Circling arrow: reset | — |
| Pomodoro, break done | Back | Check: finish | — | — |
| Plushie | Back | Heart: a pat | Cookie: a snack | Moon: a nap |
| Plushie, napping | Back | Heart: a pat wakes it | — | — |
| Info | Back | — | — | — |
| A question from Muse | Back: not now | — | Cross: no | Check: yes |

In Apps and Settings, arrows at the edges of the screen show which side button is up and
which is down.

Back returns to Apps if you opened the app from there, otherwise to the main screen.

One line above the icons is for messages, such as "Already asked - give it a moment",
and, on the main screen, for the connection until the reader is connected.

### Questions from Muse

Your Muse can ask you a yes or no question, such as "Send the draft to Ana?". The question
takes over the screen, whatever was open, with a thought bubble beside the character.

| Button | Answer |
| --- | --- |
| Bottom Right | Yes |
| Bottom Left | No |
| Back | Not now: the question goes away and Muse is told nothing |

Confirm does nothing here, so a long press of the side button cannot answer by accident.
The icons for the answers appear about a second after the question. Until then no button
answers, so a press that was meant for the screen before cannot.

Muse gets your answer as a chat message, and you are back where you were. If the reader is
not connected, it says so and keeps the question. A question keeps the reader awake for 5
more minutes. Going to sleep drops it, and a sleeping reader cannot be asked.

## Settings and controls

Press **Back** on the main screen to open Settings. The **side buttons** move through the
rows and **Confirm** changes the selected one.

| Setting | Choices |
| --- | --- |
| Refresh | 2, 5, 15 or 30 seconds |
| Hand | Right or left: which side button is down and, with a long press, Confirm |
| Wi-Fi | The network in use and the saved ones: join, add or forget one |
| Sleep | Show a "Sleeping" screen, with the last caption from Muse, and stop live updates |
| Auto sleep | On or off: [sleep by itself](#sleep) after 5 minutes without use. It starts on |
| Return to CrossPoint | Hold Confirm for 3 seconds to return |

Refresh, hand and auto sleep are saved in the separate `muse_pocket` settings area.

Holding Back on the main screen also returns to CrossPoint. Both use the same recovery
check. If CrossPoint is not verified, the row says so and Confirm does nothing on it, and
holding Back only shows a message.

### Sleep

The reader goes to sleep after 5 minutes without a button press or a new caption or picture
from Muse. Tap **Power** to wake it; it then reconnects. While it sleeps, Muse cannot reach it
and new captions do not show. The Sleeping screen keeps the last caption Muse sent, under
"Last from Muse:", so you can still read it.

It stays awake while a Pomodoro is running or paused, while a phone is pairing, and while it
is adding or joining a network. It does sleep while charging. To keep it on, for example as a
display on your desk, set **Settings > Auto sleep** to off.

### Wi-Fi and phone hotspots

**Settings > Wi-Fi** lists up to 8 saved networks and marks the one in use. The reader must
be paired first; pairing saves the first network.

- **Join another:** move to it and press Confirm. The reader looks for it for 30 seconds,
  then goes back to a network it can reach.
- **Forget one:** hold Confirm on it for 3 seconds. The pairing with Muse stays, even
  without any network.
- **Add one:** choose **Add a network**. The reader opens its own Wi-Fi, called
  "Muse Pocket", and shows a new password for it each time. Join it with your phone; a page
  opens where you enter the new network. If no page opens, go to `http://192.168.4.1`. The
  reader closes this Wi-Fi when you send the page, press Back, or wait 5 minutes.

While it is adding or joining, Back stops that, and the reader is not connected to Muse.

**When Wi-Fi drops**, or none is found at startup, the reader looks for any saved network and
joins one in range, the last one used first. It first looks after about 15 seconds, then less often, down to every
2 minutes. So with your hotspot saved, turning it on is enough. The reader stays on a
network until it drops: to go back to home Wi-Fi sooner, turn the hotspot off or pick the
network in **Settings > Wi-Fi**.

**Your phone's own hotspot:**

1. Choose **Add a network** and enter the hotspot's name and password on the page. The name
   must be typed, because the phone cannot share its hotspot while it is on the reader's Wi-Fi.
2. Then turn the hotspot on. The reader looks for it for 2 minutes. On an iPhone, keep the
   Personal Hotspot screen open and turn on **Maximize Compatibility**.

The reader only has 2.4 GHz Wi-Fi. Networks that need a sign-in page, as in many hotels, or
a user name do not work.

## Mini-apps

Press **Confirm** on the main screen to open Apps, move with the **side buttons**, and
press **Confirm** to open one. To add your own, see
[Adding a mini-app](code-map.md#adding-a-mini-app).

| Mini-app | What it does |
| --- | --- |
| Status | Sends your Muse a chat request; it replies by pushing its current activity as the caption |
| Quotes | Shows a cute/ironic reading quote from a built-in list (local, offline). Opens on a random one, never the same twice in a row |
| Weather | Asks your Muse to push the current weather + forecast as the caption (Celsius) |
| Brief | Asks your Muse to push a short brief (calendar highlights, urgent items, one suggestion) |
| History | Shows the last 5 captions Muse sent |
| Pomodoro | Focus timer, 25 minutes unless changed (5 to 60), then a 5-minute break; minute-resolution e-ink updates, runs in the background, says when it is done |
| Plushie | The plushie as a pet: pat it, feed it, tuck it in (local, offline). See [Plushie](#plushie) |
| Info | Battery % and whether it is charging, connection state, Muse name, caption freshness, recovery state |
| Settings | The settings menu above |

Status/Weather/Brief requests are rate-limited (one per 15 seconds) and
sent over the same `/chat/stream` path as the setup request; if the
reader is not connected, the screen says so instead of queueing.

### Plushie

The plushie as a pet. It works offline and has nothing to do with your Muse: even if Muse
has sent its own picture for the main screen, the plushie is the one here.

| Button | What it does |
| --- | --- |
| Confirm | A pat |
| Bottom Left | A snack, if it is hungry |
| Bottom Right | Tucks it in for a nap, which lasts until the next pat |

- **Hungry:** until its first snack, and again 8 hours after each one. It thinks of a cookie.
- **Lonely:** after 2 days without a pat or a snack. A rain cloud hangs over it, and Apps
  says "It misses you" beside its name. One pat mends it.
- **It remembers:** the day of your time together and every pat and snack are kept through
  sleep and restarts.

It does something about each press, in two or three pictures:

- **A pat:** a hand presses it down and its eyes close, it hops as the hand lifts, and a
  heart appears. If it had been lonely, its cloud drifts off first and there are more hearts.
- **A snack:** it eats the cookie bite by bite, down to the crumbs. If it is not hungry, it
  turns away from the cookie, one way and the other.
- **A nap:** its eyes close and the Z appear one at a time.

The screen takes most of a second to change to each picture, so a press takes about four
seconds to play out. A press before it is over starts again from the first picture. The
full refresh that clears the traces of the fast ones waits until the plushie is calm
again, which is after about every third press.

Time is counted on the reader's own clock, which runs on while the reader sleeps. The
reader does not know the date. If the battery runs empty, the plushie cannot tell how long
that lasted, so that time does not count.

### Per-app graphics and the character wave

Each mini-app has its own cute graphic, embedded in the firmware as a
480×480 1-bit bitmap (original line art, generated by
`esp32/tools/pocket/gen_app_art.py`): Status is a speech bubble, Quotes
an open book with a heart, Weather a sun behind a rainy cloud, Brief a
sunrise with a checklist, History a rewind clock, Pomodoro a tomato
timer, Info a battery with a heart, Settings two gears, and the Apps
launcher a grid of rounded squares. They work fully offline. Plushie has
no graphic of its own: it shows the character.

While an app is active its graphic fills the character canvas —
Status/Quotes/Weather/Brief/History keep the main layout (graphic +
caption), while the launcher, Info, Pomodoro and Settings show their
graphic scaled above their content. A caption arriving from Muse
updates the text only; it never replaces the app graphic, so Muse
should push character art only on setup or Confirm-hold, and captions
for everything else. The Muse-pushed character comes back when you
return to the main screen.

When a new caption arrives on the main screen, the character **waves**:
a raised-hand overlay with motion arcs animates in the corner of the
character canvas for about two seconds (one full refresh, then fast
ones), then the screen redraws clean. The character pixels are Muse-pushed and
held in memory, so the wave is drawn around them, never into them. If
a caption arrives while an app or menu is up, one wave is queued and
plays when you return to the main screen. No wave while sleeping.

### Screen refreshes

The refresh setting spaces out connection and name changes on the character
screen; a new caption does not wait for it. Opening a screen, a new image, name
or caption use a full refresh, which flashes and leaves nothing of the old picture.
Small changes (moving between rows, messages, reconnecting) use a fast one,
which can leave a faint trace; after ten of those the display does a full refresh.

## Commands your Muse can call

| Command | Parameters | Result |
| --- | --- | --- |
| `display.draw_url` | `url`, optional `row` | Draw an image; keep the caption |
| `pocket.set_status` | `text`, up to 240 UTF-8 bytes | Set the caption below the character |
| `display.show_animation` | None | Return to the default character |
| `pocket.ask` | `text`, up to 240 UTF-8 bytes | Show a [yes or no question](#questions-from-muse). The answer comes later, as a chat message that starts with "Muse Pocket answer:". Empty text takes the question back |

Use a **baseline JPEG** prepared for the **480×480 character canvas**, or
big-endian RGB565 data. Gray is converted to black and white with dithering.
An incomplete image download leaves the previous character visible.
Captions show up to four lines of 35 ASCII characters each. Longer text can be
accepted up to the byte limit, but only the visible lines are drawn. Keep status
updates short and use plain ASCII; accented letters and emoji become `?`.

Example `pocket.set_status` parameters:

```json
{"text": "Reading your notes.\nNext: drafting a reply."}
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
- **Reconnecting:** the reader keeps trying by itself. If it goes on, check the network in
  **Settings > Wi-Fi** and the Muse service. Your
  previous image and caption remain visible during ordinary reconnects.
- **CrossPoint not verified:** follow the [recovery guide](install.md); do not
  weaken the pinned-image check to make the warning disappear.
- **Screen is blank or stuck:** the driver stops after an inconclusive panel
  probe or a busy timeout. Try holding Side Right during startup. Do not
  flash a different model's pin map or partition table. Leave the bootloader,
  partition table, eFuses, stock calibration and pairing storage alone.

For a bug report, include your panel variant if known, source version, what
you pressed and a photo of the screen. Do not share raw device
logs: paste only the lines that matter, after checking them for credentials and
network details ([the full rule](../CONTRIBUTING.md#before-opening-an-issue-or-pull-request)).
Never attach a private `.bin`, SDK token, device token, Wi-Fi password or generated `sdkconfig`.
