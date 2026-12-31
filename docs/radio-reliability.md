# Radio reliability — delivery, beacon state, health, test mode

What BuzzAir does so no press is silently lost, how to measure it
without pressing buttons, and what the bench measured. Current as of
fw 0.12.0; the latest measurements are in `integrity-tests.md`.

## How a press is delivered

1. The controller timestamps the press in the button ISR and queues it
   (up to 32 waiting).
2. It sends it **unicast** to BuzzAirHive (the Hive's MAC comes from
   its beacon). The radio acknowledges unicast frames; broadcasts get
   no acknowledgement and no retries.
3. No acknowledgement → resend after 1–5 ms, up to 6 attempts. Each
   attempt re-stamps `age_us`, so a resent press keeps its place.
4. BuzzAirHive drops repeats (same `boot_id` + `seq` — a resend after a
   lost ack) and counts gaps in `seq` as **lost presses**.

### Press rate (fw 0.7)

Presses go out at the PHY rate BuzzAirHive announces in its beacon
(`{"buzzair":"set_rate","mbps":6}`, stored in NVS). Default 6 since
fw 1.9.21, 12 before; a Hive with a saved rate keeps it. From the 3rd
attempt a press drops to 1 Mbps, the most robust rate. Older
controllers always send at 1 Mbps.

A frame at 12 Mbps takes about a tenth of the airtime of one at
1 Mbps, so more presses fit on the channel and fewer collide. With 14
controllers, Dec 7:

| Press rate | 1400 presses / s | 2800 presses / s |
| --- | --- | --- |
| 1 Mbps | 37 % lost | 66 % lost |
| 6 Mbps | 0 | 25 % lost |
| 12 / 18 / 24 Mbps | 0 | 0 |

A 20-player show makes ~200 presses / s at its very worst. 6 Mbps is the
default: about 3 dB more margin than 12, and still 0 lost at 1400
presses / s. The 5 ms burst test needs 12.

## Game state in the beacon (fw 0.6.0)

There are no separate command packets any more. BuzzAirHive's beacon
carries the current game state (IDLE / ARMED with the eligible MACs /
LOCKED with the winner) and a `state_seq` that changes on every state
change. On a change the beacon goes out at once and twice more 20 ms
apart; then every 500 ms. A controller applies the state whenever
`state_seq` differs from the last one it applied, so:

- a controller that missed the change catches up on the next beacon
  (≤ 500 ms);
- a controller that reboots mid-round comes back in the right state
  (bench: board 26 reset while ARMED came back on the same round from
  the beacon alone, no new command);
- a Hive reboot is seen as a change (`state_seq` starts random).

The state only drives LEDs: controllers send every press and the Hive
filters, so a missed state cannot change who wins. The eligible list
holds up to 20 MACs (was 8). `status` shows each controller's `round`
next to the Hive's, so a controller that is out of step is visible.

### Late-press correction (fw 0.8.0)

`age_us` is stamped just before the controller hands a press to the
radio. About 1 % of sends then wait 2–10 ms inside the radio (for the
air, or radio-level retries) before the Hive receives them; the Hive
would place those presses that much too late. The controller times
each send to its acknowledgement; when one takes longer than 1.5 ms it
sends a `PressFixPacket` (seq + extra µs over its usual time), and
BuzzAirHive moves the press earlier if its fairness window is still
open. Measured: worst timing error 10.7 ms → 1.95 ms in 10 000 rounds
(`integrity-tests.md`). `status` counts `fixes` (received) and
`fixes_applied` (moved a press still in play) per controller.
Controllers also print a `[slow]` line on USB for every send over 2 ms.

## Health and pre-show check

Controllers send a HELLO every 5 s (uptime, channel, fw, battery,
send counters). Since fw 0.7.1 it goes unicast to BuzzAirHive once
the Hive is known, so the radio retries it like a press (broadcast
HELLOs from some S3s were lost 15–28 % of the time). Every packet
from a controller marks it alive. After 12 s of silence
it is `stale`, after 30 s `offline`; each change prints
`{"buzzair":"health","id":"3","state":"offline"}`.
`{"buzzair":"status"}` lists every labeled controller with:

| Field | Meaning |
| --- | --- |
| `health` | alive / stale / offline / unknown (not heard since Hive boot) |
| `rssi` | signal of the last packet, dBm |
| `presses`, `dups`, `lost` | unique presses, repeats dropped, presses that never arrived |
| `tx_retries`, `tx_drops` | controller-side resends, presses given up |
| `tx_slow` | acks slower than 5 ms — a busy channel (see below) |
| `press_mbps` | PHY rate of its last packet |
| `fixes`, `fixes_applied` | late-press corrections received / applied (above) |
| `temp_c` | chip temperature, °C (fw 0.9.0+; `null` before). Reads the chip, not the room: on USB the S3s read ~67–88 °C, the C3s ~55–58 °C (Dec 7 bench). Look for one board well above the rest |
| `reset_reason` | why the controller last restarted (fw 0.9.0+): `power_on`, `software`, `panic`, `brownout` (battery too low), `task_wdt`, … |
| `hellos_lost`, `reboots`, `uptime_s`, `fw`, `channel`, `battery_mv` | |

BuzzAirHive's own counters, all 0 when healthy: `rx_drops` and
`hello_drops` (receive queue full), `serial_short` (a line cut short
on USB — lost to the Pi) and `diag_skipped` (`window` diagnostics
skipped to keep USB room for game lines).

`"ready": true` when every labeled controller is alive. Use
`{"buzzair":"forget","id":"N"}` for a label that should not count.

## Channel choice matters most

The bench sits next to a home router with two networks on channel 6
(the old fixed BuzzAir channel). Sends there often waited 6–77 ms for
the radio to get through. That wait happens inside the radio, after
`age_us` is stamped, so it is a **fairness error**, and anything over
the 15 ms window can rank a press behind a later one.

| 3000-press soak, one controller | ch 6 (router) | ch 11 | ch 1 |
| --- | --- | --- | --- |
| received | 3000 | 3000 | 3000 |
| average press → send | 0.9 ms | 0.03 ms | 0.03 ms |
| worst | 77 ms | 2.3 ms | 4.1 ms |
| sends acked slower than 5 ms | ~8 % | 0.4 % | 0.5 % |

So at every venue: **the quietest channel.** Since fw 0.12.0
BuzzAirHive picks it itself at every boot (auto mode): it scans before
its first beacon and moves to the quietest of 1 / 6 / 11 only if that
is at least 6 dB quieter than the stored channel, so a mid-show reboot
almost always comes back on the same channel. By hand:

```
python tools/buzzair_cli.py COM18 survey       # APs per channel + recommendation
python tools/buzzair_cli.py COM18 channel 1    # fixed on 1 (NVS), no boot scan
python tools/buzzair_cli.py COM18 channel auto # scan now, then at every boot
```

The survey takes the radio off-air ~3 s, the boot scan ~1.5 s.
Controllers follow a channel change on their own: they re-scan after
3 s without a beacon (scan listens > one beacon interval per channel;
it used to listen 300 ms and could miss a 500 ms beacon). If a scan
hears nothing they stay on the channel they were on (fw 0.12.0;
before, they went to 6), where a rebooting Hive most likely returns.

The beacon also carries BuzzAirHive's clock (`host_us`, fw 0.12.0):
controllers run their blink patterns on it, so blinks are in step on
every controller.

Wi-Fi modem sleep is off on both roles (Arduino turns it on by default
on C3/S3). It did not explain the delays, but a dozing radio delays
sends and misses beacons.

## Test mode

Started from the laptop; while a test runs BuzzAirHive sends **nothing**
to the Pi (no `controllerId` lines). Only alive controllers take part.

- **Soak** — every controller sends `count` synthetic presses,
  `interval_ms` apart on average (randomized, so controllers collide).
  Result per controller: received, lost, retried, press→send delay,
  RSSI.
- **Tie** — each round, BuzzAirHive broadcasts one frame listing the
  controllers in a shuffled order; controller *k* fires a press
  *k* × `spacing_us` after hearing it. The Hive ranks them exactly as
  in a game and checks the order. `err_*_us` is measured gap vs
  `spacing_us`. "incomplete" = a controller missed the (unacked)
  start frame — a test artifact, not a lost press. (Soak starts are
  re-sent until every controller has begun.)

With `"e2e": true` (fw 0.6.1) the synthetic presses also go through
the real lockout / window / `controllerId` path, so what the Pi would
read can be checked; `tools/integrity_suite.py` uses this
(`integrity-tests.md`).

```
python tools/buzzair_cli.py COM18 soak --count 2000 --interval-ms 10
python tools/buzzair_cli.py COM18 tie --rounds 200 --spacing-us 1000
python tools/buzzair_cli.py COM18 stop
```

## Walk test, Dec 9, 2026 (fw 0.12.0, S3 on battery, 12 Mbps, channel 1)

Board #30 carried through two floors of a house, 51 presses plus 5
lost. Signal is as BuzzAirHive received it.

| Signal | Result |
| --- | --- |
| −50 to −75 dBm | All arrived first try, held by the radio under 1.2 ms |
| −79 to −89 dBm | All arrived; 5 of 21 needed a retry (18–29 ms) |
| −83 to −95 dBm (farthest room) | 15 arrived, 5 lost, 2 arrived 2–3 s late |

A venue in one room should stay in the first band. If a spot is weak:
raise BuzzAirHive into the open; `set_rate 1` buys about 8 dB at the
cost of air time (rerun the tie test first).

## Bench results, Dec 4, 2026 (fw 0.5.0, 3× C3, channel 1)

| Test | Result |
| --- | --- |
| Soak, 3 controllers × 2000 presses at once, 10 ms | **6000 / 6000, 0 lost**; 6 repeats dropped; 25 slow acks |
| Tie, 2 controllers, 1 ms apart, 200 rounds | **200 / 200 correct**; error avg 0.17 ms, max 4.8 ms |
| Tie, 3 controllers, 1 ms apart, 200 rounds | 197 / 200 correct; error avg 0.22 ms, max 11 ms |
| Tie, 3 controllers, 2 ms apart, 200 rounds | **197 / 197 correct** (3 incomplete); error avg 0.18 ms |
| Tie, 2 controllers, 0.3 ms apart, 300 rounds | 253 / 297 correct (85 %); error avg 0.6 ms |

**Reading it:** presses ≥ 2 ms apart rank correctly; ~1 ms apart is
right ~99 % of the time; below ~0.5 ms it is close to a coin toss.
For people, < 1 ms is a tie. The floor is roughly one frame's airtime
(~0.5 ms): when two controllers send at once, one radio waits for the
other after `age_us` is stamped. Rare large errors (up to ~11 ms) are
slow acks from the radio retrying on a busy channel.

Since then the press rate went up to 12 Mbps, which cut the average
timing error to 0.2–0.5 ms, and the late-press correction (0.8.0)
removed the rare large errors (above).

After fw 0.6.0 (beacon ~130 bytes, boards 24 + 26 on 0.6.0, 23 + 25
on 0.5.0 — the press format did not change): soak 3 × 2000, 0 lost;
tie 2 ms apart 197 / 198 correct (1 wrong, from a slow ack).

## Open

- Range / through-housing / crowded-venue tests at show distance.
- Run the survey + soak at the real venue during load-in.
