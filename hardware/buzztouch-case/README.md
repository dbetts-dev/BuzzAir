# BuzzTouch case

3D-printed case for BuzzTouch (board #21): DFRobot DFR0669 3.5" 480x320
touch display, FireBeetle 2 ESP32-C5 (DFR1222, 25.4 x 60 mm) and a
2000 mAh LiPo. Landscape, screen-first. Source is parametric OpenSCAD
(`buzztouch_bezel.scad`); STLs are exported from it.

## Front bezel v2 (current, not yet printed)

![drawing](BuzzTouch_Bezel_v2_drawing.png)

- Outside 100.5 x 61.5 mm, 12.0 mm deep, R5 corners, 2.4 mm walls.
- Window 75.4 x 51.0 mm (active area 73.44 x 48.96 + 1.0 per side), shifted
  2.2 mm toward the pin-header end where the picture sits, with a 1.5 mm 45°
  chamfer on the front so the edges of the picture are not shaded.
- The module drops in from the back, glass against the 1.8 mm front face.
  Four 4.0 mm posts on the module's 90 x 50 hole pattern, trimmed flat where
  they meet the glass ends; M2 x 6 self-tapping screws go from the back
  through the PCB into 1.7 mm pilots.
- 16 mm relief in the bottom long wall where the display ribbon exits and
  folds back to the FireBeetle.
- The last 4 mm of the wall is thinned to 1.2 mm so the back shell nests
  inside, with four snap windows on the long walls.
- Print face-down, no supports (the window chamfer is 45°).

v1 (same PR, never printed) had the window centred and posts that could
touch the glass; v2 corrects both from a photo of #21.

Back-shell layout options: [BuzzTouch_layout_options.png](BuzzTouch_layout_options.png).

Render: `openscad -o BuzzTouch_Bezel_v2.stl -D 'part="bezel"' buzztouch_bezel.scad`
(`part="assembly"` / `"section"` add stand-in display parts).
Drawing: `python3 make_drawing.py buzztouch_bezel.scad BuzzTouch_Bezel_v2_drawing.png`.

### Numbers still to measure on #21

Module outline (95 x 55.5), hole pitch (90 x 50, Ø2) and active area
(73.44 x 48.96) come from DFRobot's wiki; `[PHOTO]` values are estimated from
a photo of #21; `[MEASURE]` values are guesses:

| Parameter | Assumed | What to measure |
| --- | --- | --- |
| `stack_t` | 3.61 (measured) | PCB front surface to top of the touch glass |
| `glass_l` x `glass_w` | 86 x 56 (photo) | top glass outline (must clear the posts at x = ±42.8) |
| `glass_off_x` | -0.3 (photo) | glass centre vs PCB centre, along the long side |
| `aa_off_x`, `aa_off_y` | 2.2, 0 (photo) | where the lit picture sits in the glass (FPC side usually has a wider border) |
| `pcb_t` | 1.6 | PCB thickness |

Also wanted for the back shell: the tallest part on the module's back, and
the battery's exact size.

Battery (measured): 38 x 59.75 x 7.62 mm, PKCELL 2000 mAh.
