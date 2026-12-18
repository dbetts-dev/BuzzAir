# Power meter: measuring controller current with the INA228

A bench tool for the power-saving work (see `docs/roadmap.md`, "S3s run
hot"). A spare board reads an **Adafruit 5832** (INA228, 15 mΩ shunt,
I2C 0x40, STEMMA QT) placed in the controller's battery lead, and prints
current, voltage and mAh over USB. Measure before and after each
firmware change, same cell, same distance from the Hive.

![Wiring](images/power-meter-wiring.png)

## Parts

- Adafruit 5832 INA228 breakout. **Close the VBUS jumper** on its back
  (or wire VBUS to VIN+): without it the voltage column reads 0. The
  current and mAh work either way.
- The meter board, on USB to the PC: **board #17, a Seeed XIAO
  ESP32-C5** (env `power_meter_c5`, Dave's pick, Dec 16). A spare S3
  SuperMini (`power_meter_s3sm`) or XIAO ESP32-C3 (`power_meter_c3`)
  works too.
- The controller under test with its cell and power switch.

## Wiring

| From | To |
| --- | --- |
| Meter 3V3 (not 5V: the INA228 pulls SDA/SCL up to its VIN) | INA228 VIN |
| Meter GND | INA228 GND |
| Meter SCL: #17 XIAO C5 **D5** (GPIO24); S3 SuperMini GPIO9; XIAO C3 D5 (GPIO7) | INA228 SCL |
| Meter SDA: #17 XIAO C5 **D4** (GPIO23); S3 SuperMini GPIO8; XIAO C3 D4 (GPIO6) | INA228 SDA |
| Cell + (through the power switch) | INA228 **VIN+** |
| INA228 **VIN−** | Controller **B+** |
| Cell − | Controller **B−**, and also the meter's GND |

The picture shows an S3 SuperMini as the meter; on #17 the same four
wires go to the XIAO's 3V3, GND, D4 and D5 pins. The STEMMA QT cable carries 3V3, GND, SCL and SDA in one plug if the
meter board has the matching socket; otherwise four jumper wires. Only
the red lead goes through the INA228. The grounds must be tied, or the
reading floats.

**Unplug the controller's USB while measuring.** On USB it runs from
5 V and its charger pushes current back into the cell, which shows as
negative mA.

The SDA/SCL pins are set in `platformio.ini` (`METER_SDA`,
`METER_SCL`) if another pair suits the wiring better.

## Flash and run

```
pio run -e power_meter_c5 -t upload --upload-port COMxx
py tools\power_log.py COMxx --label baseline --minutes 30
```

Or, for the live graph:

```
py tools\power_console.py COMxx
```

## Power Console (live graphs)

`tools/power_console.py` opens a page at http://127.0.0.1:8770/ on the
PC the meter is plugged into (pyserial only, no other installs). Since
fw 3.0 the meter also serves this page itself over Wi-Fi (see below).
Open the page as a file, or add `?sim`, to try it with a simulated
controller (nine scenarios, from idle to a low-battery brownout).

- **Graphs:** current (line = average, band = lowest to highest
  reading in each step) and cell voltage, on a shared time axis.
  Window 10 s to 1 h or the whole run; scale to the peaks, to the
  average line, or from 0. Hover for values; scroll to zoom; Space
  pauses; the arrow keys move back and forth while paused.
- **Key numbers:** now, average, peak (and when), floor, cell voltage,
  power, mAh and mWh used, elapsed, and a runtime estimate for the cell
  size typed in (700 mAh by default; remembered).
- **Measure a stretch:** drag across a graph for its length, average,
  peak, floor, charge, power, cell range and runtime.
- **Marks and segments:** press a chip (idle, armed, no hive, LED show,
  sleep) or type a label and Enter (M jumps there) when the controller
  changes state. The Segments table gives each state's numbers from
  its mark to the next; "copy table" copies it as Markdown, and a
  row click selects that stretch.
- **Rate:** 100 ms lines, or 10 ms to see radio bursts in detail.
- **Record** saves everything (with marks) to
  `docs/test-reports/power-<name>-<time>.csv`. **Reset** clears the
  page and restarts the meter's clock, mAh and mWh.
- `--replay FILE.csv` opens a saved recording (or a `power_log.py`
  file) for review; `--demo` runs a simulated meter to try the page.
- The header shows the meter firmware, the INA228's die temperature
  and conversions per second; a banner warns if readings are missed.

`power_log.py` restarts the meter's clock and mAh, saves
`docs/test-reports/power-<label>-<time>.csv`, prints a summary every
10 s and, at the end, the average, peak, mAh and what that average means
for a 700 mAh cell. `pio device monitor` works too.

## Output

One CSV line every 100 ms (10 ms after `f`):

| Column | Meaning |
| --- | --- |
| `t_s` | seconds since start or reset |
| `mA` | average current over the last 100 ms |
| `peak_mA` | highest reading in those 100 ms |
| `V` | cell voltage at VIN+ (VBUS jumper) |
| `avg10_mA` | average over the last full 10 s |
| `peak10_mA` | highest reading in that 10 s |
| `mAh` | charge used since start, from the INA228's own accumulator |
| `min_mA` | lowest reading in the line's period (fw 2.0) |
| `mW` | mA × V for the line (fw 2.0) |
| `mWh` | energy used since start, from the INA228's energy accumulator (fw 2.0) |

Lines starting with `#` are comments (start banner, 10 s summaries,
`# info,...` status). Typed commands: `r` resets time, mAh and mWh;
`q` pauses the lines, `g` resumes them; `f` fast (10 ms) lines, `s`
standard (100 ms); `i` prints the info line.

## On its own: Wi-Fi, setup page and console on the meter (fw 3.0)

Since fw 3.0 the meter works like the Hive Bridge: it needs no laptop.
The same Power Console page is built into the firmware.

- **First start, or no network saved:** the meter makes its own open
  network **BuzzAir-Meter-xxxxxx** (5 GHz channel 36 on the C5, channel
  1 on the S3/C3, never the Hive's channel 11). Join it from a phone
  and the welcome page pops up; the console is at http://192.168.4.1.
- **Wi-Fi settings** (welcome page, or `/wifi`): pick your network and
  type its password there. It is kept only in the meter's flash and is
  never shown again. Optional: a band choice (C5: 5 GHz only, the
  default, or any band) and a **console password**. The meter restarts
  and joins; the console is then at http://buzzair-meter.local (or the
  IP it prints on USB).
- **Can't join** (25 s): it opens its own network again and, while
  nobody is on it, tries your network every 3 minutes.
- **Console password:** every page then asks for it (user `buzzair`).
  It is also the OTA password; without one, OTA uses the Wi-Fi
  password.
- **On the meter's console:** everything from the laptop version
  except Record; instead, **CSV** downloads the meter's history (about
  100 minutes at 100 ms on the C5's PSRAM, 5 minutes on boards
  without it). Marks, Reset, rate and the meter log all work from a
  phone.
- **Firmware updates:** `/update` takes a `.bin` from the browser
  (`.pio/build/power_meter_c5/firmware.bin`), or over the network:

  ```
  set PLATFORMIO_UPLOAD_FLAGS=--auth=<console or wifi password>
  pio run -e power_meter_c5_ota -t upload
  ```

  Readings pause during the upload and the board restarts on the new
  firmware. A failed upload keeps the old firmware.
- **USB commands:** `W<ssid><TAB><password>` Enter saves a network,
  `O` Wi-Fi on, `o` Wi-Fi off (USB only, no radio; remembered), `X`
  forgets the network and console password.

On #17 (C5) Wi-Fi stays on 5 GHz, clear of the Hive's 2.4 GHz ESP-NOW,
and readings continue at full rate (starting Wi-Fi costs about 6% of
readings for the 10 s it takes). The S3/C3 meters only have 2.4 GHz:
turn Wi-Fi off (`o`) on those while measuring radio behaviour.
The first flash with fw 3.0 must be over USB.

## Two channels: a second INA228 (fw 3.1)

A second Adafruit 5832 makes the meter measure two controllers at once,
for example an S3 next to a XIAO through the same overnight run.

1. On the second board, **bridge the A0 address jumper** on the back.
   That moves it from 0x40 to 0x41. Close its VBUS jumper too, as on
   the first one.
2. Daisy-chain it from the first board's spare STEMMA QT socket. One
   cable from the meter powers both.
3. Put it in the second controller's battery lead, wired the same way
   (cell + to VIN+, VIN− to B+, all grounds tied).

The first board (0x40) is **channel A**, and the meter needs it. The
second (0x41) is **channel B**. The meter finds it at start-up, or
within 5 s when it is plugged in later, and logs "channel B: INA228
found". Each channel has its own mAh and mWh, and Reset zeroes both.

- **USB lines:** with B present, each line carries ten more columns
  with the same names prefixed `B_` (`B_mA`, `B_peak_mA`, `B_V`, ...).
  The header line is printed again when B comes or goes. Without B,
  the output is the same as fw 3.0.
- **Console:** an **A | B** switch appears in the top bar, showing each
  channel's present current. The graphs, readouts, segments and
  measurements follow the selected channel. Marks are shared.
- **CSV download:** adds `B_` columns.
- **API:** `/api/data` adds `ma2`, `peak2`, `min2`, `v2`, `mw2`, `mah2`,
  `mwh2`. The info line adds `ina_b`, `conv_s_b` and `late_b`.
- **Scripts:** `power_matrix.py --meter-channel b`, and
  `fleet_battery_log.py --meter-board-b #16`, which logs the board on B
  alongside the board on A (`--meter-board`).

Both chips share the bus and the sampler. Each still reads about 580
conversions a second, shown as "Readings" in the console.

The AirMeter case (v9) holds one INA228. The second board sits outside
it on its STEMMA cable.

## Timing (fw 2.0)

Readings are taken by their own high-priority task, not the main loop.
Every INA228 access holds one lock (fw 2.1.1), so the task can't cut
into the loop's voltage and mAh reads.
It polls the INA228's conversion-ready flag and reads each conversion
exactly once, so every reading stands for the same ~1.7 ms of chip
time and printing to USB can't skew the averages. The 10 s summary
says how many conversions per second were read (about 580 means none
missed) and how many were read without the flag ("late"). The `mAh`
and `mWh` columns come from the chip's own accumulators, which add
up every conversion in hardware, so they stay exact whatever the
board is doing. (One quirk: the chip's energy register is unsigned,
so while the cell charges mAh counts down but mWh still counts up.)

The INA228 converts about every 1.7 ms (shunt 280 µs, bus 150 µs,
4-sample average), so `peak_mA` catches most radio bursts but not a
sub-millisecond spike's true top. The `mAh` column comes from the chip's
charge register, which adds up every conversion, so it is accurate
even when the 100 ms lines miss a burst. Full scale is about 2.7 A
(±40.96 mV range on the 15 mΩ shunt).

## What to measure

Run each for a few minutes and note `avg10_mA` in each state:

1. Game **idle** (controller blinking blue).
2. **Armed** (solid white): the LED's worst case.
3. **No Hive** in range: the re-scan loop.
4. An LED show, if it will be used at shows.

Then repeat on each firmware change (80 MHz CPU, dimmer LED, radio
power save between rounds, sleep with no Hive) to see what each one
actually saves.

## Baseline every controller

`tools/controller_baseline.py` measures one controller after another on
the same cell and meter, with almost no typing. It reads the #17 meter
over Wi-Fi and the BuzzAir console (Hive Bridge page or the laptop
console) for presses, arming and each controller's own report.

```
py tools\controller_baseline.py --console http://<bridge or console address>
```

Close any open console page first: the console feeds one live stream.

For each board:

1. Put the cell (through the meter) on the controller; its USB unplugged.
2. Wait until its LED blinks in step with the others.
3. Press its game button.

The script then does the rest (about 80 s): finds the board from the
press (number from `tools/console_tags.json`), waits 10 s, logs 45 s
idle, arms every controller for 20 s, resets, and reads the controller's
fw, reported battery, temperature and signal. It adds a row to
`docs/test-reports/baseline-<time>.csv`, prints the table so far, beeps,
and waits for the next board. Ctrl+C ends it.

Columns: idle mA (average, peak, minimum), armed mA, the cell at the
meter, the battery the board reports and the gap between the two (about
0.7–0.9 V on #30 and #31: a power loss between B+ and the board), chip
temperature and signal. Times can be changed with `--settle`, `--idle`
and `--armed`. Each window is also marked on the meter's graph.

## Power lab: one controller through test settings (fw 1.5.0)

`tools/power_matrix.py` steps one controller through test settings and
measures each with the meter. The controller stays on its cell through
the meter, USB unplugged; the settings go by radio. Needs the Hive and
the controller on fw 1.5.0 or later.

```
py tools\power_matrix.py --list
py tools\power_matrix.py --console http://<bridge> --id 1
py tools\power_matrix.py --console http://<bridge> --id 1 --only baseline,ps_25,light_10
```

Each step is a Hive `power` command (see the command list at the top of
`src/buzzair_hive/main.cpp` and `PowerPacket` in `lib/common/packet.h`):
the controller flashes white for 200 ms (a marker on the meter graph),
takes the setting for the hold time, then goes back to normal by itself.
Radio off restarts the controller at the end; deep sleep wakes on a
timer and boots. The script waits for the controller to be back on the
Hive before the next step, and stops if it does not come back.

The built-in plan changes one setting at a time from normal, so each
row's "vs baseline" is that setting's cost or saving: LED off / white,
CPU 160 / 240 MHz, transmit power 8 / 2 dBm, sensors off, HELLO every
60 s, ESP-NOW power save with a 50 / 25 / 10 % wake window, light sleep
between 25 / 10 % windows, radio off, deep sleep. About 13 minutes.
Results: `docs/test-reports/power-matrix-<board>-<time>.csv` and `.md`.

From fw 1.5.1 the controller reports its light-sleep counts by radio at
the end of each step (sleeps, refused, ended early, % of the step
asleep): USB serial on the S3 goes dead after the first light sleep.
Three diagnostic steps look for what holds the light-sleep floor up:
`light_10_ps` (modem sleep on), `light_10_wifioff` (Wi-Fi stopped for
each sleep) and `light_5_2s` (100 ms awake every 2 s).

Bench only: in the power-save and light-sleep steps the controller can
miss the game state, which is what these steps are measuring.
Light sleep in the Arduino build is done by hand (no automatic light
sleep: power management is off in the prebuilt core); the controller's
serial log counts light sleeps that the chip refused.
