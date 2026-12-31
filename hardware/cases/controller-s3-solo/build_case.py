"""BuzzAir controller case, ESP32-S3 SuperMini by itself. Builds the cap, button, LED ring and tray, or checks the saved STLs and the fit.

    pip install trimesh shapely manifold3d mapbox_earcut scipy networkx fonttools matplotlib
    python build_case.py check        # rebuild, compare with the saved STLs, test the fit
    python build_case.py OUT_DIR      # write the rebuilt STLs to OUT_DIR

Same grip and outside as ../controller-c3-bff, whose build_case.py this one starts from. Coordinates as there: mm, z up, grip top at 92, USB faces +X.
The parts are drawn for a cap as high as the C3's first ones (top at 112); raised() then makes cap and tray 3 mm longer just above the grip, to match C3 cap v8 (top at 115).
The S3 lies face up under the lid. The big button presses the board's own BOOT button (B), which is 5.6 mm off centre, so the button is a lever: an arm under the lid
rests on a post of the tray at -Y, and a foot at +Y stands over BOOT. RESET, on the other side, is never touched. A ring between lid and board carries 14 LEDs around the button and holds the board down.
    python build_case.py number N DIR           write the cap with controller number N etched in it
"""
import importlib.util
import os
import sys
import numpy as np
from shapely.geometry import LineString, Point, Polygon, box
from shapely.ops import unary_union

HERE = os.path.dirname(os.path.abspath(__file__))
C3 = os.path.join(HERE, '..', 'controller-c3-bff')
_s = importlib.util.spec_from_file_location('c3', os.path.join(C3, 'build_case.py')); c = importlib.util.module_from_spec(_s); _s.loader.exec_module(c)
B, U, D, ex, bx, disc, pill, loft = c.B, c.U, c.D, c.ex, c.bx, c.disc, c.pill, c.loft
LID, TOP, GRIP, P = c.LID, c.TOP, c.GRIP, c.P

# ---- ESP32-S3 SuperMini (P = read from the listing photo, pin pitch as scale, about 0.1; G = guess) ----
SL, SW = 23.55, 17.76                   # P  board
S_OUT, S_USBW = 1.68, 8.95              # P  USB shell past the board, shell width
S_T = 1.03                              # board thickness, by Dave's calipers
S_USBH = 4.74-S_T                      # shell above the board; back of the board to its far side is 4.74 by Dave's calipers
S_BTN = 2.65-S_T                       # top of BOOT and RESET above the board; back of the board to the top of BOOT is 2.65 by Dave's calipers. Sets the length of the button's foot
S_LED = .9                              # G  LED height
EDGE = 11.84; FAR = EDGE-SL; TIP = EDGE+S_OUT       # USB end, other end, face of the USB socket: centred in the cap
at = lambda px, py: np.array([EDGE-(py-100)/40.55, -(px-405)/40.55])        # P  photo pixel (front view, USB up, 40.55 px/mm) to wand x, y
BOOT, RESET, LED = at(222, 447), at(587, 447), at(636, 828)
ZT = 102.5; ZB = ZT-S_T                 # board top and bottom
S_USBZ = ZT+S_USBH/2

SKIN = 14.2                             # a shallow recess lets the plug's body into the wall as far as this: 0.68 from the socket's face (0.43 on the C3)
PLUG_W, PLUG_H = 12.6, 6.8              # the recess (USB-C allows plug bodies of 12.35 x 6.5)

def s3_parts():                         # board, USB socket, then everything else on it
    def q(x0, x1, y0, y1, h):           # block between photo pixels x0..x1, y0..y1, h high
        a, b = at(x0, y0), at(x1, y1); return bx(b[0], a[0], b[1], a[1], ZT-.2, ZT+h)
    parts = [bx(FAR, EDGE, -SW/2, SW/2, ZB, ZT), c.stadium(S_USBW, S_USBH, EDGE-5.7, TIP, S_USBZ), ex(Point(*at(405, 727)).buffer(4.95, quad_segs=1), ZT-.2, ZT+.9)]
    for b, x0, x1 in ((BOOT, 140, 308), (RESET, 505, 672)): parts += [q(x0, x1, 402, 495, 1.4), ex(Point(*b).buffer(.75), ZT, ZT+S_BTN)]
    parts += [q(598, 672, 782, 868, S_LED), q(175, 455, 958, 1045, 1.1), q(323, 408, 418, 485, .9), q(135, 250, 510, 630, 1.2), q(545, 665, 510, 630, 1.2), q(620, 670, 245, 372, 1.1), q(140, 172, 130, 185, .8), q(645, 670, 130, 185, .8),
              q(140, 178, 665, 740, .9)]
    return parts
def s3(): return U(*s3_parts())

S_DIO = 3.67-S_T                        # diode from B+ to 5V on the back: 3.67 from the front of the board to its far side by Dave's calipers
def diodes():                           # as soldered on two of Dave's boards (from a photo): along the 5V edge, and slanted towards the middle; each with its bent lead
    def d(x, y, a, lead):
        m = c.trimesh.creation.box([5.4, 2.7, S_DIO]); m.apply_transform(rot(np.radians(a), [0, 0, 1])); m.apply_translation([x, y, ZB-S_DIO/2-.01])
        return U(m, *[ex(LineString(q).buffer(.35), ZB-S_DIO+.3, ZB-S_DIO+1) for q in lead])
    return {'diode along the edge': d(4.8, -7.9, 0, ([(2.2, -7.9), (.9, -6.6), (.6, -5), (1.5, -3.2), (7, -2.9), (10, -2.2)], [(7, -7.9), (10.2, -7.9)])),
            'diode slanted': d(6.2, -3.1, 136, ([(4.2, -1.1), (2.6, .6), (3, 1.7), (4.5, 1.8), (9.5, -1.8)], [(8.2, -5), (10.2, -7.6)]))}

# ---- button: same top as the C3 one, with the lever under the lid ----
CL = .35                                # room around the board
LEDS, PITCH, TRIM, WIRE_GAP = 14, 6.25, 2.0, 1.2       # strip with 160 LEDs per metre; cut off right behind its last LED, which saves about this much; left open between its ends
S_IN = (LEDS*PITCH-TRIM+WIRE_GAP-16)/(2*np.pi)-.125; R_IN = S_IN-1.2      # LED ring: half width of the strip's seat, inside
ARM_W, ARM_T, PIV_Y = 3.6, 2.2, -12.4   # half width and thickness of the arm, where it rests on the tray's post
ARM_Z = P+c.FL_T-ARM_T                  # underside of the arm
REST = .2                               # gap between foot and BOOT at rest
def button(up=5.0):
    arm = box(-ARM_W, -13.3, ARM_W, -5).intersection(pill(R_IN-.25))                              # stays inside the LED ring
    return U(c.button4(up), ex(arm, ARM_Z, P+c.FL_T), ex(Point(*BOOT).buffer(1.9), ZT+S_BTN+REST+1.2, P+.1), loft(Point(*BOOT).buffer(1.3), ZT+S_BTN+REST, Point(*BOOT).buffer(1.9), ZT+S_BTN+REST+1.25))

# ---- the C3's light pipe v5, unchanged, over the board's own LED ----
rot = c.rot
NV = LED/np.hypot(*LED); LP = NV*10.2; ANG = np.degrees(np.arctan2(NV[1], NV[0]))      # as close to the LED as the button's flange allows, 1.8 further out
def pipe():                             # C3 light pipe v5, unchanged, turned and moved here
    m = c.pipe5(); m.apply_translation([-c.LP_X, 0, 0]); m.apply_transform(rot(np.radians(ANG), [0, 0, 1])); m.apply_translation([*LP, 0]); return m
def pipe_room(g):                       # the pipe and its two ears, g larger all around
    from shapely import affinity as af
    return unary_union([Point(*LP).buffer(c.LP_R+g, quad_segs=32), af.rotate(box(LP[0]-1-g, LP[1]-c.EAR-g, LP[0]+1+g, LP[1]+c.EAR+g), ANG, origin=tuple(LP))])

# ---- ring under the lid: 14 LEDs around the button, feet on the board's bare corners ----
# strip 3.0 wide, 1.4 thick, as in ../controller-s3-led
STRIP_W, STRIP_T = 3.0, 1.4
R_LIT = 13.7                            # inside of the cap's thinner wall beside the LEDs (1.3 left)
RING_TOP, SEAT_Z = LID-.1, 106.4        # top of the ring, lower edge of the strip
GAP = 1.5                               # slot for the strip's three thin wires, one above the other
def gap():                              # seen from above: the slot, a ramp on the inside of its +Y side and a cut outer corner on the other, so that the wires pass at a slant
    o, i, h = -S_IN, -R_IN, GAP/2
    return Polygon([(o-1, -h-.6), (o, -h-.6), (o+.6, -h), (i+1, -h), (i+1, h+3.2+1), (i, h+3.2), (o+.45, h), (o-1, h)])
def lead_paths():                            # the three wires, 0.9 thick, from the strip's end at -Y through the slot and along the inside
    return [c.spline([[-S_IN-.8, -2.0, z], [-S_IN-.7, -1.0, z], [-S_IN+.35, .3, z], [-R_IN+.35, 1.9, z], [-R_IN+.75, 3.4, z], [-8.3, 5.2, z-.4]])[::6] for z in (106.95, 107.95, 108.95)]
def leads(): return [c.tube(q, .45, 8) for q in lead_paths()]
FL_IN, FL_OUT, FL_B = 9.0, 12.4, ZT+1.45    # the ring's foot: a flat flange under the strip; stays clear of solder on the board's corner pads (the diode's lead at 5V)
SPR, SLIT = 1.2, .55                    # spring arms cut out of the flange, and the slit behind them
CLIPS = ((1, 1, 76, 22, 27), (-1, 1, 76, 22, 27), (1, -1, 60, 15, 20), (-1, -1, 50, 93, 88))     # side in x and y, root, free end and middle of the bump, as angles about the centre of the round end
def sector(sx, sy, a, b, r=30):         # wedge between two of these angles
    q = np.radians(np.linspace(min(a, b), max(a, b), 24)); return Polygon([(0, sy*4)]+[(sx*r*np.cos(w), sy*(4+r*np.sin(w))) for w in q]).buffer(0)
def bumps(g=0):                         # catches on the arms; g > 0: the pockets for them in the cap's wall
    out = []
    for sx, sy, _, _, m in CLIPS:
        h = 1.6+g/12*3; w = np.degrees(h/FL_OUT); s = sector(sx, sy, m-w, m+w)
        if g: out += [B.intersection([U(loft(pill(c.R_CAV-.05), 104.35, pill(13.55), 104.7), ex(pill(13.55), 104.69, 106)), ex(s, 100, 110)]), ex(pill(12.95).intersection(s), 80, 94.2)]       # and the way in through the cap's mouth
        else: out.append(B.intersection([U(loft(pill(FL_OUT-.05), 104.15, pill(13.4), 104.75), ex(pill(13.4), 104.74, 104.96), loft(pill(13.4), 104.95, pill(FL_OUT-.05), 106.05)), ex(s.difference(pill(FL_OUT-SPR/2)), 100, 110)]))
    return out
def ring():                             # prints as it sits, flange down
    fl = pill(FL_OUT).difference(pill(R_IN)); wide = pill(FL_OUT).difference(pill(FL_IN)).difference(box(-9.5, -20, 4.6, -4))          # narrower where the post and the light pipe are
    m = U(c.exs(unary_union([fl, wide]), FL_B, SEAT_Z), ex(pill(S_IN).difference(pill(R_IN)), SEAT_Z-.01, RING_TOP),
          ex(pill(S_IN).difference(pill(8.7)).intersection(box(5, -4.8, 20, 6)), SEAT_Z-.01, RING_TOP))                                # twice as thick over the USB socket
    slits = unary_union([pill(FL_OUT-SPR).difference(pill(FL_OUT-SPR-SLIT)).intersection(sector(sx, sy, a, b)) for sx, sy, a, b, _ in CLIPS]+[pill(20).difference(pill(FL_OUT-SPR-SLIT)).intersection(sector(sx, sy, b, b-np.sign(a-b)*3.2)) for sx, sy, a, b, _ in CLIPS])
    arms = unary_union([pill(20).difference(pill(FL_OUT-SPR-.01)).intersection(sector(sx, sy, a, b)) for sx, sy, a, b, _ in CLIPS])
    m = D(m, c.exs(slits, 90, SEAT_Z+.01), c.exs(arms, SEAT_Z-.6, SEAT_Z+.01))                                                              # the arms end .6 below the strip and the wall, so that they do not stick to it in the print
    m = U(m, *bumps())
    return D(m, bx(5, 20, -S_USBW/2-.5, S_USBW/2+.5, 90, ZT+S_USBH+.4),                          # room for the USB socket
             ex(gap(), SEAT_Z, 120), ex(pipe_room(.15).intersection(pill(S_IN-.45)), 90, 120))                                         # the strip's wires go in at -X, above the flange; light pipe
def strip():                            # stand-in, wires' gap at -X
    return ex(pill(S_IN+STRIP_T).difference(pill(S_IN+.02)).difference(box(-20, -WIRE_GAP/2, 0, WIRE_GAP/2)), SEAT_Z+.05, SEAT_Z+.05+STRIP_W)

# ---- cap: outside, lid and button hole of the C3 cap v6 (same height), new inside ----
def cap(old):
    m = U(old, ex(pill(13.3), 93.0, 110.0), ex(disc(0, 9.95), 107.9, TOP))
    m = U(m, ex(pill(15.0).difference(pill(c.R_CAV)).intersection(box(12, -7, 16, 7)), 92.9, 99.5))
    m = D(m, ex(pill(12.6), 92.9, 93.3), loft(pill(12.6), 93.2, pill(c.R_CAV), 93.9), ex(pill(c.R_CAV), 93.8, LID))
    keep = pill(R_IN-.2).difference(pill(R_IN-1.4))                                             # ribs on the lid that centre the ring from inside
    add = [c.exs(keep.intersection(box(-7, 4, 7, 20)), 107.2, LID+.5), *[c.exs(keep.intersection(box(min(s*5.4, s*9), -11.5, max(s*5.4, s*9), -5)), 107.2, LID+.5) for s in (1, -1)],
           *[B.intersection([bx(s*(ARM_W+.35), s*(ARM_W+1.55), -11.6, -7.5, 106.8, LID+.5), ex(pill(R_IN-.2), 90, 111)]) for s in (1, -1)]]       # keep the arm straight
    lit = U(loft(pill(c.R_CAV), 105.1, pill(R_LIT), 105.8), ex(pill(R_LIT), 105.75, LID))
    m = D(U(m, *add), D(lit, ex(pill(c.R_CAV), 90, 120), bx(12, 16, -PLUG_W/2-.6, PLUG_W/2+.6, 90, 120)))                                       # thinner wall beside the LEDs, not behind the opening for the plug
    room = unary_union([disc(0, c.R_FL+.55), box(-ARM_W-.35, -13.6, ARM_W+.35, 0)])
    return D(m, ex(room, ARM_Z-.8, LID), ex(disc(0, c.R_BORE), 107, 113), loft(disc(0, c.R_BORE), TOP-.3, disc(0, c.R_BORE+.35), TOP+.05),
             ex(box(FAR, -SW/2, EDGE, SW/2).buffer(CL, join_style=2), 83, ZT+.15),                # the four corners, all the way down so that the board can go in
             bx(FAR-1.0, 0, -SW/2-CL, SW/2+CL, 83, 94),                                          # more room at the far end while it goes in
             xz([(12, 83), (TIP+.4, 83), (TIP+.4, S_USBZ-PLUG_H/2-.9), (TIP+.22, S_USBZ-PLUG_H/2-.5), (TIP+.22, S_USBZ), (12, S_USBZ)], -S_USBW/2-CL, S_USBW/2+CL),                              # the USB socket's groove up to its hole, .4 deeper than the socket and .22 beside the recess: no sliding, so the far wall stops the board when a plug goes in
             c.stadium(S_USBW+.6, S_USBH+.6, 12, 16, S_USBZ), c.stadium(PLUG_W, PLUG_H, SKIN, 16, S_USBZ),
             *bumps(.3),                                                                         # the ring's catches click in here
             ex(Point(*LP).buffer(c.LP_R+.15, quad_segs=64), 107, 113), ex(pipe_room(.3), 100, LID))        # light pipe

# ---- tray: battery and plug bays of the C3 tray v11, new top: two walls under the board and the post the button's arm rests on ----
SEAT, TB, K = c.SEAT, c.TB, c.BACK
def xz(p, y0, y1):                      # profile in x-z, from y0 to y1
    w = ex(Polygon(p), 0, y1-y0); v = w.vertices.copy(); w.vertices = np.c_[v[:, 0], y1-v[:, 2], v[:, 1]]; w.fix_normals(); return w

RAIL = (-6.0, 6.0)                      # where the rails reach over the board
def rail(sy, prof, x0=-7.5, x1=K):      # y-z profile (y outwards on side sy) carried along x
    w = ex(Polygon(prof), x0, x1); v = w.vertices.copy(); w.vertices = np.c_[v[:, 2], sy*v[:, 0], v[:, 1]]; w.fix_normals()
    if w.volume < 0: w.invert()
    return w
def plate():                            # cradle: the board hooks under the fixed rail at -Y and clicks under the springy one at +Y
    slot = box(-14, -2.9, -5, 5.2).buffer(-1).buffer(1).union(box(-20, -2.9, -9, 5.2))                                          # the battery wires come up here
    foot = lambda z0, z1, r: c.exs(pill(r).difference(slot).intersection(box(-20, -20, K, 20)), z0, z1)
    m = U(foot(TB-.1, GRIP+.2, c.NECK-.05), foot(GRIP+.1, SEAT-.1, 12.35))
    f = SEAT-.2; b = ZB-.05; h = ZT+1.25
    spine = lambda y0, y1: xz([(K, f), (K, b), (-12.34, b), (-12.34, b-2.6), (-10.4, b-2.6), (-4.6, f+1), (-4.6, f)], y0, y1)      # under the board, from end to end
    parts = [D(spine(3.2, 5.2), xz([(20, ZB-1.3), (5.9, ZB-1.3), (4.5, ZB+.1), (20, ZB+.1)], 0, 9)),                      # low under the tabs of the USB socket, which come through the board at x 6.3 and 10.4
             D(spine(-5.2, -3.2), xz([(20, ZB-3), (-.2, ZB-3), (-3.4, ZB+.2), (20, ZB+.2)], -9, 0)), bx(-12.34, -10.6, -5.2, 5.2, b-2.6, b)]        # the -Y one makes room for the diode; a bar joins the two at the far end
    parts.append(ex(box(-12.34, -4.2, -FAR*-1-.12, 4.2), b-.1, ZT-.1))                                                          # stop for the far end of the board
    w, g, k = SW/2, 9.15, 9.05                                                                   # half the board's width; the springy and the fixed rail stand 18.2 apart, because real boards can be wider than the listing photo says
    spring = rail(1, [(g, f), (g, b-1.2), (w-.5, b-.4), (w-.5, b), (g, b), (g, ZT+.2), (8.55, ZT+.4), (8.55, ZT+.7), (9.3, ZT+2.3), (g+1.2, ZT+2.3), (g+1.2, f+1.2), (g+2.4, f)], -3.8)          # 1.2 thick, hooks .2 to .6 over the board
    fixed = rail(-1, [(5.1, f), (5.1, ZB-3), (k, ZB-3), (k, b-1.1), (w-.5, b-.4), (w-.5, b), (k, b), (k, ZT+.25), (w-.55, ZT+.6), (w-.55, h-.1), (w-.3, h+.1), (w+4.5, h+.1), (w+4.5, f)])
    top = D(U(spring, fixed), ex(box(1.2, -w-.6, 20, 0), ZB-3, ZB+.1))                                                        # diode along the edge of the board
    for x0, x1 in ((RAIL[1], 30), (-30, RAIL[0])):                                                                              # above the board only between the ring's feet, with slanted ends
        s = 1 if x0 > 0 else -1; e = x0 if s > 0 else x1; top = D(top, xz([(e, ZT+2.4), (e+s*2.6, ZT-.15), (e+s*30, ZT-.15), (e+s*30, ZT+2.4)], -20, 20))
    top = D(top, *[ex(Polygon([(6.1, s*9.1), (4.9, s*8), (4.9, 0), (20, 0), (20, s*9.1)]), ZT-.05, 120) for s in (1, -1)])               # in the print the hooks grow out of the rails at 45 degrees, not from mid-air
    parts.append(B.intersection([top, U(ex(pill(12.35), 90, ZT-.1), ex(pill(FL_IN-.35).union(pill(R_IN-.35).intersection(box(-9.2, -20, 4.3, -4))), 90, 120))]))
    t = ARM_Z-.15
    post = B.intersection([xz([(K, f), (K, 96.5), (3.8, 101.5), (3.8, t-3), (.8, t), (-3, t), (-3, ZT), (-7.5, ZT-4.5), (-7.5, f)], -13.4, -11.4), U(ex(pill(12.35), 90, ZT-.1), ex(pill(R_IN-.35), 90, 110))])
    return D(U(m, *parts, D(post, *[crown(s, t) for s in (1, -1)])), ex(slot.intersection(box(-20, -2.9, -5, 2.9)), 80, ZB-3), ex(pipe_room(.4), ZT+.6, 120))

def crown(s, top):                       # rounds the top of the post, so that the arm rocks on its middle
    p = Polygon([(PIV_Y+s*.5, top+.01), (PIV_Y+s*1.6, top-1.1), (PIV_Y+s*1.6, top+.01)]); w = ex(p, 0, 20); v = w.vertices.copy(); w.vertices = np.c_[v[:, 2]-8, v[:, 0], v[:, 1]]; w.fix_normals(); return w

def tray():                             # bays of the C3 tray v11; its narrow webs give way to one solid block between the bays and the cradle
    t = D(c.bays(), bx(-3, K-1.2, -2.7, 2.7, c.ZP1+1.45, 95), bx(K-1.3, K+1, -2.7, 2.7, 85, 95), bx(-20, 20, 5.5, 20, 85, 95), bx(5.4, K+1, 5.9, 14.5, 85, 95))
    block = ex(box(-5, -20, K, 20), c.ZP1+1.4, TB+.1)
    arms = [ex(box(-9, min(s*5.2, s*8.6), -4.9, max(s*5.2, s*8.6)), c.ZP1+1.4, TB+.1) for s in (-1,)]
    gus = [xz([(K, 68), (K, TB), (-5, TB), (-5, 84), (3.5, 75.5), (6.8, 68)], *sorted((s*7.3, s*14.5))) for s in (1, -1)]             # gussets on the outside of both side walls
    return U(plate(), B.intersection([U(t, block, *arms, *gus), ex(pill(c.NECK-.05), 0, 95)]))

W = 1.6                                 # battery wire
def wires():                            # from the plug up the open side of the tray, then between the two walls to B+ and B- on the back of the board
    out = []
    for s in (1, -1):
        out.append(c.spline([[-2.6, c.CY+1.2*s, c.CZ0+.2], [-3.4, c.CY+1.2*s, 56.8], [-6.2, c.CY+1.1*s, 56.9], [-8.2, 1.0+1.0*s, 60], [-8.4, .4+1.0*s, 72], [-8.4, .6+1.0*s, 82], [-7.6, 1.2+1.0*s, 89],
                             [-6.4, .6+1.0*s, 94.5+UP], [-2.5, 1.1*s, 98.2+UP], [4, 1.4*s, 99.2+UP], [EDGE-3.2, 1.85*s, 99.9+UP], [EDGE-1.9, 1.85*s, ZB-.8+UP]]))
    return out[::-1]                    # B+ is the one at -Y

vol = lambda a, b: B.intersection([a, b]).volume
def pressed(m, d):                      # the button turned about the post until its foot is d lower
    m = m.copy(); m.apply_transform(rot(np.arctan(-d/(BOOT[1]-PIV_Y)), [1, 0, 0], [0, PIV_Y, ARM_Z+UP])); return m

UP = c.UP                               # 3 mm
def up(m): return m.copy().apply_translation([0, 0, UP])      # what moves up with the lid
def raised(m, cut):                     # m cut at this height, its upper part moved up, the cross-section carried on in between
    sec = m.section(plane_origin=[0, 0, cut], plane_normal=[0, 0, 1]).to_2D(to_2D=np.array([[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, -cut], [0, 0, 0, 1.]]))[0]
    return U(B.intersection([m, ex(pill(40), -10, cut+.01)]), c.exs(unary_union(sec.polygons_full), cut, cut+UP), up(B.intersection([m, ex(pill(40), cut-.01, 200)])))

NEW = ('Cap_v5', 'Button_v4', 'LEDRing_v5', 'Tray_v6b')
def build(): return dict(zip(NEW, (raised(cap(c.cap_up(c.load('source/cap_v6.3.stl'))), 94.2), up(button()), up(ring()), raised(tray(), 95.0))))
flat = c.flat                           # wand position to print position

def padded(m):                          # button in print position with a one-layer pad around its 2.6 mm foot, so that it holds on the plate; cut off after printing
    f = flat('Button_v4', m); v = f.vertices[f.vertices[:, 2] < .01]; x, y = (v.min(0)+v.max(0))[:2]/2
    return U(f, ex(Point(x, y).buffer(6), 0, .2))

def up_bumps(): return [up(b) for b in bumps()]
def bumps_up(): return [up(ex(sector(sx, sy, m-9, m+9).difference(pill(FL_OUT-.03)), 90, SEAT_Z-.2)) for sx, sy, _, _, m in CLIPS]

def mv0(m, z): return m.copy().apply_translation([0, 0, z])
def check(new):
    ok = True
    for n, m in new.items():
        a, b = flat(n, m), c.trimesh.load(os.path.join(HERE, f'BuzzAir_S3Solo_{n}.stl')); d = D(a, b).volume+D(b, a).volume; k = len(m.split())
        ok &= d < .5 and m.is_watertight and k == 1; print(f'{n}: {a.volume:.1f} mm3, difference to the saved file {d:.3f}, {k} piece')
    cap_, but, rng, trY = (new[n] for n in NEW); lp, board, stp = up(pipe()), up(s3()), up(strip()); dio = {q: up(d) for q, d in diodes().items()}
    parts = {**new, 'Grip_v13': c.grip13(), 'pipe': lp}; k = list(parts)
    ins = {'s3': board, 'strip': stp, 'battery': c.cell(), 'connector': c.bplug(), **{f'lead {i}': up(w) for i, w in enumerate(leads())}, **{f'wire {i}': c.tube(w[::4], W/2, 8) for i, w in enumerate(wires())}, **dio}
    v = {(a, b): vol(parts[a], parts[b]) for i, a in enumerate(k) for b in k[i+1:]}
    v.update({(a, b): vol(ins[a], parts[b]) for a in ins for b in k if (a, b) != ('s3', 'Tray_v6b')}); v.update({(a, 's3'): vol(ins[a], board) for a in ins if a[:4] in ('wire', 'stri')})
    for wd in (17.6, 18.0, 18.2):                                                                # boards of other widths, against the fixed rail
        m = up(bx(FAR, EDGE, -9.05, -9.05+wd, ZB, ZT)); v[f'{wd} wide board in the cradle'] = vol(m, trY); h_ = vol(mv0(m, .8), D(trY, bx(-20, 20, -20, 0, 0, 200))); print(f'{wd} wide board held by the springy rail: {h_:.2f} mm3')
    tact = ex(Point(*BOOT).buffer(1.5), ZT+UP, ZT+UP+S_BTN+.01); rest = D(board, tact)             # everything on the board but the BOOT plunger
    for d in (.2, .5, .8): b = pressed(but, d); v.update({(f'button {d} down', n): vol(b, q) for n, q in (('cap', cap_), ('ring', rng), ('board', rest), ('tray', trY), ('pipe', lp))})
    mv = lambda m, z: m.copy().apply_translation([0, 0, z]); Z = (0, .5, 1, 2, 3, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 25, 28)
    load_ = U(trY, ins['battery'], ins['connector']); v['loaded tray slid into the grip'] = max(vol(mv(load_, z), parts['Grip_v13']) for z in range(0, 91, 6))
    top, low = U(cap_, but, rng, lp), D(U(trY, board, *dio.values()), ex(box(-20, 8.8, 20, 9.0), ZB+UP-.1, ZT+UP))
    v['cap with button, light pipe and ring lowered over tray and board'] = max(vol(mv(top, z), low) for z in Z)
    v['light pipe into the cap'] = max(vol(mv(lp, -z), U(cap_, but)) for z in Z)
    stiff = D(rng, *bumps_up()); v['ring with its strip into the cap, all but the four catches'] = max(vol(U(mv(stiff, -z), mv(stp, -z)), U(cap_, but, lp)) for z in Z)
    print(f'face of the LEDs {S_IN+STRIP_T:.2f} from the middle, mouth of the cap 12.6')
    pull = [vol(mv(b, -.5), cap_) for b in up_bumps()]; ok &= min(pull) > .15; print('ring pulled .5 down, each catch against the cap:', np.round(pull, 2), 'mm3')
    lift = vol(mv(board, .6), trY); ok &= lift > 1; print(f'board lifted .6, against the hooks of the cradle: {lift:.1f} mm3')
    for q, d in dio.items():                                                                    # board hooked under the fixed rail, then turned down; the springy rail gives way
        bd = D(U(board, mv(d, .1)), ex(box(-20, 8.3, 20, 20), 90, 120)); w = []
        for a in (1, 2, 4, 6, 8):
            m = bd.copy(); m.apply_transform(rot(np.radians(a), [1, 0, 0], [0, -SW/2, ZB+UP])); w.append(min(vol(m.copy().apply_translation([0, y, z]), trY) for y in (0, .03, .1, .2, .3) for z in (-.05, 0, .05, .1, .15)))
        v[f'board hooked in and turned down, {q}'] = max(w)
    bad = {p: round(float(x), 3) for p, x in v.items() if x > .1}; ok &= not bad; print('overlaps:', bad or 'none')
    hit = vol(pressed(but, REST+.25), tact); ok &= hit > .05; print(f'foot reaches BOOT: {hit:.2f} mm3 at {REST+.25:.2f} down')
    q = c.numbered(cap_, 8); d = D(cap_, q); ok &= q.is_watertight and len(q.split()) == 1 and 0 < d.volume < 100 and D(q, cap_).volume < .01 and d.bounds[1][0] < 0 and d.bounds[1][2] < 105.1+UP
    print('number 8:', d.bounds.round(2).tolist(), f'{d.volume:.1f} mm3 etched')
    cut = trY.section(plane_origin=[0, 0, 86.5], plane_normal=[0, 0, 1]).to_2D()[0]; print(f'join between tray and cradle: {cut.area:.0f} mm2 (v4: 56)'); ok &= cut.area > 200
    print('OK' if ok else 'PROBLEM'); return ok

if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'number':
        n = int(sys.argv[2]); flat('Cap_v5', c.numbered(build()['Cap_v5'], n)).export(os.path.join(sys.argv[3], f'BuzzAir_S3Solo_Cap_v5_no{n}.stl')); sys.exit()
    if len(sys.argv) != 2: sys.exit(__doc__)
    new = build()
    if sys.argv[1] == 'check': sys.exit(not check(new))
    os.makedirs(sys.argv[1], exist_ok=True)
    padded(new['Button_v4']).export(os.path.join(sys.argv[1], 'BuzzAir_S3Solo_Button_v4_pad.stl'))
    for n, m in new.items():
        flat(n, m).export(os.path.join(sys.argv[1], f'BuzzAir_S3Solo_{n}.stl')); print(n, m.is_watertight, m.extents.round(2).tolist())
