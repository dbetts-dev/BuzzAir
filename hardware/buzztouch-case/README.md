# BuzzTouch case

3D-printed two-part case for BuzzTouch (board #21): DFRobot DFR0669 3.5"
480x320 touch display, FireBeetle 2 ESP32-C5 (DFR1222, 25.4 x 60 mm) and a
PKCELL 2000 mAh LiPo (38 x 59.75 x 7.62 mm, measured). Landscape,
screen-first. Source: parametric OpenSCAD `buzztouch_case.scad`; STLs are
exported from it. 3D viewer: `viewer/index.html`.

## v10 (current, not yet printed)

![exploded](BuzzTouch_v10_render_exploded.png)
![tray](BuzzTouch_v10_render_tray_inside.png)

**100.5 x 66.5 x 18.6 mm.** Layout "A": the FireBeetle stands upright at the
pin-header end (antenna at the top corner, USB-C out of the bottom edge),
the battery lies flat beside it, top edge against the top-left screw column. Display at the top, 5 mm strip
below it.

| Part | Print | Hardware |
| --- | --- | --- |
| `BuzzTouch_Bezel_v10.stl` (10.5 mm deep) | face down, no supports | |
| `BuzzTouch_Tray_v10.stl` (8.1 mm + 3 mm tongue) | back face down, no supports | 4 x M2 x 14 self-tapping for the whole case |

- Bezel: window 75.4 x 51.0 with a 45° chamfer, shifted 2.2 mm toward the
  pin-header end (v2's window fitted well on #21). Posts on the display's
  4 holes and a ledge under its bottom edge with a gap for the ribbon.
- Tray: tongue nests inside the bezel's thinned rim. Four columns sit on the
  display's holes; 4 screws from the back go through the columns and the
  display into the bezel posts, so one set of screws clamps the display and
  closes the case (symmetric 90 x 50 pattern on the back). The battery lies
  between the columns on the left, the FireBeetle between rails on the
  right (captive between floor and display). USB-C opening in the bottom wall.
- Both parts have a 0.6 mm 45° chamfer on the edge that sits on the bed
  (less elephant's foot); nothing is engraved on a bed face.
- Screw columns are 6 mm with a flared foot on the floor and merge into the
  side walls; counterbores are 1 mm deep (the floor is 1.6).
- USB-C opening hugs the receptacle (9.4 x 3.7) with a 12.6 x 6.6 recess
  outside, leaving 0.8 mm of wall so the plug seats fully.
- FireBeetle pocket: full-length rails, 0.25 mm per side, an end stop, no
  bumps. The left rail is notched 2-21.5 mm from the USB end (BOOT button and
  the board's battery plug), the right rail 2-12 mm (RST button).
- Battery: flat, top edge against the top-left screw column, 6 mm walls on
  top, bottom and right end at 0.3 mm per side (tape it down). The bottom
  wall stops 10 mm short and the right end wall 12 mm short of the
  bottom-right corner, so the leads get out to the board's plug.
- No button pinholes and no power switch (Dave, Dec 15).

### Still to measure

| Parameter | Now | Why |
| --- | --- | --- |
| `fb_parts` | 6.0 | tallest part on the FireBeetle (battery plug) |
| `back_parts` | 2.0 | tallest part on the display's back |

## History

- v1: bezel only, all display numbers from the datasheet.
- v2: bezel from a photo of #21 (window offset, posts clear of the glass,
  ribbon notch); measured glass stack 3.61 mm. Printed: window good, long-way
  screw spacing short.
- v3: case 5 mm taller for the measured battery (layout A), back tray added
  (2 hooks + 2 screws in the strip below the screen), hole spacing 91.
- v4: replaced hooks and the 2 bunched screws with 4 screws through the
  display's own holes (Dave found the 2 screws odd).
- v5: long-way hole spacing back to 90, measured centre to centre on #21.
- v6: v5's first print failed (layers lifted and were dragged). Removed the
  engraved name from the tray's bed face, added bed-edge chamfers.
- v7: v6 printed and fitted; fixed screw columns (v6's counterbore was deeper
  than the floor, so the columns barely touched it and one broke off),
  USB-C opening hugs the connector, snug FireBeetle pocket.
- v8: v7 tray fitted with the parts: battery stood upright (lying flat it sat
  on the board's battery plug and could not move up past the top-left screw
  column), 6 mm battery walls, FireBeetle bumps removed and 0.25 mm per side
  (the board would not go in), notch for the battery plug. USB-C confirmed
  centred.
- v9: Dave: battery back to flat, top against the screw column (it fits),
  BOOT and RST notches. Keeps v8's taller walls and looser bump-free pocket.
- v10: the right screw columns' flared feet stuck 1.2 mm into the FireBeetle
  pocket at the floor (found when Dave asked); feet trimmed flush with the
  pocket, checked by intersecting the tray with both pockets (empty).

Commands: `openscad -o BuzzTouch_Bezel_v10.stl -D 'part="bezel"' buzztouch_case.scad`
(`tray`, `assembly`, `exploded`, `mock` for the stand-in parts).
