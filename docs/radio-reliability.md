# Radio reliability — acked presses, health, test mode (fw 0.5.0)

What AirBuzz does so no press is silently lost, how to measure it
without pressing buttons, and what the bench measured (Dec 4, 2026).

## How a press is delivered

1. The controller timestamps the press in the button ISR and queues it.
2. It sends it **unicast** to AirBuzzHost (the host's MAC comes from
   its beacon). The radio acknowledges unicast frames; broadcasts get
   no acknowledgement and no retries.
3. No acknowledgement → resend after 1–5 ms, up to 6 attempts. Each
   attempt re-stamps `age_us`, so a resent press keeps its place.
4. AirBuzzHost drops repeats (same `boot_id` + `seq` — a resend after a
   lost ack) and counts gaps in `seq` as **lost presses**.

Host → controller commands stay broadcast (3× repeat). They only drive
LEDs: controllers send every press anyway and the host does the
filtering, so a lost command cannot change who wins. Putting the game
state in the beacon (so a missed command self-corrects) is phase 2.

## Health and pre-show check

Every packet from a controller marks it alive. After 12 s of silence
it is `stale`, after 30 s `offline`; each change prints
`{"airbuzz":"health","id":"3","state":"offline"}`.
`{"airbuzz":"status"}` lists every labelled controller with:

| Field | Meaning |
| --- | --- |
| `health` | alive / stale / offline / unknown (not heard since host boot) |
| `rssi` | signal of the last packet, dBm |
| `presses`, `dups`, `lost` | unique presses, repeats dropped, presses that never arrived |
| `tx_retries`, `tx_drops` | controller-side resends, presses given up |
| `tx_slow` | acks slower than 5 ms — a busy channel (see below) |
| `hellos_lost`, `reboots`, `uptime_s`, `fw`, `channel`, `battery_mv` | |

`"ready": true` when every labelled controller is alive. Use
`{"airbuzz":"forget","id":"N"}` for a label that should not count.

## Channel choice matters most

The bench sits next to a home router with two networks on channel 6
(the old fixed AirBuzz channel). Sends there often waited 6–77 ms for
the radio to get through. That wait happens inside the radio, after
`age_us` is stamped, so it is a **fairness error**, and anything over
the 15 ms window can rank a press behind a later one.

| 3000-press soak, one controller | ch 6 (router) | ch 11 | ch 1 |
| --- | --- | --- | --- |
| received | 3000 | 3000 | 3000 |
| average press → send | 0.9 ms | 0.03 ms | 0.03 ms |
| worst | 77 ms | 2.3 ms | 4.1 ms |
| sends acked slower than 5 ms | ~8 % | 0.4 % | 0.5 % |

So at every venue: **survey, then pick the quietest channel.**

```
python tools/airbuzz_cli.py COM13 survey       # APs per channel + recommendation
python tools/airbuzz_cli.py COM13 channel 1    # stored on AirBuzzHost (NVS)
```

The survey takes the radio off-air ~3 s — setup only. Controllers
follow a channel change on their own: they re-scan after 3 s without
a beacon (scan listens > one beacon interval per channel; it used to
listen 300 ms and could miss a 500 ms beacon).

Wi-Fi modem sleep is off on both roles (Arduino turns it on by default
on C3/S3). It did not explain the delays, but a dozing radio delays
sends and misses beacons.

## Test mode

Started from the laptop; while a test runs AirBuzzHost sends **nothing**
to the Pi (no `controllerId` lines). Only alive controllers take part.

- **Soak** — every controller sends `count` synthetic presses,
  `interval_ms` apart on average (randomised, so controllers collide).
  Result per controller: received, lost, retried, press→send delay,
  RSSI.
- **Tie** — each round, AirBuzzHost broadcasts one frame listing the
  controllers in a shuffled order; controller *k* fires a press
  *k* × `spacing_us` after hearing it. The host ranks them exactly as
  in a game and checks the order. `err_*_us` is measured gap vs
  `spacing_us`. "incomplete" = a controller missed the (unacked)
  start frame — a test artefact, not a lost press.

```
python tools/airbuzz_cli.py COM13 soak --count 2000 --interval-ms 10
python tools/airbuzz_cli.py COM13 tie --rounds 200 --spacing-us 1000
python tools/airbuzz_cli.py COM13 stop
```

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

Possible improvements, not done: a faster ESP-NOW PHY rate (shorter
frames, less waiting; less range), and using the radio's hardware
receive timestamp on AirBuzzHost.

## Open

- Phase 2: game state in the beacon; faster beacon after a change.
- Range / through-housing / crowded-venue tests at show distance.
- Run the survey + soak at the real venue during load-in.
