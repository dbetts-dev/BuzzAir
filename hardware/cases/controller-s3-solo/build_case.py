"""BuzzAir controller case, ESP32-S3 SuperMini by itself. Builds the cap, button, light pipe and tray, or checks the saved STLs and the fit.

    pip install trimesh shapely manifold3d mapbox_earcut scipy networkx fonttools matplotlib
    python build_case.py check        # rebuild, compare with the saved STLs, test the fit
    python build_case.py OUT_DIR      # write the rebuilt STLs to OUT_DIR

Same grip and outside as ../controller-c3-bff, whose build_case.py this one starts from. Coordinates as there: mm, z up, grip top at 92, cap top at 112, USB faces +X.
The S3 lies face up under the lid. The big button presses the board's own BOOT button (B), which is 5.6 mm off centre, so the button is a lever: an arm under the lid
rests on a post of the tray at -Y, and a foot at +Y stands over BOOT. RESET, on the other side, is never touched. The light pipe stands over the board's LED.
"""
import importlib.util
import os
import sys
import numpy as np
from shapely import affinity as af
from shapely.geometry import LineString, Point, Polygon, box
from shapely.ops import unary_union

HERE = os.path.dirname(os.path.abspath(__file__))
C3 = os.path.join(HERE, '..', 'controller-c3-bff')
_s = importlib.util.spec_from_file_location('c3', os.path.join(C3, 'build_case.py')); c = importlib.util.module_from_spec(_s); _s.loader.exec_module(c)
B, U, D, ex, bx, disc, pill, loft = c.B, c.U, c.D, c.ex, c.bx, c.disc, c.pill, c.loft
LID, TOP, GRIP, P = c.LID, c.TOP, c.GRIP, c.P

# ---- ESP32-S3 SuperMini (P = read from the listing photo, pin pitch as scale, about 0.1; G = guess, check with calipers) ----
SL, SW = 23.55, 17.76                   # P  board
S_OUT, S_USBW = 1.68, 8.95              # P  USB shell past the board, shell width
S_T = 1.2                               # G  board thickness
S_USBH = 3.2                            # G  shell height above the board
S_BTN = 2.0                             # G  top of BOOT and RESET above the board: the one that matters most, it sets the length of the button's foot
S_LED = .9                              # G  LED height
EDGE = 11.84; FAR = EDGE-SL; TIP = EDGE+S_OUT       # USB end, other end, face of the USB socket: centred in the cap
at = lambda px, py: np.array([EDGE-(py-100)/40.55, -(px-405)/40.55])        # P  photo pixel (front view, USB up, 40.55 px/mm) to wand x, y
BOOT, RESET, LED = at(222, 447), at(587, 447), at(636, 828)
ZT = 103.0; ZB = ZT-S_T                 # board top and bottom
S_USBZ = ZT+S_USBH/2

SKIN = 13.7                             # the plug's body goes into the wall as far as this
PLUG_W, PLUG_H = 13.2, 7.4              # opening for the plug's body (USB-C allows 12.35 x 6.5)

def s3():
    def q(x0, x1, y0, y1, h):           # block between photo pixels x0..x1, y0..y1, h high
        a, b = at(x0, y0), at(x1, y1); return bx(b[0], a[0], b[1], a[1], ZT-.2, ZT+h)
    parts = [bx(FAR, EDGE, -SW/2, SW/2, ZB, ZT), c.stadium(S_USBW, S_USBH, EDGE-5.7, TIP, S_USBZ), ex(Point(*at(405, 727)).buffer(4.95, quad_segs=1), ZT-.2, ZT+.9)]
    for b, x0, x1 in ((BOOT, 140, 308), (RESET, 505, 672)): parts += [q(x0, x1, 402, 495, 1.4), ex(Point(*b).buffer(.75), ZT, ZT+S_BTN)]
    parts += [q(598, 672, 782, 868, S_LED), q(175, 455, 958, 1045, 1.1), q(323, 408, 418, 485, .9), q(135, 250, 510, 630, 1.2), q(545, 665, 510, 630, 1.2), q(620, 670, 245, 372, 1.1), q(140, 172, 130, 185, .8), q(645, 670, 130, 185, .8),
              q(140, 178, 665, 740, .9)]
    return U(*parts)

# ---- light pipe: as thick as the C3 one, moved 1.8 mm outwards from the LED so that the button can keep its size; its foot reaches back over the LED ----
LP_R, EAR = c.LP_R, c.EAR
NV = LED/np.hypot(*LED); LP = NV*10.2; ANG = np.degrees(np.arctan2(NV[1], NV[0]))
lp = lambda r: Point(*LP).buffer(r, quad_segs=64)
ears = lambda g=0: af.rotate(box(LP[0]-1-g, LP[1]-EAR-g, LP[0]+1+g, LP[1]+EAR+g), ANG, origin=tuple(LP))
foot = lambda g=0: unary_union([lp(LP_R), Point(*LED).buffer(1.5, quad_segs=32)]).convex_hull.buffer(g)
FOOT_Z = ZT+S_LED+2.6
def pipe():
    z0, z1 = ZT+S_LED+.35, LID-.25
    top = loft(lp(LP_R), TOP+.3, lp(LP_R-.7), TOP+1)
    return U(ex(lp(LP_R), z0, TOP+.4), top, ex(ears(), z0, z1), ex(foot(), z0, FOOT_Z))

# ---- button: same top as the C3 one, with the lever under the lid ----
ARM_W, ARM_T, PIV_Y = 3.6, 2.2, -12.4   # half width and thickness of the arm, where it rests on the tray's post
ARM_Z = P+c.FL_T-ARM_T                  # underside of the arm
REST = .2                               # gap between foot and BOOT at rest
def button(up=5.0):
    fl = unary_union([Point(0, 0).buffer(c.R_FL, quad_segs=64)]).difference(lp(LP_R+.5))
    arm = box(-ARM_W, -14.6, ARM_W, -5)
    b = U(c.button4(up), ex(fl, P, P+c.FL_T))
    b = D(b, ex(lp(LP_R+.5), 100, P+c.FL_T+.01))
    return U(b, ex(arm.difference(lp(LP_R+.5)), ARM_Z, P+c.FL_T), ex(Point(*BOOT).buffer(1.9), ZT+S_BTN+REST+1.2, P+.1),
             loft(Point(*BOOT).buffer(1.3), ZT+S_BTN+REST, Point(*BOOT).buffer(1.9), ZT+S_BTN+REST+1.25))

# ---- cap: outside, lid and button hole of the C3 cap v6 (same height), new inside ----
CL = .35                                # room around the board
def cap(old):
    m = U(old, ex(pill(13.3), 93.0, 110.0), ex(disc(0, 9.95), 107.9, TOP))
    m = U(m, ex(pill(15.0).difference(pill(c.R_CAV)).intersection(box(12, -7, 16, 7)), 92.9, 99.5))
    m = D(m, ex(pill(12.6), 92.9, 93.3), loft(pill(12.6), 93.2, pill(c.R_CAV), 93.9), ex(pill(c.R_CAV), 93.8, LID))
    y0, add = SW/2+CL, []
    for s in (1, -1):
        far = (-10.4, -7.4) if s > 0 else (-11.9, -10.4)
        for x0, x1 in (far, (5.4, 8.6)):
            xm = (x0+x1)/2
            add += [bx(x0, x1, s*6.95, s*(y0+.1), ZT+.15, LID+.5),                               # holds the board down, on its bare edge
                    bx(x0, x1, s*y0, s*10.95, 100.2, LID+.5),                                    # beside the board
                    bx(xm-.8, xm+.8, s*10.8, s*16, 103.4 if s < 0 else 100.2, LID+.5)]           # tie to the wall, above the tray's post on that side
        add.append(bx(s*(ARM_W+.35), s*(ARM_W+1.55), -15.2, -11.9, 106.4, LID+.5))               # keep the arm straight
    sl = D(ex(lp(4.2), FOOT_Z+.4, LID+.5), ex(lp(LP_R+.2), 90, LID), ex(ears(.25), 90, LID))
    m = U(m, *[B.intersection([a, ex(pill(13.5), 90, 111)]) for a in add], B.intersection([sl, ex(pill(13.5), 90, 111)]))
    room = unary_union([disc(0, c.R_FL+.55), box(-ARM_W-.35, -15.2, ARM_W+.35, 0)])
    return D(m, ex(room, ARM_Z-.8, LID), ex(disc(0, c.R_BORE), 107, 113), loft(disc(0, c.R_BORE), TOP-.3, disc(0, c.R_BORE+.35), TOP+.05), ex(lp(LP_R+.15), 107, 113),
             ex(box(FAR, -SW/2, EDGE, SW/2).buffer(CL, join_style=2), 83, ZT+.15),                # the four corners, all the way down so that the board can go in
             bx(FAR-1.0, 0, -SW/2-CL, SW/2+CL, 83, 94),                                          # more room at the far end while it goes in
             bx(12, TIP+.1, -S_USBW/2-CL, S_USBW/2+CL, 83, S_USBZ),                              # the USB socket's way up to its hole: no sliding, so the far wall stops the board when a plug goes in
             bx(12, SKIN+.1, -S_USBW/2-CL, S_USBW/2+CL, S_USBZ-PLUG_H/2, S_USBZ),                # open below the socket, where only a film would be left
             c.stadium(S_USBW+.6, S_USBH+.7, 12, 16, S_USBZ), c.stadium(PLUG_W, PLUG_H, SKIN, 16, S_USBZ))

# ---- tray: battery and plug bays of the C3 tray v11, new top: two walls under the board and the post the button's arm rests on ----
SEAT, TB, K = c.SEAT, c.TB, c.BACK
def xz(p, y0, y1):                      # profile in x-z, from y0 to y1
    w = ex(Polygon(p), 0, y1-y0); v = w.vertices.copy(); w.vertices = np.c_[v[:, 0], y1-v[:, 2], v[:, 1]]; w.fix_normals(); return w

def plate():
    m = U(ex(pill(c.NECK-.05), TB, GRIP+.2), ex(pill(12.35), GRIP+.1, SEAT-.1))
    m = D(m, ex(c.SLOT4, TB-1, 100), bx(K, 20, -20, 20, 80, 110))
    m = B.intersection([m, U(bx(-5, K, -5.2, 5.2, 80, 110), bx(-13, -4, -6.6, -3.0, 80, 110), bx(1.5, K, -20, 20, 80, 110))])
    walls = [xz([(K, TB), (K, ZB-.2), (-2, ZB-.2), (-2, ZB-1.7), (1.5, ZB-5.2), (1.5, TB)], *y) for y in ((3.2, 5.2), (-5.2, -3.2))]
    top = ARM_Z-.15
    post = B.intersection([xz([(K, GRIP+.15), (K, top-7.4), (.8, top), (-3, top), (-3, 97), (1.5, 92.5), (1.5, GRIP+.15)], -13.4, -11.4), U(ex(pill(12.35), 90, SEAT-.1), ex(pill(R_IN-.2), 90, 110))])
    stud = B.intersection([bx(3, 5.5, 9.9, 13, SEAT-.5, RING_Z+1.4), ex(pill(R_IN-.2), 90, 110)])              # the LED ring's tabs go around this
    return U(m, *walls, stud, D(post, *[crown(s, top) for s in (1, -1)]))

def crown(s, top):                       # rounds the top of the post, so that the arm rocks on its middle
    p = Polygon([(PIV_Y+s*.5, top+.01), (PIV_Y+s*1.6, top-1.1), (PIV_Y+s*1.6, top+.01)]); w = ex(p, 0, 20); v = w.vertices.copy(); w.vertices = np.c_[v[:, 2]-8, v[:, 0], v[:, 1]]; w.fix_normals(); return w

def tray():                             # as tray11() in the C3 script, with this plate
    t = D(c.bays(), bx(-3, K-1.2, -2.7, 2.7, c.ZP1+1.45, 95), bx(K-1.3, K+1, -2.7, 2.7, 85, 95), bx(-20, 20, 5.5, 20, 85, 95), bx(5.4, K+1, 5.9, 14.5, 85, 95))
    link = [bx(-5, K, -7.4, -5.2, 82, TB+.1), bx(5.5, K, -14, -6, 83, TB+.1), bx(4.6, K, -1.2, 1.2, 84, TB+.1)]
    return U(plate(), B.intersection([U(t, *link), ex(pill(c.NECK), 0, 95)]))

# ---- optional ring for 13 LEDs, between the grip's rim and the board: drops over the tray's walls and post ----
LEDS, PITCH, WIRE_GAP = 13, 6.25, 3.0   # strip with 160 LEDs per metre, 3.0 wide, 1.4 thick, as in ../controller-s3-led
STRIP_W, STRIP_T = 3.0, 1.4
S_IN = (LEDS*PITCH+WIRE_GAP-16)/(2*np.pi)-.125      # half width of the strip's seat
RING_Z, RING_TOP = SEAT-.05, 99.8       # underside, on the tray's tabs; top, under the cap's posts
R_IN = S_IN-1.2
R_LIT = 13.7                            # inside of the thinner wall of the lit cap beside the LEDs (1.3 left, as in the lit cap of ../controller-s3-led)
def ring():
    m = U(ex(pill(12.3), RING_Z, RING_Z+1.0), ex(pill(S_IN), RING_Z, RING_TOP))
    m = D(m, ex(pill(R_IN), 90, 110))
    tabs = B.intersection([U(bx(1.6, 2.8, 9.9, 14, RING_Z, RING_Z+1.4), bx(5.7, 6.9, 9.9, 14, RING_Z, RING_Z+1.4)), ex(pill(R_IN+.3), 90, 110)])
    return D(U(m, tabs), bx(-20, -5, -1.6, 1.6, RING_Z+1.0, 110))         # the strip's wires go in here
def strip():                            # stand-in, wires' gap at -X
    p = pill(S_IN+STRIP_T).difference(pill(S_IN+.02)).difference(box(-20, -1.4, 0, 1.4)); return ex(p, RING_Z+1.3, RING_Z+1.3+STRIP_W)
def cap_lit(m): return D(m, loft(pill(12.6), 93.2, pill(R_LIT), 94.3), ex(pill(R_LIT), 94.25, 100.1))

W = 1.6                                 # battery wire
def wires():                            # from the plug up the open side of the tray, then between the two walls to B+ and B- on the back of the board
    out = []
    for s in (1, -1):
        out.append(c.spline([[-2.6, c.CY+1.2*s, c.CZ0+.2], [-3.4, c.CY+1.2*s, 56.8], [-6.2, c.CY+1.1*s, 56.9], [-8.2, 1.0+1.0*s, 60], [-8.4, .4+1.0*s, 72], [-8.4, .6+1.0*s, 82], [-7.6, 1.2+1.0*s, 89],
                             [-6.4, .6+1.0*s, 94.5], [-2.5, 1.1*s, 98.2], [4, 1.4*s, 99.2], [EDGE-3.2, 1.85*s, 99.9], [EDGE-1.9, 1.85*s, ZB-.8]]))
    return out[::-1]                    # B+ is the one at -Y

rot = c.rot; vol = lambda a, b: B.intersection([a, b]).volume
def pressed(m, d):                      # the button turned about the post until its foot is d lower
    m = m.copy(); m.apply_transform(rot(np.arctan(-d/(BOOT[1]-PIV_Y)), [1, 0, 0], [0, PIV_Y, ARM_Z])); return m

NEW = ('Cap_v1', 'Button_v1', 'LightPipe_v1', 'Tray_v1', 'LEDRing_v1', 'CapLit_v1')
def build():
    m = cap(c.cap_up(c.load('source/cap_v6.3.stl'))); return dict(zip(NEW, (m, button(), pipe(), tray(), ring(), cap_lit(m))))
def flat(n, m):                         # wand position to print position
    return c.flat(n, m)

def tilt(m, a, x, z):                   # turned a degrees about y, USB end up, then moved
    m = m.copy(); m.apply_transform(rot(np.radians(-a), [0, 1, 0], [0, 0, ZT])); m.apply_translation([x, 0, z]); return m
def clear(q): return vol(tilt(_st, *q), _cap) < .02
def _init(a, b):
    global _cap, _st; _cap, _st = a, b
def path_in(cap_, st):                  # is there a free way in for the board, from below the cap to home? Small steps in tilt, shift and height
    from multiprocessing import Pool
    from scipy.ndimage import binary_dilation, binary_propagation
    A, X, Z = np.arange(-8, 9, 4), np.arange(-1.4, .61, .2), (-24, -20, -17, -14, -11, -9, -7, -5, -3.5, -2.2, -1.5, -1, -.6, -.3, 0)
    Q = [(float(a), float(x), z) for z in Z for a in A for x in X]
    with Pool(4, _init, (cap_, st)) as p: F = np.array(p.map(clear, Q, 16)).reshape(len(Z), len(A), len(X))
    s, w = F[0], []
    for f in F: s = binary_propagation(binary_dilation(s) & f, mask=f); w.append(int(s.sum()))
    print('free positions of the board on its way in:', w); return bool(s[list(A).index(0), np.argmin(abs(X))])

def check(new):
    ok = True
    for n, m in new.items():
        a, b = flat(n, m), c.trimesh.load(os.path.join(HERE, f'BuzzAir_S3Solo_{n}.stl')); d = D(a, b).volume+D(b, a).volume; k = len(m.split())
        ok &= d < .5 and m.is_watertight and k == 1; print(f'{n}: {a.volume:.1f} mm3, difference to the saved file {d:.3f}, {k} piece')
    parts = {**new, 'Grip_v13': c.grip13()}; k = list(parts); ins = {'s3': s3(), 'strip': strip(), 'battery': c.cell(), 'connector': c.bplug(), **{f'wire {i}': c.tube(w[::4], W/2, 8) for i, w in enumerate(wires())}}
    v = {(a, b): vol(parts[a], parts[b]) for i, a in enumerate(k) for b in k[i+1:] if {a, b} != {'Cap_v1', 'CapLit_v1'}}
    v.update({(a, b): vol(ins[a], parts[b]) for a in ins for b in k}); v.update({(a, 's3'): vol(ins[a], ins['s3']) for a in ins if a[:4] == 'wire'})
    tact = ex(Point(*BOOT).buffer(1.5), ZT, ZT+S_BTN+.01); rest = D(ins['s3'], tact)           # everything on the board but the BOOT plunger
    for d in (.2, .5, .8): b = pressed(new['Button_v1'], d); v.update({(f'button {d} down', n): vol(b, q) for n, q in (('cap', new['Cap_v1']), ('pipe', new['LightPipe_v1']), ('board', rest))})
    load_ = U(new['Tray_v1'], ins['battery'], ins['connector']); v['loaded tray slid into the grip'] = max(vol(load_.copy().apply_translation([0, 0, z]), parts['Grip_v13']) for z in range(0, 91, 6))
    v['cap with board, button and pipe lowered over the tray'] = max(vol(U(new['Cap_v1'], ins['s3'], new['Button_v1'], new['LightPipe_v1']).apply_translation([0, 0, z]), new['Tray_v1']) for z in (1, 2, 4, 6, 9, 12, 16))
    v['the same over the LED ring'] = max(vol(U(new['CapLit_v1'], ins['s3'], new['Button_v1']).apply_translation([0, 0, z]), U(new['LEDRing_v1'], ins['strip'])) for z in (.1, 1, 2, 4, 6, 9, 12, 16))
    v['LED ring dropped over the tray'] = max(vol(new['LEDRing_v1'].copy().apply_translation([0, 0, z]), new['Tray_v1']) for z in (.5, 1, 2, 3, 5, 8, 12))
    bad = {p: round(float(x), 3) for p, x in v.items() if x > .1}; ok &= not bad; print('overlaps:', bad or 'none')
    hit = vol(pressed(new['Button_v1'], REST+.25), tact); ok &= hit > .05; print(f'foot reaches BOOT: {hit:.2f} mm3 at {REST+.25:.2f} down')
    p = path_in(new['Cap_v1'], ins['s3']); ok &= p; print('way in for the board:', 'yes' if p else 'NO')
    print('OK' if ok else 'PROBLEM'); return ok

if __name__ == '__main__':
    if len(sys.argv) != 2: sys.exit(__doc__)
    new = build()
    if sys.argv[1] == 'check': sys.exit(not check(new))
    os.makedirs(sys.argv[1], exist_ok=True)
    for n, m in new.items():
        flat(n, m).export(os.path.join(sys.argv[1], f'BuzzAir_S3Solo_{n}.stl')); print(n, m.is_watertight, m.extents.round(2).tolist())
