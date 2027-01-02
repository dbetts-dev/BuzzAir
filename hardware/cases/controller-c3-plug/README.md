# Controller case 4: plug-in XIAO C3, 16 mm button, 14 LEDs

Handheld controller that drops into a charger: the XIAO ESP32C3 stands at
the bottom of the grip with its USB-C in the middle of the bottom. The cap
holds only the 16 mm push button (Adafruit 1445) and a ring of 14 LEDs, and
comes off with one 4-pin 1.25 mm plug. 30 x 38 x 112 mm plus the button.
Open `viewer.html` in a browser to turn it, cut it in half or pull it apart.

![Assembled, tray from both sides, cut in half](render.png)

**Status: drawn, not printed.** The parts clear each other in the model.
Sizes are from calipers, except the two listed below.

## Print these

All STLs are already the right way up. Bambu A1, 0.4 mm nozzle, 0.2 mm gap
between brim and part.

| File | Part | How |
| --- | --- | --- |
| `BuzzAir_C3Plug_Cap_v2.stl` | Cap, the shape of the S3 + LED strip cap with a thinner lid under the button | lid down; white PLA, or clear PETG with 0.12 mm layers and tree supports from the plate as in [S3 + LED strip](../controller-s3-led/) |
| `BuzzAir_C3Plug_LEDRing_v3.stl` | LED ring | no supports |
| `BuzzAir_C3Plug_Tray_v3.stl` | Tray | on its flat back, no supports |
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
   wires inwards through the slot and down through the hole. Ring into the
   cap, button from above, nut from below, without the lock washer: the nut
   clamps the ring against the lid. Then solder the cap's half of the 4-pin
   plug.
2. Board: solder the wires, no pin headers. Hook the USB end into the tray
   and press the other end in until the tab clicks. Lift the tab with a
   fingernail to take it out.
3. Antenna on the flat back of the tray, cable through the window. Battery,
   its plug, and the tray's half of the 4-pin plug go in from the other
   side; the 4-pin half clicks in, its wires in the slot below it. One 2.5 mm cable tie holds battery and plug.
4. Slide the tray into the grip until both arms click. Pinch them to get it
   out again.
5. Join the 4-pin plug just below the rim and snap the cap on.

## Sizes it is built around

From Seeed's KiCad file: board 20.955 x 17.78 x 1.6, pad and part
positions. Calipers: back of the board to the far side of the USB shell
4.52, shell 2.14 past the board, battery 14.27 round, 17.51 over the bump, 50.41 long, battery plug
25.54 x 11.52 x 8.94, button nut 19 across flats and 2.2 thick. The
button has 7.5 mm of usable thread below its rim, which catches 1.85 mm of
the nut. 4-pin plug 7.09 wide, 3.37 thick.

Not measured:

- **4-pin plug, length:** drawn 8 mm per half. The tray's pocket is open at
  the top, so a longer one fits too.
- **Battery bump, width:** drawn 8 mm; up to 9 mm fits.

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
