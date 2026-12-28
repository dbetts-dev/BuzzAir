# 13 LEDs on a controller (prototype)

A 13-pixel piece (14 until Dec 28; the case's ring holds 13) of the WS2812B strip on a battery-powered controller.
**Compiles; not yet on hardware, nothing below is measured.**

| | S3 SuperMini | XIAO ESP32-C3 |
| --- | --- | --- |
| Build | `controller_s3_leds` | `controller_c3_leds` |
| Data, through 330 Ω | GPIO5 | D3 (GPIO5) |
| Power switch, high = on | GPIO6 | D10 (GPIO10) |
| Strip + (through the switch) | B+ | BAT+ |
| Strip − | GND | GND |
| Picture | [S3](images/controller-leds-s3.png) | [C3](images/controller-leds-c3.png) |

The pictures come from `tools/draw_led_strip_wiring.py`.

## Wiring notes

- **From the cell, not 5V or 3V3.** On the S3 the 5V rail sits behind the
  battery diode and is what the battery reading measures; LED current
  through it would lower both. At cell voltage the 3.3 V data line is also
  high enough (the datasheet wants 2.7 V).
- The datasheet range is 3.7–5.3 V. Below about 3.7 V the strip is out of
  spec: expect blue and white to fade first. To be seen on ours.
- **The switch** (AO3401A P-MOSFET, 2N3904, 100k / 10k / 100k) is what
  makes it workable on a cell: each pixel draws 0.6–1 mA doing nothing, so
  13 add 8–13 mA to a controller that rests at 2–5 mA. A bare GPIO can't
  drive the MOSFET: 3.3 V on the gate of a part fed 4.2 V leaves it partly
  on. R3 keeps the strip off while the chip sleeps or boots.
- C1 is on the cell side of the switch, so turning the strip on doesn't
  pull the cell down while it charges.
- Without the switch the firmware works the same; the dark draw stays.
- C3: not D4 (GPIO6), which has a pull-up at reset.

## What it shows (first guess, to be settled with Dave)

| State | Strip | Estimated LED current, at most |
| --- | --- | --- |
| Idle, locked out | off, power cut | 0 |
| Armed | all soft white, 10 % | 100 mA |
| Winner | three green flashes, then steady green 40 % | 200 / 126 mA |
| Hive lost | first pixel: amber double blink, red before sleep | ~25 mA |
| LED show | all in this controller's show color | up to the limit |

Looks and limits: `lib/common/strip_look.h` (test:
`tests/strip_look_test.cpp`) and `LED_STRIP_*` in `lib/common/config.h`.
The number of LEDs is `LED_STRIP_COUNT` there (13), or
`-D LED_STRIP_COUNT=14` in the build flags; nothing else changes.
Every frame is dimmed to fit **200 mA**, or 80 mA once the reported cell is
under 3.5 V. The XIAO C3 reports no cell voltage without its divider, so it
always uses 200. The estimate counts 20 mA per color at full plus 1 mA per
pixel, the high end for these parts.

Presses go first: the strip isn't written while one is waiting to be sent.
Radio rest only starts once the strip is off.

## Bench check without a Hive

Hold the game button (GPIO4 to GND, not BOOT) while switching the power on,
for 3 s. The radio stays off and each press steps to the next look: armed,
winner, red, blue, white at the limit, power cut, powered but dark. Put the
AirMeter in the cell lead and note each one. RST or 10 minutes untouched
goes back to normal.

Or over USB serial, in the running controller, while no round is on:
`strip test` runs count (one pixel walking), red, green, blue, armed,
winner, Hive lost, white at the limit and dark, round and round; `strip 0`
to `strip 8` hold one; `strip stop`; `strip state` prints write counters.

To measure: dark with power cut and with power on, armed, winner, white at
the limit, and whether the board restarts on a low cell.

## Updates

The version ends in `L` (`1.9.11L`). The image carries the same marker as
the plain controllers', so it can go by radio to one controller
(`"only"`). A fleet-wide update puts the plain firmware back.
