// BuzzTouch case v11 (snap-fit, no screws): front bezel + back tray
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
hole_dx = 90.0;                        // [MEASURED] centre to centre on #21 (Dec 16)
hole_dy = 50.0;                        // [MEASURED] centre to centre on #21 (Dec 16)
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
usb_off = 0;                           // [MEASURED] Dave: centred in the v6 opening USB-C centre vs board centre, across the board
usb_w = 9.4; usb_h = 3.7;              // hugs the receptacle (8.94 x 3.26 + 0.2 per side)
usb_rec_w = 12.6; usb_rec_h = 6.6;     // outside recess for the plug's overmould
usb_wall = 0.8;                        // wall left at the receptacle, so the plug seats fully

// ---------- battery ----------
// Lies flat (59.75 along X), top edge against the top-left column (Dave, v9), so it sits
// above the board's battery plug (JST PH on the board's left edge, ~10-20 mm from the USB end).
bat_l = 59.75; bat_w = 38.0; bat_t = 7.62;   // [MEASURED]

// ---------- case ----------
fit = 0.35;  wall = 2.4;  face_t = 1.8;  corner_r = 5.0;
window_m = 1.0;  chamfer = 1.5;
lip_t = 1.2;  lip_d = 3.0;  tongue_gap = 0.15;
floor_t = 1.6;
post_d = 4.0;  pin_d = 1.8;            // bezel posts end in pins through the display's 4 holes [GUESS hole Ø2.0]
col_d = 6.0;                           // tray columns on the display holes (merge into the side walls)
col_foot = 9.0;                        // flared foot where each column meets the floor
fb_gap = 0.25;                         // FireBeetle clearance per side (v7's 0.15 + bumps was too tight)
rst_y0 = 2.0; rst_y1 = 12.0;           // [PHOTO] RST button span from the USB end: notch in the right rail
jst_y0 = 2.0; jst_y1 = 21.5;           // [PHOTO] BOOT button (3-10 mm) + battery plug (10-20 mm) from the USB end: notch in the left rail
bat_gap = 0.3;                         // battery clearance per side
// v11: no screws. Pins on the bezel posts locate the display, the tray columns press it from
// behind, and 5 snap arms on the tray click into windows in the bezel's lap rim.
snap_w = 8.0;                          // arm width
snap_t = 1.25;                         // arm thickness (flexes inward)
snap_hook = 0.6;                       // hook depth into the bezel window
snap_slot = 0.4;                       // slot beside each arm
// [rotation, position along the wall, half-size of the case across that wall]
snaps = [[0, -30, 0], [0, -10, 0], [180, 30, 0], [180, 10, 0], [-90, -2.5, 1]];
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
// rounded box with a 45° chamfer on its bottom (z = 0) edge: the edge that sits on the print bed
bed_ch = 0.6;
module rrect_ch(l, w, h, r, c = bed_ch) hull() {
    rrect(l - 2*c, w - 2*c, 0.01, r - c);
    translate([0, 0, c]) rrect(l, w, h - c, r);
}
module out() mirror([1, 0, 0]) children();

module disp_holes() for (sx = [-1, 1], sy = [-1, 1]) translate([sx*hole_dx/2, disp_cy + sy*hole_dy/2, 0]) children();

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
                rrect_ch(out_l, out_w, bez_d, corner_r);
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
            // ledge under the display's bottom edge, open for the ribbon
            difference() {
                translate([-in_l/2, disp_cy - disp_w/2 - rib_t, face_t - 0.01]) cube([in_l, rib_t, pcb_back - face_t]);
                translate([fpc_x - fpc_w/2, -50, 0]) cube([fpc_w, 100, 50]);
            }
        }
        snaps_at() snap_window();
    }
    // pins through the display's holes, chamfered tips
    disp_holes() translate([0, 0, pcb_z - 0.01]) {
        cylinder(d = pin_d, h = pcb_t + 0.8);
        translate([0, 0, pcb_t + 0.79]) cylinder(d1 = pin_d, d2 = pin_d - 0.8, h = 0.4);
    }
}

// ---------------- tray ----------------
bat_wall_h = 6.0;                      // battery walls (v7 ribs were 3 mm)
bat_px0 = -in_l/2;                                 // battery pocket: against the left wall
bat_px1 = bat_px0 + bat_l + 2*bat_gap;
bat_py1 = disp_cy + hole_dy/2 - col_d/2;           // top edge against the top-left column
bat_py0 = bat_py1 - bat_w - 2*bat_gap;
bat_lead_gap = 12;                     // bottom of the right end wall left open for the leads
fb_x1 = hole_dx/2 - col_d/2 - 0.3;     // FireBeetle pocket: right, inside the columns, USB-C down
fb_x0 = fb_x1 - fb_w - 2*fb_gap;
fb_y0 = -in_w/2 + fb_gap;              // USB end against the bottom wall

// snap geometry in local coords: wall on +Y, arm centred on x = 0
function snap_so(h) = h - lip_t - tongue_gap;          // tongue's outer face
snap_tip = bez_d - lip_d + 0.3;                         // arm tip = tongue tip
module snaps_at() for (sn = snaps) rotate([0, 0, sn[0]]) translate([sn[1], 0, 0])
    let(h = sn[2] == 0 ? out_w/2 : out_l/2) children_with(h) children();
module children_with(h) { $snap_h = h; children(); }
module snap_arm() let(so = snap_so($snap_h)) {
    translate([-snap_w/2, so - snap_t, snap_tip]) cube([snap_w, snap_t, inner_back - snap_tip + 0.01]);
    // hook: lead-in ramp toward the tip, flat catch behind it
    rotate([90, 0, 90]) linear_extrude(snap_w, center = true)
        polygon([[so - 0.01, snap_tip], [so + snap_hook, snap_tip + 1.0], [so + snap_hook, snap_tip + 1.6], [so - 0.01, snap_tip + 1.6]]);
}
module snap_slot() let(so = snap_so($snap_h))
    translate([-snap_w/2 - snap_slot, so - snap_t - 3, bez_d - lip_d]) cube([snap_w + 2*snap_slot, snap_t + 3 + 0.25, inner_back - (bez_d - lip_d)]);
module snap_window() let(so = snap_so($snap_h))
    translate([-snap_w/2 - 0.3, so + tongue_gap - 0.1, bez_d - lip_d - 0.01]) cube([snap_w + 0.6, lip_t + 1, snap_tip + 1.65 - (bez_d - lip_d)]);

module tray_raw() {
    union() {
        difference() { tray_base(); snaps_at() snap_slot(); }
        snaps_at() snap_arm();
    }
}
module tray_base() {
    tw = out_l - 2*lip_t - 2*tongue_gap;  ww = out_w - 2*lip_t - 2*tongue_gap;
    difference() {
        union() {
            // body
            difference() {
                translate([0, 0, total_d]) mirror([0, 0, 1]) rrect_ch(out_l, out_w, total_d - bez_d, corner_r);
                translate([0, 0, bez_d - 1]) rrect(in_l, in_w, inner_back - bez_d + 1, 1.0);
            }
            // tongue into the bezel's lap
            difference() {
                translate([0, 0, bez_d - lip_d + 0.3]) rrect(tw, ww, lip_d - 0.3 + 0.01, corner_r - lip_t);
                translate([0, 0, bez_d - lip_d]) rrect(in_l, in_w, lip_d + 1, 1.0);
            }
            // columns from the floor up to the display PCB's back (they clamp it)
            // (they grow from the floor when printed back-down: a flared foot ties each to the floor)
            intersection() {
                translate([0, 0, bez_d - 1]) rrect(in_l, in_w, inner_back - bez_d + 1.01, 1.0);
                disp_holes() {
                    translate([0, 0, pcb_back + 0.1]) cylinder(d = col_d, h = inner_back - pcb_back);
                    translate([0, 0, inner_back - 2.5]) cylinder(d1 = col_d, d2 = col_foot, h = 2.51);
                }
            }
            // battery: walls on top, bottom and right end (case wall on the left); right end open at the bottom for the leads
            translate([bat_px0, bat_py1, inner_back - bat_wall_h]) cube([bat_px1 - bat_px0 + rib_t, rib_t, bat_wall_h + 0.01]);
            translate([bat_px0, bat_py0 - rib_t, inner_back - bat_wall_h]) cube([bat_px1 - bat_px0 - 10, rib_t, bat_wall_h + 0.01]);
            translate([bat_px1, bat_py0 + bat_lead_gap, inner_back - bat_wall_h]) cube([rib_t, bat_py1 - bat_py0 - bat_lead_gap + 0.01, bat_wall_h + 0.01]);
            // FireBeetle pocket: full-length rails on both long edges, snug, and a stop at the antenna end
            translate([fb_x0 - rib_t, fb_y0, inner_back - 3.5]) cube([rib_t, fb_l + 2*fb_gap + rib_t, 3.51]);
            translate([fb_x1, fb_y0, inner_back - 3.5]) cube([rib_t, fb_l + 2*fb_gap + rib_t, 3.51]);
            translate([fb_x0 - rib_t, fb_y0 + fb_l + 2*fb_gap, inner_back - 3.5]) cube([fb_w + 2*fb_gap + 2*rib_t, rib_t, 3.51]);
        }
        // FireBeetle pocket stays clear (v9 fix: the right columns' flared feet stuck 1.2 mm into it)
        translate([fb_x0, fb_y0, inner_back - 8]) cube([fb_x1 - fb_x0, fb_l + 2*fb_gap, 8.01]);
        // battery pocket stays clear (trims the top-left column's flared foot)
        translate([bat_px0 + 0.01, bat_py0, inner_back - bat_t - 1]) cube([bat_px1 - bat_px0 - 0.01, bat_py1 - bat_py0, bat_t + 1]);
        // notch in the left rail under the BOOT button and the board's battery plug
        translate([fb_x0 - rib_t - 1, fb_y0 + jst_y0, inner_back - 4]) cube([rib_t + 1.01, jst_y1 - jst_y0, 5]);
        // notch in the right rail under the RST button
        translate([fb_x1 - 0.01, fb_y0 + rst_y0, inner_back - 4]) cube([rib_t + 0.02, rst_y1 - rst_y0, 5]);
        // blind holes for the bezel pins' tips
        disp_holes() translate([0, 0, pcb_back]) cylinder(d = pin_d + 0.6, h = 2.0);
        // USB-C: opening that hugs the receptacle, and an outside recess for the plug's
        // overmould so only usb_wall is left between the receptacle and the outside
        translate([(fb_x0 + fb_x1)/2 + usb_off, -out_w/2 - 1, inner_back - fb_t - 1.63]) rotate([-90, 0, 0]) {
            linear_extrude(wall + 2) offset(1.5) offset(-1.5) square([usb_w, usb_h], center = true);
            linear_extrude(1 + wall - usb_wall) offset(2.5) offset(-2.5) square([usb_rec_w, usb_rec_h], center = true);
        }
    }
}

// ---------------- stand-ins (renders only) ----------------
module mock_raw() {
    translate([0, disp_cy, pcb_z]) color("#1b5e20") rrect(pcb_l, pcb_w, pcb_t, 0.5);
    translate([glass_off_x, disp_cy, face_t]) color("#111") rrect(glass_l, glass_w, stack_t, 0.5);
    translate([aa_off_x, disp_cy + aa_off_y, face_t - 0.02]) color("#2e7dd7") rrect(aa_l, aa_w, 0.05, 0.1);
    translate([bat_px0 + bat_gap, bat_py0 + bat_gap, inner_back - bat_t]) color("#c9ccd1") cube([bat_l, bat_w, bat_t]);
    translate([fb_x0 - 2, fb_y0 + 11, inner_back - fb_t - 4.5]) color("#eee") cube([7, 8, 4.5]);   // battery plug
    translate([fb_x0 + 0.3, fb_y0, inner_back - fb_t]) color("#222") cube([fb_w, fb_l, fb_t]);
    translate([(fb_x0 + fb_x1)/2 - 4.5, fb_y0, inner_back - fb_t - 3.2]) color("#aaa") cube([9, 7, 3.2]);
}

if (part == "bezel") out() bezel_raw();
if (part == "tray") out() tray_raw();
if (part == "mock") out() mock_raw();
if (part == "assembly") out() { color("#f2c230") bezel_raw(); color("#e0a800") tray_raw(); mock_raw(); }
if (part == "exploded") out() { color("#f2c230") bezel_raw(); translate([0, 0, 30]) { color("#e0a800") tray_raw(); } translate([0, 0, 15]) mock_raw(); }

echo(str("BAT pocket x ", bat_px0, "..", bat_px1, " y ", bat_py0, "..", bat_py1, "; FB x0 ", fb_x0));
echo(str("CASE outer ", out_l, " x ", out_w, " x ", total_d, " mm; bezel depth ", bez_d,
         "; display centre y ", disp_cy, "; chin ", in_w - disp_w));
