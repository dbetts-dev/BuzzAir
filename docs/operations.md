# BuzzAir 🐝 — Operations

Charge, set up, play, and keep the fleet healthy. Nothing about
playing a round involves cables or pairing; the fiddly work happens
once, at load-in. Commands are in `buzzair-hive.md`; steps marked
*(open item)* are not built yet.

## The fleet and its numbers

Each controller's number is a fixed label `"1"`–`"20"` per MAC,
stored in BuzzAirHive's NVS (namespace `airbuzz`, kept from the old name). It survives reset
and reflash. Brian's game maps numbers to players in roster order, so
**the number printed on each housing must match its label**.

- A new MAC gets the lowest free number on its first HELLO or press.
  For a show, set every number on purpose with `set_label` instead.
- Board numbers (#13, #30, …) are the owner's inventory stickers
  (`BOARD_INVENTORY.md` in `dbettinger/ha_config`; the S3s #30–39 are
  not in it yet). Controller numbers are what players see.
- The S3s are controllers `"1"`–`"10"` in board order. Production
  controllers are S3s only (Dec 9, 2026); 10 more are on order. When
  they arrive, free `"11"`–`"14"` from the C3 bench boards (`forget`)
  so the new S3s take `"11"`–`"20"`. Plug them in one at a time, in
  their physical row, so the numbers follow the row.

### BuzzAir Console (laptop)

`py tools/buzzair_console.py COM18` opens a live web page on
http://localhost:8765 (this laptop only): Monitor (fleet tiles,
fairness windows, live lines), Setup (channel, survey, rate, numbers,
**number by pressing**: press each button in row order and each takes
the next number), Controller detail, Tests (soak, tie), LED shows and a
raw Console. Every control sends a `buzzair` line from
`buzzair-hive.md`. It holds the port, so stop it before running the
CLI or the integrity suite. Housing tags (#30…) per MAC are kept in
`tools/console_tags.json`; BuzzAirHive only knows MACs and numbers.
On a laptop it is for bench and setup; on show day Brian's Pi owns the
port (bridge for running both: [pi-bridge.md](pi-bridge.md), not yet
installed). How to use each screen: [console.md](console.md).

### Bench boards (Dec 7, 2026)

> Historical. The fleet has changed since (#30 and the C3 SuperMinis
> retired, XIAO test controllers added); the current table is in the
> [operating manual](manual.md#8-controller-numbers).

| Board | MAC | Firmware | Controller | Port (Dave's laptop) |
| --- | --- | --- | --- | --- |
| 13 (XIAO C3, A-01 antenna) | `AC:27:6E:FA:B8:CC` | `buzzair_hive` 0.12.0 | BuzzAirHive | COM18 |
| 14 (XIAO C3, whip antenna) | `AC:27:6E:FA:B4:9C` | `buzzair_hive` 0.13.0 | spare Hive, kept unplugged | COM16 |
| 30 (S3 SuperMini) | `90:DA:72:73:64:B8` | `controller_s3` 0.13.0 | `"1"` | COM17 |
| 31 | `D4:05:92:49:8F:34` | `controller_s3` 0.13.0 | `"2"` | COM19 |
| 32 | `90:DA:72:73:5C:E4` | `controller_s3` 0.12.0 | `"3"` | COM27 |
| 33 | `90:DA:72:73:5D:F4` | `controller_s3` 0.12.0 | `"4"` | COM26 |
| 34 | `90:DA:72:73:6B:A8` | `controller_s3` 0.12.0 | `"5"` | COM25 |
| 35 | `90:DA:72:73:4C:9C` | `controller_s3` 0.12.0 | `"6"` | COM24 |
| 36 | `90:DA:72:74:0D:30` | `controller_s3` 0.12.0 | `"7"` — weak receiver, replace before a show | COM21 |
| 37 | `D4:05:92:49:8D:68` | `controller_s3` 0.12.0 | `"8"` | COM20 |
| 38 | `90:DA:72:74:13:F0` | `controller_s3` 0.12.0 | `"9"` | COM23 |
| 39 | `90:DA:72:73:A1:20` | `controller_s3` 0.12.0 | `"10"` | COM22 |
| 23 (C3 HW-466AB) | `30:ED:A0:5B:6B:78` | `controller` 0.12.0 | `"11"` | COM12 |
| 24 | `48:F6:EE:16:A0:88` | `controller` 0.12.0 | `"12"` | COM13 |
| 25 | `48:F6:EE:16:9F:4C` | `controller` 0.12.0 | `"13"` | COM14 |
| 26 | `48:F6:EE:16:98:9C` | `controller` 0.12.0 | `"14"` | COM15 |

BuzzAirHive is on **channel 1** (the home router is on 6) at press
rate **12 Mbps**, in auto channel mode (its boot scan keeps 1: 1 and
11 read about −82 dBm, 6 about −42). Board 14 is the spare Hive: on Dec 10 it ran all 14 controllers with 0
of 42 000 presses lost in the soak, so the Dec 5 ack fault did not
recur. Its controller numbers were copied from board 13 that day.
**Never power both Hives at once** (`roadmap.md`).
Windows keeps each board's COM number (keyed by its MAC) whichever
USB port or hub it is on.

### Moving BuzzAirHive to another board

A new Hive board starts with empty NVS: auto channel (it scans at
its first boot), rate 12, and numbers handed out in the order it hears
controllers. Re-apply:

1. `{"buzzair":"clear_labels"}`, then one `set_label` per MAC from the
   table above.
2. `set_rate` if not 12.
3. `set_channel` last, on its own line, after the others have
   settled — only if you want a fixed channel.

## Phase 1 — Charge (before the show)

- Power switch ON (required to charge), plug in USB-C. The LED shows
  the charging state, then full *(open item: charge display)*.
- Power shows through the light pipe (the RGB LED): a dead controller
  is obvious on a glance down the row. The board has no power LED; its
  blue LED lights while charging.
- 700 mAh charges at 100 mA in ~7 h, at 300 mA in ~2.3 h plus CV
  taper.
- Between shows: switch controllers off for storage (roadmap R1
  removes the switch).

## Phase 2 — Set up (at load-in, once)

1. Plug BuzzAirHive into the venue Pi's USB (where the Buzz Pico
   went) and start Brian's server as usual (`HARDWARE_INPUT=1`,
   `PICO_PORT` = BuzzAirHive's port, e.g. `/dev/ttyACM0`).
   BuzzAirHive prints `{"buzzair":"ready",…}` at boot; Brian's server
   ignores it.
2. Channel: BuzzAirHive picks one itself at every boot (auto mode,
   the default) — the quietest of 1, 6 and 11, moving only for a
   clear gain. Check its choice in `status` (`channel`, `boot_scan`).
   To choose by hand: `survey` lists the venue's Wi-Fi per channel,
   `channel N` fixes it (no more boot scans), `channel auto` goes
   back to auto. A busy channel
   delays presses inside the radio, which hurts fairness
   (`radio-reliability.md`).
3. Power the controllers. They find BuzzAirHive's channel from its
   beacon (every 500 ms), at boot and whenever beacons stop. No
   setup on the controllers.
4. Check numbers: `labels` lists MAC → number; fix any with
   `set_label`.
5. Walk test: arm from Brian's tablet, press each controller once,
   and check the tablet shows the number on its housing. A wrong
   number is a wrong label, not a firmware fault.
6. Pre-show check: `status` shows every controller `alive` and
   `"ready": true`. Optionally a short soak
   (`python tools/buzzair_cli.py PORT soak --count 200`) to confirm 0
   lost on the chosen channel. Tests are for setup only — never
   during the show.

## Phase 3 — Play

Nothing changes for the operator: Brian's tablet runs the game as it
does with the wired Pico. Behind it:

1. Brian's judge arms a window; eligible controllers light solid,
   locked-out ones slow-blink.
2. Presses go to the Pi as `{"controllerId":"N"}`, earliest first
   after the 15 ms fairness window. The judge accepts the first;
   the winner fast-blinks and the rest go dark.
3. Presses during a locked window (clock votes) are forwarded too;
   Brian's server routes them. `RESET` returns everyone to idle.

Controller LEDs:

| State | S3 (RGB, brightness 40/255 since fw 1.4.0) | C3 (blue only) |
| --- | --- | --- |
| Idle | slow-blink blue | slow blink |
| Armed | solid white | solid |
| Armed, but locked out of this window | slow-blink blue (same as idle) | slow blink |
| Winner | fast-blink green | fast blink |
| Someone else won | off | off |
| Idle, LED show running (laptop, not in a game) | the show's effect | its brightness |
| Hive lost, searching (fw 1.4.3) | amber double blink every 2 s | double blink |
| Hive lost, sleeping within a minute (battery only) | red blink every second | blink every second |
| Going to sleep (10 min with no Hive, on battery) | three quick red flashes, then dark | — |
| Going to sleep (Sleep all, fw 1.7.0) | one red flash, then dark | — |

On battery, a controller that hears no Hive for 10 minutes sleeps
(fw 1.4.0) at about 0.4 mA; BOOT or the GPIO4 game button wakes it.
Since fw 1.6.0 this also happens on a plain charger, but not with a
computer on its USB. Asleep, it wakes every 2 minutes for about a
second to listen for the Hive, for up to 4 hours.

**Sleep all (Hive and controllers fw 1.7.0).** The console's Monitor
tab has a **Sleep all** button. While it is on, the Hive's beacon
carries a nap flag, and every idle controller goes into deep sleep
(one red flash). Each one wakes every 2 minutes, sees the flag still
set, and goes back to sleep. This keeps going for as long as the Hive
is heard, with no 4-hour limit. Any of these ends the nap:

- **Wake all** on the console (controllers are back within 2 minutes)
- the game arming a round
- a press, or a controller woken by its button: one button press wakes
  the whole room

On the Setup tab, **Sleep all after idle** turns the nap on by itself
after that many minutes with no round, press or game command (0 means
never, the default, and the setting is saved on the Hive). A controller
with a computer on its USB never naps, so bench work and flashing are
not affected.

**Radio rest (Hive and controllers fw 1.9.0, on by default).** Between
rounds an idle controller turns its radio off and light-sleeps, waking
just before each of the Hive's beacons (every 0.5 s) to listen, and for
each LED blink. Nothing looks different: the slow blink keeps going.
What changes:
- Arming reaches a resting controller at the next beacon, so up to
  0.5 s after the host arms, instead of at once.
- A press wakes it at once and goes out as soon as the radio is up
  (a few ms), carrying its true press time as always.
- After a press or any game change it stays fully awake for 5 s, and
  during a round (armed or locked) it never rests.
- The Hive allows rest only while the game is reset with no round,
  show, test or firmware update on. Setup tab: **Radio rest between
  rounds** turns it off for the whole room (saved on the Hive).
- A controller with a computer on its USB never rests.
- The Controller page shows each one's share of time with the radio
  off, and its longest radio restart.

Blinks are in step on every controller, whenever each was powered on
(fw 0.12.0): they run on BuzzAirHive's clock, sent in every beacon. A
controller that cannot hear the Hive blinks on its own clock, so one
out of step with the rest has lost the Hive. The colors are
placeholders until Brian's game sends its own (see `roadmap.md`, R2). Any game state other than idle ends a show at
once, so a show can never hide who is armed or who won.

## Failure modes

| If this happens | System behavior | Operator action |
| --- | --- | --- |
| A controller is low on battery | Nothing reported yet *(open item: battery sense)* | Swap in a spare; charge it later |
| A controller dies mid-round | The round continues for the rest | Put a spare module in the housing and give it the same number with `set_label` |
| A press is not acknowledged | The controller resends (12 Mbps, then 1 Mbps from the 3rd attempt); BuzzAirHive drops repeats and counts any truly lost press (`lost`) | None; if `lost` or `tx_slow` climbs, survey and move channel |
| A controller goes quiet | `health` line (stale at 12 s, offline at 30 s); `ready` goes false | Check power and range; swap in a spare |
| A state change to controllers is lost | The state is in every beacon (3× on a change, then every 500 ms); the controller catches up | None |
| A controller reboots mid-round | It rescans, then takes the current state from the next beacon | None |
| Brian's server dies mid-round | BuzzAirHive keeps running; presses during the outage are lost (no buffering) | Restart Brian's server; BuzzAirHive needs no action unless its USB stalled |
| BuzzAirHive USB stalls (seen on Windows after force-killing the program holding the port) | No presses reach the Pi | Tap RST on BuzzAirHive *(real-Pi test pending)* |
| Disputed finish | BuzzAirHive prints an `{"buzzair":"window",…}` line per window with every press and its delta | Brian's server ignores these lines today *(open item: log them on the Pi)* |

## Retrofit, per controller (one time)

1. Bench test first: flashed, numbered, press checked.
2. Open the housing, disconnect the RJ45 lead.
3. Wire the module to the existing button: 2 wires to GPIO4 + GND,
   through-hole or connector joints only (controller fw 1.2.0 or
   later; [where the pads are](images/controller-gpio4-button.png)).
4. Battery: red wire → power switch → B+ pad, black → B-.
5. Seat the light pipe over the RGB LED (GPIO48), line up a
   pinhole over the blue charge LED, close the housing.
6. Switch ON, plug in USB-C, check the charge LED, then a final arm
   and press test in the closed housing.

Controllers are updated over USB; no OTA on show day.

## Flashing and maintenance

Build and flash with PlatformIO (Arduino core 4.0); `pio` is on
`PATH` on Dave's machine.

```bash
pio run -t upload -e controller_s3 --upload-port COMx   # S3 controllers
pio run -t upload -e controller    --upload-port COMx   # C3 controllers
pio run -t upload -e buzzair_hive  --upload-port COM18  # BuzzAirHive
```

- Every board has native USB only (`303A:1001`); the USB serial
  number is the MAC, so a port can be matched to a board.
- **Use a USB data cable.** A board on a charge-only cable powers up
  but never appears as a port — nothing can reach it.
- After a Hive reflash, wait ~25 s for every controller to report
  in before running tests.
- `platformio.ini` resets with `watchdog-reset` after upload (the
  default RTS reset left boards in the ROM bootloader). To restart
  a running board by hand:
  `python -m esptool --port COMx --before default-reset --after watchdog-reset chip-id`.
- Flashing with esptool directly (e.g. to follow boards by MAC while
  COM ports move) needs `--flash-mode dio`. A `qio` image header
  leaves the S3 in a watchdog boot loop (`ets_loader.c 79`).
- New S3s ship with firmware that boot-loops, so they drop off USB
  every 2–3 s until flashed.
- A board silent after flashing is usually in download mode — press
  RST. If an upload fails with "No serial data received": hold BOOT,
  tap RST, release BOOT, upload again.
- Force-killing a program that holds a COM port can stall the
  board's USB until RST. Close ports cleanly. Tools here open ports
  with DTR/RTS low, so they never reset the board.
- On native USB the boot log is lost unless the monitor is open
  before reset — press RST *after* opening it. RST and BOOT sit side
  by side on the SuperMini.

### LED shows (bench and demo)

Not during a game: arming stops a show, and BuzzAirHive will not start
one while the game is armed. Run from the laptop (BuzzAirHive on USB):

```
python tools/buzzair_cli.py COM18 show demo                     # 2 min, every effect
python tools/buzzair_cli.py COM18 show wave --secs 30
python tools/buzzair_cli.py COM18 show bounce --color FF0080 --period-ms 1500
python tools/buzzair_cli.py COM18 show count                    # each blinks its number
python tools/buzzair_cli.py COM18 show sync --secs 30           # measure the sync
python tools/buzzair_cli.py COM18 show stop
```

`--ids 1,2,3,…` limits a show to those controllers, in that order:
list them in their physical row so wave, chase, bounce and fill move
along it. The S3s show colors; the C3 bench boards have one blue LED
and show brightness only, so leave them out (`--ids 1,2,…,10`).

During a show BuzzAirHive broadcasts the show time 4× a second; each
controller works out its own color from it and its position. The
controllers never talk to each other, and no animation frames go over
the radio (well under 1 % of airtime). A button press during a show
still goes to the Pi, and adds a pulse along the row. The `sync`
effect measures how far apart the flashes are: about 1–1.5 ms
(median) on the 10 S3s, Dec 9. All commands: `buzzair-hive.md`,
"LED shows".

### Health checks

`python tools/buzzair_cli.py COM18 status` — per controller: `health`,
`rssi`, `lost`, `tx_drops`, `tx_slow`, `hellos_lost`, `reboots`, `fw`,
`press_mbps`, `fixes`, `temp_c` (chip temperature; a board well
above the rest is suspect), `reset_reason` (`brownout` = battery ran
low). Hive counters `rx_drops`, `hello_drops`, `serial_short`
and `diag_skipped` should all be 0. `clear_stats` zeroes everything
before a measurement. Field meanings: `radio-reliability.md`.

Each controller prints a `[slow]` line on its USB port for any press
send over 2 ms (seq, tie round, ack time); handy with every board on
USB.

The integrity suite (`python tools/integrity_suite.py COM18`, ~6 min)
is the full regression check after any firmware change
(`integrity-tests.md`).
