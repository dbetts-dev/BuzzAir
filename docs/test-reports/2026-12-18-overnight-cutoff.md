# Overnight battery-protection run, Dec 18–19 (controller fw 1.6.3)

**Result: pass.** Every controller that can measure its battery stopped
itself at the 3.35 V low-battery cutoff and stayed in deep sleep, with no
brownout restart loops. In the Dec 17 run, on fw 1.5.3, the S3s ended in
brownout loops and ran down until the cells' protection cut out.

## Setup
- Hive #13 (fw 1.5.1) on the laptop USB, on all night. Bridge #15 off.
- Logger `tools/fleet_battery_log.py` on the Hive's USB, one row per controller per minute.
  CSV: `fleet-battery-2026-12-18-2228Z.csv` (on the laptop). Meter labels in it are swapped before 01:09Z.
- AirMeter #17, fw 3.1.0, two channels: A = #16 (XIAO C5), B = #34 (S3).
- Cells (700 mAh class) charged, then all USB pulled at 7:18 PM ET (00:18Z). #38 has no cell and stayed on USB.
- #32 started half charged (3.86 V; its hub slot had been switched off).
- #14 had a 5-minute USB top-up at 8:41–8:46 PM.

## Results

| Unit | Board | Stopped (ET) | Hours on cell | Last report | DVM next morning, disconnected |
| --- | --- | --- | --- | --- | --- |
| #32 | S3 (half charged) | 10:58 PM | 3.7 | 3354 mV | 3.44 V |
| #33 | S3 | 2:11 AM | 6.9 | 3348 mV | 3.42 V |
| #36 | S3 | 2:21 AM | 7.1 | 3352 mV | 3.43 V |
| #35 | S3 | 2:57 AM | 7.7 | 3356 mV | 3.42 V |
| #34 | S3, meter B | 3:29 AM | 8.2 | 3348 mV | 3.44 V |
| #37 | S3 | 3:41 AM | 8.4 | 3348 mV | 3.44 V |
| #31 | S3 | 4:01 AM | 8.7 | 3354 mV | 3.44 V |
| #16 | XIAO C5, meter A | 4:10 AM | 8.9 | 3290 mV | 3.40 V |
| #14 | XIAO C3, no battery sense | 5:58 AM | 10.7 | — | **0 V** (protection tripped) |

On the meters:
- **Awake with the Hive:** #34 (S3) drew about 96 mA, #16 (C5) about 80 mA.
- **Charge delivered, full to cutoff:** #16 753 mAh, #34 654 mAh. The S3 loses some in its B+ diode.
- **Cell under load at cutoff:** #34 3.387 V, #16 3.312 V.
- **Asleep after cutoff:** #34 about 0.6 mA (0.56 shown + 0.08 zero offset). #16 is below the meter's resolution, under 0.1 mA.
- **Meter zero offset:** about −0.08 mA with no load (INA228 offset, about 1 µV on 15 mΩ).

## Findings
1. **The S3 cutoff is accurate.** Every S3 stopped between 3348 and 3356 mV reported. That matches the cell, within about 30 mV of the meter, thanks to the 1.6.2 diode allowance of 410 mV.
2. **The C5 stops late.** It reads about 20 mV low and took four readings past 3350 before acting, so it stopped at 3.31 V true under load. It is still safe. Fix: add a +20 mV correction, or act on the first reading under the cutoff.
3. **The XIAO C3 has no cutoff.** #14 ran until it reset twice (panic, cell sagging), then went quiet, and its protection tripped (0 V). It would need a 2×200k divider from BAT to A1/GPIO3 for battery sense.
4. **The cells recovered to 3.40–3.44 V** with no charger needed to wake them. The protection boards never acted, except on #14.
