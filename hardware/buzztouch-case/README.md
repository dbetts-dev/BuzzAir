# BuzzTouch case

3D-printed two-part case for BuzzTouch (board #21): DFRobot DFR0669 3.5"
480x320 touch display, FireBeetle 2 ESP32-C5 (DFR1222, 25.4 x 60 mm) and a
PKCELL 2000 mAh LiPo (38 x 59.75 x 7.62 mm, measured). Landscape,
screen-first. Source: parametric OpenSCAD `buzztouch_case.scad`; STLs are
exported from it. 3D viewer: `viewer/index.html`.

## v3 (current, not yet printed)

![exploded](BuzzTouch_v3_render_exploded.png)

**100.5 x 66.5 x 18.6 mm.** Layout "A": the FireBeetle stands upright at the
pin-header end (antenna at the top corner, USB-C out of the bottom edge),
the battery lies beside it at the top-left. Display at the top, 5 mm strip
below it.

| Part | Print | Hardware |
| --- | --- | --- |
| `BuzzTouch_Bezel_v3.stl` (10.5 mm deep) | face down, no supports | 4 x M2 x 6 self-tapping (display) |
| `BuzzTouch_Tray_v3.stl` (8.1 mm + 3 mm tongue) | back face down, no supports | 2 x M2 x 16 self-tapping (tray to bezel) |

- Bezel: window 75.4 x 51.0 with a 45° chamfer, shifted 2.2 mm toward the
  pin-header end (v2's window fitted well on #21). Display posts on the
  module's holes, a ledge under its bottom edge with a gap for the ribbon,
  and two screw bosses in the strip below the screen.
- Tray: tongue nests inside the bezel's thinned rim; two hooks click into
  windows in the top wall, two screws from the back hold the bottom. Ribs
  locate the battery and a rail guides the FireBeetle (it is captive between
  the tray floor and the display). USB-C opening in the bottom wall.
  "BuzzTouch" engraved on the back.
- No button pinholes and no power switch (Dave, Dec 15).

### Still to measure

| Parameter | Now | Why |
| --- | --- | --- |
| `hole_dx`, `hole_dy` | 91 x 50 | v2's long-way screw spacing (DFRobot's 90) printed short |
| `usb_off` | 0 | USB-C centre vs the FireBeetle's centre line |
| `fb_parts` | 6.0 | tallest part on the FireBeetle (battery plug) |
| `back_parts` | 2.0 | tallest part on the display's back |

## History

- v1: bezel only, all display numbers from the datasheet.
- v2: bezel from a photo of #21 (window offset, posts clear of the glass,
  ribbon notch); measured glass stack 3.61 mm. Printed: window good, long-way
  screw spacing short.
- v3: case 5 mm taller for the measured battery (layout A), back tray added,
  hole spacing 91.

Commands: `openscad -o BuzzTouch_Bezel_v3.stl -D 'part="bezel"' buzztouch_case.scad`
(`tray`, `assembly`, `exploded`, `mock` for the stand-in parts).
