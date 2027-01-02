# Hive + Bridge cases (C3 v4 printed, fit not confirmed yet; S3 not printed)

One design, four cases: two ESP32-S3 SuperMinis or two XIAO ESP32C3s with
A-01 film antennas, either end to end or side by side. Drawn from scratch for
BuzzAir by `build_hive.py`. 3D view: open `viewer.html` in a browser.

![All four cases](render.png)

| Case | Outside, mm | Files |
| --- | --- | --- |
| S3 end to end, v2 | 25.2 x 65.2 x 11.0 | `BuzzAirHive_S3_EndToEnd_*` |
| S3 side by side, v2 | 46.0 x 33.2 x 11.0 | `BuzzAirHive_S3_SideBySide_*` |
| C3 end to end, v4 | 25.2 x 85.2 x 10.1 | `BuzzAirHive_C3_EndToEnd_*` |
| C3 side by side, v4 | 47.6 x 44.8 x 10.8 | `BuzzAirHive_C3_SideBySide_*` |

## C3 cases, v4

![C3 cases v4](c3-v4.png)

Made because the older C3 case (`../dual-case/` v4) did not stay closed once the
UART wires were soldered on, and the metal cans on the boards got dents. In that
case the boards rest on rails right under the soldered pads, and a ridge in the
lid ends 0.47 mm above each can. Solder thicker than that pushes the can into
the ridge and the lid up, and only friction holds that lid.

- Nothing of the lid within 1.5 mm above the cans; it holds the boards by their edges.
- The boards rest on spots without solder. 2.9 mm under them (3.0 side by side): the solder on the measured pair sticks out 2.3 mm.
- Four snap hooks near the corners and two catches in the middle.
- 10.1 mm high (was 11.0) and 25.2 wide (was 27).
- "BuzzAir Hive" on the lid, the bee on the bottom, the port names on the side (end to end: on one long side).
- The two power diodes go in the middle, between the boards, not under them.

v4 follows photos of the wired pair: the wires run over the top of the boards,
along the 5V/GND edge. On that edge the lid now has no tabs and only a slim lip,
and the boards' back stops sit in the base, no higher than the board, so the
wires pass over them. v2 would have pressed on the wires; it was never printed. v3 had four holes in the lid.

To open: press the corner hooks in through their windows, then pull.

## What is different from the earlier cases

- **One paper-clip hole, over the Bridge's BOOT button.** Plug the Bridge in, then
  press BOOT within 3 seconds: it forgets its saved Wi-Fi and opens its setup
  network. Do not hold BOOT while plugging in. The lid goes on with the hole at
  the BRIDGE end.
- **Names on the outside**: HIVE and BRIDGE, beside or pointing to their ports.
- **Boards drop straight in**, already wired together: the USB openings are
  open at the top and the lid closes them.
- **Room for the wires**: 3 mm under the boards (2.9 in the C3 end to end), and on the S3 also for the power diodes.
- **S3 end to end: 14.5 mm between the boards**, where the two ceramic antennas
  face each other. It was about 2 mm. The effect on range is not measured.
- **Snap-on lid** with the arms and windows of the BuzzTouch case v11. To open,
  press the hooks in through the windows with a small screwdriver.

## Printing

The lid lettering and the bee are 0.4 mm deep, in the faces that lie on the bed.
Base floor down, lid top face down, no supports. 9 to 12 g a set.

## Check before printing

- **No header pins under the boards**: there is no room for them.
- The S3 button positions were read from the seller's photo, and the XIAO button
  height is a guess.
- On the XIAO, BOOT is the button on the D6 side, RESET the one on the D7 side.
- The C3 film antenna lies flat on the floor, half of it under the board, as in
  the older C3 case.

## Build

    pip install trimesh shapely manifold3d mapbox_earcut scipy networkx fonttools
    python build_hive.py .

It rebuilds the STLs and checks them: parts are solid, lid and base do not touch
except where they should, nothing hits the boards, diodes or antennas, the boards
can go straight in, and the hooks catch. Font: Space Grotesk (`fonts/OFL.txt`).
