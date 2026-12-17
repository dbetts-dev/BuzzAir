# Power matrix, Dec 17, 2026 (boards #31 and #32)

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

## Board #32, fw 1.5.1 (11:25 AM ET)

#31 stopped running on its cell at 10:23 AM: the B+ to 5V diode had
failed (1.61 V across it on the cell, 5V and 3V3 rails at 2.67 V). #32
(controller 2) took over; its diode drops 0.83 V while running, which
is far above a healthy Schottky's ~0.3 V. No step browned out at 4.03 V.
From 1.5.1 the controller reports its light-sleep counts by radio.

| Step | Avg mA | vs normal | Peak | Min | Sleeps (refused, early, % asleep) |
| --- | --- | --- | --- | --- | --- |
| baseline | 103.64 | 0 | 202 | 99.9 | |
| led_off | 103.06 | −0.58 | 201 | 99.7 | |
| led_white | 109.41 | +5.77 | 205 | 105.5 | |
| cpu_160 | 108.38 | +4.74 | 208 | 105.3 | |
| cpu_240 | 115.52 | +11.88 | 216 | 113.0 | |
| tx_8dbm | 103.52 | −0.12 | 160 | 101.1 | |
| tx_2dbm | 103.25 | −0.39 | 134 | 99.2 | |
| sensors_off | 103.10 | −0.54 | 202 | 100.6 | |
| hello_60s | 103.06 | −0.58 | 110 | 100.6 | |
| ps_50 | 69.69 | −33.95 | 200 | 36.0 | |
| ps_25 | 51.97 | −51.67 | 195 | 34.2 | |
| ps_10 | 41.23 | −62.41 | 193 | 33.0 | |
| light_25 | 43.54 | −60.10 | 196 | 18.2 | 74 (0, 0, 75 %) |
| light_10 | 32.40 | −71.24 | 192 | 17.1 | 74 (0, 0, 90 %) |
| light_10_ledoff | 32.24 | −71.40 | 193 | 17.4 | 74 (0, 0, 90 %) |
| light_10_ps | 32.64 | −71.00 | 181 | 18.0 | 74 (0, 0, 90 %) |
| light_10_wifioff | 13.54 | −90.10 | 241 | 1.9 | not reported |
| light_5_2s | 19.68 | −83.96 | 190 | 6.3 | 19 (0, 0, 95 %) |
| radio_off | 32.73 | −70.91 | 40 | 31.2 | |
| deep_sleep | 0.57 | −103.07 | 1 | 0.0 | |

- #32 runs ~10 mA above #31, but every difference matches within
  ~1 mA (CPU 240 +11.9 vs +11.6, LED white +5.8 vs +6.0, light_10 32.4
  vs 32.4, radio off 32.7 vs 31.8, deep sleep 0.57 vs 0.56).
- **Light sleep works:** every sleep taken, none refused or cut short,
  time asleep exactly as asked.
- **The light-sleep floor is the radio kept powered through the sleep:**
  ~17-18 mA with Wi-Fi left started, 1.9 mA with Wi-Fi stopped for each
  sleep. Modem sleep on (light_10_ps) changes nothing.
- light_10_wifioff sent no report and took 4 s to come back: restarting
  Wi-Fi put the radio back on its default channel, so its listening
  windows (and the report) were on the wrong channel. Fixed in 1.5.2
  (returns to the Hive's channel); its mA figure is still a fair cost.
- Longer sleeps (100 ms every 2 s) bring the floor to 6.3 mA even with
  Wi-Fi left on. Next step: light_5_2s_wifioff (added to the plan).

Raw: `power-matrix-#32-2026-12-17-1125.csv` on Dave's laptop.

## Board #32, fw 1.5.2 (12:10 PM ET): Wi-Fi off between listens

| Step | Avg mA | vs normal | Peak | Min | Sleeps (refused, early, % asleep) |
| --- | --- | --- | --- | --- | --- |
| baseline | 102.47 | 0 | 240 | 99.0 | |
| light_10_wifioff (50 ms / 500 ms) | 13.52 | −88.95 | 195 | 2.1 | 73 (0, 0, 89 %) |
| light_5_2s (100 ms / 2 s, Wi-Fi on) | 19.16 | −83.31 | 247 | 4.2 | not reported |
| light_5_2s_wifioff (100 ms / 2 s) | 7.30 | −95.17 | 192 | 1.7 | 19 (0, 0, 94 %) |
| radio_off | 32.83 | −69.64 | 40 | 31.3 | |

- 1.5.2's channel fix works: the Wi-Fi-off step reports and rejoins.
- Within Dave's 0.5 s arm budget, Wi-Fi off between 50 ms listens gives
  13.5 mA (7.6x less than normal). 2 s cycles reach 7.3 mA but would
  delay arming up to 2 s.
- One end-of-step report was lost (light_5_2s), so the radio report is
  best-effort. Rejoins took 3-4 s this run (1 s before), baseline
  included. `buzzair-meter.local` failed to resolve once; use the IP.

Raw: `power-matrix-#32-2026-12-17-1210.csv` on Dave's laptop.
