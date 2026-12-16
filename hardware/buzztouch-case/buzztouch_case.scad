// BuzzTouch case v3: front bezel + back tray
// DFRobot DFR0669 3.5" touch module + FireBeetle 2 ESP32-C5 + 2000 mAh LiPo (38 x 59.75 x 7.62).
// Layout "A": board standing upright beside the battery, both behind the screen.
//
// Units: mm. Coordinates are as seen from the FRONT: +X toward the display's pin-header end
// (right), +Y up (the display ribbon exits at the bottom), Z = 0 at the front face and
// positive going back. A right-handed model seen from the front shows +X on the left, so
// every printed part is mirrored in X at the end (see `out()`).
//
// [DATASHEET] DFRobot wiki. [PHOTO] estimated from a photo of #21. [MEASURED] Dave's calipers.
// [GUESS] not yet measured.

$fn = 48;
part = "assembly";   // bezel | tray | assembly | exploded | mock

// ---------- display module ----------
pcb_l = 95.0;  pcb_w = 55.5;           // [DATASHEET]
pcb_t = 1.6;                           // [GUESS]
hole_dx = 91.0;                        // [GUESS] datasheet says 90 but the printed v2 was short; measure
hole_dy = 50.0;                        // [DATASHEET] measure too
aa_l = 73.44; aa_w = 48.96;            // [DATASHEET] active area
aa_off_x = 2.2;  aa_off_y = 0;         // [PHOTO] picture sits toward the pin-header end; v2 window fit well
glass_l = 86.0; glass_w = 56.0;        // [PHOTO]
glass_off_x = -0.3;                    // [PHOTO]
stack_t = 3.61;                        // [MEASURED] PCB front to top of glass
back_parts = 2.0;                      // [GUESS] tallest part on the display's back (GDI socket)
fpc_w = 16; fpc_x = 1.5;               // [PHOTO] display ribbon at the bottom edge

// ---------- FireBeetle 2 ESP32-C5 ----------
fb_l = 60.0; fb_w = 25.4; fb_t = 1.6;  // [DATASHEET]
fb_parts = 6.0;                        // [GUESS] tallest part (battery plug) above the board
usb_off = 0;                           // [GUESS] USB-C centre vs board centre, across the board
usb_w = 11; usb_h = 5.5;               // opening for the plug's overmould

// ---------- battery ----------
bat_l = 59.75; bat_w = 38.0; bat_t = 7.62;   // [MEASURED]

// ---------- case ----------
fit = 0.35;  wall = 2.4;  face_t = 1.8;  corner_r = 5.0;
window_m = 1.0;  chamfer = 1.5;
lip_t = 1.2;  lip_d = 3.0;  tongue_gap = 0.15;
floor_t = 1.6;
post_d = 4.0;  pilot_d = 1.7;          // display screws: M2 x 6 self-tapping
boss_d = 4.6;  boss_x = [-40, -16];    // tray screws: M2 x 16 self-tapping, from the back
rib_t = 1.2;

disp_l = pcb_l + 2*fit;
disp_w = max(pcb_w, glass_w) + 2*fit;
in_l = disp_l;
in_w = fb_l + 1.0 + 2*fit;             // tall enough for the board standing upright
out_l = in_l + 2*wall;  out_w = in_w + 2*wall;
disp_cy = in_w/2 - disp_w/2;           // display pushed to the top, strip ("chin") below
chin_cy = -in_w/2 + (in_w - disp_w)/2;
pcb_z = face_t + stack_t;              // front of the display PCB
pcb_back = pcb_z + pcb_t;
bez_d = pcb_back + 3.5;                // bezel depth (split plane)
inner_back = pcb_back + back_parts + max(bat_t + 0.4, fb_t + fb_parts + 0.4);
total_d = inner_back + floor_t;

module rrect(l, w, h, r) { translate([-l/2, -w/2, 0]) linear_extrude(h) offset(r) offset(-r) square([l, w]); }
module out() mirror([1, 0, 0]) children();

module disp_holes() for (sx = [-1, 1], sy = [-1, 1]) translate([sx*hole_dx/2, disp_cy + sy*hole_dy/2, 0]) children();
module boss_xy() for (x = boss_x) translate([x, chin_cy, 0]) children();

// ---------------- bezel ----------------
module window() {
    wl = aa_l + 2*window_m; ww = aa_w + 2*window_m;
    translate([aa_off_x, disp_cy + aa_off_y, 0]) {
        translate([0, 0, -0.01]) rrect(wl, ww, face_t + 0.02, 0.8);
        hull() {
            translate([0, 0, -0.01]) rrect(wl + 2*chamfer, ww + 2*chamfer, 0.01, 0.8 + chamfer);
            translate([0, 0, chamfer]) rrect(wl, ww, 0.01, 0.8);
        }
    }
}
module bezel_raw() {
    difference() {
        union() {
            difference() {
                rrect(out_l, out_w, bez_d, corner_r);
                translate([0, 0, face_t]) rrect(in_l, in_w, bez_d, 1.0);
                // lap joint: outer skin only for the last lip_d, the tray's tongue goes inside
                translate([0, 0, bez_d - lip_d]) rrect(out_l - 2*lip_t, out_w - 2*lip_t, lip_d + 1, corner_r - lip_t);
                window();
            }
            // display posts, trimmed where they would touch the glass ends
            difference() {
                disp_holes() translate([0, 0, face_t - 0.01]) cylinder(d = post_d, h = stack_t + 0.01);
                translate([glass_off_x - glass_l/2 - 0.4, -50, 0]) cube([glass_l + 0.8, 100, 50]);
            }
            // tray screw bosses in the chin
            boss_xy() translate([0, 0, face_t - 0.01]) cylinder(d = boss_d, h = bez_d - face_t + 0.01);
            // ledge under the display's bottom edge, open for the ribbon and around the bosses
            difference() {
                translate([-in_l/2, disp_cy - disp_w/2 - rib_t, face_t - 0.01]) cube([in_l, rib_t, pcb_back - face_t]);
                translate([fpc_x - fpc_w/2, -50, 0]) cube([fpc_w, 100, 50]);
                boss_xy() translate([0, 0, -1]) cylinder(d = boss_d + 1, h = 50);
            }
        }
        disp_holes() translate([0, 0, face_t + 0.6]) cylinder(d = pilot_d, h = stack_t + 1);
        boss_xy() translate([0, 0, face_t + 0.8]) cylinder(d = pilot_d, h = bez_d);
        // two snap windows in the top wall for the tray's hooks
        for (x = [-25, 25]) translate([x - 4, out_w/2 - lip_t - 0.01, bez_d - lip_d + 0.6]) cube([8, lip_t + 0.02, 1.6]);
    }
}

// ---------------- tray ----------------
bat_x0 = -in_l/2 + 0.4;                // battery: top-left seen from the front
bat_y1 = in_w/2 - 0.4;
fb_x1 = in_l/2 - 0.4;                  // FireBeetle: right end, USB-C down
fb_x0 = fb_x1 - fb_w - 0.6;
fb_y0 = -in_w/2 + 0.4;

module tray_raw() {
    tw = out_l - 2*lip_t - 2*tongue_gap;  ww = out_w - 2*lip_t - 2*tongue_gap;
    difference() {
        union() {
            // body
            difference() {
                translate([0, 0, bez_d]) rrect(out_l, out_w, total_d - bez_d, corner_r);
                translate([0, 0, bez_d - 1]) rrect(in_l, in_w, inner_back - bez_d + 1, 1.0);
            }
            // tongue into the bezel's lap
            difference() {
                translate([0, 0, bez_d - lip_d + 0.3]) rrect(tw, ww, lip_d - 0.3 + 0.01, corner_r - lip_t);
                translate([0, 0, bez_d - lip_d]) rrect(in_l, in_w, lip_d + 1, 1.0);
            }
            // hooks on the tongue (top wall) that click into the bezel's windows
            for (x = [-25, 25]) translate([x - 3.5, ww/2 - 0.01, bez_d - lip_d + 0.8]) cube([7, 0.6, 1.2]);
            // screw columns from the floor up to the bezel bosses
            boss_xy() translate([0, 0, bez_d + 0.2]) cylinder(d = boss_d + 0.6, h = inner_back - bez_d);
            // battery corner ribs (bottom edge and right end of the cell)
            translate([bat_x0, bat_y1 - bat_w - 0.6 - rib_t, inner_back - 3]) cube([20, rib_t, 3.01]);
            translate([bat_x0 + bat_l + 0.6, bat_y1 - 20, inner_back - 3]) cube([rib_t, 20, 3.01]);
            translate([bat_x0 + bat_l + 0.6, bat_y1 - bat_w - 0.6 - rib_t, inner_back - 3]) cube([rib_t, 8, 3.01]);
            // FireBeetle guide rail along its left edge, and a stop at its top (antenna) end
            translate([fb_x0 - rib_t, fb_y0 + 8, inner_back - 3]) cube([rib_t, fb_l - 16, 3.01]);
            translate([fb_x0 + 4, fb_y0 + fb_l + 0.6, inner_back - 3]) cube([fb_w - 8, rib_t, 3.01]);
        }
        // screw clearance + counterbore from the back
        boss_xy() {
            translate([0, 0, bez_d - 1]) cylinder(d = 2.4, h = total_d);
            translate([0, 0, total_d - 1.8]) cylinder(d = 4.2, h = 2);
        }
        // USB-C opening in the bottom wall, centred on the board's plug
        translate([(fb_x0 + fb_x1)/2 + usb_off, -out_w/2 - 1, inner_back - fb_t - 1.6])
            rotate([-90, 0, 0]) linear_extrude(wall + 2) offset(1.2) offset(-1.2) square([usb_w, usb_h], center = true);
        // name on the back
        translate([0, 6, total_d - 0.6]) linear_extrude(1)
            mirror([1, 0, 0]) text("BuzzTouch", size = 8, halign = "center", valign = "center", font = "DejaVu Sans:style=Bold");
    }
}

// ---------------- stand-ins (renders only) ----------------
module mock_raw() {
    translate([0, disp_cy, pcb_z]) color("#1b5e20") rrect(pcb_l, pcb_w, pcb_t, 0.5);
    translate([glass_off_x, disp_cy, face_t]) color("#111") rrect(glass_l, glass_w, stack_t, 0.5);
    translate([aa_off_x, disp_cy + aa_off_y, face_t - 0.02]) color("#2e7dd7") rrect(aa_l, aa_w, 0.05, 0.1);
    translate([bat_x0 + 0.3, bat_y1 - 0.3 - bat_w, inner_back - bat_t]) color("#c9ccd1") cube([bat_l, bat_w, bat_t]);
    translate([fb_x0 + 0.3, fb_y0, inner_back - fb_t]) color("#222") cube([fb_w, fb_l, fb_t]);
    translate([(fb_x0 + fb_x1)/2 - 4.5, fb_y0, inner_back - fb_t - 3.2]) color("#aaa") cube([9, 7, 3.2]);
}

if (part == "bezel") out() bezel_raw();
if (part == "tray") out() tray_raw();
if (part == "mock") out() mock_raw();
if (part == "assembly") out() { color("#f2c230") bezel_raw(); color("#e0a800") tray_raw(); mock_raw(); }
if (part == "exploded") out() { color("#f2c230") bezel_raw(); translate([0, 0, 30]) { color("#e0a800") tray_raw(); } translate([0, 0, 15]) mock_raw(); }

echo(str("CASE outer ", out_l, " x ", out_w, " x ", total_d, " mm; bezel depth ", bez_d,
         "; display centre y ", disp_cy, "; chin ", in_w - disp_w));
