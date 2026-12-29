# Controller case 2: XIAO C3 + IoT Button BFF

Handheld controller for the Seeed XIAO ESP32C3 under an Adafruit IoT
Button BFF (#5666): a grip, and a snap-on cap that holds both boards, a
printed push button and a light pipe over the BFF's LED. USB-C comes out
of the side of the cap. 30 x 38 x 112 mm, plus 5 mm of button. Open
`viewer.html` in a browser to turn it, cut it in half or pull it apart.
The other design is [S3 + LED strip](../controller-s3-led/).

![Assembled, pulled apart and cut in half](render.png)

**Status: being fit-tested.** The boards, USB, button and light pipe lined
up in the v2 cap. The parts below are newer.

**Not finished:** nothing holds the battery yet. It sits loose in the
grip, below the keeper. The S3 design's holder is too tall for this cap.

## Print these

All STLs are already the right way up for printing. Bambu A1, 0.4 mm
nozzle. Use a 0.2 mm gap between brim and part.

| File | Part | Material |
| --- | --- | --- |
| `BuzzAir_C3BFF_Grip_v8.5_etched_v2.stl` | Grip with the bee and BuzzAir name, 5 mm outer brim | PLA |
| `BuzzAir_C3BFF_Cap_v5.stl` | Cap, lid down, no supports | PLA |
| `BuzzAir_C3BFF_Button_v4_5mm.stl` | Button, stands 5 mm above the cap | PLA |
| `BuzzAir_C3BFF_Keeper_v4.stl` | Keeper, holds the boards up from below | PLA |

Plus one light. All three fit the same cap; the pick is still open:

| Light | Files (`BuzzAir_C3BFF_...`) | Material |
| --- | --- | --- |
| All clear | `LightPipe_v5` | clear PETG |
| White tip | `LightTip_v6` + `LightCore_v6` | white PLA + clear PETG |
| Thin white tip | `LightTip_thin_v6` + `LightCore_thin_v6` | white PLA + clear PETG |

PLA and PETG need different bed temperatures, so the clear parts go on
their own plate.

## Putting it together

1. Cap upside down: drop in the light, then the button. A white tip goes
   in first, then the clear core with its narrow end into the tip.
2. Drop in the boards, BFF first, and push them 2 to 3 mm toward the USB
   hole.
3. Keeper on, with the antenna cable and battery wires through its slot.
4. Antenna flat against the inside of the grip, battery below it. Snap
   the cap on; the keeper then rests on the rim of the grip.

## Sizes it is built around

Calipers, mm: BFF top to far side of the USB shell 8.65, BFF top to
button top 5.69, pins 4.74 below the XIAO (not trimmed), XIAO
20.92 x 17.77, battery 17.30 x 50.41. Antenna (Seeed A-01), from its data
sheet: 40 x 20 x 0.2.

## Changing it

`build_case.py` rebuilds every part, with the sizes near the top. For a
4 or 6 mm button, change `button4(5)` in `build()`.
`python build_case.py check` compares the parts with the saved STLs and
tests that they clear each other, the boards and the battery.

`source/` holds the two STL-only starting points: the plain cap v6.3
(outside shape and snap joint) and the plain grip v8.5, which can be
printed in place of the etched one. The font in `fonts/` is Space
Grotesk, under the SIL Open Font License (`fonts/OFL.txt`).
