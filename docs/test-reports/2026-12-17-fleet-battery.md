# Overnight fleet battery run, Dec 17-18, 2026

All home controllers on fw 1.5.3, normal ready mode (radio always
listening, no presses, no game cycling), Hive #13 idle. Logged by
`tools/fleet_battery_log.py` straight off the Hive's USB port (COM18),
one row per controller per minute, 6:30 PM to 5:25 AM ET. The Bridge
console stream was not involved, so nothing cut the log short (the
Dec 15 run died when a console page took the Bridge's single stream).
AirMeter #17 on #32. Cells sold as 700 mAh LiPo.

Raw: `fleet-battery-2026-12-17-1830.csv` / `.log`, chart
`fleet-battery-2026-12-17.png`.

## Full runs from a full cell

| Unit | Board | Battery path | Runtime | Reported mV start → end |
| --- | --- | --- | --- | --- |
| #14 | XIAO ESP32-C3 | no diode | **10.62 h** | (no battery sense) |
| #16 | XIAO ESP32-C5 | no diode | **9.70 h** | (no battery sense) |
| #36 | S3 SuperMini | Schottky added 10 PM, full cell | 7.47 h | 3988 → 2922 |
| #34 | S3 SuperMini | original diode, ~0.9 V drop | 7.10 h | 3556 → 2854 |
| #31 | S3 SuperMini | Schottky added Dec 17 PM | 5.63 h | 3790 → 2840 |

#36 ran from 9:57 PM; the others from 6:30 PM. #38 has no cell (left out).

## S3 SuperMinis with high-drop diodes (two legs)

These read ~0.7 V low (B+ to 5V drop ~0.7 V), dropped out early, and
got a parallel SS14 Schottky at ~10 PM, then ran on their part-drained
cells.

| Unit | Original diode | After Schottky |
| --- | --- | --- |
| #33 | 0.87 h | +0.29 h |
| #35 | 0.98 h | +0.16 h |
| #37 | 1.88 h | +0.80 h |
| #32 (metered) | 2.53 h | +1.42 h |

#32 on the AirMeter: with the original diode it dropped out with the
cell at 3.61 V under load (263 mAh used). With the Schottky it ran on
to 3.13 V; 476 mAh drawn over the night in total. Its reported mV went
from 0.70 V under the true cell to 0.20 V under.

## Findings

1. **The XIAOs last longest** (9.7-10.6 h vs 5.6-7.5 h for the best
   S3s): lower current and no diode, so the regulator gets the cell
   directly and runs it down to the bottom.
2. **The parallel Schottky fixes the S3's early dropout.** Most S3s
   lost 0.7-0.9 V in the original B+→5V diode (likely a non-Schottky
   part fitted at the factory: #30 already showed it a day after
   arrival). Now fitted on #31, #32, #33, #35, #36, #37, #38; #34 still
   original.
3. **Every S3 ended in a brownout restart loop** that kept drawing
   26-100 mA from the cell, unheard by the Hive. #32's cell went to
   2.5 V (deep discharge). Firmware to-do: after a brownout reset on
   battery, go to deep sleep instead of restarting the radio.
4. **#34 outlasted #31** despite its 0.9 V diode: it ran the S3 at
   ~2.9 V (below the 3.0 V spec), which likely cut its current; or its
   cell is better. Not metered.
5. **Cells vary a lot:** #31 and #36 (both Schottky, full cell) differ
   by 1.8 h. Treat single runs as indicative.

## Next

- Metered XIAO run for its current curve and cutoff voltage.
- Same overnight run in light-sleep listening (light_10 with Wi-Fi off:
  9.0 / 9.5 / 13.5 mA on C3 / C5 / S3 vs 80-104 mA here).
- Brownout → deep sleep in firmware.
