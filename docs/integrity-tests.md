# Integrity tests — BuzzAir as a replacement for the wired Buzz Pico

The question: can BuzzAir (radio controllers + BuzzAirHive) replace
Brian's wired Buzz Pico without the game ever getting a wrong or
missing answer? `tools/integrity_suite.py` answers it with numbers,
on the bench, without anyone pressing a button. Latest results:
[`test-reports/`](test-reports/) (one Markdown report per run, raw
JSON in `tests/results/`).

## What "as good as wired" means

The wired Buzz Pico (`pico/buzz_pico/main.py` in
`brianncunningham/game-show` @ `0dc27d3`) is the baseline. What it
does, read from its code:

| | Wired Buzz Pico | BuzzAir |
| --- | --- | --- |
| Lost presses | none (a wire) — **BuzzAir must show 0** | radio: acknowledged + resent, counted if lost |
| How a press is seen | polls all 20 buttons once per loop; `sleep_ms(10)` + LED work, so **≥ 10 ms per loop** | button interrupt, timestamped in µs |
| Order of near-simultaneous presses | buttons down in the same poll are sent in **GPIO number order**, not press order | ranked by press time inside a 15 ms window |
| Held button | resends every 50 ms while held (level-triggered, 50 ms debounce) | one press per button edge (20 ms debounce) |
| Locked-out press / `BUZZ_REJECTED` | red strip flash with blocking sleeps: **~280 ms with no buttons read** | press dropped, nothing blocks |
| Press → line to the Pi | 0–10 ms (+ loop work) | ~15–17 ms (the fairness window), measured below |

So the bar is: **no lost or extra presses, correct lockout, correct
clock, ordering at least as good as wired, and latency people cannot
notice.**

## Running it

BuzzAirHive fw ≥ 0.6.1 on USB, every labeled controller powered and
`alive`. Bench only: the suite floods the Pi path and moves the radio
channel (and moves it back).

```bash
pip install pyserial
python tools/integrity_suite.py COM18            # full, ~6 min
python tools/integrity_suite.py COM18 --quick    # ~2 min
python tools/integrity_suite.py COM18 --only e2e,order
```

Exit code 0 = everything passed. Writes
`tests/results/integrity-<timestamp>.json` and
`docs/test-reports/<date>-integrity[-quick][-HHMM].md` (a later run
the same day adds `-HHMM`).

How the laptop stands in for the Pi: it sends Brian's judge messages
(`WINDOW_STATE`, `RESET`, `CLOCK_START`) verbatim and reads the
`{"controllerId":"N"}` lines exactly as Brian's `hardwareInput.ts`
would. For "e2e" tests BuzzAirHive (fw 0.6.1) lets the controllers'
synthetic test presses through the **real** path — lockout check,
fairness window, `controllerId` output — and adds `lat_us` (press →
line written) to its `window` diagnostic. Real button presses are
still not forwarded during a test.

## The tests

| Test | What it does | Pass |
| --- | --- | --- |
| `preflight` | `status`: who is alive, channel, fw | `ready`, ≥ 2 controllers alive, all on the Hive's channel |
| `serial` | 12 malformed / unknown / oversized / binary lines, 10 port close + re-opens, 50 USB round trips | no BuzzAirHive reset, a reply every time |
| `soak` | every controller sends 3000 presses (10 ms mean, randomized so they collide) | **0 lost** |
| `burst` | every controller sends 1000 presses ~2 ms apart, all at once | **0 lost** |
| `e2e` | judge ARMED, every controller sends 1000 presses through the real path; count the `controllerId` lines | **every press → exactly one line**, no strays |
| `lockout` | ARMED with controller 1 in `failedControllers`, 300 presses each, then `RESET` and 20 more | locked: 0 lines, every press dropped; others: all through; after RESET: all through |
| `order` | 200 tie rounds at 5, 2, 1, 0.5, 0.25 ms spacing: BuzzAirHive broadcasts a shuffled order, controller *k* fires *k* × spacing later | at ≥ 2 ms, the Pi's **first line is the first press in ≥ 99 %** of rounds |
| `state` | judge ARMED; poll `status` until every controller reports the new round | all within 15 s (HELLO every 5 s bounds the *reporting*; the beacon applies it in < 0.5 s) |
| `clock` | 10× `CLOCK_START 2000` → `CLOCK_EXPIRED`, timed on the laptop | within ± 20 ms |
| `channel` | move to another channel, wait for every controller, 200-press soak there, move back | each move ≤ 20 s, 0 lost |
| `stability` | after everything | no BuzzAirHive or controller reboot |

Statistics in the report: loss rates come with a **95 % upper
bound** (rule of three when nothing was lost: 0 in *n* → < 3/*n*);
ordering rates with a **95 % Wilson interval**; latency as
min / p50 / p95 / p99 / max.

### The wired column in `order`

The suite also computes what the wired Pico would score on the same
rounds, from a model of its loop (not a measurement — there is no
Pico on this bench): buttons are read once every 10 ms at a random
phase; presses read in the same poll go out in GPIO order; GPIOs are
assigned at random. 10 ms is the best case — the real loop also
pushes 320 LEDs and runs effects, so it is slower and the wired
numbers would be lower.

## Results

**Latest: fw 0.12.0, Dec 9, 14 controllers** — 10 / 11: everything
but the channel move, which C3 board #26 (controller `"13"`) slows
because it cannot hear channel 11; every S3 followed in ≤ 8 s. See
"Dec 9: 0.12.0" below and
[`test-reports/2026-12-09-integrity-1011.md`](test-reports/2026-12-09-integrity-1011.md).
The runs are listed oldest first.

### Dec 5: first full run, 3 C3 controllers — 11 / 11

[`test-reports/2026-12-05-integrity.md`](test-reports/2026-12-05-integrity.md)
(BuzzAirHive on channel 1, bench distance), 5.8 min.

| | BuzzAir, measured | Wired Buzz Pico |
| --- | --- | --- |
| Presses lost, radio | **0 of 12 000** (soak 9000 + burst 3000); 95 % upper bound 0.025 % | 0 (wire) |
| Presses → `controllerId` lines, end to end | **3000 of 3000**, no extras | — |
| Lockout | 300 / 300 locked presses dropped, 600 / 600 others through, all through again after `RESET` | drops locked presses, then ~280 ms blind (red flash) |
| First line = first press, 5 ms apart | **100 %** (CI 98–100 %) | 74 % (model) |
| … 2 ms apart | **100 %** (CI 98–100 %) | 50 % (model) |
| … 1 ms apart | **99 %** (CI 96–100 %) | 42 % (model) |
| … 0.5 ms apart | 98.5 % | 38 % (model) |
| … 0.25 ms apart | 82.5 % | 36 % (model) |
| Press → line written | p50 15.4 ms, p99 17.6 ms, max 20.2 ms | 0–10 ms + loop work |
| `CLOCK_EXPIRED` vs 2000 ms | +1.8 to +2.9 ms (incl. USB) | — |
| Channel move → every controller back | 9.3 s / 7.7 s (HELLO-limited), 0 lost after | — |
| Bad serial input, 10 port re-opens | no reset, 10 / 10 replies, USB round trip 2.7 ms | — |
| Reboots during the run | 0 | — |

Reading it:

- **Nothing was lost or invented.** 12 000 radio presses and 3000
  end-to-end lines, all accounted for — the wired baseline.
- **BuzzAir orders close presses far better than the wire.** The
  Pico reads buttons once per ≥ 10 ms loop and sends whatever is down
  in GPIO order, so below ~10 ms the lowest-numbered button wins about
  as often as the first one. BuzzAir timestamps each press and gets
  the winner right 99–100 % of the time down to 1 ms.
- **The price is ~15 ms of latency** — the fairness window, by
  design, and constant (p50 → p99 is 2 ms). It is far below what a
  player or the Hive can notice, and every controller pays it equally.
- Below 0.5 ms the full order (2nd vs 3rd) is close to a coin toss
  (one radio frame's airtime); the winner is still right 82–98 %.

### Dec 5 afternoon: new BuzzAirHive board, 4 controllers — 8 / 11

[`test-reports/2026-12-05-integrity-1231.md`](test-reports/2026-12-05-integrity-1231.md).
BuzzAirHive moved to board 14 (Seeed XIAO ESP32-C3, external
antenna); board 24 became controller `"4"`. Same firmware, same
bench, channel 1.

| Test | Result |
| --- | --- |
| soak | **FAIL** — 115 of 12 000 lost (controller 1: 93, 2: 22, 3 and 4: 0) |
| burst | **FAIL** — 43 of 4000 lost (4: 38, 2: 4, 1: 1) |
| channel | **FAIL** — move took 16.6 s; on ch 11 one controller's 200 presses all lost |
| e2e, lockout, order, state, clock, serial, stability | PASS — 4000 / 4000 lines, lockout exact, first press right 100 % at 2 ms, 98.5 % at 1 ms |

What the counters say: every lost press is a controller `tx_drop`
(gave up after all resends), and BuzzAirHive counted **1430 and 1265
duplicates** from controllers 1 and 2 (board 24 as Hive: 1–9). So the
presses *arrived*, but the radio acknowledgement from BuzzAirHive
often did not get back, the controller resent, and after 6 tries gave
up. Controller 3, nearest (−37 dBm), had 0 duplicates and 0 lost.
Board 14 hears the controllers well (−37 to −62 dBm vs −70 to −79
via board 24), so the weak direction is **BuzzAirHive → controller**:
the XIAO's transmit path (antenna connector / placement / TX power)
or an extra controller's airtime. Not yet separated — open item:
swap the Hive back to board 24 with 4 controllers, and check board
14's U.FL connection.

(The 5 ms ordering row is skipped with 4 controllers: 3 × 5 ms
exceeds the 15 ms fairness window.)

### Dec 6: board 13 (XIAO C3, A-01 antenna), 5 controllers — 10 / 11

[`test-reports/2026-12-06-integrity.md`](test-reports/2026-12-06-integrity.md).
Same XIAO ESP32-C3 model as board 14, with an A-01 antenna; the first
S3 SuperMini joined as controller `"5"`.

| | Board 24 (stock) | Board 14 (whip) | Board 13 (A-01) |
| --- | --- | --- | --- |
| Controllers | 3 | 4 | 5 |
| Signal at the Hive | −70 to −79 dBm | −37 to −62 dBm | −39 to −52 dBm |
| Soak lost | 0 / 9000 | 115 / 12 000 | **0 / 15 000** |
| Duplicates from controller 1 | 9 | 1430 | **0** |
| Channel move, lost after | 0 / 600 | 200 / 800 | **0 / 1000** (7.3 s) |
| Burst lost | 0 / 3000 | 43 / 4000 | **1302 / 5000** |

Board 13's acks reach the controllers, so board 14's problem was that
unit (or its antenna fitting), not the XIAO. e2e 5000 / 5000, lockout
exact, first press right 100 % at 1 ms and in every complete round at
2 ms, latency p50 15.5 ms.

**Burst is open.** Controllers 2, 4 and 5 lost 589, 497 and 216 of
1000 (1 and 3: none); duplicates were low (0–4) except controller 2,
and worst press→send delay reached ~200 ms, so presses backed up on
the controllers rather than acks going missing. Not a plain channel
capacity limit: a check with each controller at 4 ms (1250 / s total,
less than the 1500 / s that passed with 3 controllers) still lost
1270. Next: per-controller logs during burst (queue-full vs. 6 failed
attempts), and burst with the C3s alone vs. with the S3.

### Dec 7: 14 controllers — the air is the limit, not the Hive

Reports: [`2026-12-07-integrity-0726.md`](test-reports/2026-12-07-integrity-0726.md)
(soak, burst, e2e, lockout) and
[`2026-12-07-integrity-0728.md`](test-reports/2026-12-07-integrity-0728.md)
(serial, order, state, clock, channel), BuzzAirHive 0.6.3 on board 13,
10 S3s + 4 C3s within a few meters. Run in groups with `--only`
(the laptop was short of memory for one long run).

| Test | Result |
| --- | --- |
| e2e, lockout, serial, state, clock, stability | pass (e2e 14 000 / 14 000) |
| order, 5 ms (3 ctrl) / 2 ms (8 ctrl) | first right 200 / 200 and 200 / 200 |
| order, 1 ms (14 ctrl) | first right 129 / 129, but 71 of 200 rounds incomplete |
| soak, 14 × 100 / s | **16 692 / 42 000 lost** |
| burst, 14 × 500 / s | **10 059 / 14 000 lost** |
| channel | move fine (7.8 s each way); soak on 11 lost 39 % (same overload) |

Loss vs. total rate, 14 controllers × 400 presses (`buzzair_cli.py soak`):

| Total presses / s | 175 | 350 | 650–700 | 933 | 1400 | 2800 |
| --- | --- | --- | --- | --- | --- | --- |
| Lost | 0 | 0 | 0 | 9 % | 38 % | 71 % |

**Why.** Not the Hive: BuzzAirHive 0.6.3 counts presses lost to a full
receive queue (`rx_drops` in `status`, queue now 256) and it stayed 0
while loss was unchanged. The controllers' own counters (`tx_drops`,
`tx_slow` in `status`) are in the thousands: with 14 boards contending,
each send waits for airtime, the one-at-a-time send backs up, and the
8-deep press queue on the controller overflows. That is channel
capacity — roughly 700–800 packets / s at the current ESP-NOW rate with
14 senders (less than with 3, since contention grows with senders). It
also explains burst since Dec 5 and the incomplete 14-way ties
(presses arriving after the 15 ms window).

**Does it matter for a show?** 20 players mashing is ~200 presses / s,
well under the knee (0 lost at 700 / s). A 14-way tie inside 13 ms is
beyond it: the first press is still right (100 % at 1 ms), the tail
arrives late. Ways to raise the ceiling, if wanted: a faster ESP-NOW
PHY rate (shorter airtime, some range cost — test at show distance),
a deeper controller queue, and counting controller-side drops in the
suite. The soak / burst pass criteria assume more capacity than 14
senders have at this rate; rerun them per rate rather than read them
as regressions.

### Dec 7, later: 0.7.1 — 11 / 11 with 14 controllers

Reports: [`2026-12-07-integrity-0900.md`](test-reports/2026-12-07-integrity-0900.md)
and [`2026-12-07-integrity-0903.md`](test-reports/2026-12-07-integrity-0903.md).
All controllers on 0.7.1 except #37 (0.6.2, no USB data on its cable;
reflashed later the same day).

**Faster press rate.** The Hive announces a press PHY rate in the
beacon (`{"buzzair":"set_rate","mbps":12}`, NVS, default 12); 0.7.x
controllers send presses at it and drop to 1 Mbps from the 3rd attempt.
Loss vs. rate and load, 14 controllers × 400 presses (13 on 0.7.0):

| Press rate | 1400 / s | 2800 / s |
| --- | --- | --- |
| 1 Mbps (before) | 37 % | 66 % |
| 6 Mbps | 0 | 25 % |
| 12 / 18 / 24 Mbps | 0 | 0 |

2800 / s is the most the soak can ask for (5 ms per controller
minimum) — ~14× a 20-player show. 12 is the slowest clean rate, so it
keeps the most range margin. **Range at show distance is untested** —
do that before trusting 12 Mbps at a venue.

**Three more robustness fixes, each found by these runs:**

- **USB output.** With faster delivery, 1 of 42 000 `controllerId`
  lines was cut short on USB: writes never wait (so a Pi that stops
  reading cannot stall the radio), and the 256-byte TX buffer was full
  behind a long `window` diagnostic. Now an 8 KB buffer, whole lines,
  diagnostics skipped when room is short; `serial_short` and
  `diag_skipped` in `status` (both 0 since).
- **HELLO loss.** The `90:DA:72…` S3s packed on the USB hub lost
  15–28 % of their broadcast HELLOs (at 1 and 12 Mbps alike; the
  `D4:05:92…` S3s and the C3s lost none), so the Hive kept marking
  healthy controllers stale. Presses were unaffected — unicast frames
  are retried by the radio. HELLOs now go unicast to the Hive once it
  is known: 0 lost of 390.
- **Missed soak start.** On a busy channel a controller could miss the
  broadcast start and sit a soak out (read as 400 lost). The Hive now
  re-sends the start every 100 ms for 2 s to any controller that has
  not sent a test press.

**Results (12 Mbps):** soak 0 / 42 000, burst 0 / 14 000 (no resends,
nothing dropped on the controllers), e2e 14 000 / 14 000, lockout,
serial, state, clock, channel (0 lost on 11) all pass. Order, no
incomplete rounds now:

| Spacing | Controllers | First right, 12 Mbps | First right, 1 Mbps |
| --- | --- | --- | --- |
| 5 ms | 3 | 199 / 200 | 199 / 199 |
| 2 ms | 8 | 198 / 200 | 198 / 200 |
| 1 ms | 14 | 198 / 200 | 196 / 200 |
| 0.5 ms | 14 | 195 / 200 | 168 / 200 |
| 0.25 ms | 14 | 170 / 200 | 125 / 199 |

Average timing error 0.2–0.5 ms at 12 Mbps vs 1.2–5.6 ms at 1 Mbps
(≤ 1 ms spacing). **Open:** the rare miss at 2–5 ms comes from single
timing errors of 4–10 ms at either rate — most likely the radio's own
retries, which `age_us` cannot see (`tx_slow`). Worth a look; the
pass bar (≥ 99 % at ≥ 2 ms) holds.

### Dec 7, evening: 0.8.0 — late-press correction, every round right

Reports: [`2026-12-07-integrity-1622.md`](test-reports/2026-12-07-integrity-1622.md)
(order), [`-1625`](test-reports/2026-12-07-integrity-1625.md) (soak,
burst, e2e, lockout), [`-1627`](test-reports/2026-12-07-integrity-1627.md)
(serial, state, clock, channel). All 14 controllers on 0.8.0,
channel 1, 12 Mbps. **11 / 11.**

**What caused the rare misses.** A 10 000-round tie run at 10 ms
(0.7.1) got 9 998 right. With every controller on USB, 0.7.2 logged
each send slower than 2 ms (`[slow]` lines) and the Hive logged every
round more than 3 ms off. About 1 % of sends wait 2–10 ms inside the
radio — on every controller, on channel 1 and 11 alike — after
`age_us` is stamped, so the Hive places that press late. Every late
round (27 of 27) was a slow send from the late controller, and the
Hive's error was that send's send → acknowledgement time minus the
controller's usual time (~0.7 ms), within ± 0.3 ms (one outlier of
28: 3.3 ms error from a 7.9 ms send).

**The fix (0.8.0).** After a send slower than 1.5 ms the controller
sends a small `PressFixPacket` with the extra time; BuzzAirHive moves
that press earlier if its fairness window (or tie round) is still
open. The correction lands < 1 ms after the press, well inside the
15 ms window.

| Order, first press right | 0.7.1 | 0.8.0 |
| --- | --- | --- |
| 5 ms, 3 controllers | 199 / 200 | **200 / 200** |
| 2 ms, 8 controllers | 198 / 200 | **200 / 200** |
| 1 ms, 14 controllers | 198 / 200 | **200 / 200** |
| 0.5 ms, 14 controllers | 195 / 200 | **200 / 200** |
| 0.25 ms, 14 controllers | 170 / 200 | 176 / 200 |
| 10 ms, 2 controllers × 5 pairs | 9 998 / 10 000, worst error 10.7 ms | **10 000 / 10 000**, worst error 1.95 ms |

Delivery is unchanged: soak 0 / 42 000 lost, burst 0 / 14 000, e2e
14 000 / 14 000.

**Board #36 (controller `"7"`) has a weak receiver.** On channel 11
it kept losing the Hive's beacon and missed the broadcast tie start
in 761 and then 866 of 2 000 rounds (other controllers: none in two
minutes idle; channel 1: 11 of 2 000). Moving it on the hub did not
help. Its presses still arrive (they are acknowledged and resent);
replace it with a spare before a show.

### Dec 7, night: 0.9.0 — chip temperature and reset reason

Report: [`2026-12-07-integrity-2121.md`](test-reports/2026-12-07-integrity-2121.md).
All 14 controllers on 0.9.0 (HELLO carries chip temperature and reset
reason). **11 / 11**: soak 0 / 42 000, burst 0 / 14 000, e2e
14 000 / 14 000, order 200 / 200 at 1, 2 and 5 ms, 198 / 199 at
0.5 ms (1 round incomplete) (200 / 200 on 0.8.0), 176 / 200 at 0.25 ms.

The first full run straight after flashing all 15 boards
(`tests/results/integrity-20261207-211221.json`) failed 4 of 11, each by a
single miss: 1 press lost in the soak (controller `"9"`), 1 line
missing in lockout (controller `"7"`), one `status` reply and one
`CLOCK_EXPIRED` not seen by the laptop. Its report crashed on the
state test's error (fixed in the suite). The 4 tests passed on a rerun
([`-2119`](test-reports/2026-12-07-integrity-2119.md)) and the full suite passed after it (`-2121`). Cause not
found; the run came right after 15 boards re-enumerated on the USB
hubs. Watch for it on the next runs.

### Dec 8: 0.10.0 — rename to BuzzAir

Report: [`2026-12-08-integrity.md`](test-reports/2026-12-08-integrity.md).
All 15 boards flashed to 0.10.0 (rename only; radio unchanged).
**11 / 11 on the first full run after flashing** (the Dec 7 misses
did not recur): soak 0 / 42 000, burst 0 / 14 000, e2e
14 000 / 14 000, order 200 / 200 at 1 and 5 ms, 199 / 199 at 2 ms
(1 round incomplete), 198 / 200 at 0.5 ms, 172 / 199 at 0.25 ms.
BuzzAirHive kept its labels, channel and rate (NVS namespace
unchanged). The suite's preflight compared firmware versions as text
(`"0.10.0" < "0.6.1"`) and failed; fixed to compare numbers.

### Dec 9: 0.11.0 — LED shows

Reports: [`2026-12-09-integrity.md`](test-reports/2026-12-09-integrity.md)
and [`-0833`](test-reports/2026-12-09-integrity-0833.md). Controllers
gained the LED show code (idle only; no show ran during the suite).
**10 / 11:** soak 0 / 42 000, burst 0 / 14 000, e2e 14 000 / 14 000,
lockout, state, clock and stability pass; the first press was reported
first in 200 / 200 rounds at 5, 2, 1 **and 0.5 ms**, 171 / 200 at
0.25 ms. **Channel failed on time only:** every controller was back on
channel 11 after 38.8 s (limit 20 s, usually ~8 s), 0 lost of 2800
there. The suite does not say which controller was slow; the 0.12.0
runs below found it: C3 board #26 (controller `"13"`). The channel
test alone passed straight after (7.9 s, 0 lost).

### Dec 9: 0.12.0 — channel picked at boot, blinks in step

Report: [`2026-12-09-integrity-1011.md`](test-reports/2026-12-09-integrity-1011.md).
**10 / 11:** soak 0 / 42 000, burst 0 / 14 000, e2e 14 000 / 14 000,
lockout, order, state, clock and stability pass. **Channel failed:**
back on 11 after 31.5 s, 200 of 2800 lost there. Timing each
controller through a move (laptop polling `status`): all 10 S3s and
3 C3s followed in ≤ 8 s (HELLO every 5 s bounds this); **C3 board
#26 (controller `"13"`) did not hear BuzzAirHive on channel 11 at
all** — its log shows scan after scan finding nothing; it got there
after 32.5 s on a later try. On channel 1 it is fine. Board fault, not
firmware; the C3s are being retired (S3-only production, Dec 9). The
lost 200 are its soak presses.

The boot scan, on the bench: channels 1 and 11 at about −82 dBm, 6 at
−42 dBm (the home router); BuzzAirHive kept 1. All 14 controllers were
`alive` again 12 s after the Hive rebooted (scan included).

## What this does not prove (yet)

- **The button itself.** Test presses are made in firmware, so the
  button interrupt and debounce are not exercised. They were checked
  by hand (Dec 3–4); a jig (one switch wired to every controller, or
  an MCU driving their pins) would close this.
- **Range, housings, a crowded room.** Bench distance, one room, a
  home router nearby. Run `soak` and `order` again at show distance,
  in the housings, and at the venue during load-in.
- **20 controllers.** 14 on the bench since Dec 7 (see above): fine
  at realistic rates; at 12 Mbps 0 lost up to 2800 presses / s (the
  soak's maximum).
- **A real Pi.** The laptop plays the Pi; USB behavior on Linux and
  Brian's server reading the lines is still the open real-Pi test.
- **Wired numbers are modeled**, not measured on a Pico.

### Dec 10: the two Hive boards, 14 controllers, same firmware (0.13.0)

Reports: `test-reports/2026-12-10-integrity-hive14*.md` and
`...-hive13*.md`. Controllers were on a hub, close to the Hive; the Hive
boards were not checked to be in the same spot and orientation.

| | Board 14 (whip) | Board 13 (A-01, installed) |
| --- | --- | --- |
| Soak lost, of 42 000 | 0 (rerun; see below) | 0 |
| Burst lost, of 14 000, per run | 92, 0, 0, 0 | 154, 48, 0 |
| First press right at 2 ms, of 200 | 200 | 184, 190, 191 |
| First press right at 1 ms, of 200 | 200 | 174, 177, 187 |
| e2e, lockout, state, clock, channel | pass | pass |

- **Board 13 fails `order`** in all three runs; it passed on Dec 7-9.
  Cause not known. Not the firmware (14 passes on the same build). To
  try: 13 out of its case, same spot as 14.
- Burst losses were all in the controllers' send queues, on both boards.
- **Bench-tool bug:** a controller skips a soak with the same number as
  its last one, and a freshly booted Hive starts at 1 again. Board 14's
  first soak "lost" all of controller 1's presses this way.
