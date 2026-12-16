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

`power_log.py` restarts the meter's clock and mAh, saves
`docs/test-reports/power-<label>-<time>.csv`, prints a summary every
10 s and, at the end, the average, peak, mAh and what that average means
for a 700 mAh cell. `pio device monitor` works too.

## Output

One CSV line every 100 ms:

| Column | Meaning |
| --- | --- |
| `t_s` | seconds since start or reset |
| `mA` | average current over the last 100 ms |
| `peak_mA` | highest reading in those 100 ms |
| `V` | cell voltage at VIN+ (VBUS jumper) |
| `avg10_mA` | average over the last full 10 s |
| `peak10_mA` | highest reading in that 10 s |
| `mAh` | charge used since start, from the INA228's own accumulator |

Lines starting with `#` are comments (start banner, 10 s summaries).
Typed commands: `r` resets time and mAh, `q` pauses the 100 ms lines,
`g` resumes them.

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
