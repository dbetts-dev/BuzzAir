"""BuzzAir controller case, ESP32-S3 SuperMini by itself. Builds the cap, button, LED ring and tray, or checks the saved STLs and the fit.

    pip install trimesh shapely manifold3d mapbox_earcut scipy networkx fonttools matplotlib
    python build_case.py check        # rebuild, compare with the saved STLs, test the fit
    python build_case.py OUT_DIR      # write the rebuilt STLs to OUT_DIR

Same grip and outside as ../controller-c3-bff, whose build_case.py this one starts from. Coordinates as there: mm, z up, grip top at 92, USB faces +X.
The parts are drawn for a cap as high as the C3's first ones (top at 112); raised() then makes cap and tray 3 mm longer just above the grip, to match C3 cap v8 (top at 115).
The S3 lies face up under the lid. The big button presses the board's own BOOT button (B), which is 5.6 mm off centre, so the button is a lever: an arm under the lid
rests on a post of the tray at -Y, and a foot at +Y stands over BOOT. RESET, on the other side, is never touched. A ring between lid and board carries 14 LEDs around the button and holds the board down.
    python build_case.py number N DIR    write the cap with controller number N etched in it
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
def ring():
    m = U(ex(pill(S_IN), SEAT_Z-.8, RING_TOP), loft(pill(S_IN), SEAT_Z-.8, pill(S_IN+.05), SEAT_Z-.75), loft(pill(S_IN+.75), SEAT_Z-.8, pill(S_IN), SEAT_Z-.05))       # small sloped ledge under the strip: prints without supports
    wall = pill(S_IN).difference(pill(R_IN))
    m = U(m, *[c.exs(wall.intersection(box(min(0, sx*20), min(sy*a, sy*10.4), max(0, sx*20), max(sy*a, sy*10.4))), z, SEAT_Z) for sx in (1, -1) for sy in (1, -1) for a, z in ((6.95, ZT+.1), (SW/2+CL, ZT-1.5))])   # feet, and lips beside the board
    return D(m, ex(pill(R_IN), 90, 120), bx(5, 20, -S_USBW/2-.5, S_USBW/2+.5, 90, ZT+S_USBH+.4), ex(gap(), 90, 120))        # room for the USB socket; the strip's wires go in at -X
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
    walls = [xz([(K, TB), (K, ZB-.2), (-2, ZB-.2), (-2, ZB-1.7), (1.5, ZB-5.2), (1.5, TB)], *y) for y in ((3.2, 5.2),)]
    walls.append(xz([(K, TB), (K, ZB-4.1), (-.3, ZB-4.1), (-.3, ZB-.2), (-3.5, ZB-.2), (-3.5, ZB-3.5), (1.5, ZB-8.5), (1.5, TB)], -5.2, -3.2))         # stands back and lower: room for the diode on the back of the board
    top = ARM_Z-.15
    post = B.intersection([xz([(K, GRIP+.15), (K, top-7.4), (.8, top), (-3, top), (-3, 97), (1.5, 92.5), (1.5, GRIP+.15)], -13.4, -11.4), U(ex(pill(12.35), 90, SEAT-.1), ex(pill(R_IN-.2), 90, 110))])
    return U(m, *walls, D(post, *[crown(s, top) for s in (1, -1)]))

def crown(s, top):                       # rounds the top of the post, so that the arm rocks on its middle
    p = Polygon([(PIV_Y+s*.5, top+.01), (PIV_Y+s*1.6, top-1.1), (PIV_Y+s*1.6, top+.01)]); w = ex(p, 0, 20); v = w.vertices.copy(); w.vertices = np.c_[v[:, 2]-8, v[:, 0], v[:, 1]]; w.fix_normals(); return w

def tray():                             # as tray11() in the C3 script, with this plate
    t = D(c.bays(), bx(-3, K-1.2, -2.7, 2.7, c.ZP1+1.45, 95), bx(K-1.3, K+1, -2.7, 2.7, 85, 95), bx(-20, 20, 5.5, 20, 85, 95), bx(5.4, K+1, 5.9, 14.5, 85, 95))
    link = [bx(-5, K, -7.4, -5.2, 82, TB+.1), bx(5.5, K, -14, -6, 83, TB+.1), bx(4.6, K, -1.2, 1.2, 84, TB+.1)]
    return U(plate(), B.intersection([U(t, *link), ex(pill(c.NECK), 0, 95)]))

W = 1.6                                 # battery wire
def wires():                            # from the plug up the open side of the tray, then between the two walls to B+ and B- on the back of the board
    out = []
    for s in (1, -1):
        out.append(c.spline([[-2.6, c.CY+1.2*s, c.CZ0+.2], [-3.4, c.CY+1.2*s, 56.8], [-6.2, c.CY+1.1*s, 56.9], [-8.2, 1.0+1.0*s, 60], [-8.4, .4+1.0*s, 72], [-8.4, .6+1.0*s, 82], [-7.6, 1.2+1.0*s, 89],
                             [-6.4, .6+1.0*s, 94.5+UP], [-2.5, 1.1*s, 98.2+UP], [4, 1.4*s, 99.2+UP], [EDGE-3.2, 1.85*s, 99.9+UP], [EDGE-1.9, 1.85*s, ZB-.8+UP]]))
    return out[::-1]                    # B+ is the one at -Y

rot = c.rot; vol = lambda a, b: B.intersection([a, b]).volume
def pressed(m, d):                      # the button turned about the post until its foot is d lower
    m = m.copy(); m.apply_transform(rot(np.arctan(-d/(BOOT[1]-PIV_Y)), [1, 0, 0], [0, PIV_Y, ARM_Z+UP])); return m

UP = c.UP                               # 3 mm
def up(m): return m.copy().apply_translation([0, 0, UP])      # what moves up with the lid
def raised(m, cut):                     # m cut at this height, its upper part moved up, the cross-section carried on in between
    sec = m.section(plane_origin=[0, 0, cut], plane_normal=[0, 0, 1]).to_2D(to_2D=np.array([[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, -cut], [0, 0, 0, 1.]]))[0]
    return U(B.intersection([m, ex(pill(40), -10, cut+.01)]), c.exs(unary_union(sec.polygons_full), cut, cut+UP), up(B.intersection([m, ex(pill(40), cut-.01, 200)])))

NEW = ('Cap_v4', 'Button_v4', 'LEDRing_v4', 'Tray_v4')
def build(): return dict(zip(NEW, (raised(cap(c.cap_up(c.load('source/cap_v6.3.stl'))), 94.2), up(button()), up(ring()), raised(tray(), 95.0))))
def flat(n, m):                         # wand position to print position; the ring prints top down
    if n.startswith('LEDRing'): m = m.copy(); m.apply_transform(rot(np.pi, [1, 0, 0]))
    return c.flat(n, m)

def padded(m):                          # button in print position with a one-layer pad around its 2.6 mm foot, so that it holds on the plate; cut off after printing
    f = flat('Button_v4', m); v = f.vertices[f.vertices[:, 2] < .01]; x, y = (v.min(0)+v.max(0))[:2]/2
    return U(f, ex(Point(x, y).buffer(6), 0, .2))

def tilt(m, a, x, z):                   # turned a degrees about y, USB end up, then moved
    m = m.copy(); m.apply_transform(rot(np.radians(-a), [0, 1, 0], [0, 0, ZT+UP])); m.apply_translation([x, 0, z]); return m
def clear(q): return vol(tilt(_st, *q), _cap) < .02
def _init(a, b):
    global _cap, _st; _cap, _st = a, b
def path_in(cap_, st):                  # is there a free way in for the board, from below the cap to home? Small steps in tilt, shift and height
    from multiprocessing import Pool
    from scipy.ndimage import binary_dilation, binary_propagation
    A, X, Z = np.arange(-8, 9, 4), np.arange(-1.4, .61, .2), (-28, -24, -20, -17, -14, -11, -9, -7, -5, -3.5, -2.2, -1.5, -1, -.6, -.3, 0)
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
    parts = {**new, 'Grip_v13': c.grip13()}; k = list(parts); ins = {'s3': up(s3()), 'strip': up(strip()), 'battery': c.cell(), 'connector': c.bplug(), **{f'lead {i}': up(w) for i, w in enumerate(leads())}, **{f'wire {i}': c.tube(w[::4], W/2, 8) for i, w in enumerate(wires())}}
    v = {(a, b): vol(parts[a], parts[b]) for i, a in enumerate(k) for b in k[i+1:]}
    v.update({(a, b): vol(ins[a], parts[b]) for a in ins for b in k}); v.update({(a, 's3'): vol(ins[a], ins['s3']) for a in ins if a[:4] in ('wire', 'stri')})
    dio = {q: up(d) for q, d in diodes().items()}
    for q, d in dio.items(): v.update({(q, b): vol(d, parts[b]) for b in k}); v[q, 'lowered over the tray'] = max(vol(d.copy().apply_translation([0, 0, z]), new['Tray_v4']) for z in (1, 2, 4, 6, 9, 12))
    tact = ex(Point(*BOOT).buffer(1.5), ZT+UP, ZT+UP+S_BTN+.01); rest = D(ins['s3'], tact)           # everything on the board but the BOOT plunger
    for d in (.2, .5, .8): b = pressed(new['Button_v4'], d); v.update({(f'button {d} down', n): vol(b, q) for n, q in (('cap', new['Cap_v4']), ('ring', new['LEDRing_v4']), ('board', rest), ('tray', new['Tray_v4']))})
    load_ = U(new['Tray_v4'], ins['battery'], ins['connector']); v['loaded tray slid into the grip'] = max(vol(load_.copy().apply_translation([0, 0, z]), parts['Grip_v13']) for z in range(0, 91, 6))
    v['cap with everything in it lowered over the tray'] = max(vol(U(new['Cap_v4'], ins['s3'], new['Button_v4'], new['LEDRing_v4']).apply_translation([0, 0, z]), new['Tray_v4']) for z in (1, 2, 4, 6, 9, 12, 16, 20))
    v['ring with its strip into the cap'] = max(vol(U(new['LEDRing_v4'], ins['strip']).apply_translation([0, 0, -z]), U(new['Cap_v4'], new['Button_v4'])) for z in (0, .5, 1, 2, 4, 7, 11, 14, 16, 18, 20, 22, 25))
    print(f'face of the LEDs {S_IN+STRIP_T:.2f} from the middle, mouth of the cap 12.6')
    bad = {p: round(float(x), 3) for p, x in v.items() if x > .1}; ok &= not bad; print('overlaps:', bad or 'none')
    hit = vol(pressed(new['Button_v4'], REST+.25), tact); ok &= hit > .05; print(f'foot reaches BOOT: {hit:.2f} mm3 at {REST+.25:.2f} down')
    for q, d in dio.items(): p = path_in(U(new['Cap_v4'], new['LEDRing_v4']), U(ins['s3'], d.apply_translation([0, 0, .1]))); ok &= p; print(f'way in for the board, {q}:', 'yes' if p else 'NO')
    q = c.numbered(new['Cap_v4'], 8); d = D(new['Cap_v4'], q); ok &= q.is_watertight and len(q.split()) == 1 and 0 < d.volume < 100 and D(q, new['Cap_v4']).volume < .01 and d.bounds[1][0] < 0 and d.bounds[1][2] < 105.1+UP
    print('number 8:', d.bounds.round(2).tolist(), f'{d.volume:.1f} mm3 etched')
    print('OK' if ok else 'PROBLEM'); return ok

if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'number':
        n = int(sys.argv[2]); flat('Cap_v4', c.numbered(build()['Cap_v4'], n)).export(os.path.join(sys.argv[3], f'BuzzAir_S3Solo_Cap_v4_no{n}.stl')); sys.exit()
    if len(sys.argv) != 2: sys.exit(__doc__)
    new = build()
    if sys.argv[1] == 'check': sys.exit(not check(new))
    os.makedirs(sys.argv[1], exist_ok=True)
    padded(new['Button_v4']).export(os.path.join(sys.argv[1], 'BuzzAir_S3Solo_Button_v4_pad.stl'))
    for n, m in new.items():
        flat(n, m).export(os.path.join(sys.argv[1], f'BuzzAir_S3Solo_{n}.stl')); print(n, m.is_watertight, m.extents.round(2).tolist())
