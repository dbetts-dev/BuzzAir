# Controller case 4: plug-in XIAO C3, 16 mm button, 14 LEDs

Handheld controller that drops into a charger: the XIAO ESP32C3 stands at
the bottom of the grip with its USB-C in the middle of the bottom. The cap
holds only the 16 mm push button (Adafruit 1445) and a ring of 14 LEDs, and
comes off with one 4-pin 1.25 mm plug. 30 x 38 x 112 mm plus the button.
Open `viewer.html` in a browser to turn it, cut it in half or pull it apart.

![Assembled, tray from both sides, cut in half](render.png)

**Status: drawn, not printed.** The parts clear each other in the model.
Two sizes still need a check before printing, see below.

## Print these

All STLs are already the right way up. Bambu A1, 0.4 mm nozzle, 0.2 mm gap
between brim and part.

| File | Part | How |
| --- | --- | --- |
| `BuzzAir_C3Plug_Cap_v1.stl` | Cap, the shape of the S3 + LED strip cap | lid down; white PLA, or clear PETG with 0.12 mm layers and tree supports from the plate as in [S3 + LED strip](../controller-s3-led/) |
| `BuzzAir_C3Plug_LEDRing_v2.stl` | LED ring | closed top down, no supports |
| `BuzzAir_C3Plug_Tray_v1.stl` | Tray | on its flat back, no supports |
| `BuzzAir_C3Plug_Grip_v1.stl` | Grip v13 outside, new inside and bottom | upright, 0.16 mm layers, 5 mm outer brim |

## Wiring

| Pin | From | To |
| --- | --- | --- |
| 1 LED + | BAT+ | strip +5V |
| 2 LED data | D3 (GPIO5) through 330 ohm | strip DIN |
| 3 button | D2 (GPIO4) | button |
| 4 ground | GND | strip GND and the button's other tab |

A 100 uF or larger capacitor between LED + and ground fits below the
battery plug, as does the optional strip power switch from
[controller-leds.md](../../../docs/controller-leds.md). Without the switch
the strip draws about 8 mA even when dark. Check pin 1 on both halves of
the plug before connecting: 1.25 mm pigtails often come with the order
reversed.

The firmware build is `controller_c3_leds14`. It compiles, but has not run on
a board yet and is not in the releases.

## Putting it together

1. Cap: cut the strip right behind its last LED and lay it around the ring,
   wires inwards through the slot. Push the ring up into the cap and lay the
   button's nut inside it, flats to the long sides. Put the button in from
   above and turn the button: the ring holds the nut, and the nut clamps the
   ring against the lid. Leave the lock washer out. Then solder the cap's
   half of the 4-pin plug.
2. Board: solder the wires, no pin headers. Hook the USB end into the tray
   and press the other end in until the tab clicks. Lift the tab with a
   fingernail to take it out.
3. Antenna on the flat back of the tray, cable through the window. Battery,
   its plug, and the tray's half of the 4-pin plug go in from the other
   side. One 2.5 mm cable tie holds battery and plug.
4. Slide the tray into the grip until both arms click. Pinch them to get it
   out again.
5. Join the 4-pin plug just below the rim and snap the cap on.

## Sizes it is built around

From Seeed's KiCad file: board 20.955 x 17.78 x 1.6, pad and part
positions. Calipers: back of the board to the far side of the USB shell
4.52, shell 2.14 past the board, battery 17.30 x 50.41, battery plug
25.54 x 11.52 x 8.94, button nut 19 across flats and 2.2 thick. The
button's thread needs to reach 5.6 mm below the rim for a full nut.

To check before printing:

- **4-pin plug:** drawn as 6.75 x 3.2 x 8 per half, a Molex 51047 listing.
- **Battery strip:** the raised strip may be up to 8 mm wide; it points at
  45 degrees towards the battery plug.

The bottom is agreed with the charging dock: socket in the exact middle,
long side along the 38 mm side, its face 0.5 mm up, a bevel from
9.70 x 3.85 to 8.55 x 2.70 around it, and 0.4 mm off the outer edge. The
push of the plug goes into a solid stop behind the board and from there
through the tray's two arms into the grip.

The antenna sits high in the grip, because its cable does not reach the cap
from down here.

## Changing it

`build_case.py` rebuilds every part, with the sizes near the top.
`python build_case.py check` compares the parts with the saved STLs and
tests that they clear each other, also while the board, tray and cap go in.
