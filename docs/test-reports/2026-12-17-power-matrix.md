# Power matrix, Dec 17, 2026 (boards #31, #32, #14, #16)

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

## Board #14, Seeed XIAO ESP32-C3 (2:58 PM ET)

Controller 10, `controller` build fw 1.5.2, cell through the meter to
the BAT pads at ~3.90 V. No user LED and no battery divider on this
build. 240 MHz is above the C3's maximum (160), so cpu_240 stayed at
the normal clock.

| Step | Avg mA | vs normal | Peak | Min | Sleeps (refused, early, % asleep) |
| --- | --- | --- | --- | --- | --- |
| baseline | 79.86 | 0 | 220 | 74.6 | |
| led_off / led_white | 80.08 / 80.06 | ~0 | 215 | 74.2 | |
| cpu_160 | 83.28 | +3.42 | 219 | 77.5 | |
| cpu_240 (not supported) | 80.18 | +0.32 | 216 | 74.6 | |
| tx_8dbm / tx_2dbm | 80.17 / 80.38 | ~0 | 142 / 114 | 74.4 | |
| sensors_off / hello_60s | 80.39 / 80.26 | ~0 | 214 / 84 | 74.6 | |
| ps_50 / ps_25 / ps_10 | 49.70 / 34.26 / 25.15 | −30 / −46 / −55 | ~200 | 18.2 | |
| light_25 / light_10 | 37.68 / 28.44 | −42 / −51 | 219 | 18.0 | 74 (0, 0, 75 / 90 %) |
| light_10_ps | 28.74 | −51.13 | 210 | 18.2 | 74 (0, 0, 90 %) |
| light_10_wifioff | 9.01 | −70.86 | 218 | −0.1 | 73 (0, 0, 89 %) |
| light_5_2s | 17.70 | −62.16 | 219 | 4.8 | 19 (0, 0, 95 %) |
| light_5_2s_wifioff | 4.49 | −75.38 | 223 | −0.2 | 19 (0, 0, 94 %) |
| radio_off | 18.77 | −61.09 | 20 | 18.0 | |
| deep_sleep | −0.04 (meter offset) | −79.9 | 0 | −0.5 | |

## Board comparison so far (fw 1.5.2)

| | XIAO C3 (#14) | S3 SuperMini (#32) | C3 lower by |
| --- | --- | --- | --- |
| Always listening | 79.9 | 103.6 | 23 % |
| Awake, radio off | 18.8 | 32.8 | 43 % |
| Light sleep 10 %, radio on | 28.4 | 32.4 | 12 % |
| Light sleep 10 %, Wi-Fi off (0.5 s arm) | 9.0 | 13.5 | 33 % |
| Light sleep 2 s, Wi-Fi off | 4.5 | 7.3 | 38 % |
| Deep sleep | ~0 (under 0.1) | 0.57 | — |

- The XIAO C3 is lower at every level; the biggest gaps are the awake
  CPU and the board's sleep overhead.
- With Wi-Fi off between listens its floor is ~0, so the average is
  almost all wake windows plus the radio restart: shortening the
  window (listening just for the Hive's beacon) is the main lever.
- radio_off took 9 s to rejoin (S3: 3-4 s).

Raw: `power-matrix-#14-2026-12-17-1457.csv` on Dave's laptop.

## Board #16, Seeed XIAO ESP32-C5 (4:42-5:20 PM ET)

Controller 11 (MAC 10:BD:A3:CE:82:E4), `controller_c5` build, cell
through the meter to the BAT pads at ~3.85 V (DVM: BAT+ 3.85 V, 3V3
3.29 V, no loss in the battery path). No battery divider on this build.

On fw 1.5.2 the first light sleep with Wi-Fi running (light_25, then
light_10 on a retry) killed the radio: it kept sleeping and waking
(~19 mA, floor ~13 mA) but never sent again, and after the hold it sat
at a flat ~62 mA until RST. Fw 1.5.3 makes the C5 stop Wi-Fi around
every light sleep, which fixes it; on the C5 the plain and `wifioff`
light steps are now the same thing. Once it hung, the USB port also
stopped answering: flash needed BOOT+RST download mode.

| Step | fw | Avg mA | vs normal | Peak | Min | Sleeps (refused, early, % asleep) |
| --- | --- | --- | --- | --- | --- | --- |
| baseline | 1.5.2 | 83.25 | 0 | 231 | 74.5 | |
| led_off / led_white | 1.5.2 | 82.36 / 83.54 | ~0 / +1.2 | 197 | 74.5 | |
| cpu_160 / cpu_240 | 1.5.2 | 85.37 / 85.80 | +2.1 / +2.6 | 268 | 74.2 | |
| tx_8dbm / tx_2dbm | 1.5.2 | 83.05 / 83.00 | ~0 | 199 / 124 | 74.9 | |
| sensors_off / hello_60s | 1.5.2 | 82.99 / 83.05 | ~0 | 200 / 89 | 75.0 | |
| ps_50 / ps_25 / ps_10 | 1.5.2 | 54.21 / 39.29 / 30.74 | −29 / −44 / −53 | ~200 | 23.7 | |
| light_10 | 1.5.3 | 9.61 | −73.6 | 201 | −0.2 | 73 (0, 0, 88 %) |
| light_10_wifioff | 1.5.3 | 9.47 | −73.8 | 203 | −0.3 | 73 (0, 0, 88 %) |
| light_5_2s | 1.5.3 | 4.70 | −78.6 | 188 | −0.2 | 19 (0, 0, 94 %) |
| light_5_2s_wifioff | 1.5.3 | 4.69 | −78.6 | 187 | −0.3 | 19 (0, 0, 94 %) |
| radio_off | 1.5.2 | 25.15 | −58.1 | 27 | 23.8 | |
| deep_sleep | 1.5.2 | −0.07 (meter offset) | −83.3 | 0 | −0.6 | |

Not run: light_25, light_10_ledoff, light_10_ps (duplicates on the C5).

## Three-board comparison (mA)

| | XIAO C5 (#16) | XIAO C3 (#14) | S3 SuperMini (#32) |
| --- | --- | --- | --- |
| Always listening | 83.3 | 79.9 | 103.6 |
| Power save 10 % | 30.7 | 25.2 | 41.2 |
| Awake, radio off | 25.2 | 18.8 | 32.8 |
| Light sleep 10 %, Wi-Fi off (0.5 s arm) | 9.5 | 9.0 | 13.5 |
| Light sleep 2 s, Wi-Fi off | 4.7 | 4.5 | 7.3 |
| Deep sleep | ~0 | ~0 | 0.57 |

- Sleeping with Wi-Fi off between listens, the two XIAOs are even and
  about a third below the S3 SuperMini.
- Awake, the C3 is cheapest; the C5 costs ~6 mA more with the radio off.
- The XIAOs feed the regulator straight from the cell; the S3 SuperMini
  loses 0.3-0.8 V in its B+ diode first.

Raw: `power-matrix-#16-2026-12-17-{1642,1655,1658,1716}` on Dave's laptop
(1658 = the 1.5.2 hang).
