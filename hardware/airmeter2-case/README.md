# AirMeter 2 case (XIAO C5 + two INA228s)

Two-channel AirMeter: one Seeed XIAO ESP32-C5 and two Adafruit 5832
INA228 breakouts. Parametric OpenSCAD in `airmeter2_case.scad`, built on
the AirMeter v9 case (`../airmeter-case/`), which printed and fit: same
corner board holds, snap-on lid, walls and heights.

`AirMeter2_layout_options.png`: the layouts considered (Dec 18). Dave
picked B (in a row) with the changes below.

## v1 (current, printed and confirmed working by Dave Dec 18)

- Outside 95.1 x 30.6 x 16.1 mm. Base + snap lid (4 tabs), no screws.
- XIAO centred on the USB-C end wall.
- INA #1 against the bottom wall, terminal block up; its leads leave
  through the top wall. INA #2 turned 180° against the top wall,
  terminal block down; its leads leave through the bottom wall.
- Turning INA #2 staggers the two facing STEMMA QT sockets by 8.3 mm, so
  the INA #1 to INA #2 plugs sit side by side in the 10 mm gap instead
  of butting (two plugs face to face would need about 14 mm).
- Lead holes 7.2 mm wide (4 x 22 AWG), open up to the lid, one pair
  opposite each terminal block. Labels follow the terminal: VIN+ is IN
  (from the cell), VIN− is OUT. INA #1: OUT 1 left, IN 1 right; INA #2
  (turned): IN 2 left, OUT 2 right.
- 6 mm lane between each terminal block and its wall for the wires and
  the splice of the minus wires.
- INA #2 needs its A0 jumper closed (I2C 0x41).
- 3D viewer: `viewer.html`.

Guesses: `gap_ii` (10 mm between the INAs) and `lane` (6 mm).
