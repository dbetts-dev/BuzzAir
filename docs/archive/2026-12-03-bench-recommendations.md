# BuzzAir — Recommendations after the first bench test (Dec 3, 2026)

> Dated bench record. The Dec 3 tests ran on the old Wi-Fi hubs
> (`host_a`, `host_single`), since removed; their fairness and UNLOCK
> logic carried into BuzzAirHost. REST calls below refer to that removed
> API. Current state: `../../README.md`; what happened since:
> `../history.md`.

First real-hardware session: 2x ESP32-C3 SuperMini (board 23 =
controller `30:ED:A0:5B:6B:78`, board 24 = controller
`48:F6:EE:16:A0:88`, later `host_a`, then `host_single`, then
BuzzAirHost), Arduino
core 4.0, flashed and driven from Dave's Windows laptop. Board 25
(controller `48:F6:EE:16:9F:4C`) was added later for the fairness test.

## What the bench test proved

| Test | Result |
| --- | --- |
| Flash + boot both controllers, real MACs, channel scan → ch 6 | PASS (after fixes below) |
| Controller finds host beacon at boot (`host_a` and `host_single`) | PASS, ready ~0.6 s after start |
| HELLO telemetry, `/health`, token required (no token → 401) | PASS |
| ARM → press → 15 ms window → LOCK → winner LED fast-blink | PASS, LOCK ~20 ms after press |
| RESET; selective arm (other MAC only → press ignored locally) | PASS |
| Held-at-ARM ignored; release → fresh press wins | PASS |
| Unplug → stale at 15 s → offline at 30 s → replug → alive | PASS, exact |
| Press after UNLOCK | FAIL at first; fixed in fw 0.3.1, PASS (see 2) |
| Two-controller fairness / ranking (fw 0.3.0, board 25 added) | PASS both orders (see 4) |

## Bugs fixed in this session

- `WiFi.disconnect(true)` in `controller` and `host_a` turned Wi-Fi
  **off** on Arduino core 3.x/4.x (`wifioff=true` → `STA.end()`).
  Effects: MAC read as `00:00:00:00:00:00`, every ESP-NOW send failed
  ("Peer channel is not equal to the home channel"), and the boot
  channel scan could never hear a host. Now `WiFi.disconnect()`.
- Controller left the radio on ch 13 (last scanned) when no beacon
  was found; it now always retunes to the chosen channel.
- Controller MAC is read after `WiFi.mode(WIFI_STA)`.
- Secrets (Wi-Fi SSID/password, AP password, API token) moved to
  gitignored `lib/common/secrets.h`; template `secrets.example.h`.
- Diagnostics kept: controller prints its reset reason at boot;
  `host_single` logs each STA disconnect reason and why the join
  failed (`4WAY_HANDSHAKE_TIMEOUT` = wrong password, in practice).

## Recommendations, in priority order

### 1. Integration with Brian: stay on his current API — the Buzz Pico serial protocol

**Status (Dec 4, 2026): first cut built and bench-tested as
`host_pico` (fw 0.4.0), now BuzzAirHost — see `docs/buzzair-host.md`.** Everything below
except the LED strip is implemented; a real-Pi test is next.

Yes, stay with Brian's current API. For the chosen "Pico-only
replacement" architecture the API that matters is not REST/WS but
the **USB-serial JSON-lines protocol between the Buzz Pico and the
Pi** (`server/src/shared/buzzer/inputs/hardwareInput.ts`,
`pico/buzz_pico/main.py`, game-show `master` @ `0dc27d3`,
re-read Dec 3, 2026). Speaking it exactly means **zero changes on
Brian's side**, and it keeps everything that lives in that adapter
working — notably NTT clock-vote routing, which is why the
`JUDGE_URL` judge swap was ruled out.

What Host-A must do to be a drop-in Buzz Pico:

- **Up (Host-A → Pi):** `{"controllerId":"N"}\n` per press, `N` =
  `"1"`–`"20"`. Also `{"event":"CLOCK_EXPIRED"}\n` if Host-A runs the
  clock countdown (see LED strip below).
- **Down (Pi → Host-A):** judge events `{type, timestamp, payload}`
  (`WINDOW_STATE` with `failedControllers` instead of
  `eligibleControllers`, `BUZZ_ACCEPTED` + `teamColor`, `BUZZ_REJECTED`,
  `RESET`) and flat LED commands `{"event": …}` (`CLOCK_START/STOP`,
  `LED_EFFECT`, `LED_TEST`, `LED_PIXEL`). Unknown lines must be ignored,
  never fatal.
- **IDs:** MAC → `"1"`–`"20"` is a **fixed physical label**, exactly
  like GP0→"1" … GP19→"20" on the Pico (`BUTTON_MAP`). Brian maps IDs
  to teams per show from the roster; BuzzAir does not need a per-show
  map. Store the label map in Host-A NVS; print the label on the
  housing.

Consequences for BuzzAir firmware (real work, not just a new env):

- **Forward every press, always.** The Pico sends a press whenever a
  button goes down; Brian's judge decides early-buzz / penalty / lock,
  and clock votes are *loser presses during LOCKED*. Today BuzzAir
  controllers drop presses unless armed — a "Brian mode" must send
  every press and Host-A must forward all of them. BuzzAir's own
  ARM/LOCK commands become LED-state mirroring of Brian's
  `WINDOW_STATE`, not gating.
- **Keep the fairness edge:** when presses arrive within 15 ms,
  Host-A emits them in `ts_us` order (winner first). Brian's judge
  locks on first arrival, so it agrees with BuzzAir's ranking. Cost:
  ≤15 ms extra latency on the winner.
- **Lockout:** like the Pico, drop presses from `failedControllers`
  locally and flash that controller red.
- **USB:** Brian opens `/dev/ttyACM0` at 115200 with `hupcl:false`.
  The C3/S3 native USB enumerates as `ttyACM*`, but its USB-Serial/JTAG
  reset logic reacts to DTR/RTS — we hit download mode once on this
  bench from a DTR/RTS toggle. **Test open/close/reconnect with Node
  `serialport` on a Pi before relying on it.**
- **The 320-LED perimeter strip is the big open item.** The Buzz Pico
  also drives a 320-pixel WS2812 strip on GP20 (pulse, marquee,
  rainbow, clock bar, spin, flash…, ~870 lines of MicroPython) and
  runs the clock countdown that reports `CLOCK_EXPIRED`. Removing the
  Pico removes all of that. Options:
  1. Host-A drives the strip too (port the effects to C++, GPIO on
     the host board) — no change for Brian, most work for us.
  2. Keep the Buzz Pico for the strip; Host-A forwards Pi→Pico lines
     to it over UART — needs a small Pico change on Brian's side.
  3. Two serial devices on the Pi (Pico on `ttyACM0`, Host-A on
     `ttyACM1`) — needs a second input instance on Brian's server.
  **Decide with Brian before building Host-A's USB side.** Wired Pico
  buttons also give a free fallback in options 2–3.
- This supersedes the v1 "BuzzAir Host as WS input adapter"
  recommendation in `brian-integration.md` for the Pico-only
  architecture; that doc's "no `JUDGE_URL` swap" advice still holds.

### 2. UNLOCK — fixed in fw 0.3.1

Bug: after `/unlock` from LOCKED, `host_single` and `host_a` kept
`winner_set`/`lock_sent`, so later presses were collected but the
round never locked again.

Rule now (steal): UNLOCK from LOCKED clears the lock and opens a new
fairness window in the same round; the previous winner **sits out**
until the next ARM or RESET (several unlocks accumulate). The UNLOCK
command carries the sit-out MACs (`macs[]`, up to 8); a 0.3.1
controller on the list goes dark and drops presses locally, and the
host also drops their presses (authoritative — covers older
controllers and lost commands). UNLOCK during COLLECTING still just
cancels the window. Forced lock with no press, then UNLOCK: plain
re-arm, nobody sits out.

Bench (board 24 host, boards 23/25): 25 wins → UNLOCK → 25 dark, 23
solid → 25 press not sent (`press_count` unchanged), 23 wins. Then
23 (fw 0.3.0) wins → UNLOCK → 23 press reaches host and is ignored →
25 wins.

If BuzzAir goes on Brian's judge (rec. 1), steal rules are his and
this path is standalone-only.

### 3. Make host→controller commands robust

ESP-NOW broadcasts are unacknowledged and each command is sent once;
the first ARM of the session was lost on the bench. A controller
that reboots mid-round also comes back IDLE. Put the current state
(round, state, armed set / failed set, winner) in the existing
500 ms beacon and have controllers converge on it; optionally also
repeat each command 2–3 times.

**Status: done.** fw 0.4.0 repeated every command 3× and carried
forward-all mode in the beacon. fw 0.5.0 made presses acknowledged
and resent, and added health tracking and test mode. fw 0.6.0
replaced the command packets with the full game state in the beacon
(`radio-reliability.md`).

### 4. Fix the fairness ranking — it compares unsynchronised clocks (critical)

**Status: fixed in fw 0.3.0 and verified on 3 boards** (`age_us`
approach below, in `controller`, `host_a`, `host_single`). Board 25
flashed as a 2nd controller (`48:F6:EE:16:9F:4C`), booted ~5 min after
board 23 — the case the old code got wrong. Host built with a 1 s
window (`-DAIRBUZZ_FAIRNESS_WINDOW_MS=1000`, bench only) so presses
could be made by hand in a known order:

| Round | Pressed | Rank 1 | Rank 2, `delta_ms` | `age_us` |
| --- | --- | --- | --- | --- |
| 3 | 25 then 23 | 25 | 23, 579 | 580 / 707 |
| 4 | 23 then 25 | 23 | 25, 526 | 265 / 831 |

Round 4 is the decisive one: raw controller clocks would have ranked
the later-booted board 25 first. `age_us` is 0.3–0.9 ms (ISR to send
from `loop()`); it cancels out, so it does not bias the ranking.
Not done: presses genuinely < 15 ms apart (needs a jig, not hands).
In round 2 board 23's press never reached the host (`press_count`
0, board 23 not on USB so no serial log) — most likely a lost ARM
broadcast, see 3; both LEDs were confirmed solid before rounds 3–4.
Minor: `timestamp_ms` is `uint32` `micros()`/1000, so it wraps every
~71.6 min of host uptime — fine for in-window ranking, confusing in
logs.

`add_ranked_press()` in `host_a` and `host_single` sorts presses by
raw `ts_us`, but each `ts_us` is `micros()` **since that controller
booted** — there is no clock offset or sync anywhere in the code.
Inside the 15 ms window the press from the most recently booted
controller always "wins", regardless of who pressed first; `delta_ms`
is meaningless across controllers. (Single-controller tests pass,
which is why the bench test didn't show it.) This is the product's
selling point, so fix it before any demo to Brian.

Simplest robust fix: the controller adds `age_us = micros() - ts_us`
(press-to-send delay, measured on its own clock) to `PressPacket`;
the host computes `press_host_us = rx_host_us - age_us` using its own
`micros()` at receive time and ranks on that. ESP-NOW airtime is
sub-millisecond and near-constant per packet, so the residual error
is small and the same for every controller. (Alternative: per-
controller offset learned from HELLO arrival times, minimum over
samples.) Bump the packet / fw version — all nodes reflash together.

Next: a < 15 ms test with a jig (one switch wired to both controllers'
GPIO9 through a small RC delay, or a second MCU driving both pins) to
check `delta_ms` accuracy at the real window size.

### 5. Housekeeping

- ~~`platformio.ini`: rename deprecated `src_filter` →
  `build_src_filter`~~ — done Dec 4, 2026.
- Repo cleanup Dec 4, 2026: only `controller`, `controller_s3` and
  `airbuzz_host` remain; the Wi-Fi hubs (`host_a`, `host_b`,
  `host_single`) and their REST/WS API were removed.
- CI: `.github/workflows/build.yml` builds all targets on every push
  to `main` and every PR.
- `brian-integration.md` cites `hardwareInput.ts:199-231` / `:283`;
  in `0dc27d3` the clock-vote routing is lines 98–122 and the hard-coded
  15-controller cap is line 150.
- Bench tooling note: on native USB the boot log is lost unless the
  monitor is attached before reset; press RST *after* opening the
  monitor. RST and BOOT sit side by side on the SuperMini — easy to
  hit the wrong one.
