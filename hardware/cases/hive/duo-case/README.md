# Hive + Bridge cases, v1 (not printed yet)

One design, four cases: two ESP32-S3 SuperMinis or two XIAO ESP32C3s with
A-01 film antennas, either end to end or side by side. Drawn from scratch for
BuzzAir by `build_hive.py`. 3D view: open `viewer.html` in a browser.

![All four cases](render.png)

| Case | Outside, mm | Files |
| --- | --- | --- |
| S3 end to end | 25.2 x 65.2 x 11.0 | `BuzzAirHive_S3_EndToEnd_*` |
| S3 side by side | 46.0 x 33.2 x 11.0 | `BuzzAirHive_S3_SideBySide_*` |
| C3 end to end | 25.2 x 85.2 x 10.8 | `BuzzAirHive_C3_EndToEnd_*` |
| C3 side by side | 47.6 x 44.8 x 10.8 | `BuzzAirHive_C3_SideBySide_*` |

## What is different from the earlier cases

- **BOOT and RESET holes** for a paper clip. The Bridge forgets its saved
  Wi-Fi when BOOT is pressed in the first seconds after a start: press RESET,
  then BOOT. Before, that meant opening the case.
- **Names on the outside**: HIVE and BRIDGE, beside or pointing to their ports.
- **Boards drop straight in**, already wired together: the USB openings are
  open at the top and the lid closes them.
- **Room for the wires and power diodes**: 3 mm under the boards.
- **S3 end to end: 14.5 mm between the boards**, where the two ceramic antennas
  face each other. It was about 2 mm. The effect on range is not measured.
- **Snap-on lid** with the arms and windows of the BuzzTouch case v11. To open,
  press the hooks in through the windows with a small screwdriver.

## Printing

Base floor down, lid top face down, no supports. 9 g (S3) or 12 g (C3) a set.

## Check before printing

- **No header pins under the boards**: they need more than the 3 mm there.
- The S3 button positions were read from the seller's photo, and the XIAO button
  height is a guess.
- On the XIAO, look which of the two buttons is marked B (BOOT): both have a hole.
- The C3 film antenna lies flat on the floor, half of it under the board, as in
  the older C3 case.

## Build

    pip install trimesh shapely manifold3d mapbox_earcut scipy networkx fonttools
    python build_hive.py .

It rebuilds the STLs and checks them: parts are solid, lid and base do not touch
except where they should, nothing hits the boards, diodes or antennas, the boards
can go straight in, and the hooks catch. Font: Space Grotesk (`fonts/OFL.txt`).
