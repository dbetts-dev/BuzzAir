# BuzzAir 🐝 — History

What was built and verified, by date (all Dec 2026). Test details:
`integrity-tests.md` and `test-reports/`; the Dec 3 bench session:
`archive/2026-12-03-bench-recommendations.md`.

**Names:** BuzzAirHive was called BuzzAirHost until Dec 10, 2026 (and
`host_pico` before that). Test reports and `archive/` keep the names
used at the time.

## Built and verified

| Date | Work | fw | Verified |
| --- | --- | --- | --- |
| Dec 2–3 | Scaffold: controller + Wi-Fi hubs, ESP-NOW ch 6, 15 ms fairness window, HELLO heartbeat | 0.2.0 | builds |
| Dec 3 | S3 targets added (WS2812 RGB, S3 pins) | — | compile only |
| Dec 3 | Radio fix: Wi-Fi-off made every build deaf on core 4.0; MAC read fix | 0.2.x | 2 boards |
| Dec 3 | Fairness clock fix: rank on Hive clock (`rx_us − age_us`), channel beacon, held-at-ARM fix | 0.3.0 | 3 boards, both orders |
| Dec 3 | UNLOCK fix: previous winner sits out, others can steal | 0.3.1 | 3 boards, both directions |
| Dec 4 | BuzzAirHive (as `host_pico`): drop-in Buzz Pico (presses, clock votes, lockout, CLOCK_EXPIRED, LED mirroring, NVS labels, 3× command repeat, `BEACON_FLAG_FORWARD_ALL`) | 0.4.0 | 3 boards, laptop as Pi |
| Dec 4 | CI; repo cleanup to 3 envs; `host_pico` → `airbuzz_host` | 0.4.1 | CI |
| Dec 4 | Acked/resent presses, dedup + loss count, health + `ready`, channel survey/select, re-scan, test mode (soak / tie), modem sleep off | 0.5.0 | 3 boards: 6000/6000 soak, tie 200/200 at 1 ms (2 ctrl) |
| Dec 4 | Game state in the beacon (`state_seq`, 3× burst on change), eligible list up to 20, `round` in `status` | 0.6.0 | board 26 reset mid-round recovered state; soak 6000/6000 |
| Dec 5 | Integrity suite (`tools/integrity_suite.py`); BuzzAirHive e2e test hooks + `lat_us` | 0.6.1 (Hive) | full run, `test-reports/2026-12-05-integrity.md` |
| Dec 5 | BuzzAirHive moved to board 14 (XIAO C3, whip antenna); board 24 → controller | 0.6.1 | **8 / 11**: 158 lost — acks from the Hive often did not reach controllers |
| Dec 5 | First S3 SuperMini boots (4 MB flash, quad PSRAM), MAC from eFuse, WS2812 is GRB, watchdog reset after flashing | 0.6.2 | LED colors and BOOT button checked |
| Dec 6 | BuzzAirHive moved to board 13 (XIAO C3, A-01 antenna) | 0.6.2 (Hive) | **10 / 11** with 5 controllers: soak 0 / 15 000, channel 0 / 1000; burst lost 1302 / 5000 |
| Dec 6 | S3 SuperMinis #31–39 flashed as controllers | 0.6.2 | 12 live controllers: soak 300 / 300 each, 0 resends; armed white and BOOT checked on all |
| Dec 6 | Renamed AirBuzz → BuzzAir in all docs; S3s numbered `"1"`–`"10"` in board order, C3s `"11"`–`"14"` | — | numbers checked board by board |
| Dec 7 | Hive receive queue 32 → 256, `rx_drops` / `hello_drops`, loop wakes on each press; tie test takes `ids`; order test covers 2 / 5 ms with fewer controllers | 0.6.3 (Hive) | 14 controllers: e2e / lockout / order pass; soak and burst lose above ~700 presses / s — channel capacity, not the Hive |
| Dec 7 | Press PHY rate set by the Hive (`set_rate`, default 12 Mbps, 1 Mbps fallback from the 3rd attempt); controller press queue 8 → 32; HELLO unicast to the Hive; Hive USB TX buffer 8 KB, diagnostics yield to game lines; soak start re-sent until every controller has started | 0.7.1 | **11 / 11** with 14 controllers: soak 0 / 42 000, burst 0 / 14 000, e2e 14 000 / 14 000; HELLO loss 15–28 % → 0 |
| Dec 7 | Board 37 reflashed (its cable had been power-only) — every board on 0.7.1 | 0.7.1 | 14 / 14 alive at 12 Mbps |
| Dec 7 | `[slow]` send log on controllers; tie test logs late rounds with measured gaps | 0.7.2 | found the cause of the rare misses: ~1 % of sends wait 2–10 ms in the radio after `age_us` |
| Dec 7 | Late-press correction (`PressFixPacket`): controller reports a slow send's extra time, Hive moves the press earlier while its window is open | 0.8.0 | **11 / 11**; order 200 / 200 at 0.5–5 ms; 10 000 / 10 000 at 10 ms, worst error 10.7 → 1.95 ms |
| Dec 7 | Chip temperature and reset reason in the HELLO and `status` | 0.9.0 | **11 / 11** on the second full run (the first, right after flashing, had 4 single misses — `integrity-tests.md`) |
| Dec 9 | Auto channel: BuzzAirHive scans at every boot and moves only to a ≥ 6 dB quieter channel (`channel auto` / fixed `channel N`, `boot_scan` in `status`); blinks in step on every controller from the Hive's clock in the beacon; a controller whose scan hears nothing stays on its channel | 0.12.0 | all 15 boards; boot scan kept ch 1 (1: −82, 6: −42, 11: −81 dBm); suite 10 / 11 — channel slow because C3 board #26 cannot hear ch 11; every S3 followed a move in ≤ 8 s |
| Dec 9 | LED shows on the controllers (`{"buzzair":"show",…}`): 12 effects plus a demo, all in step from a shared show time; a press sends a pulse along the row; `sync` measures the flashes; `ids` picks and orders the controllers; idle only, the game stops a show | 0.11.0 | 10 S3s: sync flashes 1.05 ms apart (median), 90 % within 1.6 ms, 60 / 60 flashes complete |
| Dec 8 | Code and repo renamed AirBuzz → BuzzAir: `buzzair_hive` env and `src/buzzair_hive/`, `tools/buzzair_cli.py`, `"buzzair"` command key (`"airbuzz"` still accepted), `BUZZAIR_*`, repo `dbetts-dev/BuzzAir`. NVS namespace stays `airbuzz` | 0.10.0 | **11 / 11** on the first full run after flashing |
| Dec 13 | Wireless LED strip: Apollo MLED-1 runs the Buzz Pico's strip effects, fed by BuzzAirHive over ESP-NOW (`StripPacket`, `buzzlight`; `buzzlight.md`) | 0.16.0 | Hive + MLED-1 on the bench: strip seen (160 LEDs), rainbow / armed / clock lines arrived in 3–6 ms; soak and tie with the strip still to run |
| Dec 14 | BuzzLight (the wireless strip's name): plays the Hive's LED shows too (`BUZZ_SHOW`), `strip` command, console card; all fleet controllers moved to 0.18.0 over USB; #46 and the strip to 0.19.0 | 0.19.0 | Hive show reached the strip, a show for chosen ids did not; strip commands (rainbow, solid, armed, off) arrived |
| Dec 14 | BuzzLight over-the-air updates: same receiver as the controllers (own marker and chip), `target:buzzlight`, `for=buzzlight` through the Bridge, `buzzlight/esp32` in the manifest, env renamed `buzzlight` (CI too) | 0.20.0 | Hive #48 + the strip: 0.20.0 to 0.20.1 over the radio (4,484 chunks), kinds refused both ways, crash image rolled back |
| Dec 14 | **1.0.0**: Bridge, Hive, controllers and BuzzLight all at 1.0.0, tag `v2026.12.14`. Ten controllers (#30–#39); #40–#47 retired (transmit faults, a bad batch). Console fixes (blank first load, stale TEST chip, status age) | 1.0.0 | Integrity suite 11 / 11 on #48/#49 and on #13/#15 with the same ten controllers (`docs/test-reports/2026-12-14-hive-pair-comparison.md`) |
| Dec 14 | **No Pi: judge on the Bridge, relay on Brian's VPS.** `buzzair/relay` merged into `brianncunningham/game-show` (PR 7). Bridge #49 on the venue's guest Wi-Fi dials out over plain `ws://` to port 3003, and the game's `JUDGE_URL` points at the relay | 1.0.0 | Real presses from Hive #48 reached the game on the VPS; `[PiSniffer] connected`, buzzer state 200 instead of 503 (`docs/test-reports/2026-12-14-vps-relay.md`). Not yet TLS or a service |
| Dec 15 | End-to-end suite from Dave's house: Hive #13 / Bridge #15 over the uplink to Brian's game on the VPS | 1.0.0 | **5 / 5**: judge parity 1 000 commands identical to his `master`, round trip median 51–59 ms, link drop seen in ≤ 0.7 s and back in ≤ 0.4 s (3 / 3); real presses all arrived once, first wins, early buzz and lock-out as his judge (`docs/test-reports/2026-12-15-vps-e2e-suite.md`). Findings for Brian's code collected in `docs/game-show-findings.md` |

The Dec 3 tests ran on the old `host_single` Wi-Fi hub; the fairness
and UNLOCK logic they verified lives on in BuzzAirHive.

Dec 9, after the table above: console press sound; console bridge mode
for the Pi (tested on the laptop with a stand-in game, 390 presses,
not yet run on Linux); first 700 mAh cell and power switch on board
#30; walk test (`radio-reliability.md`); battery sense on S3 (fw
0.13.0, flashed to #31 only).

## Where BuzzAirHive has lived

| Dates | Board | Notes |
| --- | --- | --- |
| Dec 4–5 | 24 (C3 SuperMini) | now controller `"14"` |
| Dec 5 | 14 (XIAO C3, whip antenna) | its acks often did not reach the controllers; unplugged |
| Dec 6 → | 13 (XIAO C3, A-01 antenna) | current |

## Firmware compatibility

| Version | Change | Mixing |
| --- | --- | --- |
| 0.5.0 | Press and HELLO format | a 0.4.x controller shows `offline` |
| 0.6.0 | Beacon format (game state) | a 0.5.0 controller still delivers presses, but its LED does not follow the game (`round` stays 0) |
| 0.7.0 | `press_rate` appended to the beacon | older controllers accept the beacon and send at 1 Mbps |
| 0.7.1 | HELLO unicast to the Hive | no format change |
| 0.8.0 | New `PressFixPacket` (type 6) | older Hives ignore it; older controllers just send no corrections |
| 0.9.0 | HELLO gains `temp_c10` and `reset_reason` at the end | a 0.9.0 Hive accepts the shorter older HELLO (fields `null`); older Hives read the start and ignore the rest |
| 0.12.0 | Beacon v5: `host_us` appended | older controllers ignore it (blink on their own clock); 0.12.0 controllers read `press_rate` from v4 beacons as before |
| 0.11.0 | New `ShowPacket` (type 7) | older controllers ignore it (no show); older Hives never send it. Game packets unchanged |
| 0.10.0 | Laptop command key `"airbuzz"` → `"buzzair"` | radio unchanged, any mix works. A 0.10.0 Hive accepts both keys but replies with `"buzzair"`; the 0.10.0 tools need a 0.10.0 Hive |

## Where the older docs came from

`plan.md`, `decisions.md`, `operations.md` (first written as the
concept of operations) and `archive/technical-brief.md` were carried
over from the Dec 2 presentation artifacts (plan web artifact,
10-page brief PDF), which describe the old two-host Wi-Fi design.
Those artifacts are unchanged; the repo is the source of truth.
