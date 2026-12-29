// AirMeter 2 case v1: base + snap lid
// One Seeed XIAO ESP32-C5 + two Adafruit 5832 INA228 breakouts in a row (Dave's layout B, Dec 18).
// Built on the AirMeter v9 case (hardware/cases/airmeter/): same board holds, snap lid, wall, heights.
//
// Seen from the top: +X from the USB end, +Y up. XIAO centred on the USB wall. INA #1 sits against
// the bottom wall with its terminal block up; INA #2 is turned 180° and sits against the top wall
// with its terminal block down. That staggers their facing STEMMA QT sockets by ~8 mm in Y, so the
// two plugs pass side by side in the gap instead of butting. Leads: INA #1 through the top wall,
// INA #2 through the bottom wall, each pair opposite its terminal block.
// Terminal (fab print, terminal up): VIN− left, VBUS middle, VIN+ right. IN (cell) -> VIN+, OUT -> VIN−.
//
// [DATASHEET] maker's drawing. [MEASURED] Dave's calipers. [GUESS] check and change here.

$fn = 40;
part = "assembly";      // base | lid | assembly | exploded | lid_inplace | mock

// ---------- XIAO ESP32-C5 (as AirMeter v9) ----------
x_l = 21.0; x_w = 17.8;          // [DATASHEET]
x_t = 1.2;                       // [GUESS]
x_under = 1.0;                   // [MEASURED] no pins underneath; 1 mm is enough (Dave)
x_parts = 3.4;                   // [GUESS]
usb_z = 1.6;                     // printed fine on v9
usb_w = 9.8; usb_h = 4.0;
usb_stick = 1.0;

// ---------- INA228 (Adafruit 5832) ----------
i_l = 25.4; i_w = 20.32;         // [DATASHEET] fab print
i_hole_in = 2.54;                // [DATASHEET] mounting holes on the terminal-block edge
i_peg_d = 2.1;
stemma_y = 9.0;                  // [DATASHEET] socket centre from the header edge
tb_x = 7.6; tb_l = 10.2; tb_d = 7.4;   // [DATASHEET]
i_t = 1.6;
i_under = 1.0;
tb_h = 8.6;                      // [MEASURED] Dave, Dec 16
gap_xi = 8.0;                    // XIAO to INA #1: one STEMMA plug + bend (fine on v9)
gap_ii = 10.0;                   // [GUESS] INA #1 to INA #2: two staggered plugs + the cable's S-bend
lane = 6.0;                      // between a terminal block and its wall: wires + splice of the minus wires

// ---------- leads ----------
wire_d = 1.7; lead_n = 4;
lead_w = lead_n*wire_d + 0.4;    // 7.2: 4 x 22 AWG side by side
lead_h = wire_d + 0.1;
lead_sp = 1.0;                   // wall between the two holes of a pair

// ---------- case (as v9) ----------
wall = 2.0; floor_t = 1.6; lid_t = 1.8; r_out = 3.0;
snug = 0.15; rim_t = 1.2; rim_up = 1.0; pad_s = 1.5; guide_l = 3.5;
lip_h = 2.0; lip_t = 1.0; lip_gap = 0.2;
snap_w = 8; snap_t = 1.2; snap_len = 9; snap_hook = 0.7; snap_gap = 0.15;

in_w = i_w + lane + 2*snug;
x0 = snug;  xy0 = (in_w - x_w)/2;                // XIAO centred on the USB wall
i1x = x0 + x_l + gap_xi;  i1y = snug;            // INA #1: header on the bottom wall, terminal up
i2x = i1x + i_l + gap_ii; i2y = in_w - snug - i_w; // INA #2: 180°, header on the top wall, terminal down
in_l = i2x + i_l + snug + 1.0;
in_h = max(x_under + x_t + x_parts, i_under + i_t + tb_h) + 1.5;
out_l = in_l + 2*wall; out_w = in_w + 2*wall; base_h = floor_t + in_h;
echo(str("AirMeter 2 outside: ", out_l, " x ", out_w, " x ", base_h + lid_t, " mm"));
echo(str("STEMMA stagger between the facing sockets: ", (i2y + i_w - stemma_y) - (i1y + stemma_y), " mm (plug ~7 wide)"));

// holes: [x centre, wall (0 bottom, 1 top), label]. Left/right of each terminal block's centre.
c1 = i1x + i_l/2; c2 = i2x + i_l/2; hd = lead_w/2 + lead_sp/2;
holes = [[c1 - hd, 1, "OUT 1"], [c1 + hd, 1, "IN 1"],      // INA #1 up:   VIN− left, VIN+ right
         [c2 - hd, 0, "IN 2"],  [c2 + hd, 0, "OUT 2"]];    // INA #2 180°: VIN+ left, VIN− right
// snap tabs [x, wall]: clear of the holes
snaps = [[x0 + x_l/2, 0], [x0 + x_l/2, 1], [c1, 0], [c2, 1]];

module rbox(l, w, h, r) { translate([r, r, 0]) linear_extrude(h) offset(r) square([l - 2*r, w - 2*r]); }
module inside() translate([wall, wall, floor_t]) children();
module on_wall(x, side) translate([x, side*in_w, 0]) mirror([0, side, 0]) children();

module corner_hold(px, py, l, w, under, t) {
    for (cx = [0, 1], cy = [0, 1]) translate([px + cx*l, py + cy*w, 0]) mirror([cx, 0, 0]) mirror([0, cy, 0]) {
        cube([pad_s, pad_s, under]);
        difference() {
            translate([-snug - rim_t, -snug - rim_t, 0]) cube([guide_l + snug + rim_t, guide_l + snug + rim_t, under + t + rim_up]);
            translate([-snug, -snug, -1]) cube([guide_l + 1, guide_l + 1, 20]);
        }
    }
}

module base() {
    difference() {
        union() {
            difference() {
                rbox(out_l, out_w, base_h, r_out);
                inside() rbox(in_l, in_w, in_h + 1, max(0.5, r_out - wall));
            }
            inside() {
                corner_hold(x0, xy0, x_l, x_w, x_under, x_t);
                corner_hold(i1x, i1y, i_l, i_w, i_under, i_t);
                corner_hold(i2x, i2y, i_l, i_w, i_under, i_t);
                // locating pegs in each INA's two mounting holes (terminal-block edge)
                for (hx = [i_hole_in, i_l - i_hole_in]) {
                    translate([i1x + hx, i1y + i_w - i_hole_in, 0]) cylinder(d = i_peg_d, h = i_under + i_t + 0.8);
                    translate([i2x + hx, i2y + i_hole_in, 0]) cylinder(d = i_peg_d, h = i_under + i_t + 0.8);
                }
            }
        }
        // snap grooves
        inside() for (s = snaps) on_wall(s[0], s[1])
            translate([-snap_w/2 - 0.5, -(snap_gap + snap_hook + 0.3), in_h - snap_len + 0.9])
                cube([snap_w + 1, snap_gap + snap_hook + 0.3 + 0.01, 1.6]);
        // USB-C
        translate([-0.1, wall + xy0 + x_w/2 - usb_w/2, floor_t + x_under + x_t + usb_z - usb_h/2]) cube([wall + 0.2, usb_w, usb_h]);
        translate([wall - usb_stick - 0.01, wall + xy0 + x_w/2 - usb_w/2 - 0.5, floor_t + x_under + x_t]) cube([usb_stick + 0.02, usb_w + 1, usb_h + 1]);
        // lead holes, open at the top (the lid's lip is cut away over them too)
        for (h = holes) translate([wall + h[0] - lead_w/2, h[1] == 1 ? out_w - wall - 0.1 : -0.1, base_h - lip_h - lead_h])
            cube([lead_w, wall + 0.2, lead_h + lip_h + 1]);
        // lid lip seat
        translate([wall - lip_t - lip_gap, wall - lip_t - lip_gap, base_h - lip_h])
            rbox(in_l + 2*(lip_t + lip_gap), in_w + 2*(lip_t + lip_gap), lip_h + 1, max(0.5, r_out - wall + lip_t));
        translate([out_l/2, out_w/2, 0.5]) rotate([180, 0, 0]) linear_extrude(1)
            text("AirMeter 2", size = 5, halign = "center", valign = "center", font = "Liberation Sans:style=Bold");
    }
}

module lid() {
    z0 = base_h;
    difference() {
        union() {
            translate([0, 0, z0]) rbox(out_l, out_w, lid_t, r_out);
            difference() {
                translate([wall - lip_t, wall - lip_t, z0 - lip_h]) rbox(in_l + 2*lip_t, in_w + 2*lip_t, lip_h, max(0.5, r_out - wall + lip_t));
                translate([wall, wall, z0 - lip_h - 0.1]) rbox(in_l, in_w, lip_h + 0.2, max(0.5, r_out - wall));
            }
            inside() for (s = snaps) on_wall(s[0], s[1])
                translate([-snap_w/2, 0, 0]) rotate([90, 0, 90]) linear_extrude(snap_w)
                    polygon([[snap_gap, in_h + 0.01], [snap_gap + snap_t, in_h + 0.01], [snap_gap + snap_t, in_h - snap_len],
                             [snap_gap, in_h - snap_len], [-snap_hook + snap_gap, in_h - snap_len + 1.4],
                             [-snap_hook + snap_gap, in_h - snap_len + 2.0], [snap_gap, in_h - snap_len + 2.4]]);
            inside() {
                // hold-down pins: XIAO far corners; each INA's two header-edge corners
                for (p = [[x0 + x_l - 1.5, xy0 + 1.5], [x0 + x_l - 1.5, xy0 + x_w - 1.5]])
                    translate([p[0], p[1], x_under + x_t + 0.2]) cylinder(d = 2.4, h = in_h - (x_under + x_t + 0.2) + 0.01);
                for (p = [[i1x + 1.5, i1y + 1.5], [i1x + i_l - 1.5, i1y + 1.5],
                          [i2x + 1.5, i2y + i_w - 1.5], [i2x + i_l - 1.5, i2y + i_w - 1.5]])
                    translate([p[0], p[1], i_under + i_t + 0.2]) cylinder(d = 2.4, h = in_h - (i_under + i_t + 0.2) + 0.01);
            }
        }
        for (h = holes) translate([wall + h[0] - lead_w/2, h[1] == 1 ? out_w - wall - lip_t - lip_gap - 0.1 : -0.1, z0 - lip_h - 0.1])
            cube([lead_w, wall + lip_t + lip_gap + 0.2, lip_h + 0.1]);
        translate([wall + (i1x + i2x + i_l)/2, out_w/2, z0 + lid_t - 0.6]) linear_extrude(1)
            text("AirMeter 2", size = 6, halign = "center", valign = "center", font = "Liberation Sans:style=Bold");
        for (h = holes) translate([wall + h[0], h[1] == 1 ? out_w - 4.2 : 4.2, z0 + lid_t - 0.6]) linear_extrude(1)
            text(h[2], size = 2.1, halign = "center", valign = "center", font = "Liberation Sans:style=Bold");
        translate([4, out_w/2, z0 + lid_t - 0.6]) rotate(-90) linear_extrude(1)
            text("USB", size = 2.6, halign = "center", valign = "center", font = "Liberation Sans:style=Bold");
    }
}

module mock() inside() {
    color("#2a6") translate([x0, xy0, x_under]) cube([x_l, x_w, x_t]);
    color("silver") translate([x0 - usb_stick, xy0 + x_w/2 - 4.5, x_under + x_t]) cube([7.5, 9, 3.2]);
    color("#321a5a") { translate([i1x, i1y, i_under]) cube([i_l, i_w, i_t]); translate([i2x, i2y, i_under]) cube([i_l, i_w, i_t]); }
    color("#2a8a3a") {
        translate([i1x + tb_x, i1y + i_w - tb_d, i_under + i_t]) cube([tb_l, tb_d, tb_h]);
        translate([i2x + i_l - tb_x - tb_l, i2y, i_under + i_t]) cube([tb_l, tb_d, tb_h]);
    }
    color("#ddd") {   // STEMMA plugs: XIAO -> INA #1 left; INA #1 right <-> INA #2 left (staggered)
        translate([i1x - 4.5, i1y + stemma_y - 3.5, i_under + i_t]) cube([4.5, 7, 2.8]);
        translate([i1x + i_l, i1y + stemma_y - 3.5, i_under + i_t]) cube([4.5, 7, 2.8]);
        translate([i2x - 4.5, i2y + i_w - stemma_y - 3.5, i_under + i_t]) cube([4.5, 7, 2.8]);
    }
    color("#c33") for (h = holes) translate([h[0] - lead_w/2, h[1] == 1 ? in_w - lane + 1 : -wall - 6, in_h - lip_h - lead_h])
        cube([lead_w, lane + wall + 5, lead_h]);
}

if (part == "base") base();
else if (part == "lid_inplace") lid();
else if (part == "mock") mock();
else if (part == "lid") translate([0, 0, base_h + lid_t]) rotate([180, 0, 0]) lid();
else if (part == "exploded") { base(); mock(); translate([0, 0, 16]) color("#ddd") lid(); }
else { base(); mock(); color("#ddd", 0.35) lid(); }
