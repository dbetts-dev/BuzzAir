# 13 LEDs on a controller (prototype)

A 13-pixel piece (14 until Dec 28; the case's ring holds 13) of the WS2812B strip on a battery-powered controller.
On board #38 (S3) since Dec 27, wired without the power switch.
**Currents below are estimates, nothing is measured yet.**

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

## What it shows

The whole strip copies the onboard LED (Dave, Dec 28), from fw 1.9.13L:

| State | Strip | Estimated strip current while lit, at most |
| --- | --- | --- |
| Idle | slow blue blink, dim (40/255) | 54 mA, half the time |
| Armed | solid white, 100 % | 790 mA |
| Winner | fast green blink, 100 % | 270 mA, half the time |
| Locked out | off | 0 |
| Hive lost | amber double blink, red before sleep, dim | ~70 mA, briefly |
| LED show | each LED its own part of the effect, 100 % | up to 790 mA |

In a show the strip is a row of its own, like BuzzLight: rainbow, wave,
chase, bounce, sparkle, fire, police, fill and the Christmas effects move
around the 13 LEDs, the same on every controller except the random ones.
Breathe, strobe, count and sync light all of them together. The onboard LED
still shows this controller's place in the row of controllers.

**Brightness:** the console's LED shows tab, "Controller LED strips", 0 to
100 %. The Hive (fw 1.9.13) saves it and sends it in the beacon, so every
strip follows within half a second; raw command
`{"buzzair":"strip_level","pct":60}`. With an older Hive the strip runs at
100 %. The brightness of a show is for the onboard LEDs and BuzzLight only.

**Limits** (`StripBudget` in `lib/common/strip_look.h`, test
`tests/strip_look_test.cpp`; values `LED_STRIP_*` in
`lib/common/config.h`). A frame over the limit is dimmed evenly:

- Reported cell under 3.7 V: 400 mA. Under 3.5 V: 80 mA. A XIAO C3 without
  the battery divider can't tell, so it always uses 400.
- Heat: full white is about 3 W inside a small PLA cap. Once the one-minute
  average reaches 300 mA (about 27 s of full white from cold) the strip is
  held to 300 mA until it has cooled down. One color alone never gets there; a
  colorful show does after a minute or two.

The estimate counts 20 mA per color at full plus 1 mA per pixel, the high
end for these parts. The number of LEDs is `LED_STRIP_COUNT` (13), or
`-D LED_STRIP_COUNT=14` in the build flags; nothing else changes.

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

To measure: dark with power cut and with power on, idle, armed, winner, and whether the board restarts on a low cell.

## Updates

The version ends in `L` (`1.9.13L`). The image carries the same marker as
the plain controllers', so it can go by radio to one controller
(`"only"`). A fleet-wide update puts the plain firmware back.
