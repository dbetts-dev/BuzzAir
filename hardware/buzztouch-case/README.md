# BuzzTouch case

3D-printed case for BuzzTouch (board #21): DFRobot DFR0669 3.5" 480x320
touch display, FireBeetle 2 ESP32-C5 (DFR1222, 25.4 x 60 mm) and a
2000 mAh LiPo. Landscape, screen-first. Source is parametric OpenSCAD
(`buzztouch_bezel.scad`); STLs are exported from it.

## Front bezel v1 (current, not yet printed)

![drawing](BuzzTouch_Bezel_v1_drawing.png)

- Outside 100.5 x 61.0 mm, 13.0 mm deep, R5 corners, 2.4 mm walls.
- Window 74.6 x 50.2 mm (active area 73.44 x 48.96 + 0.6 per side) with a
  1.5 mm 45° chamfer on the front so the edges of the picture are not shaded.
- The module drops in from the back, glass against the 1.8 mm front face.
  Four 4.4 mm posts on the module's 90 x 50 hole pattern; M2 x 6
  self-tapping screws go from the back through the PCB into 1.7 mm pilots,
  clamping glass to face.
- The last 4 mm of the wall is thinned to 1.2 mm so the back shell
  (board + battery, next) nests inside, with four snap windows on the long
  walls.
- Print face-down, no supports needed (the window chamfer is on the bed side).

Render: `openscad -o BuzzTouch_Bezel_v1.stl -D 'part="bezel"' buzztouch_bezel.scad`
(`part="assembly"` / `"section"` add stand-in display parts).
Drawing: `python3 make_drawing.py buzztouch_bezel.scad BuzzTouch_Bezel_v1_drawing.png`.

### Numbers still to measure on #21

Only the module outline (95 x 55.5), hole pitch (90 x 50, Ø2) and active
area (73.44 x 48.96) come from DFRobot's wiki. These are assumptions marked
`[MEASURE]` in the .scad:

| Parameter | Assumed | What to measure |
| --- | --- | --- |
| `stack_t` | 4.6 | PCB front surface to top of the touch glass |
| `glass_l` x `glass_w` | 85 x 55.5 | top glass outline (must clear the posts at x = ±42.8) |
| `glass_off_x` | 0 | glass centre vs PCB centre, along the long side |
| `aa_off_x`, `aa_off_y` | 0, 0 | where the lit picture sits in the glass (FPC side usually has a wider border) |
| `pcb_t` | 1.6 | PCB thickness |

Also wanted: what sticks out of the module's back (GDI socket, headers) and
its height, for the back shell.
