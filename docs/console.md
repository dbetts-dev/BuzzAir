# BuzzAir Console

A live web page for BuzzAirHive, run from a laptop. It shows every
controller's health, sets up the radio and the controller numbers, runs
the bench tests and the LED shows, and has a raw console for every
serial line. Every control sends one of the `{"buzzair":…}` commands in
[buzzair-hive.md](buzzair-hive.md); nothing new is needed on
BuzzAirHive or on Brian's side.

![The Monitor screen: 14 controllers alive on channel 1](images/console-monitor.png)

On a laptop it is for bench and setup. On show day Brian's Pi owns
BuzzAirHive's port; to run the console alongside his game, use the
bridge mode on the Pi ([pi-bridge.md](pi-bridge.md)).

## Start it

Needs Python 3 and pyserial (`py -m pip install pyserial`), the same as
the CLI. From the repo folder in PowerShell:

```
py tools\buzzair_console.py COM18
```

It prints `BuzzAir Console on http://localhost:8765 (serial COM18)` and
opens the page in your browser. **Ctrl+C** in the terminal stops it.

| Option | Use |
| --- | --- |
| `COM18` | BuzzAirHive's port (on Linux, `/dev/ttyACM0`) |
| `--http-port 8800` | another web port, if 8765 is taken |
| `--no-browser` | don't open the browser |
| `--tags FILE` | another housing-tags file (default `tools/console_tags.json`) |
| `--lock` | read-only: only status, labels and stopping a test or show |
| `--listen ADDR` | address for the page (default 127.0.0.1; `0.0.0.0` serves the LAN) |
| `--game-port PATH` | bridge on the Pi: virtual serial port for the game (Linux) |
| `--game-tcp PORT` | bridge test on any OS: the game connects to 127.0.0.1:PORT |

Good to know:

- **One program per port.** While the console runs, `buzzair_cli.py`,
  `integrity_suite.py` and serial monitors can't open COM18. Stop the
  console first (Ctrl+C).
- **It doesn't reset BuzzAirHive** when it opens the port (DTR and RTS
  stay low). If USB drops, it reopens the port every 2 s by itself; the
  top-right chip shows `HIVE PORT NOT OPEN` meanwhile.
- **This laptop only by default:** the page listens on 127.0.0.1, so
  other machines on the network can't reach it.
- Reloading the page is safe: the server keeps the last 5000 lines and
  replays them, then carries on live.

## Press sound

Tick **Beep** (top right) to hear every `controllerId` line, from the
BOOT button or the wired button; **Say number** speaks the controller
and its sticker. Both are remembered. After a reload, click the page
once so the browser allows sound. Quiet during bench tests.

## Phones and tablets

The page works on an iPhone and an Android tablet (checked Dec 12, 2026
at 393 px and 800 px wide). On a phone the brand row scrolls away and
the tabs and status chips stay at the top, Monitor shows the controller
tiles before the Hive and Bridge cards, and Setup lists each number as a
card with Identify, Renumber and Forget. On its side a phone's header
scrolls away completely.

- Turn Auto-Lock off (iPhone) or Stay awake on (Android) on the show
  device. Over plain HTTP the page cannot keep the screen on, and a
  locked phone drops the live feed. When it comes back the page says
  "Reconnected"; the Hive Bridge only resends a few recent lines, so
  presses made while it was locked may be missing from the feed.
- On iPhone the silent switch can mute **Beep**.
- While a round is in play, or the console is read-only, setup, tests
  and shows are greyed out with a banner saying why. Stop buttons
  stay live.
- The Hive Bridge serves one live page: opening it on the phone takes
  it from the tablet (**Use here** takes it back).
- The brand fonts come from Google when there is internet. Without it
  the page uses the system font and does not wait for them.

## The screens

The Monitor tab has a card for the Hive (number, firmware, uptime,
channel, MAC), and one for the Hive Bridge when it serves the page.

The header chips show the link (`HIVE #13 · fw …`: the number is the
Hive board's own, from its tag), the channel and mode,
and a running test, show or numbering.

### Monitor

The show-day view of the fleet. With **Refresh every 3 s** ticked it
asks for `status` every 3 s while this screen, Setup or Controller is
open (not during a test).

- **Cards:** controllers alive and `ready`, channel with auto/fixed and
  the boot scan's choice, press rate and round, and the USB link's
  loss counters (`serial_short`, `rx_drops`, `hello_drops`,
  `diag_skipped`; all should stay 0).
- **Tiles 1–20:** health (ALIVE / STALE / OFFLINE), housing tag, fw,
  signal bar and dBm, chip temperature, seconds since last heard.
  Click a tile for its detail.
- **Last fairness window:** every press in the latest window, first
  one in green, the gap from the first, how long the radio held it,
  and press → USB line time.
- **Live lines:** presses and replies, newest first (no `status`).
- **Identify all:** each controller blinks its own number for 30 s
  (`show count`). **Clear stats** zeroes every counter on BuzzAirHive.

### Setup

- **Radio:** current channel and mode, the boot scan's interference
  per channel (1 / 6 / 11).
  - **Scan and pick (auto):** scans now, moves to the quietest of 1 / 6
    / 11, and scans again at every boot.
  - **Fix on channel N:** stays on N, no boot scans, until you pick auto
    again.
  - **Survey networks:** lists nearby Wi-Fi with channel and signal,
    and the channel it recommends.
  - Scan and survey take the radio off air for ~3 s: setup only.
  - **Press rate:** 6 Mbps is the default. 1 reaches farthest but carries
    few presses at once; 12 carries the 5 ms burst test. Saved on the Hive.
- **Controller numbers:** each number's MAC, housing tag, health and
  signal.
  - **Housing:** type the sticker (`#30`) and click away; it is saved
    in `tools/console_tags.json` on this laptop.
  - **Identify:** that controller blinks its number for 20 s.
  - **Renumber:** gives it another number; a controller that had that
    number loses it and takes the lowest free one when next heard.
  - **Forget:** frees the number. **Clear all** forgets every number.
- **Number by pressing:** the quick way to number a new batch. Click
  it, enter the first number to give out, then press each controller's
  button in the order they stand in the row: each press takes the next
  number. Click **Done** when finished. A controller pressed twice keeps
  its first number.

### Controller

Everything `status` reports for one controller (pick it in the list or
click its tile), in plain words: signal, channel, packet rate, HELLOs
lost, presses, lost, duplicates, retries, late-press corrections,
round, temperature, battery (once battery sense exists), reboots and
reset reason. A warning shows below −80 dBm. The signal chart builds up
from the status polls while the page is open, and the last presses it
made show their place in each fairness window. Identify, Renumber and
Forget work as on Setup.

### Tests

Bench only: while a test runs, no `controllerId` lines go out and
real presses are ignored. Each form shows the exact command it sends.

- **Soak:** every alive controller sends N presses at an interval.
  Results per controller: sent, received, **lost** (must be 0), retries,
  how long presses were held, signal.
- **Tie:** controllers fire in random order a fixed gap apart (µs);
  optionally only the listed numbers. Results: correct / complete,
  wrong, incomplete, average and worst timing error, plus any round
  worth a look.
- **e2e** sends the test presses through the real game path too (what
  the integrity suite uses).
- **Stop test** ends either early and reports what it has.

### LED shows

Light shows on the controllers, all in step. Only while the game is
idle: BuzzAirHive refuses to start one otherwise, and arming a round,
a test or a channel change stops it.

1. Pick an effect (demo runs ten of them in turn).
2. Options, all optional: length, cycle time, your own color,
   brightness, demo step.
3. **Row order:** the numbers in the order they stand, so waves and
   chases run along the row. **Order by housing tag** fills it from the
   tags (#30, #31, … in order). Blank means every alive controller by
   number.
4. **Start**. **Stop show** returns the lights to the game.

**Now playing** shows the show, the current demo step and the time
left. Run **sync** to measure the timing: every flash, each controller
reports when it lit, and **Sync check** shows the median and worst
spread and how late each controller was on the last flash (about 1 ms
is normal).

### Console

Every line on the serial link: → laptop to BuzzAirHive, ← BuzzAirHive
to laptop, ⇒ from the game (bridge mode), • the console's own notes.

- **Template** fills the send box with any command; edit it and press
  **Send** or Enter. Judge messages can be sent too, to try the game
  path without the tablet.
- **Filters:** game, buzzair, status (off by default: it repeats every
  3 s), window, other (controller logs, boot text).
- **Pause** freezes the view; **Save log** downloads every line kept.
- **Last reply** shows the newest `buzzair` reply, formatted.

## Housing tags

`tools/console_tags.json` maps each MAC to the sticker on its board,
Hive boards (#13, #14) included. The console reads the Hive's MAC from
its USB port:

```json
{
 "90:DA:72:73:64:B8": "#30",
 "30:ED:A0:5B:6B:78": "#23"
}
```

Edit it in the Setup screen or by hand. BuzzAirHive doesn't know the
stickers: only MACs and numbers. To check a sticker against a MAC,
**Identify** the number and see which board blinks.

## How it works

`tools/buzzair_console.py` (Python standard library plus pyserial)
owns the serial port and serves `tools/buzzair_console.html`, one page
with no other files. The page gets every line live over server-sent
events (`GET /events`) and sends commands with `POST /send` (one JSON
line; anything else is refused). Edits to the page take effect on
reload; edits to the script need a restart.
