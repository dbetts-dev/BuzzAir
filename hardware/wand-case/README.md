# BuzzAir wand case

Handheld controller case: a grip, a drop-in holder for the ESP32-S3
SuperMini and battery, and a snap-on cap with the button. 30 x 38 x 112 mm.
Two caps: a plain one, and a lit one with a ring for 13 LEDs. Open
`viewer.html` in a browser to turn it, cut it in half or pull it apart.

![Assembled, pulled apart and cut in half](BuzzAir_Wand_render.png)

## Print these

All STLs are already the right way up for printing. Bambu A1, 0.4 mm
nozzle, 3 walls, PLA unless noted.

| File | Part | How it was printed |
| --- | --- | --- |
| `BuzzAir_Wand_Grip_v8.5.stl` | Grip | 0.20 mm layers, no supports, 5 mm outer brim |
| `BuzzAir_Wand_Holder_v9.6.stl` | Holder for the S3 and battery | flat on its back, 0.20 mm, no supports, no brim |
| `BuzzAir_Wand_Cap_v6.3.stl` | Plain cap | lid down, 0.20 mm, tree supports from the plate only |
| `BuzzAir_Wand_LitCap_v9.8.stl` | Lit cap | lid down, 0.12 mm, solid infill, tree supports from the plate only; clear PETG |
| `BuzzAir_Wand_LEDRing_v9.10.stl` | LED ring, for the lit cap | 0.20 mm, Arachne walls, no supports, no brim |
| `BuzzAir_Wand_NutWrench_v1.stl` | Wrench for the button's nut | 4 walls, no supports, no brim |

Use a 0.2 mm gap between brim and part. The grips were first printed with
0.1 mm, and some brims were too hard to peel off.

A plain wand is grip + holder + plain cap. A lit wand is grip + holder +
LED ring + lit cap. The same holder fits both.

## Putting it together

1. Press the S3 into the holder. Two spring fingers hold it by its bare
   edges, clear of the button wires.
2. Battery in, raised strip facing away from the plug. The plug sits
   beside the battery.
3. Slide the holder in from the top of the grip until both arms click.
   The USB-C ends up flush with the bottom. Pinch the two clips to
   release it.
4. Lit wand only: wrap the 13-LED strip around the ring, wires through
   the slot, and press the ring onto the holder's prongs.
5. Button in the cap, washer and nut inside. In the lit wand, the nut's
   flats must face the long sides (within 5 degrees) to clear the ring.
   Snap the cap on.

## Sizes it is built around

Calipers, mm. Button: threads 15.8, rim 18.91, nut 19 across flats and
2.2 thick. Battery (ELXJAR 14500, 700 mAh): 50.41 long, 17.30 across the
raised strip. Connected battery plug: 25.54 x 11.52 x 8.94. LED strip:
160 per metre, 3.0 wide, 1.4 thick.

## Changing it

`build_wand.py` rebuilds the lit cap, holder and LED ring, with their
sizes at the top. `python build_wand.py check` compares them with the
saved STLs and tests that no parts overlap in the assembled wand.

The grip v8.5, plain cap v6.3 and holder v8.5
(`source/holder_v8.5.stl`, the starting point for v9.6) are STL only: no
build script for them was found. Changes to those have to start from
the mesh.
