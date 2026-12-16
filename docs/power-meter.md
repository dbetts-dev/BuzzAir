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
PC the meter is plugged into (pyserial only, no other installs). The
meter stays on USB, so its radio stays off and can't crowd the Hive.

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

## Updates over Wi-Fi (fw 2.1)

Wi-Fi is **off** unless OTA is turned on, so by default the meter has
no radio at all. To update #17 without its USB cable:

1. In the Power Console, card **Updates over Wi-Fi**: type the network
   and password, **save**, then **OTA on**. (Over a plain serial
   terminal: `W<ssid><TAB><password>` then Enter, then `O`.) The setting
   is remembered across restarts; **OTA off** (`o`) turns the radio off
   again. `O` does nothing until a network is saved.
2. The meter joins as `buzzair-meter` and prints its IP (or a "can't
   join ... retrying" line every 30 s). On #17 (C5) it is held to
   **5 GHz**, so it stays off the Hive's 2.4 GHz ESP-NOW channel and
   readings continue while it is on. Starting Wi-Fi costs about 6% of
   readings for the 10 s it takes (the 10 s summary shows ~546 instead
   of 581 conv/s); after that it is back to 581. The S3/C3 meters only
   have 2.4 GHz: turn OTA off on those while measuring.
3. Upload (the OTA password is the Wi-Fi password):

   ```
   set PLATFORMIO_UPLOAD_FLAGS=--auth=<wifi password>
   pio run -e power_meter_c5_ota -t upload
   ```

   Add `--upload-port <ip>` if `buzzair-meter.local` doesn't resolve.
   Readings pause during the upload and the board restarts on the new
   firmware. A failed upload keeps the old firmware.

The first flash with fw 2.1 must be over USB.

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
