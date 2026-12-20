# Radio rest bench and all-day battery run, Dec 20 (fw 1.9.0 → 1.9.1, PR 107)

**Result: passed.** Idle draw drops 18–30×, arming stays within about 0.5 s, presses arrive with a few ms of extra age, and the blink stays in step.

## Setup
- Hive #13, #31 and #32 (S3), and #14 (XIAO C3) were updated to 1.9.0 by radio on Dec 19–20.
- The AirMeter had #14 on channel A and #32 on channel B. Everything ran on its cell, off USB, with the game reset. Hive on channel 11.

## Bench (fw 1.9.0)

| Test | #14 XIAO C3 | #32 S3 |
|---|---|---|
| Idle, rest off (3 min average) | 100.8 mA | 80.8 mA |
| Idle, rest on (3 min average) | 5.2–5.9 mA | 2.2–3.1 mA |
| Time with the radio off | 97–98 % | 97–98 % |
| Radio restart per beacon | 3.1–3.2 ms | 3.1–3.2 ms |
| Arm heard (5 tries, ±0.1 s) | 0.02 / 0.20 / 0.24 / 0.51 / 0.18 s | same |
| Back at rest after reset | about 3 s | about 3 s |
| First press from rest (age_us) | 3.8 ms | 4.6 ms |
| Later presses | 0.36–0.74 ms | 0.44–2.0 ms |
| Presses lost, duplicated or retried | 0 | 0 |
| Blink in step with 1.7.0 units | (no LED) | yes |

Hive to judge stayed at 15–20 ms per press, which is mostly the fairness window and unchanged.

## All-day battery run, from 15:15Z

- Radio rest units:
  - #32 (S3, meter): 4.12 → 4.03 V in 7.8 h, 26.6 mAh used (3.4 mA average including OTA bursts; about 2.6 mA idle).
  - #14 (C3, meter): 4.19 → 4.10 V, 46.7 mAh used (6.0 mA average; about 5.0 mA idle).
  - #31 (S3): 4.14 → 4.03 V.
  - Projected idle life on a 700 mAh cell: about 10 days for the S3 and about 5 days for the C3.
- Normal idle (fw 1.7.0): #33, #16, #36, #35, #37 and #34 all cut off at the 3.35 V floor after 6.3–7.5 h.
- Events:
  - #31 deep-slept once (16:46:10Z, back at 16:48:21Z with reset_reason deep_sleep) with the Hive up and nap off. It recovered through the no-Hive recheck.
  - fw 1.9.1 then added:
    - the sleep reason in HELLO (last_sleep, prev_rescans, prev_resyncs)
    - a restart when no beacon is heard for 30 s while the Hive still acknowledges HELLOs
  - The Hive, #31, #32 and #14 went to 1.9.1 by radio at 18:52–19:12Z. No drop-outs since.

## Notes
- C3 idle with rest off measured higher than the S3 here (101 vs 81 mA), the reverse of the Dec 17 lab (80 vs 104). Not yet explained; the units and cells differ.
- The log CSVs are on the laptop: docs/test-reports/battery-day-1.9.0-2026-12-20.csv and battery-day-1.9.1-2026-12-20.csv.
