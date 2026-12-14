# Backup Hive pair vs main pair, Dec 14 2026

Both pairs ran firmware 0.20.0 (Bridge 0.16.0) with the same ten controllers (#30–#39, numbers 1–10, fw 0.18.0, all moved to the same spot), channel 11, full `tools/integrity_suite.py`.

| | #13 Hive + #15 Bridge (XIAO C3) | #48 Hive + #49 Bridge (S3 SuperMini) |
| --- | --- | --- |
| Suite | 11 / 11 (first run 9 / 11, see below) | 11 / 11 |
| Soak, 30,000 presses | 0 lost | 0 lost |
| Burst, 10,000 presses at ~2 ms | 0 lost | 0 lost |
| End to end, 10,000 presses | one line each, no strays | one line each, no strays |
| Press to line, first in window (p50 / p99 / max) | 15.9 / 19.4 / 26.3 ms | 16.0 / 20.1 / 35.9 ms |
| Worst press-to-send delay | 9.1 ms | 10.1 ms |
| Order, 1 ms spacing, 10 controllers | 199 / 200 in order | 200 / 200 |
| Order, 0.25 ms spacing | 106 / 200 in order, first right 96 % | 66 / 200 in order, first right 91 % |
| Weakest controller signal | -45 dBm | -53 dBm |
| Reboots during the run | none | none |

The two are equivalent at game timing. The 0.25 ms row is below what a button press can resolve and differs run to run; the signal difference is where the boards stood relative to each Hive, not the Hive.

## First run on #13: 9 / 11

The first full run on #13 (`2026-12-14-hive13-first-run.md`) lost every press from controller 6 (#35) in the soak and every press from controller 4 (#33) in the lockout test. A rerun of those tests, and then a full run, passed with nothing lost. Different controllers each time, each losing a whole run: a missed test-start broadcast (sent once, no retry), not the radio. Real rounds repeat the Hive's state on its beacon, so this does not apply at game time.

## Not tested on the C3 pair

Controller and BuzzLight updates over the radio, and the console's Updates card against the C3 Bridge.
