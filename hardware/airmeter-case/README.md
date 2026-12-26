# AirMeter case (power meter, board #17)

3D-printed case for the AirMeter (formerly BuzzAir-Meter): board #17, a
Seeed XIAO ESP32-C5 running the meter firmware (`docs/power-meter.md`),
plus an Adafruit 5832 INA228 breakout.

Parametric OpenSCAD in `airmeter_case.scad`; measured or datasheet values
are tagged, guesses are tagged `[GUESS]`.

## v9 (current, printed and confirmed good by Dave Dec 17)

Dave (Dec 17): the v4-v8 ledge ring and side walls sat right where the
XIAO's castellated pins and their solder bumps are.
- Both boards are now held only at their 4 corners: a 1.5 mm square pad
  under each corner (outside the pin rows, which start about 2.1 mm in
  from the short edges) and a snug L-shaped guide around it. The long
  edges and the whole underside are open for soldering, wires and
  solder bumps. Nothing sits under the middle of the boards, so the
  back pads (BAT+/BAT-, test pads) are clear too.
- 1 mm clear under both boards (Dave: no more needed); case 71.2 x
  33.1 x 16.1 mm.
- "USB" on the lid turned 180°.

## v8 (superseded)

Dave's notes from looking over v7 (Dec 17):
- Lid flat inside: antenna pocket removed.
- Bigger lead holes: the lid's clamp tabs are gone and its lip is cut
  away over each hole, so each hole is 7.2 x 3.8 mm, open from its floor
  to the underside of the lid. The zip-tie anchors inside take the pull.
- No pry notch in the base's long wall.

## v7 (superseded, printed by Dave Dec 17 for a fit test)

- INA228 from Adafruit's fab print (Dave): board 25.4 x 20.32 mm (was
  25.8 x 20.2 from the store listing), two locating pegs (2.1 mm) through
  its mounting holes 0.10 in in from the corners on the terminal-block
  edge, STEMMA QT gaps moved to the sockets' real position (centre about
  9 mm from the header edge), terminal block shown centred on that edge.
  Case 71.2 x 33.1 x 16.1 mm.

## v6 (superseded)

- No pins under either board (Dave): both sit on 1 mm ledges (were 2
  and 3 mm), so the case is 71.6 x 33 x 16.1 mm. Lead holes confirmed
  ample.

## v5 (superseded)

- Terminal block height measured by Dave: 8.6 mm above the PCB top
  (`tb_h`, was a guess of 8.5). Still 1.5 mm under the lid; case
  71.6 x 33 x 18.1 mm.

## v4 (superseded)

- Each board sits in a snug pocket: 0.15 mm clearance per side, walls
  1.2 mm thick rising 1 mm above the board top, and a ledge ring under
  the board's edge (so parts and pads underneath stay clear).
- XIAO: walls on 3 sides (the USB end is the case wall), 7 mm lift
  notch in the far-end wall to get a fingertip or small screwdriver
  under the board.
- INA228: the long case wall on one side, pocket walls on the other 3,
  8 mm gaps in the middle of both short ends for the STEMMA QT plugs; the
  gap toward the leads goes down to the floor and doubles as the lift
  notch.

## v3 (superseded)

- Each lead hole takes 4 x 22 AWG wires side by side (a JST SM 2-pin
  pigtail and an Adafruit JST PH battery pigtail in parallel), so the
  meter goes between either connector type: hole 7.2 x 1.8 mm from
  `wire_d = 1.7` (guess, measure one wire). Lid tabs still press each
  row 0.3 mm.
- Zip-tie anchors widened to match and moved toward the end wall.
  Splice bay stays 12 mm (Dave: no more room needed); case 71.6 x 33 x 18 mm.

## v2 (superseded)

- Snap-on lid, no screws: four springy tabs (8 mm wide, 1.2 mm thick,
  9 mm long) hang from the lid just inside the long walls, and a 0.7 mm
  hook on each clicks into a groove in the wall. A notch in the middle of
  one long rim takes a fingernail or small screwdriver to lift the lid.
  `close = "screws"` in the .scad brings back the v1 screw version.
- Lid hold-down pins stop at the lid (in v1 they poked through the top).
- 1.5 mm clearance over the INA228 terminal block (was 0.8), so the case
  is 71.6 x 33 x 18 mm.
- 3D viewer: `viewer.html` (open in a browser).

## v1 (superseded)

- Outside 71.6 x 33 x 17.3 mm. Base + flat lid, 4 x M2 x 16 self-tapping
  screws from the top (countersunk).
- XIAO at one end on two ledges with side guides, USB-C through the end
  wall (opening for the plug's metal shell, 9.8 x 4 mm).
- INA228 flat in the middle on corner ledges, L-shaped corner guides so
  both STEMMA QT sockets stay free. 8 mm lane on the terminal-block side
  for the wires.
- Lead end: two notches (OUT, IN) for flat twin lead, 4.4 x 2.2 mm. The
  lid's tabs press 0.3 mm onto each lead; a zip-tie anchor behind each
  notch takes the pull. Free space here for the splice of the two minus
  wires and the meter's GND.
- Lid: hold-down pins on the XIAO's far corners and the INA228's
  non-terminal corners, a 38 x 12 x 0.5 mm pocket underneath for the
  stick-on FPC antenna, and "AirMeter", "IN", "OUT", "USB" engraved on
  top. "AirMeter #17" is engraved under the base.

Print: base open side up, lid top face down (the lid STL is already
flipped), 0.2 mm layers, no supports.

## To check before printing

- Lead size (`lead_w`, `lead_h`), terminal block height (`tb_h`), XIAO
  USB-C height (`usb_z`).
- Whether the XIAO or INA228 has header pins pointing down (`x_under`,
  `i_under`).
- The FPC antenna's size (pocket) and cable length.
