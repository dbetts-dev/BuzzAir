# Controller case 1: S3 + push button + LED strip

Handheld controller for the ESP32-S3 SuperMini: a grip, a drop-in holder
for the board and battery, and a snap-on lit cap with a push button and a
ring of 13 LEDs. 30 x 38 x 112 mm. Open `viewer.html` in a browser to turn
it, cut it in half or pull it apart. The other design is
[C3 + BFF](../controller-c3-bff/).

![Assembled, logo side, pulled apart and cut in half](render.png)

## Print these

All STLs are already the right way up for printing. Bambu A1, 0.4 mm
nozzle, 3 walls, PLA unless noted.

| File | Part | How it was printed |
| --- | --- | --- |
| `BuzzAir_S3LED_Grip_v8.5_etched_v2.stl` | Grip with the bee and BuzzAir name | 0.20 mm layers, no supports, 5 mm outer brim |
| `BuzzAir_S3LED_Holder_v9.6.stl` | Holder for the S3 and battery | flat on its back, 0.20 mm, no supports, no brim |
| `BuzzAir_S3LED_LEDRing_v9.10.stl` | LED ring | 0.20 mm, Arachne walls, no supports, no brim |
| `BuzzAir_S3LED_LitCap_v9.8.stl` | Lit cap | lid down, 0.12 mm, solid infill, tree supports from the plate only; clear PETG |

The wrench for the button's nut is in [`tools/`](../tools/).

Use a 0.2 mm gap between brim and part. The grips were first printed with
0.1 mm, and some brims were too hard to peel off.

## Putting it together

1. Press the S3 into the holder. Two spring fingers hold it by its bare
   edges, clear of the button wires.
2. Battery in, raised strip facing away from the plug. The plug sits
   beside the battery.
3. Slide the holder in from the top of the grip until both arms click.
   The USB-C ends up flush with the bottom. Pinch the two clips to
   release it.
4. Wrap the 13-LED strip around the ring, wires through the slot, and
   press the ring onto the holder's prongs.
5. Button in the cap, washer and nut inside. The nut's flats must face
   the long sides (within 5 degrees) to clear the ring. Snap the cap on.

## Sizes it is built around

Calipers, mm. Button: threads 15.8, rim 18.91, nut 19 across flats and
2.2 thick. Battery (ELXJAR 14500, 700 mAh): 50.41 long, 17.30 across the
raised strip. Connected battery plug: 25.54 x 11.52 x 8.94. LED strip:
160 per metre, 3.0 wide, 1.4 thick.

## Changing it

`build_case.py` rebuilds the lit cap, holder and LED ring, with their
sizes at the top. `python build_case.py check` compares them with the
saved STLs and tests that no parts overlap.

The etched grip is the same one as in [C3 + BFF](../controller-c3-bff/),
whose `build_case.py` cuts the logo into the plain grip.
`source/grip_v8.5.stl` is that plain grip, and can be printed instead.

The three parts in `source/` are STL only: no build script for them was
found, so changes to those start from the mesh. The lit cap is
cut from `source/cap_v6.3.stl`, a plain cap that also fits this grip and
holder. Holder v9.6 is `source/holder_v8.5.stl` plus the prongs and posts
that take the LED ring.
