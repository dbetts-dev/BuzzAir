// BuzzTouch case: front bezel (v1)
// DFRobot DFR0669 3.5" 480x320 touch module + FireBeetle 2 ESP32-C5 + 2000 mAh LiPo.
// This file is the FRONT BEZEL only. The back shell (board + battery) comes next.
//
// Units: mm. Landscape, viewed from the front. X = long side, Y = short side,
// Z = 0 at the front face, positive going back into the case.
//
// Numbers marked [DATASHEET] come from the DFRobot wiki for DFR0669.
// Numbers marked [MEASURE] are assumptions until checked with calipers on board #21.

$fn = 48;

part = "bezel";          // "bezel" | "assembly" | "section"

// ---------- display module ----------
pcb_l      = 95.0;       // [DATASHEET] module outline 95.00 x 55.50
pcb_w      = 55.5;
pcb_t      = 1.6;        // [MEASURE]
hole_dx    = 90.0;       // [DATASHEET] hole pitch 90 x 50, dia 2.0
hole_dy    = 50.0;
hole_d     = 2.0;
aa_l       = 73.44;      // [DATASHEET] active area 73.44 x 48.96
aa_w       = 48.96;
aa_off_x   = 0.0;        // [MEASURE] active-area centre minus PCB centre (+ = toward right edge)
aa_off_y   = 0.0;        // [MEASURE]
glass_l    = 85.0;       // [MEASURE] top glass outline
glass_w    = 55.5;       // [MEASURE]
glass_off_x = 0.0;       // [MEASURE] glass centre minus PCB centre
stack_t    = 4.6;        // [MEASURE] PCB front surface to top of touch glass

// ---------- bezel ----------
fit        = 0.35;       // clearance around the PCB/glass, per side
wall       = 2.4;        // side wall
face_t     = 1.8;        // front face thickness in front of the glass
corner_r   = 5.0;        // outer corner radius
window_m   = 0.6;        // window margin past the active area, per side
chamfer    = 1.5;        // front chamfer on the window (opens the viewing angle)
skirt      = 5.0;        // wall depth behind the PCB back (back shell slides in here)
lip_d      = 4.0;        // depth of the lap joint for the back shell
lip_t      = 1.2;        // wall thinned to this at the lap joint
post_d     = 4.4;        // screw posts that clamp the PCB
pilot_d    = 1.7;        // M2 self-tapping pilot
clip_w     = 8.0;        // snap windows for the back shell clips
clip_h     = 1.6;

in_l = pcb_l + 2*fit;
in_w = pcb_w + 2*fit;
out_l = in_l + 2*wall;
out_w = in_w + 2*wall;
pcb_z = face_t + stack_t;            // front surface of the PCB
depth = pcb_z + pcb_t + skirt;       // total bezel depth

module rrect(l, w, h, r) {
    translate([-l/2, -w/2, 0]) linear_extrude(h)
        offset(r) offset(-r) square([l, w]);
}

module window() {
    wl = aa_l + 2*window_m; ww = aa_w + 2*window_m;
    translate([aa_off_x, aa_off_y, 0]) {
        // straight part through the face
        translate([0, 0, -0.01]) rrect(wl, ww, face_t + 0.02, 0.8);
        // chamfer on the front
        hull() {
            translate([0, 0, -0.01]) rrect(wl + 2*chamfer, ww + 2*chamfer, 0.01, 0.8 + chamfer);
            translate([0, 0, chamfer]) rrect(wl, ww, 0.01, 0.8);
        }
    }
}

module holes_xy() {
    for (sx = [-1, 1], sy = [-1, 1]) translate([sx*hole_dx/2, sy*hole_dy/2, 0]) children();
}

module bezel() {
    difference() {
        union() {
            difference() {
                rrect(out_l, out_w, depth, corner_r);
                // cavity for glass + PCB + back shell
                translate([0, 0, face_t]) rrect(in_l, in_w, depth, 1.0);
                // lap joint: thin the wall at the back so the back shell nests inside
                translate([0, 0, depth - lip_d]) rrect(out_l - 2*lip_t, out_w - 2*lip_t, lip_d + 1, corner_r - lip_t);
                window();
            }
            // posts from the face back to the PCB front surface
            holes_xy() translate([0, 0, face_t - 0.01]) cylinder(d = post_d, h = stack_t + 0.01);
        }
        // pilot holes for M2 x 6 self-tappers driven from the back through the PCB
        holes_xy() translate([0, 0, face_t + 0.6]) cylinder(d = pilot_d, h = stack_t + 1);
        // snap windows on the long walls, inside the lap joint
        for (sx = [-1, 1], sy = [-1, 1])
            translate([sx*out_l/4 - clip_w/2, sy > 0 ? out_w/2 - lip_t - 0.01 : -out_w/2 - 0.01,
                       depth - lip_d + 1.0])
                cube([clip_w, lip_t + 0.02, clip_h]);
    }
}

// simple stand-ins for the parts, for the assembly render only
module module_mock() {
    translate([0, 0, pcb_z]) color("#1b5e20") rrect(pcb_l, pcb_w, pcb_t, 0.5);
    translate([glass_off_x, 0, face_t]) color("#111") rrect(glass_l, glass_w, stack_t, 0.5);
    translate([aa_off_x, aa_off_y, face_t - 0.02]) color("#2e7dd7") rrect(aa_l, aa_w, 0.05, 0.1);
}

if (part == "bezel") bezel();
if (part == "assembly") { color("#f2c230") bezel(); module_mock(); }
if (part == "section") difference() {
    union() { color("#f2c230") bezel(); module_mock(); }
    translate([-100, hole_dy/2, -1]) cube([200, 100, 100]);
}

echo(str("BEZEL outer ", out_l, " x ", out_w, " x ", depth, " mm"));
