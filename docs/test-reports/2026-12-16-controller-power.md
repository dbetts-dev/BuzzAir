# Controller power, Dec 16, 2026 (board #31)

Board #31 (controller 1, S3 SuperMini, MAC D4:05:92:49:8F:34) on its
700 mAh cell, measured with the INA228 meter on board #17
([`power-meter.md`](../power-meter.md)). Firmware 1.2.0 (before), then
1.4.0 and 1.4.3 (PR #95). Hive #13 / Bridge #15 on channel 11.
Times are UTC.

## Summary

| | 1.2.0 | 1.4.0 | 1.4.3 |
| --- | --- | --- | --- |
| Idle, Hive on | ~107 mA | 94.0–94.5 mA | 94.2 mA |
| Armed round | — | +1 mA (94.8) | — |
| Hive off, searching | — | 93.8 mA | 93.9 mA (peaks ~249 mA from the new blinks) |
| Deep sleep (10 min after the last beacon) | — (no sleep) | 0.43 mA, red LED lit | 0.55 mA, red LED dark |
| Wake | — | BOOT ✓ | GPIO4 ✓ |

- 1.4.0 saves ~13 mA (12 %): a full cell goes from ~6.5 h to ~7.4 h.
  Most of it is the 80 MHz CPU; the dimmer game LED is ~1 mA when armed.
- The floor stays above 90 mA: the radio listens all the time. Resting
  the radio between rounds is the next big saving.
- Asleep, a full cell lasts about 7 weeks (1.4.3). The extra 0.11 mA
  over 1.4.0 is the RTC domain kept on for the GPIO4 pull-up.
- On a USB hub with the hub's power off vs unplugged: no clear
  difference (93.6 vs 92.6 mA, short stretches, within ~1 mA).
- The controller reports `battery_mv` 3380 while the meter reads the
  cell at 4.06 V: ~0.9 V is lost between B+ and the 5V rail (see
  `hardware/esp32-s3-supermini-hw747/README.md`). Open item.

## Periods

| UTC | fw | State | Avg mA | Peak mA | Min mA | Cell V |
| --- | --- | --- | --- | --- | --- | --- |
| 15:48 (≈30 s) | 1.2.0 | battery idle, Hive on (meter fw 1) | ~107 | ~125 | | 3.65 |
| 21:18:42–21:22:32 | 1.4.0 | battery idle, Hive on | 94.51 | 186.7 | 91.3 | 4.16–4.13 |
| 21:22:32–21:23:22 | 1.4.0 | armed round + press | 94.82 | 186.0 | 90.9 | 4.12 |
| 21:23:22–21:28:22 | 1.4.0 | idle after the round | 93.99 | 177.5 | 90.8 | 4.12–4.10 |
| 21:28:22–21:38:12 | 1.4.0 | Hive off, searching | 93.75 | 157.8 | 87.4 | 4.10–4.08 |
| 21:38:19–22:19:08 | 1.4.0 | deep sleep (red LED on) | 0.43 | 1.1 | −0.2 | 4.09–4.10 |
| 22:19:08 | 1.4.0 | BOOT wake | | | | |
| 22:19:20–22:23:15 | 1.4.0 | searching, unplugged, Hive off | 92.64 | 182.4 | 85.1 | 4.07–4.09 |
| 22:23:35–22:26:10 | 1.4.0 | searching, on hub with power off | 93.62 | 184.8 | 87.0 | 4.05–4.07 |
| 22:26:15–22:27:30 | 1.4.0 | on hub with power off, Hive back | 93.90 | 185.2 | 90.0 | 4.06–4.07 |
| 22:28:20–23:28:00 | 1.4.3 | idle connected (hub, power off) | 94.18 | 191.0 | 90.0 | 4.06–4.01 |
| 23:28:15–23:38:10 | 1.4.3 | Hive off, searching (amber/red blinks) | 93.90 | 249.3 | 87.5 | 4.02–3.99 |
| 23:38:15–23:45:26 | 1.4.3 | deep sleep (LED dark) | 0.55 | 1.1 | 0.0 | 4.02–4.04 |
| 23:45:26 | 1.4.3 | GPIO4 wake | | | | |
| 23:45:40–23:49:27 | 1.4.3 | searching, Hive off | 92.80 | 182.4 | 86.6 | 4.00–4.02 |
| 23:49:27–23:55:22 | 1.4.3 | searching, Hive off | ~93.6 | 176 | 88.7 | 4.00–4.01 |
| 23:55:27– | 1.4.3 | deep sleep #2 (10 min 1 s after the wake) | 0.55 | 1.0 | 0.0 | 4.02 |

The 1.2.0 row was taken with meter fw 1 (fewer conversions), so its
peak is not comparable; the averages are. Peaks from 21:18 on use meter
fw 3.0.1 (581 conversions/s).

## Data

Not committed (size): on Dave's laptop, `docs/test-reports/2026-12-16-power-31.csv`
(100 ms history, 22:09:27–23:49:27) and `…-power-31-10s.csv` (10 s
summaries, 21:18:32–23:45:42); copies in OneDrive `Claude/Projects/BuzzAir`.
