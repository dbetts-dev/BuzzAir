# BuzzAir 🐝 — Operating manual

How to set up, run, look after and update a BuzzAir system. For the
one-page version, see the [quick start](quick-start.md). For protocol
and design detail, each section links to the deeper document.

Written for firmware **1.8.0** (Hive, controllers, BuzzLight) and
**Bridge 1.2.3**, Dec 20, 2026. Where this manual and an older document
disagree, this manual is newer.

## Contents

1. [The system](#1-the-system)
2. [Lights and what they mean](#2-lights-and-what-they-mean)
3. [Batteries and charging](#3-batteries-and-charging)
4. [Setting up at a new venue](#4-setting-up-at-a-new-venue)
5. [Before every show](#5-before-every-show)
6. [Running a game](#6-running-a-game)
7. [The console](#7-the-console)
8. [Controller numbers](#8-controller-numbers)
9. [Light shows and BuzzLight](#9-light-shows-and-buzzlight)
10. [Sleep and power saving](#10-sleep-and-power-saving)
11. [Firmware updates](#11-firmware-updates)
12. [Troubleshooting](#12-troubleshooting)
13. [Maintenance and bench checks](#13-maintenance-and-bench-checks)
14. [Reference](#14-reference)

---

## 1. The system

```
 Controllers ──ESP-NOW radio──▶ Hive ══wire══ Bridge ──venue Wi-Fi──▶ relay on game server ◀── game (host tablet, TV)
 (buzzers)                       ▲  (ranks     (console,                (Brian's VPS)
                                 │   presses)   judge)
 BuzzLight (LED strip) ◀─────────┤                └──▶ phone / laptop: console at http://buzzair.local
 BuzzTouch (touch screen) ◀──────┘
```

| Part | Board | Job |
| --- | --- | --- |
| **Controller** | ESP32-S3 SuperMini (production), XIAO ESP32-C3 or C5 (test) | Sends each press by radio, shows the game state on its LED. Every controller runs the same firmware; its identity is its MAC address. |
| **Hive** (BuzzAirHive) | XIAO ESP32-C3 with external antenna (board #13) | Timestamps every press on one clock and reports them in fair order. Picks the radio channel. Never decides game logic, and has no Wi-Fi so its radio never stalls. |
| **Bridge** (Hive Bridge) | XIAO ESP32-C3 (board #15), wired to the Hive | Joins the venue Wi-Fi, serves the console, judges buzz-ins the same way Brian's server does, and dials out to the relay on the game server. Carries firmware updates to the Hive. |
| **BuzzLight** | Apollo MLED-1, 160-LED strip | The perimeter light strip. Plays the game's light effects and the LED shows. Listens only. |
| **BuzzTouch** | FireBeetle 2 ESP32-C5 + 3.5" touch screen (board #21) | Party mode (runs a quiz with scores and no server), remote mode (console controls), podium mode (live view of a real game). |
| **AirMeter** | XIAO ESP32-C5 + INA228 (board #17) | Bench current meter. Not needed for a show ([power-meter.md](power-meter.md)). |

**How a press travels.** The controller timestamps the press in the
button interrupt and sends it to the Hive, resending until it is
acknowledged. The Hive places it on its own clock, waits 15 ms for any
close presses, then reports them earliest first. The judge (the Bridge,
Brian's Pi, or BuzzTouch in party mode) accepts the first and tells the
Hive who won; the Hive lights the controllers. Ties within a millisecond
are ordered correctly in testing ([integrity-tests.md](integrity-tests.md)).

**Where the judge lives.** Exactly one judge runs a game:

| Setup | Judge | Use |
| --- | --- | --- |
| Hive + Bridge, Bridge linked to the relay | the Bridge | Normal show with Brian's game on his VPS. No Pi. |
| Hive on the Pi's USB | Brian's Pi | The original wired-Pico setup, with the Hive in the Pico's place. The Bridge's relay link stays off. |
| Hive + BuzzTouch in party mode | BuzzTouch | A quiz with no server or internet. |

---

## 2. Lights and what they mean

### Controllers

| What you see (S3, RGB) | XIAO / single-LED boards | Meaning |
| --- | --- | --- |
| Slow blue blink, in step with the others | slow blink | Idle, waiting for a round |
| Solid white | solid | Buzzers open: press now |
| Slow blue blink while others are white | slow blink | Locked out of this question |
| Fast green blink | fast blink | First in: this player won the buzz |
| Off (during a round) | off | Someone else won |
| Colors moving across the row | brightness only | An LED show (only between games) |
| Amber double blink every 2 s | double blink | Lost the Hive; searching |
| Red blink every second | blink every second | Still no Hive; going to sleep within a minute (on battery) |
| Three quick red flashes, then dark | — | Asleep after 10 min with no Hive |
| One red flash, then dark | — | Asleep because of **Sleep all** |
| Dark, button does nothing visible | — | Flat battery: it shut itself off. Charge it. |
| Small blue LED on the board | — | Charging (S3 SuperMini only; firmware cannot see it) |

A controller blinking out of step with the rest is running on its own
clock, which means it has lost the Hive.

### Hive and Bridge

The Hive and Bridge have no status lights worth reading; check them on
the console (Monitor tab, Hive and Bridge cards). A Bridge with a screen
(the S3 Feather builds) shows its Wi-Fi state and address on it.

### BuzzTouch

The bottom line of the home screen shows its firmware, the Hive's
channel (or "Looking for the Hive") and the battery.

---

## 3. Batteries and charging

**Cells.** Controllers use single-cell 700 mAh LiPo packs. Protected
cells are recommended (the boards have no low-voltage cutoff of their
own; the firmware provides one, below).

**Charging.**

- **S3 SuperMini:** the power switch sits in series with the battery,
  so it must be **ON to charge**. Plug in USB-C; the blue LED lights
  while charging and goes out when full. The on-board charger runs at
  about 100 mA, so a flat 700 mAh cell takes several hours; plan to
  charge overnight.
- **XIAO C3 / C5:** plug in USB-C; no switch.
- **Hive + Bridge:** no batteries (decided Dec 11). Either board's USB
  powers both through two diodes. Use one cable at a time. Some power
  banks switch off at the pair's small draw (90–130 mA per board).
- **BuzzTouch:** 2000 mAh LiPo on the FireBeetle, charged over USB-C.

**Run time** (full cell to cutoff, radio always listening, measured
Dec 18 and 19):

| Controller | Hours |
| --- | --- |
| S3 SuperMini | about 7–9 |
| XIAO C3 | about 10.7 |
| XIAO C5 | about 9 |

Cells vary; the spread between S3s was almost 2 hours. Charge
everything before every show.

**Battery protection (fw 1.6.0 and later).**

- Below **3.35 V** (true cell voltage) an idle controller on battery
  shuts itself down into deep sleep. Only the **button** wakes it;
  plugging in a charger does not, and its LED stays dark while charging.
  Press the button once charged.
- A brownout restart on battery also ends in deep sleep, so a flat cell
  is no longer drained further by a restart loop.
- The XIAO C3 has no battery sense, so it has no cutoff: it runs until
  the cell's own protection trips.
- **Diode fix:** every S3 controller (#31–#38) has a Schottky diode
  (SS14 / 1N5817) added from B+ to 5V. The original part wears out and
  drops up to 1 V, which made controllers brown out early. Any new S3
  controller needs the same fix ([overnight test](test-reports/2026-12-18-overnight-cutoff.md)).

**Storage.** Switch S3 controllers off. A controller left on with no
Hive sleeps after 10 minutes and uses about 0.5 mA, so a full cell
lasts weeks, but switched off is safer.

---

## 4. Setting up at a new venue

Done once per venue (the Bridge remembers the Wi-Fi).

### 4.1 Join the Bridge to the venue Wi-Fi

1. Power the Hive + Bridge pair.
2. With no Wi-Fi saved, or the saved one not found, the Bridge puts up
   its own network **`HiveBridge-xxxxxx`** (last bytes of its MAC).
3. Join it from a phone or laptop. The setup page usually pops up; if
   not, browse to `http://192.168.4.1`.
4. Pick the venue network (2.4 GHz only; strongest first, or type a
   hidden name), enter its password, and optionally a **console
   password**. Save. The Bridge restarts and joins.
5. Wrong password or out of reach: after 15 s it gives up and the setup
   network comes back. Try again.

To change networks later: the console's **Wi-Fi setup** button
(Bridge tab), or press the Bridge's **BOOT** button within 3 seconds of
plugging it in. Don't hold BOOT while plugging in: that starts the
chip's download mode and the firmware never runs.

If the venue router is not up yet when the Bridge boots, the setup
network appears; after 2 minutes with nobody on it, the Bridge restarts
and tries again.

**No venue Wi-Fi:** on the setup page, tap **Open the console on this
network**. The console then runs on the Bridge's own network at
`http://192.168.4.1`. Shows, numbers and BuzzTouch party games all work;
a game server does not (no internet).

### 4.2 Link the Bridge to the game server

The Bridge only dials out; nothing at the venue needs to be reachable
from the internet, so a guest network is fine.

1. Brian's server runs the relay (`buzzair/relay` in his repo) with the
   game's `JUDGE_URL` pointing at it. See
   [hive-bridge.md](hive-bridge.md#judge-on-the-bridge-relay-on-the-vps-070).
2. In the console, **Bridge** tab, **VPS relay** card: enter the address
   (`ws://<server>:3003/ws/hive`, or `wss://…` once TLS is on) and the
   token, then **Save**. No restart needed. The token is never shown
   again; re-enter it whenever you change the address.
3. The card shows *connected* and the sent / received counts. The game's
   buzzer diagnostics page should show the bridge connected.

Only one Bridge can be linked to the relay at a time.

**Known gaps (Dec 2026):** the link runs over plain `ws://` today; the
relay runs by hand on the server (not yet a service), so a server
restart can put the game back on the Pi judge until Brian restarts it.
Check with Brian before a show.

### 4.3 Radio channel

The Hive scans at every boot and uses the quietest of channels 1, 6 and
11, moving only for a clear gain. You normally do nothing. To check or
change: console **Setup → Radio** (section 7). Controllers, BuzzLight
and BuzzTouch follow the Hive's channel on their own.

### 4.4 Optional: console password

Set it on the Wi-Fi setup page or over the Bridge's USB serial
(`password <text>`, `password off`). The browser stays signed in for a
year. It is sent over plain HTTP, so don't reuse a valuable password.

---

## 5. Before every show

1. **Charge** every controller (section 3).
2. **Power** the Hive + Bridge, then the controllers, BuzzLight and
   BuzzTouch.
3. **Console → Game tab.** Wait for the verdict:
   - **ALL CLEAR**: every controller healthy.
   - **N TO CHECK** (amber) / **N NEED ATTENTION** (red): tap each
     tile for the reason (OFFLINE, STALE, LOW BATT, WEAK, REBOOTED, HOT,
     DROPS, LOST) and fix or swap that controller.
   - Battery thresholds: below 3.85 V amber, below 3.7 V red.
     Signal below −78 dBm amber, below −85 dBm red.
4. **Relay** (with Brian's game): Bridge tab, VPS relay *connected*.
5. **Walk test:** arm a round from the game, press each controller
   once, and check the host screen shows the number on its housing.
   A wrong number is a wrong label (section 8), not a fault.
6. **Optional soak** to prove the channel: Tests tab, Soak, 200 presses
   per controller, **lost must be 0**. Tests are for setup only: never
   while a game is running.
7. On the phone running the console: tick **Keep screen on** (Game tab),
   and turn Auto-Lock off. A locked phone drops the live feed.

---

## 6. Running a game

### 6.1 With Brian's game (Bridge judging)

Nothing changes for the host: run the game from the host page on the
tablet (`/host`), the audience page on the TV (`/show`), and pick the
game mode on `/gameadmin` (Name That Tune, Survey Says, This That or the
Other; switching resets the game). Behind it:

1. The game opens a window; eligible controllers turn solid white,
   locked-out ones keep blinking blue.
2. Presses reach the Bridge earliest first. The Bridge's judge (a copy
   of Brian's) picks the winner; the winner blinks green, the rest go
   dark, BuzzLight plays the game's effect.
3. A reset returns everyone to idle.

During a round the console refuses anything but status, numbers and
stopping a test, so a stray tap cannot disturb the game.

**If the link drops mid-round:** the open window still picks a winner
and lights it; after 30 s it closes. Results from the gap are not
replayed. The Bridge reconnects by itself every 2 s.

### 6.2 With Brian's Pi (fallback)

Plug the Hive's USB into the Pi where the Buzz Pico went and start the
server with `HARDWARE_INPUT=1` and `PICO_PORT` set to the Hive's port.
The Hive speaks the Pico's protocol, so nothing changes on Brian's side.
Leave the Bridge's relay link off (VPS relay card, **Turn off**); the
console still works through the Bridge. Details: [pi-bridge.md](pi-bridge.md).

### 6.3 Party game on BuzzTouch (no server)

1. Home screen → **Party**.
2. **Players:** press a buzzer to join, tap tiles to add or drop, or
   **All in**. Settings: answer clock (off, 5–30 s), steals on/off,
   wrong answer 0 or −1.
3. **GO** opens the buzzers. **Cancel** keeps the question, **Skip**
   moves on.
4. **First in** shows the winner and the gaps to the next presses.
   **Correct** scores +1; **Wrong** locks that player out and, with
   steals on, reopens for the rest.
5. **Scores:** tap a row for −1 / +1 or to blink that controller.
   **End game** shows the podium and plays a rainbow.

**< Home** (top left) leaves the game and keeps the scores. Don't run a
party game while Brian's game is live on the same Hive.

**Remote mode** puts the console's everyday controls on the screen:
blink a controller's number, start or stop LED shows, see the Hive's
state. **Podium mode** shows a real game live (buzzers open, first in,
the clock) without judging. Touch calibration: hold a finger anywhere
for 3 s. More: [buzztouch.md](buzztouch.md).

---

## 7. The console

Open `http://buzzair.local` on the venue Wi-Fi (or `http://192.168.4.1`
on the Bridge's own network). Some phones and guest networks don't
resolve `.local` names: use the address the router lists for `buzzair`.

The Bridge serves **one live page** at a time: opening it on a second
device takes the feed; **Use here** takes it back. Reloading is safe.

| Tab | Use |
| --- | --- |
| **Game** | Show-day view for a phone: verdict, one tile per controller, problems worst first, last round, link health. Tap a tile for detail and **Blink its number**. **Copy report** puts a text summary on the clipboard. |
| **Monitor** | Fleet tiles 1–20 (health, tag, firmware, signal, temperature), Hive and Bridge cards, the last fairness window, live lines. **Identify all** (each blinks its number for 30 s), **Clear stats**, **Sleep all / Wake all**. |
| **Setup** | Radio (channel, survey, press rate), controller numbers (housing tag, Identify, Renumber, Forget), **Number by pressing**, **Sleep all after idle**. |
| **Controller** | Everything known about one controller: signal history, battery, presses, losses, retries, reboots, reset reason. |
| **Tests** | Soak and tie tests. Bench only: during a test, real presses are ignored. |
| **LED shows** | Effects on every controller and BuzzLight; BuzzLight card. |
| **Console** | Every line between the Bridge and the Hive; send any command by hand. |
| **Bridge** | Updates, Firmware (Bridge self-update from a file), VPS relay, Wi-Fi setup, Hive link (wire or USB). |

Tick **Beep** (top right) to hear every press; **Say number** speaks it.
On iPhone the silent switch mutes it.

Full screen-by-screen guide: [console.md](console.md).

---

## 8. Controller numbers

A controller's number (`1`–`20`) is what players and the game see. The
Hive stores it per MAC, so it survives restarts and firmware updates.
**The number on each housing must match.** The sticker on the board
(#31, #14 …) is a separate inventory tag, kept in the console
(`/tags` on the Bridge, `tools/console_tags.json` on a laptop).

- **New controller:** it takes the lowest free number the first time
  the Hive hears it. To set it on purpose, **Renumber** it (Setup).
- **Numbering a batch:** Setup → **Number by pressing**, enter the first
  number, then press each controller in the order they stand. Each press
  takes the next number. **Done** when finished.
- **Which one is which:** **Identify** blinks that controller's number.
- **Replacing a dead controller mid-show:** put a spare in the housing
  and **Renumber** the spare to the dead one's number.
- **Retiring one:** **Forget** frees its number.
- **Moving to a new Hive board:** the new Hive starts empty. Renumber
  every controller (or `set_label` per MAC), see
  [operations.md](operations.md#moving-buzzairhive-to-another-board).

The current numbers, with each board's sticker and MAC, are in
[controller-numbers.csv](controller-numbers.csv), and in the notes and
files of every GitHub release from here on. That file is a record: the
Hive decides. After a **Renumber** or **Forget**, change the file too.
To compare it with the Hive, save the Hive's reply to
`{"buzzair":"labels"}` and run
`python tools/controller_numbers.py --hive reply.json`.

Hive #13, Bridge #15, BuzzTouch #21, AirMeter #17.

---

## 9. Light shows and BuzzLight

Shows run on every controller in step, and on BuzzLight, **only between
games**: the Hive refuses to start one during a round, and arming a
round stops one at once, so a show can never hide who is armed or won.

**From the console** (LED shows tab): pick an effect, set the length
and options, set the **Row order** (numbers in the order they stand, so
waves run along the row; **Order by housing tag** fills it), **Start**.
**Stop show** returns the lights to the game. BuzzTouch's remote mode
does the same.

**Effects:** rainbow, wave, chase, bounce, breathe, sparkle, fire,
police, fill, strobe, sync (measures timing), count (each blinks its
number), demo (ten in turn). **Christmas** (fw 1.8.0): candycane,
bulbs, twinkle, redgreen, snow, tree, or `christmas` to play all six,
30 s each, for an hour (up to 12 h).

**BuzzLight** follows the Hive by itself: no setup. During a game it
plays Brian's effects (team flashes, marquees, the clock bar). The LED
shows tab has a BuzzLight card to test it (rainbow, armed pulse, clock,
solid color, off). With no Hive for 60 s, BuzzLight plays the Christmas
shows on its own. More: [buzzlight.md](buzzlight.md).

---

## 10. Sleep and power saving

| Feature | What happens | Wakes on |
| --- | --- | --- |
| **No Hive for 10 min** | On battery or a plain charger (not a computer's USB) the controller sleeps at about 0.5 mA. It checks for the Hive every 2 minutes for up to 4 hours. | Its button, or the Hive coming back (within about 2 min) |
| **Sleep all** (Monitor tab) | Every idle controller sleeps (one red flash) and keeps sleeping while the Hive says so. About 1.25 mA average, roughly 3 weeks on a full cell. | **Wake all**, the game arming a round, or any one button press (wakes the whole room) |
| **Sleep all after idle** (Setup) | Turns Sleep all on by itself after N minutes with no round, press or game command. 0 = never (default). Saved on the Hive. | as Sleep all |
| **Low battery** | Shuts down at 3.35 V (section 3). | Button only |

A controller with a computer on its USB never sleeps, so bench work and
flashing are not affected. After Wake all, controllers are back within
about 2 minutes (usually under a minute).

BuzzTouch dims its screen after the sleep time (default 2 min) and turns
it off 15 s later; a touch wakes it without pressing anything.

---

## 11. Firmware updates

All updates go **over the air** through the Bridge and Hive; USB
flashing is the fallback. Nothing installs during a round: the Hive and
Bridge refuse, and an update in progress pauses while a round is open.

### 11.1 From the console (stable releases)

Bridge tab → **Updates** → **Check for updates**. The page (on your
phone or laptop, which needs internet) fetches the list of stable
releases and shows each part's version against it. Then:

| Button | Updates | Time |
| --- | --- | --- |
| **Install** (Bridge row) | the Bridge itself | under a minute |
| **Install Hive** | the Hive, through the Bridge's wire | about 7–8 minutes |
| **Update controllers** | every controller at once, by radio from the Hive | about 7–8 minutes to stage on the Hive, about a minute to send by radio, then activate |
| **BuzzLight**, **BuzzTouch** rows | that device, by radio | like the controllers |

Each tap needs a second tap to confirm. Keep the page open and on screen;
if the phone locks, the upload pauses and carries on when you come back.

**Releases** are published by pushing a `v*` tag (GitHub Release plus
the manifest on GitHub Pages). Builds newer than the last tag do not show
up there: push a tag first, or use 11.2.

### 11.2 A build from a laptop

- **Bridge:** build (`pio run -e hive_bridge_c3` for #15), then Bridge
  tab → **Firmware** → pick `.pio/build/<env>/firmware.bin` → **Install**.
- **Hive, controllers, BuzzLight, BuzzTouch:** the image is staged on
  the Hive (`ota_begin` with `"for":"controller"` / `"buzzlight"` /
  `"buzztouch"`), sent with `{"buzzair":"ota_ctl","action":"start"}`,
  and installed with `"action":"activate"`. The steps and commands are
  in [controller-ota.md](controller-ota.md).

### 11.3 Safety built in

- Every image is checked before install: chip, board marker and SHA-256.
  The wrong kind (a Hive image sent to a controller, a C3 image to an
  S3) is refused with nothing changed.
- A new image is on trial for its first minute. Three crashes in that
  minute and the device goes back to its old firmware by itself.
- A controller below 3.5 V refuses an update. Charge it first.
- An interrupted update leaves the old firmware running.

### 11.4 USB flashing (fallback)

```bash
pio run -t upload -e controller_s3 --upload-port COMx    # S3 controller
pio run -t upload -e buzzair_hive  --upload-port COMx    # Hive (XIAO C3)
pio run -t upload -e hive_bridge_c3 --upload-port COMx   # Bridge (XIAO C3)
```

- Use a USB **data** cable; a charge-only cable never shows a port.
- **After a radio update, a plain USB flash may not take**: the board
  keeps booting the other app slot. Erase the OTA data (or write both
  slots) when flashing a board that was last updated by radio.
- Upload fails with "No serial data received": hold BOOT, tap RST,
  release BOOT, upload again. Silent after flashing: press RST.
- The XIAO C5 needs BOOT + RST for every USB flash.

More: [operations.md](operations.md#flashing-and-maintenance).

---

## 12. Troubleshooting

| Symptom | Likely cause | What to do |
| --- | --- | --- |
| Controller blinks amber and never settles | Hive off, out of range, or on a channel it can't hear | Check the Hive is powered; move closer; power-cycle the controller |
| Controller dark, button does nothing | Flat battery (cutoff) or asleep | Press the button; if still dark, charge, then press the button |
| Controller blinks out of step with the rest | Lost the Hive | As above; if it persists, check its signal on the Controller tab |
| Wrong number on the host screen | Wrong label | Setup → Renumber |
| Tile says WEAK | Signal below −78 dBm | Move the Hive higher or closer; keep metal and bodies out of the path |
| Tile says LOST or DROPS | Presses needed resends or one was lost | Setup → Scan and pick (auto) between rounds; run a soak |
| Tile says REBOOTED | Restarted in the last 5 min | Check the reset reason on the Controller tab: `brownout` means a weak battery or diode |
| Tile says HOT | Chip above 95 °C | S3s run 70–95 °C on USB; a board well above the rest is suspect |
| Game shows "no bridge" / buzzers dead | Relay link down | Bridge tab → VPS relay: connected? Venue internet up? Relay running on the server? |
| `buzzair.local` won't open | Phone or network doesn't do `.local` | Use the IP from the router's client list |
| Console says the Hive is not connected | Wire between Hive and Bridge, or Hive link set to USB | Bridge tab → Hive link should be the wire; reseat the pair's wiring |
| Console froze on a phone | Another device took the live page, or the phone locked | Tap **Use here**; keep the screen on |
| Update refused | Round open, battery under 3.5 V, or wrong image | End the round; charge; check the image |
| Controller won't update by radio at all | Older than 0.18.0 | Flash it once over USB |
| BuzzTouch says "Hive update needed" | Hive older than 1.3.0 | Update the Hive |
| Presses during a server outage missing | By design: nothing is buffered | Restart the server; nothing to do on BuzzAir |

---

## 13. Maintenance and bench checks

- **After any firmware change:** run the integrity suite with the Hive
  on a laptop's USB, `python tools/integrity_suite.py COMx` (about
  6 min; must pass 11 / 11). [integrity-tests.md](integrity-tests.md).
- **Health from a laptop:** `python tools/buzzair_cli.py COMx status`.
  Hive counters `rx_drops`, `hello_drops`, `serial_short` and
  `diag_skipped` should all be 0. `clear_stats` zeroes everything.
- **Battery run-down test:** `tools/fleet_battery_log.py` logs every
  controller's battery from the Hive's USB port
  ([battery-test.md](battery-test.md)).
- **Current draw:** the AirMeter and `tools/power_matrix.py`
  ([power-meter.md](power-meter.md)).
- **Laptop console** (no Bridge): `py tools/buzzair_console.py COMx`
  opens the same console at `http://localhost:8765` with the Hive on
  USB. One program per port: stop it before running the CLI or the
  suite.
- **New S3 controller:** fit the Schottky diode (section 3), flash once
  over USB, number it, and check the press and the LED before it goes
  in a housing. Retrofit steps: [operations.md](operations.md#retrofit-per-controller-one-time).
- **Never power two Hives at once**: controllers would split between
  them.

---

## 14. Reference

| Item | Value |
| --- | --- |
| Fairness window | 15 ms |
| Radio | ESP-NOW, channel 1, 6 or 11 (auto), presses at 6 Mbps (changeable on the console, Setup), 1 Mbps from the 3rd try |
| Hive beacon | every 500 ms; carries game state, clock, sleep flag |
| Controller "stale" / "offline" | 12 s / 30 s without a hello |
| No-Hive sleep | 10 min; rechecks every 2 min for up to 4 h |
| Low-battery cutoff | 3.35 V; radio updates need 3.5 V |
| Console | `http://buzzair.local`, setup network `HiveBridge-xxxxxx` at `192.168.4.1` |
| Relay | `ws://<server>:3003/ws/hive` with a token |

| PlatformIO env | Board | Role |
| --- | --- | --- |
| `controller_s3` | ESP32-S3 SuperMini | controller |
| `controller` | ESP32-C3 boards (C3 SuperMini, XIAO C3) | test controller |
| `controller_c5` | XIAO ESP32-C5 | test controller |
| `buzzair_hive` | XIAO ESP32-C3 | Hive |
| `hive_bridge_c3` | XIAO ESP32-C3 | Bridge (wired to the Hive) |
| `buzzlight` | Apollo MLED-1 | BuzzLight |
| `buzztouch_c5` | FireBeetle 2 ESP32-C5 + touch | BuzzTouch |

Deeper documents: [console.md](console.md) ·
[buzzair-hive.md](buzzair-hive.md) (every command) ·
[hive-bridge.md](hive-bridge.md) · [controller-ota.md](controller-ota.md) ·
[buzzlight.md](buzzlight.md) · [buzztouch.md](buzztouch.md) ·
[radio-reliability.md](radio-reliability.md) ·
[operations.md](operations.md) · [roadmap.md](roadmap.md) ·
[hardware/](../hardware/README.md)
