// AirMeter case v1: base + lid
// Board #17 (Seeed XIAO ESP32-C5, meter fw 3.x) + Adafruit 5832 INA228 breakout.
// IN lead (from the cell) and OUT lead (to the controller's B+/B-) leave the far end through
// open notches (zip-tie anchors inside take the pull); USB-C at the near end.
//
// Units: mm. Seen from the top: +X from the USB end toward the lead end, +Y toward the
// INA228's terminal block, Z = 0 at the bottom of the base.
//
// [DATASHEET] maker's page. [GUESS] not measured yet: check with calipers and change here.

$fn = 40;
part = "assembly";      // base | lid | assembly | exploded | lid_inplace | mock (viewer)

// ---------- Seeed XIAO ESP32-C5 ----------
x_l = 21.0; x_w = 17.8;          // [DATASHEET]
x_t = 1.2;                       // [GUESS] PCB thickness
x_under = 2.0;                   // no pins under the board (Dave, Dec 16); 2 mm for solder bumps from the castellated pins
x_parts = 3.4;                   // [GUESS] tallest part on top (USB-C shell)
usb_z = 1.6;                     // [GUESS] USB-C centre above the PCB top
usb_w = 9.8; usb_h = 4.0;        // opening for the plug's metal shell (plug body stays outside)
usb_stick = 1.0;                 // [GUESS] receptacle sticks out past the PCB edge

// ---------- Adafruit 5832 INA228 ----------
i_l = 25.4; i_w = 20.32;         // [DATASHEET] Adafruit fab print: 1.00 x 0.80 in, long side along X
i_hole_in = 2.54;                // [DATASHEET] mounting holes 0.10 in in from the corners on the terminal-block edge (0.80 in apart)
i_peg_d = 2.1;                   // locating pegs through those holes (M2.5 holes)
stemma_y = 9.0;                  // [DATASHEET] STEMMA QT sockets: centre about 0.36 in from the header edge
tb_x = 7.6; tb_l = 10.2; tb_d = 7.4;   // [DATASHEET] terminal block footprint on the fab print
i_t = 1.6;
i_under = 2.0;                   // no pins under the board (Dave, Dec 16); 2 mm for solder bumps from header holes
tb_h = 8.6;                      // [MEASURED] Dave, Dec 16: terminal block top above the PCB top
gap_xi = 8.0;                    // between the boards: STEMMA QT plug + bend
splice_l = 12.0;                 // lead end: splices (each hole's 2 pigtails joined, minus wires + meter GND)
wire_lane = 8.0;                 // +Y side of the INA228: wires into the terminal block

// ---------- leads ----------
wire_d = 1.7;                    // [GUESS] one 22 AWG wire with insulation
lead_n = 4;                       // wires per hole: JST SM pair + Adafruit JST PH pair, side by side
lead_w = lead_n*wire_d + 0.4;    // hole width
lead_h = wire_d + 0.1;           // hole height
lead_y = [-7, 7];                // OUT, IN
clamp = 0.3;                     // (v1-v7 only: lid tabs squeezed the lead; removed in v8)

// ---------- case ----------
fit = 0.4; wall = 2.0; floor_t = 1.6; lid_t = 1.8; r_out = 3.0;
snug = 0.15;                     // board-to-pocket clearance per side (snug, not tight)
rim_t = 1.2; rim_up = 1.0;       // pocket walls: thickness, height above the board top
pad_s = 1.5;                     // v9 corner support pad (square), clear of the pins
guide_l = 3.5;                   // v9 corner guide leg length along each edge
notch_w = 7.0;                   // lift notch: room for a fingertip or small screwdriver
stemma_w = 8.0;                  // gap for a STEMMA QT plug in the INA228 pocket
lip_h = 2.0; lip_t = 1.0; lip_gap = 0.2;
close = "snap";                 // snap | screws
boss_d = 5.0; pilot_d = 1.7; screw_d = 2.3; head_d = 4.2;   // screws: 4 x M2 x 16 self-tapping
// snap: 4 springy tabs hang from the lid inside the long walls; a hook on each clicks into a
// groove in the wall. No pry notch (v8).
snap_x = [13, 61];               // tab centres along X (clear of the boards and anchors)
snap_w = 8; snap_t = 1.2; snap_len = 9; snap_hook = 0.7; snap_gap = 0.15;

in_l = x_l + gap_xi + i_l + splice_l + 2*fit;
in_w = max(x_w, i_w + wire_lane) + 2*fit;
in_h = max(x_under + x_t + x_parts, i_under + i_t + tb_h) + 1.5;   // 1.5 mm over the terminal block
out_l = in_l + 2*wall; out_w = in_w + 2*wall;
base_h = floor_t + in_h;
echo(str("AirMeter outside: ", out_l, " x ", out_w, " x ", base_h + lid_t, " mm"));

// inner floor corner = origin for layout below
x0 = snug;                                       // XIAO starts at the USB wall
xy0 = (in_w - x_w)/2;
i0 = x0 + x_l + gap_xi;                          // INA228 X start
iy0 = snug;                                      // INA228 against the -Y wall
boss_xy = [[boss_d/2, boss_d/2], [in_l - boss_d/2, boss_d/2],
           [boss_d/2, in_w - boss_d/2], [in_l - boss_d/2, in_w - boss_d/2]];

module rbox(l, w, h, r) { translate([r, r, 0]) linear_extrude(h) offset(r) square([l - 2*r, w - 2*r]); }
module inside() translate([wall, wall, floor_t]) children();

module base() {
    difference() {
        union() {
            difference() {
                rbox(out_l, out_w, base_h, r_out);
                inside() translate([0, 0, 0]) rbox(in_l, in_w, in_h + 1, max(0.5, r_out - wall));
            }
            inside() {
                // screw bosses
                if (close == "screws") {
                    for (p = boss_xy) translate([p[0], p[1], 0]) cylinder(d = boss_d, h = in_h - lip_gap);
                    for (p = boss_xy) translate([p[0] - boss_d/2, p[1] - (p[1] < in_w/2 ? boss_d/2 : 0), 0])
                        cube([boss_d, boss_d/2, in_h - lip_gap]);
                }
                // v9: both boards are held only at their 4 corners: a 1.5 mm square pad under each
                // corner (outside the pin rows, which start ~2.1 mm in from the short edges) and an
                // L-shaped snug guide around it. The long edges (castellated pins, header holes) and the
                // whole underside stay open for soldering and solder bumps.
                corner_hold(x0, xy0, x_l, x_w, x_under, x_t);
                corner_hold(i0, iy0, i_l, i_w, i_under, i_t);
                // INA228 locating pegs through its two mounting holes
                for (hx = [i_hole_in, i_l - i_hole_in]) translate([i0 + hx, iy0 + i_w - i_hole_in, 0])
                    cylinder(d = i_peg_d, h = i_under + i_t + 0.8);
                // zip-tie anchors for the leads
                for (y = lead_y) translate([in_l - 7, in_w/2 + y - lead_w/2 - 1, 0])
                    difference() { cube([4, lead_w + 2, 3.2]); translate([-0.1, 1.5, -0.1]) cube([4.2, lead_w - 1, 1.8]); }
            }
        }
        // screw pilots
        if (close == "screws") inside() for (p = boss_xy) translate([p[0], p[1], 2]) cylinder(d = pilot_d, h = in_h);
        // snap grooves in the long walls
        if (close == "snap") inside() {
            for (cx = snap_x, side = [0, 1]) translate([cx, side*in_w, 0]) mirror([0, side, 0])
                translate([-snap_w/2 - 0.5, -(snap_gap + snap_hook + 0.3), in_h - snap_len + 0.9])
                    cube([snap_w + 1, snap_gap + snap_hook + 0.3 + 0.01, 1.6]);
        }
        // USB-C
        translate([-0.1, wall + xy0 + x_w/2 - usb_w/2, floor_t + x_under + x_t + usb_z - usb_h/2])
            cube([wall + 0.2, usb_w, usb_h]);
        // recess so the receptacle can sit in the wall
        translate([wall - usb_stick - 0.01, wall + xy0 + x_w/2 - usb_w/2 - 0.5, floor_t + x_under + x_t])
            cube([usb_stick + 0.02, usb_w + 1, usb_h + 1]);
        // lead notches, open at the top
        for (y = lead_y) translate([out_l - wall - 0.1, out_w/2 + y - lead_w/2, base_h - lip_h - lead_h])
            cube([wall + 0.2, lead_w, lead_h + lip_h + 1]);
        // lid lip seat
        translate([wall - lip_t - lip_gap, wall - lip_t - lip_gap, base_h - lip_h])
            rbox(in_l + 2*(lip_t + lip_gap), in_w + 2*(lip_t + lip_gap), lip_h + 1, max(0.5, r_out - wall + lip_t));
        // label on the floor underneath
        translate([out_l/2, out_w/2, 0.5]) rotate([180, 0, 0]) linear_extrude(1)
            text("AirMeter #17", size = 5, halign = "center", valign = "center", font = "Liberation Sans:style=Bold");
    }
}

module lid() {
    // built upside down in place: top face at z = base_h + lid_t
    z0 = base_h;
    difference() {
        union() {
            translate([0, 0, z0]) rbox(out_l, out_w, lid_t, r_out);
            // lip that drops into the seat (wall top was cut down by lip_h, inner rim stays)
            difference() {
                translate([wall - lip_t, wall - lip_t, z0 - lip_h]) rbox(in_l + 2*lip_t, in_w + 2*lip_t, lip_h, max(0.5, r_out - wall + lip_t));
                translate([wall, wall, z0 - lip_h - 0.1]) rbox(in_l, in_w, lip_h + 0.2, max(0.5, r_out - wall));
            }
            // snap tabs with an outward hook near the bottom (lead-in ramp below, catch above)
            if (close == "snap") inside() for (cx = snap_x, side = [0, 1]) translate([cx, side*in_w, 0]) mirror([0, side, 0])
                translate([-snap_w/2, 0, 0]) rotate([90, 0, 90]) linear_extrude(snap_w)
                    polygon([[snap_gap, in_h + 0.01], [snap_gap + snap_t, in_h + 0.01], [snap_gap + snap_t, in_h - snap_len],
                             [snap_gap, in_h - snap_len], [-snap_hook + snap_gap, in_h - snap_len + 1.4],
                             [-snap_hook + snap_gap, in_h - snap_len + 2.0], [snap_gap, in_h - snap_len + 2.4]]);
            inside() {
                // hold-down pins: XIAO far corners, INA228 corners on the -Y side
                for (p = [[x0 + x_l - 1.5, xy0 + 1.5], [x0 + x_l - 1.5, xy0 + x_w - 1.5]])
                    translate([p[0], p[1], x_under + x_t + 0.2]) cylinder(d = 2.4, h = in_h - (x_under + x_t + 0.2) + 0.01);
                for (p = [[i0 + 1.5, iy0 + 1.5], [i0 + i_l - 1.5, iy0 + 1.5]])
                    translate([p[0], p[1], i_under + i_t + 0.2]) cylinder(d = 2.4, h = in_h - (i_under + i_t + 0.2) + 0.01);
            }
        }
        // countersunk screw holes
        if (close == "screws") inside() for (p = boss_xy) translate([p[0], p[1], 0]) {
            translate([0, 0, in_h - 1]) cylinder(d = screw_d, h = 10);
            translate([0, 0, in_h + lid_t - 1.2]) cylinder(d1 = screw_d, d2 = head_d, h = 1.21);
        }
        // v8: no clamp tabs; the lid's lip is cut away over each lead hole too, so each hole is
        // open from its floor to the underside of the lid (lead_h + lip_h tall)
        for (y = lead_y) translate([out_l - wall - lip_t - lip_gap - 0.1, out_w/2 + y - lead_w/2, z0 - lip_h - 0.1])
            cube([wall + lip_t + lip_gap + 0.2, lead_w, lip_h + 0.1]);
        // top labels
        translate([out_l/2 - 4, out_w/2, z0 + lid_t - 0.6]) linear_extrude(1)
            text("AirMeter", size = 6.5, halign = "center", valign = "center", font = "Liberation Sans:style=Bold");
        for (k = [0, 1]) translate([out_l - 5.5, out_w/2 + lead_y[k], z0 + lid_t - 0.6]) linear_extrude(1)
            text(k == 0 ? "OUT" : "IN", size = 2.6, halign = "center", valign = "center", font = "Liberation Sans:style=Bold");
        translate([4, out_w/2, z0 + lid_t - 0.6]) rotate(-90) linear_extrude(1)
            text("USB", size = 2.6, halign = "center", valign = "center", font = "Liberation Sans:style=Bold");
    }
}

module corner_hold(px, py, l, w, under, t) {
    for (cx = [0, 1], cy = [0, 1]) translate([px + cx*l, py + cy*w, 0]) mirror([cx, 0, 0]) mirror([0, cy, 0]) {
        cube([pad_s, pad_s, under]);                                   // support pad under the corner
        difference() {                                                 // snug L guide around the corner
            translate([-snug - rim_t, -snug - rim_t, 0]) cube([guide_l + snug + rim_t, guide_l + snug + rim_t, under + t + rim_up]);
            translate([-snug, -snug, -1]) cube([guide_l + 1, guide_l + 1, 20]);
        }
    }
}

// rough stand-ins for the boards, assembly view only
module mock() inside() {
    color("#2a6") translate([x0, xy0, x_under]) cube([x_l, x_w, x_t]);
    color("silver") translate([x0 - usb_stick, xy0 + x_w/2 - 4.5, x_under + x_t]) cube([7.5, 9, 3.2]);
    color("#321a5a") translate([i0, iy0, i_under]) cube([i_l, i_w, i_t]);
    color("#2a8a3a") translate([i0 + tb_x, iy0 + i_w - tb_d, i_under + i_t]) cube([tb_l, tb_d, tb_h]);
    color("#c33") for (y = lead_y) translate([in_l - splice_l, in_w/2 + y - lead_w/2, in_h - lip_h - lead_h]) cube([splice_l + wall + 8, lead_w, lead_h]);
}

if (part == "base") base();
else if (part == "lid_inplace") lid();
else if (part == "mock") mock();
else if (part == "lid") translate([0, 0, base_h + lid_t]) rotate([180, 0, 0]) lid();   // print top face down
else if (part == "exploded") { base(); mock(); translate([0, 0, 16]) color("#ddd") lid(); }
else { base(); mock(); color("#ddd", 0.35) lid(); }
