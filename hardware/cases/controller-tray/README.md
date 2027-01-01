# Tray for ten controllers

Holds ten controllers upright in two rows of five. One piece,
233 x 89 x 30 mm. Open `viewer.html` in a browser to turn it, cut it in
half, see how it is used and step through the print height.

![Full, from above, empty and from below](render.png)

**Status: v1, printed and good.**

It fits every 30 x 38 mm grip of the [C3](../controller-c3-bff/) and
[S3](../controller-s3-led/) controllers, either way round: number out for a
game, or USB out to charge in the tray. Numbers 1 to 5 read from one side
and 6 to 10 from the other.

## Print these

| File | Part | Material |
| --- | --- | --- |
| `BuzzAir_Tray10_v1.stl` | Tray | PLA |
| `BuzzAir_Tray_fit_test_v1.stl` | One socket, to try the fit first (optional) | PLA |

Print them as they lie, the numbered top plate on the bed, without
supports. Bambu A1, 0.4 mm nozzle:

| Layers | Time | Plastic | |
| --- | --- | --- | --- |
| 0.28 mm, 2 walls | 2 h 42 min | 81 g | how v1 was printed |
| 0.20 mm | 3 h 8 min | 84 g | from the slicer, not printed |

## Changing it

`build_tray.py` rebuilds both parts, with the sizes near the top. Each
socket has 0.5 mm of space around the grip (`CLEAR`), and room for a
glued-on name and bee that stand up to 0.4 mm proud. The grip rests on a
45 degree slope at the bottom, which centers it.
`python build_tray.py check` compares the parts with the saved STLs and
tests that the grip fits all ten sockets both ways round. The grip comes
from `../controller-s3-led/source/`, the font
from `../controller-c3-bff/fonts/`.
