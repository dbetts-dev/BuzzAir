# BuzzAirHive — protocol and commands

BuzzAirHive replaces Brian's Buzz Pico on the venue Pi's USB. It
speaks the Pico's USB-serial JSON-lines protocol exactly
(`pico/buzz_pico/main.py` and `server/src/shared/buzzer/inputs/hardwareInput.ts`
in `brianncunningham/game-show` @ `0dc27d3`), so **nothing changes on
Brian's side**. Source: `src/buzzair_hive/main.cpp`; PlatformIO env
`buzzair_hive`. 115200 baud, one JSON object per line.

## The game protocol (what Brian's Pi uses)

**Up (BuzzAirHive → Pi):**

| Line | When |
| --- | --- |
| `{"controllerId":"N"}` | one per press, `N` = `"1"`–`"20"`, earliest first within the fairness window |
| `{"event":"CLOCK_EXPIRED"}` | a clock started by `CLOCK_START` (or `LED_EFFECT` `clock`) ran out |

**Down (Pi → BuzzAirHive):** Brian's judge events
`{type, timestamp, payload}` and flat LED commands `{"event": …}`.

| Message | What BuzzAirHive does |
| --- | --- |
| `WINDOW_STATE` ARMED | eligible controllers solid, those in `failedControllers` slow-blink; presses from `failedControllers` are dropped |
| `WINDOW_STATE` IDLE / WAITING | everyone back to idle |
| `BUZZ_ACCEPTED` | the winner (`controllerId`) fast-blinks, the rest go dark |
| `RESET` | everyone back to idle; clears `failedControllers` |
| `WINDOW_STATE` LOCKED | nothing more (`BUZZ_ACCEPTED` already set the winner) |
| `CLOCK_START` / `CLOCK_STOP`, `LED_EFFECT` `clock` | runs the countdown and sends `CLOCK_EXPIRED` |
| anything else | ignored, never fatal |

Behavior:

- **Fairness:** each press is put on BuzzAirHive's clock (receive time
  − `age_us`) and held 15 ms after the first; then every press in the
  window goes out earliest first. Brian's judge accepts the first line
  it reads, so it agrees with BuzzAir's ranking.
- **Every press is forwarded**, in any judge state (early buzzes, and
  presses while LOCKED, which are clock votes). The beacon sets
  `BEACON_FLAG_FORWARD_ALL`, so controllers send every press.
- **Controller LEDs mirror the judge** (the Pico has no
  per-controller LEDs, so this is new). The state rides in the beacon,
  so a controller that missed a change catches up within 0.5 s
  (`radio-reliability.md`). While the game is idle, a laptop can run
  an LED show on them ("LED shows" below); Brian's Pi never starts
  one.
- **The perimeter strip** (GP20 on the Pico) is not wired here. Since
  fw 0.16.0 the Hive passes the Pi's strip lines on over ESP-NOW to a
  wireless strip (Apollo MLED-1), when one is on the air — see
  `buzzlight.md`.

## Setup and diagnostic commands (`"buzzair"`)

Lines with an `"buzzair"` key, both ways. Brian's parser ignores JSON
that has neither `controllerId` nor `event`, so these are harmless on
the Pi. `tools/buzzair_cli.py` sends the common ones:
`python tools/buzzair_cli.py PORT status|labels|survey|channel N|channel auto|soak|tie|stop|show EFFECT|listen`,
or any line with `raw '<json>'`.

### Numbers (labels)

| Send | Reply |
| --- | --- |
| `{"buzzair":"labels"}` | `{"buzzair":"labels","map":{"1":"90:DA:…",…}}` — number → MAC |
| `{"buzzair":"set_label","mac":"AA:BB:CC:DD:EE:01","id":"3"}` | `{"buzzair":"label","mac":…,"id":"3","why":"set"}`; `error` if the MAC or id (1–20) is bad. The MAC's old number is freed, and a MAC that had `"3"` loses it |
| `{"buzzair":"forget","id":"3"}` | `{"buzzair":"forgot","id":"3"}` — frees the number |
| `{"buzzair":"clear_labels"}` | `{"buzzair":"labels_cleared"}` |

A new MAC gets the lowest free number on its first HELLO or press
(`{"buzzair":"label",…,"why":…}`). With all 20 taken, its presses are
dropped: `{"buzzair":"dropped","mac":…,"reason":"no_free_label"}`.

### Health

`{"buzzair":"status"}` → one `{"buzzair":"status",…}` line:

| Top level | Meaning |
| --- | --- |
| `fw`, `uptime_s`, `channel`, `channel_auto`, `press_rate`, `round` | BuzzAirHive's own state |
| `boot_scan` | auto mode (fw 0.12.0+): the boot scan — `channel_was`, the `channel` it chose, `score_dbm` for 1 / 6 / 11 |
| `ready` | every numbered controller is alive (and there is at least one) |
| `rx_drops`, `hello_drops` | presses / HELLOs lost to a full receive queue |
| `serial_short` | lines cut short on USB — lost to the Pi |
| `uart_junk` | bytes from the Bridge's wire that were no JSON line, ignored (fw 1.9.23). A few after a Bridge restart are normal |
| `diag_skipped` | `window` lines skipped to keep USB room for game lines |
| `controllers` | one entry per number, below |

Per controller: `id`, `mac`, `health` (alive / stale / offline /
unknown), `last_seen_ms`, `rssi`, `press_mbps` (rate of its last
packet), `fw`, `uptime_s`, `channel`, `battery_mv` (`null` until
battery sense exists), `presses`, `dups`, `lost`, `retried`,
`tx_retries`, `tx_drops`, `tx_slow`, `round`, `hellos_lost`,
`reboots`, `fixes`, `fixes_applied`, `temp_c`, `reset_reason`
(`null` for controllers before fw 0.9.0). Meanings:
`radio-reliability.md`.

`{"buzzair":"clear_stats"}` → `{"buzzair":"stats_cleared"}`; zeroes
every counter.

`{"buzzair":"ota_begin","size":N,"sha256":"<64 hex>"}`,
`{"buzzair":"ota_data","off":N,"b64":"<1 KB, base64>"}`,
`{"buzzair":"ota_end"}`, `{"buzzair":"ota_abort"}` (fw 0.17.0+) → each
answers `{"buzzair":"ota","ok":true,"off":N}` or `"ok":false` with an
`error`. Firmware update into the spare slot: refused while a round is
armed or locked, the fairness window is open or a test runs; the image
must match the checksum and carry the Hive's board marker; `ota_end`
installs and restarts, with a 60 s trial and rollback after 3 crashes.
`status` gains `ota` (board, slot, room, trial, busy, note). The
Bridge's Updates card drives this; see `hive-bridge.md`.

Unprompted lines:

| Line | When |
| --- | --- |
| `{"buzzair":"ready","role":"BuzzAirHive","fw":…,"channel_auto":true,"boot_scan":{…},"channel":…,"window_ms":15}` | boot (often before anyone has the port open — `status` repeats `boot_scan`) |
| `{"buzzair":"health","id":"3","state":"stale"}` | a controller changes health |
| `{"buzzair":"window","presses":[{"id","delta_us","age_us","lat_us"},…]}` | after each fairness window: every press, its gap from the first, and press → line latency |
| `{"buzzair":"dropped","id":"1","reason":"failed"}` | a press from a locked-out controller |
| `{"buzzair":"fatal","error":"esp_now_init failed"}` | the radio did not start |

### Radio

| Send | Reply |
| --- | --- |
| `{"buzzair":"survey"}` | `survey_started`, then `{"buzzair":"survey","channel":…,…,"recommend":N}` with each AP's `ssid`, `ch`, `rssi`; the radio is off-air ~3 s |
| `{"buzzair":"set_channel","channel":11}` | `{"buzzair":"channel","channel":11,"channel_auto":false}`; **fixed** on 11 (no scan at boot), stored in NVS; controllers follow within seconds |
| `{"buzzair":"set_channel","channel":"auto"}` | scans now (~3 s off air) and moves to the quietest of 1 / 6 / 11; **auto** from then on (the default): every boot scans again |
| `{"buzzair":"set_channel","channel":11,"keep_mode":true}` | moves without changing auto / fixed (the integrity suite) |

**Auto mode** (fw 0.12.0+, the default): at every boot, before its
first beacon, BuzzAirHive scans (~1.5 s) and moves only if another of
1 / 6 / 11 is at least **6 dB quieter** (4× less interference) than
the stored channel. The margin keeps a Hive that reboots mid-show on
the same channel unless the venue really changed, so the controllers
need not search. The scan counts nearby networks and their signal, not
how busy they are: the walk test and a short soak are still the real
check. Use a fixed channel when the venue gives you one.
| `{"buzzair":"set_rate","mbps":12}` | `{"buzzair":"rate","press_rate":12}`; press PHY rate 1, 2, 11, 6, 9, 12, 18, 24, 36, 48 or 54; stored in NVS, sent in the beacon |

### Test mode (bench only, never on show day)

| Send | Does |
| --- | --- |
| `{"buzzair":"test","mode":"soak","count":500,"interval_ms":40}` | every alive controller sends `count` synthetic presses |
| `{"buzzair":"test","mode":"tie","rounds":100,"spacing_us":1000}` | tie rounds; optional `"ids":["1","5"]` limits them to those controllers |
| `{"buzzair":"test","mode":"stop"}` | ends a test |

Reply `test_started`, then `{"buzzair":"test_result",…}`: per
controller `sent`, `received`, `lost`, `retried`, `max_attempt`,
`age_avg_us`, `age_max_us`, `rssi_avg`, `rssi_min` for soak; `complete`,
`correct`, `wrong`, `incomplete`, `err_avg_us`, `err_max_us` for tie
(plus a `tie_round` line per wrong or incomplete round, and per
right round more than 3 ms off — `"result":"late"` — with `err_us` and
the measured `gap_us`).

While a test runs **no `controllerId` lines are sent**, and real
button presses are not forwarded. With `"e2e":true` the synthetic
presses also go through the real lockout / window / `controllerId`
path (tie rounds then print `tie_fire` with the order first) — for
`tools/integrity_suite.py`.

### LED shows (bench and demo, fw 0.11.0+)

Light shows on the controllers' LEDs, all in step. **Only while the
game is idle:** arming, a winner, a test, a survey or a channel change
stops a show at once, and BuzzAirHive refuses to start one otherwise.
Presses still go to the Pi as usual during a show; a press also sends
a white pulse spreading out from that controller.

| Send | Does |
| --- | --- |
| `{"buzzair":"show","effect":"demo"}` | steps through rainbow, wave, chase, bounce, breathe, sparkle, fire, police, fill and strobe, `step_secs` (8) each |
| `{"buzzair":"show","effect":"wave","secs":60}` | one effect: `rainbow`, `wave`, `chase`, `bounce`, `breathe`, `strobe`, `sparkle`, `fire`, `police`, `fill`, `count`, `sync`, or a Christmas one below |
| `{"buzzair":"show","effect":"christmas"}` | steps through the Christmas shows (candycane, bulbs, twinkle, redgreen, snow, tree), `step_secs` (30) each, `secs` 3600 by default (fw 1.8.0) |
| `{"buzzair":"show","effect":"snow","secs":14400}` | one Christmas show: `candycane`, `bulbs`, `twinkle`, `redgreen`, `snow`, `tree`; `secs` up to 43200 (12 h) for any show |
| `{"buzzair":"show","effect":"stop"}` | ends the show; the LEDs go back to the game state |
| `{"buzzair":"show",...,"strip":false}` | keep the BuzzLight strip dark for this show (it joins a show for all controllers by default; `"strip":true` makes a show for chosen `ids` play on it too) |
| `{"buzzair":"strip","mode":"rainbow"}` | try the BuzzLight strip: `off`, `solid`, `flash` (with `color`), `rainbow`, `armed`, `clock`, `reject`, `test`, `test_stop`; `secs` where it applies. Only while the game is idle; reply `strip_sent`. See `buzzlight.md` |

Options: `secs` (60, demo 120, at most 3600), `period_ms` (one cycle;
each effect has its own default), `color` (`"#RRGGBB"` or `[r,g,b]`;
replaces the effect's own colors where it has one), `brightness`
(1–255, default 120; the game uses 80), `ids` (`["1","2",…]`: only
these controllers, in this order — the physical row; default every
alive controller by number).

- `count` — each controller blinks its own number (a long white blink
  per ten, a short green one per unit): finds a controller on the
  bench.
- `sync` — a white flash every period. Each controller also reports
  the moment it lit as a test press, and BuzzAirHive compares them on
  its own clock: `{"buzzair":"sync","flash":N,"spread_us":…,"late_us":{"1":…}}`
  per flash, totals (`flashes`, `incomplete`, `spread_avg_us`,
  `spread_max_us`) in the final `show_done`.

Replies: `show_started` (`effect`, `show_id`, `controllers`, `secs`),
`show_step` per demo effect, `show_done` with `reason` (`done`,
`stopped`, `game`, `test`, `replaced`, …).

How it stays in step: the controllers share no clock, so every show
packet carries the show time (microseconds since it started, on
BuzzAirHive's clock). One broadcast reaches every controller at the
same instant, so each sets "show start = my time at receive − show
time" and draws the effect from the show time and its position. The
packet repeats every 250 ms; a controller keeps the earliest start it
has seen (a packet can only be late), and drops the show if it hears
nothing for 2 s. Strobe and sync flashes are started on the
microsecond, not at the next pass of the main loop. Details:
`lib/common/packet.h` (`ShowPacket`).

### A wireless game host (fw 1.2.0+)

BuzzTouch (`buzztouch.md`) plays the Pi's part over ESP-NOW: it says
hello (`PKT_HOST_HELLO`) to the Hive's MAC every second, and the two
swap the same JSON lines as USB (`PKT_HOST_LINE`, 236 bytes at most).
While a host is heard (5 s), the Hive copies it every short USB line
except `status` and `window`, sends `{"w":[[id,delta_us],...]}` after
each fairness window, and a roster (`PKT_HOST_ROSTER`: id, health,
RSSI, battery) every 2 s. A line from the host is handled exactly like
one from USB. `status.host` = `mac`, `fw`, `last_seen_ms`, `sent`,
`rx`, `too_big`, `dropped` (`null` if none seen since boot); a
`{"buzzair":"host","mac":…,"fw":…}` line when one appears.

**Host modes (fw 1.3.0):** the hello carries a `mode`: party (0), podium
(1), remote (2) or idle (3); an older hello without it counts as party.
Only a party host's game lines are taken; others are refused and
counted (`status.host.refused`), so a podium or remote screen can't
drive the real game. A podium host also gets the judge's lines from USB
in short form (`type` = `WINDOW_STATE`, `BUZZ_ACCEPTED`, `RESET`,
`CLOCK_START`, `CLOCK_STOP`; payload `windowState`, `isSteal`,
`controllerId`, `durationMs`, `failedControllers`, plus `teamColor`),
retried without `failedControllers` if too long. `status.host.mode`
names the current mode.

## Real serial capture (bench, Dec 4, 2026)

Taken with the first build (`host_pico`, fw 0.4.0). Hive = board 24;
board 25 = `"1"`, board 23 = `"2"`. The laptop played the Pi, sending
Brian's judge messages verbatim. `<` = Hive → Pi, `>` = Pi → Hive.

```
> {"type":"WINDOW_STATE","timestamp":1764806460000,"payload":{"windowId":"ntt-1","windowState":"ARMED","isSteal":false,"earlyBuzzPenalty":false,"failedControllers":[]}}
< {"controllerId":"2"}                       board 23 pressed first
< {"buzzair":"window","presses":[{"id":"2","delta_us":0,"age_us":703}]}
< {"controllerId":"1"}                       board 25, 250 ms later
< {"buzzair":"window","presses":[{"id":"1","delta_us":0,"age_us":451}]}
> {"type":"BUZZ_ACCEPTED","timestamp":1764806520000,"payload":{"windowId":"ntt-1","controllerId":"2","elapsedMs":15100},"teamColor":[0,255,100]}
> {"type":"WINDOW_STATE","timestamp":1764806520001,"payload":{"windowId":"ntt-1","windowState":"LOCKED","isSteal":false,"earlyBuzzPenalty":false,"failedControllers":[]}}
                                             board 23 fast-blinks, board 25 dark
> {"event":"CLOCK_START","durationMs":3000,"segment":"top","mode":"smooth"}
< {"event":"CLOCK_EXPIRED"}                  3.006 s later
< {"controllerId":"1"}                       board 25 pressed while LOCKED (clock vote) — forwarded
> {"type":"WINDOW_STATE",...,"payload":{"windowId":"ntt-2","windowState":"ARMED","isSteal":true,"earlyBuzzPenalty":true,"failedControllers":["1","3",...,"15"]}}
                                             board 23 solid, board 25 slow-blink
< {"buzzair":"dropped","id":"1","reason":"failed"}   board 25 locked out
< {"controllerId":"2"}                       board 23
```

## Bench results (Dec 4, 2026)

| Check | Result |
| --- | --- |
| Press → `{"controllerId":"N"}`, ordered | PASS |
| Judge ARMED / BUZZ_ACCEPTED / LOCKED / RESET / IDLE → controller LEDs | PASS |
| Press while LOCKED forwarded (clock vote) | PASS |
| `failedControllers` lockout | PASS |
| `CLOCK_START` → `CLOCK_EXPIRED` | PASS, 3.006 s for 3000 ms |
| Port open with DTR/RTS asserted (node serialport default) | PASS, no reset |
| 6× clean open/close | PASS, no reset, replies every time |
| Labels persist across Hive RST | PASS |
| Force-killing the program holding the port (Windows) | **USB stopped accepting writes** until RST |

The integrity suite now covers these continuously
(`integrity-tests.md`).

## Open items

1. **Test on a real Pi** with Brian's server: boot, server restart,
   `kill -9` of the server, USB unplug and replug. The force-kill
   stall above is the main risk; if it reproduces on Linux, add
   USB recovery in firmware.
2. The 320-LED strip plan, with Brian (on hold (Dec 8, 2026)).
3. A reboot of the Hive emits ROM boot text on USB; Brian's parser
   logs it as malformed and carries on (as with the Pico's plain-text
   banner).
