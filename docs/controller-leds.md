# 13 or 14 LEDs on a controller (prototype)

A 13-pixel piece (14 until Dec 28; the case's ring holds 13) of the WS2812B strip on a battery-powered controller.
On board #38 (S3) since Dec 27, wired without the power switch.
Currents are measured on that board, except where marked.
The S3 SuperMini case with the ring under the lid holds 14.

Releases carry one S3 controller image, `controller_s3_leds14`, for every S3:
without a strip nothing changes, and with 13 LEDs the 14th pixel's data is
simply unused (moving shows skip one step in 14).

| | S3 SuperMini | XIAO ESP32-C3 |
| --- | --- | --- |
| Build, 13 LEDs | `controller_s3_leds` | `controller_c3_leds` |
| Build, 14 LEDs | `controller_s3_leds14` | `controller_c3_leds14` (not run on a board yet) |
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

## What it shows

The whole strip copies the onboard LED (Dave, Dec 28), from fw 1.9.14L:

| State | Strip | Strip current while lit |
| --- | --- | --- |
| Idle | slow blue blink, dim (40/255) | see below |
| Armed | solid white, 100 % | ~224 mA |
| Winner | fast green blink, 100 % | ~80 mA (calculated), half the time |
| Locked out | off | ~8 mA without the power switch |
| Hive lost | amber double blink, red before sleep, dim | ~20 mA (calculated), briefly |
| LED show | each LED its own part of the effect, 100 % | up to ~224 mA |

Whole controller (#38, no power switch, AirMeter, Dec 28, cell 4.0 to 4.1 V):

| | Average |
| --- | --- |
| Idle, strip blinking, radio resting | 16 mA (about 8 mA more than without a strip), ~44 h on 700 mAh |
| Breathe show, green / red / blue | 120 / 127 / 128 mA, of which ~100 is the radio kept awake |
| Full white | 324 mA, 440 mA peak; the cell dipped 0.1 V, no restart |

In a show the strip is a row of its own, like BuzzLight: rainbow, wave,
chase, bounce, sparkle, fire, police, fill and the Christmas effects move
around the 13 LEDs, the same on every controller except the random ones.
Breathe, strobe, count and sync light all of them together. The onboard LED
still shows this controller's place in the row of controllers.
A board with one pixel (C3 + BFF) shows its place in that row too, so a chase
passes from controller to controller (fw 1.9.22).

The S3's onboard LED is as bright as the C3 + BFF's pixel: it follows the
brightness below, and is dim for idle and Hive lost (fw 1.9.22).

**Brightness:** the console's LED shows tab, "Controller LED strips", 0 to
100 %. The Hive (fw 1.9.14) saves it and sends it in the beacon, so every
strip follows within half a second; raw command
`{"buzzair":"strip_level","pct":60}`. With an older Hive the strip runs at
100 %. The brightness of a show is for the onboard LEDs and BuzzLight only.

**Limits** (`StripBudget` in `lib/common/strip_look.h`, test
`tests/strip_look_test.cpp`; values `LED_STRIP_*` in
`lib/common/config.h`). A frame over the limit is dimmed evenly:

- Reported cell under 3.7 V: 160 mA. Under 3.5 V: 80 mA. A XIAO C3 without
  the battery divider can't tell and has no such limit.
- Heat: full white is about 0.9 W inside a small PLA cap (cap temperature
  not measured). Once the one-minute average reaches 150 mA, after about a
  minute of full white from cold, the strip is held to 150 mA until it has
  cooled down. The colors of a show don't get there.

**Always fit a cell.** On USB alone the strip runs from the board's charger
(~100 mA): #38's chip sat at 66 °C that way, 22 to 30 °C with a cell.

The calculation counts 6 mA per color at full plus 0.6 mA per pixel, for
this strip; another kind may take two or three times that. The number of LEDs is `LED_STRIP_COUNT` (13);
`controller_s3_leds14` sets it to 14 in its build flags, nothing else changes.
Both report the same version; `strip state` over USB prints `leds=13` or `leds=14`.

Presses go first: the strip isn't written while one is waiting to be sent.
Radio rest goes on between rounds with the strip blinking: it is written at
the onboard LED's blink edges, except right before a beacon.

## Bench check without a Hive

Hold the game button (GPIO4 to GND, not BOOT) while switching the power on,
for 3 s. The radio stays off and each press steps to the next look: armed,
winner, red, blue, idle blink, power cut, powered but dark. Put the
AirMeter in the cell lead and note each one. RST or 10 minutes untouched
goes back to normal.

Or over USB serial, in the running controller, while no round is on:
`strip test` runs count (one pixel walking), red, green, blue, armed,
winner, idle, Hive lost and dark, round and round; `strip 0`
to `strip 8` hold one; `strip stop`; `strip state` prints write counters.

Still to measure: a real armed round, the cap's temperature at full white,
and whether the board restarts on a low cell.

## XIAO C3 with the IoT Button BFF

Env `controller_c3_bff`: a XIAO ESP32-C3 with Adafruit's IoT Button with
NeoPixel BFF (5666) on its back, no other wiring. The BFF's button is on A2
(GPIO4, the game button) and its NeoPixel on A3 (GPIO5, the strip's data
pin), powered from 3V3, so it also lights on battery. The firmware treats
it as a strip of one pixel, and `tools/strip_test.py` works on it. The
XIAO needs its U.FL antenna.

## Updates

The version ends in `L` (`1.9.20L`). The image carries the same marker as
the plain controllers', so it can go by radio to one controller
(`"only"`). A fleet-wide update puts the plain firmware back.
