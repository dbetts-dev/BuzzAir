# Power matrix, Dec 17, 2026 (board #31)

Board #31 (controller 1, S3 SuperMini, MAC D4:05:92:49:8F:34) on its
700 mAh cell through the AirMeter (#17, fw 3.0.1), USB unplugged.
Controller and Hive #13 on fw 1.5.0 (PR #102), Bridge #15, channel 11.
`tools/power_matrix.py`, 5 s settle + 30 s measured per step, one
setting changed at a time from normal (80 MHz, radio always listening).
Steps 1-10 ran 14:29-14:37 UTC; steps 11-17 were rerun after the meter
read fix (de92168) and checked against the meter's own history.

| Step | Setting | Avg mA | vs normal | Peak mA | Min mA | Cell V |
| --- | --- | --- | --- | --- | --- | --- |
| baseline | normal | 94.06 | 0 | 190 | 91.7 | 4.035 |
| led_off | LED off | 93.60 | −0.46 | 186 | 91.3 | 4.023 |
| led_white | LED full white | 100.08 | +6.01 | 193 | 97.5 | 4.019 |
| cpu_160 | CPU 160 MHz | 99.28 | +5.21 | 193 | 97.0 | 4.020 |
| cpu_240 | CPU 240 MHz | 105.62 | +11.56 | 203 | 103.5 | 4.017 |
| tx_8dbm | TX 8 dBm | 94.14 | +0.07 | 139 | 90.8 | 4.020 |
| tx_2dbm | TX 2 dBm | 93.25 | −0.81 | 107 | 90.6 | 4.021 |
| sensors_off | no battery/temp reads | 93.70 | −0.36 | 115 | 90.7 | 4.019 |
| hello_60s | HELLO every 60 s | 93.61 | −0.45 | 102 | 91.2 | 4.018 |
| ps_50 | ESP-NOW power save, 250/500 ms | 62.99 | −31.08 | 114 | 31.0 | 4.032 |
| ps_25 | power save, 125/500 ms | 47.57 | −46.49 | 193 | 30.8 | 4.019 |
| ps_10 | power save, 50/500 ms | 37.97 | −56.09 | 192 | 30.3 | 4.028 |
| light_25 | light sleep, 125 ms awake / 500 | 42.40 | −51.66 | 194 | 22.1 | 4.017 |
| light_10 | light sleep, 50 ms awake / 500 | 32.35 | −61.71 | 198 | 21.5 | 4.029 |
| light_10_ledoff | light 50/500, LED and sensors off | 32.48 | −61.58 | 191 | 22.2 | 4.026 |
| radio_off | Wi-Fi stopped | 31.83 | −62.23 | 40 | 30.3 | 4.030 |
| deep_sleep | deep sleep (timer) | 0.56 | −93.50 | 1 | 0.0 | 4.036 |

## Findings

- The radio's listening time is the driver: ~62 mA of the 94 mA. A 10 %
  listening window takes the board to 32-38 mA.
- With the radio off the board still draws ~31 mA: that is the CPU
  awake at 80 MHz plus the board. Deep sleep is 0.56 mA, so the board's
  own quiescent draw is small; the ~30 mA is the awake chip.
- Light sleep beats power save at the same window by ~5 mA, but its
  floor (min 21.5 mA at 100 ms resolution) is far above what a
  light-sleeping S3 should draw. Open item: read the controller's
  serial log for refused light sleeps, and check whether the sleeps
  are as long as asked.
- CPU clock: 160 MHz +5 mA, 240 MHz +12 mA over 80 MHz.
- LED white +6 mA. LED off, sensors off, 60 s HELLOs and lower TX power
  each save under 1 mA on average; 2 dBm cuts the transmit peaks from
  190 to 107 mA.
- After ps_50 the controller took more than 15 s to show alive on the
  Hive again (the script now waits 30 s). Every other step was back
  within 1-4 s.

## Data

On Dave's laptop (not committed): `power-matrix-#31-2026-12-17-0929.csv`
(steps 1-10), `-0949.csv` (steps 11-17), `-0928.csv` (baseline check).
