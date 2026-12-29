# Controller case 2: XIAO C3 + IoT Button BFF

Handheld controller for the Seeed XIAO ESP32C3 under an Adafruit IoT
Button BFF (#5666): a grip, and a snap-on cap that holds both boards, a
printed push button and a light pipe over the BFF's LED. USB-C comes out
of the side of the cap. A tray in the grip holds the battery, its
connector and the antenna, and its top holds the boards up from below. 30 x 38 x 112 mm, plus 5 mm of button. Open
`viewer.html` in a browser to turn it, cut it in half or pull it apart.
The other design is [S3 + LED strip](../controller-s3-led/).

![Assembled, pulled apart and cut in half](render.png)

**Status: fit-tested.** Cap v6, the button and the light pipe
are printed and fit. Tray v11 is v10 (printed, works) with a looser fit in
the grip, 0.3 mm per side, not printed yet. Grip v12 is v10 (printed) plus the bee on
the USB side, not printed yet. Wire runs are still being checked. Radio strength in the closed case is not
measured yet; the battery covers the lowest quarter of the antenna.

## Print these

All STLs are already the right way up for printing. Bambu A1, 0.4 mm
nozzle. Use a 0.2 mm gap between brim and part.

| File | Part | Material |
| --- | --- | --- |
| `BuzzAir_C3BFF_Grip_v12.stl` | Grip, closed bottom, name etched on one flat side and the bee on the USB side, to paint in; 5 mm outer brim | PLA |
| `BuzzAir_C3BFF_Cap_v6.stl` | Cap, lid down, no supports | PLA |
| `BuzzAir_C3BFF_Tray_v11.stl` | Tray for battery and antenna; its top holds the boards up and has a pocket for a 1/4 W resistor across the XIAO. On its back, no brim, supports only at that end | PLA |
| `BuzzAir_C3BFF_Button_v4_5mm.stl` | Button, stands 5 mm above the cap | PLA |
| `BuzzAir_C3BFF_LightPipe_v5.stl` | Light pipe, 1 mm above the cap | clear PETG |

PLA and PETG need different bed temperatures, so the light pipe
goes on its own plate.

For clean letters, print the grip at 0.16 mm layers with the seam on one of
the two narrow rounded edges, because both flat sides are etched.

## Putting it together

1. Cap upside down: drop in the light pipe, then the button.
2. Lower the boards in, BFF first, 2 to 3 mm back from the USB side. The
   two long supports beside the light hold that end up. Then slide them
   forward until the USB socket sits in its hole.
3. Battery in the tray's clips, connector in the bay above it, antenna
   flat on the tray's back. Lay the battery wires and the antenna cable
   into the open slot at the top of the tray and plug everything in.
4. Slide the tray into the grip until its three tabs rest on the rim,
   then snap the cap on.

## Sizes it is built around

Calipers, mm: BFF top to far side of the USB shell 8.65, BFF top to
button top 5.69, pins 4.74 below the XIAO (not trimmed), XIAO
20.92 x 17.77, back edge of the BFF to the button housing 2.12, bare
strips beside the light 9.75 center to center, battery 17.30 x 50.41.
Antenna (Seeed A-01), from its data sheet: 40 x 20 x 0.2.

## Changing it

`build_case.py` rebuilds every part, with the sizes near the top. For a
4 or 6 mm button, change `button4(5)` in `build()`.
`python build_case.py check` compares the parts with the saved STLs and
tests that they clear each other, the boards, the battery and the
antenna, also while the boards and the tray go in.

`source/` holds the two STL-only starting points: the plain cap v6.3
(outside shape and snap joint) and the plain grip v8.5, which has an open
bottom. The bee comes from
`../controller-s3-led/etch_grip.py`. The font in `fonts/` is Space Grotesk, under the SIL Open Font License (`fonts/OFL.txt`).
