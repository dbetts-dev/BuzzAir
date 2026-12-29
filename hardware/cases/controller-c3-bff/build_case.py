"""BuzzAir controller case, XIAO ESP32C3 + Adafruit IoT Button BFF (#5666) design. Rebuilds every part, or checks the saved STLs and the fit.

    pip install trimesh shapely manifold3d mapbox_earcut scipy networkx fonttools matplotlib
    python build_case.py check        # rebuild, compare with the saved STLs, test the fit
    python build_case.py OUT_DIR      # write the rebuilt STLs to OUT_DIR

Wand coordinates, mm: z up, grip top at 92, cap top at 112. USB faces +X. The BFF switch is centred on x 0, y 0.
Starts from two STL-only parts: source/cap_v6.3.stl (outside and snap joint of the cap) and source/grip_v8.5.stl (plain grip).
"""
import os
import sys
import numpy as np
import trimesh
from shapely import affinity as af
from shapely.geometry import LineString, Point, Polygon, box
from shapely.ops import unary_union

HERE = os.path.dirname(os.path.abspath(__file__))

B = trimesh.boolean; U = lambda *a: B.union(list(a)); D = lambda a, *c: B.difference([a, *c])
pill = lambda r: LineString([(0, -4), (0, 4)]).buffer(r, quad_segs=48)
disc = lambda x, r: Point(x, 0).buffer(r, quad_segs=64)
ex = lambda p, a, b: trimesh.creation.extrude_polygon(p, b-a).apply_translation([0, 0, a])
bx = lambda x0, x1, y0, y1, z0, z1: ex(box(min(x0, x1), min(y0, y1), max(x0, x1), max(y0, y1)), z0, z1)
def loft(p0, z0, p1, z1):
    return trimesh.convex.convex_hull(np.vstack([np.c_[np.array(p.exterior.coords), np.full(len(p.exterior.coords), z)] for p, z in ((p0, z0), (p1, z1))]))

# ---- the electronics (C = Dave's calipers, A = Adafruit's 3D model, G = guess to check) ----
PLUNGER = 5.69      # C  BFF board top to top of the black plunger
LED_H = 1.20        # A  BFF board top to top of the NeoPixel
BFF_T = 1.57        # A
GAP = 2.56          # C  between the boards, from BFF top to far side of the USB shell = 8.65
USB_FAR = 4.52      # C  XIAO back to far face of the USB shell
USB_T, USB_W = 3.18, 8.97   # C
SHIELD = 3.03       # C  XIAO back to face of the metal can
XL, XW, USB_OUT = 20.92, 17.77, 2.14   # C
LED_X, PINS_X = 18.542-8.382, 10.3505-8.382   # A  from the switch centre
PIN_OUT = 4.74      # C  pins below the XIAO, untrimmed

# ---- heights ----
TOP, LID = 112.0, 109.6                 # lid is 2.4 thick
P = 108.05                              # top of the plunger = underside of the button
BFF = P-PLUNGER; XB = BFF-BFF_T-GAP     # BFF board top, XIAO back
USBZ = XB-USB_FAR+USB_T/2; CAN = XB-SHIELD
GRIP = 92.0
R_CAV, R_BTN, R_BORE, R_FL = 13.1, 6.5, 6.75, 7.5
FL_T = 1.25                             # leaves 0.3 under the lid
SEAT = 93.6                             # keeper stops here going up

def stadium(w, h, x0, x1, z):           # slot through the +X wall
    m = ex(LineString([(-(w-h)/2, 0), ((w-h)/2, 0)]).buffer(h/2, quad_segs=24), 0, x1-x0)
    v = m.vertices.copy(); m.vertices = np.c_[v[:, 2]+x0, v[:, 0], v[:, 1]+z]; m.fix_normals(); return m

# ---- light: all-clear pipe, or a white tip over a clear core ----
LP_X, LP_R, LP_UP = 10.45, 2.4, 1.0     # as big as fits between the button's hole and the cap wall

EAR = 3.4                               # two ears along y keep the pipe from being pulled out

def pipe5():
    z0, z1 = BFF+LED_H+.35, LID-.25
    return U(ex(disc(LP_X, LP_R), z0, TOP+LP_UP-.6), loft(disc(LP_X, LP_R), TOP+LP_UP-.7, disc(LP_X, LP_R-.7), TOP+LP_UP),
             bx(LP_X-1.0, LP_X+1.0, -EAR, EAR, z0, z1))

ZC0 = 107.8                             # where the cup starts, above the core's wide part

SKIN, WALL = 0.8, 0.75                  # white the light shines through, cup side wall

def tip(SKIN=SKIN, WALL=WALL, bev=.6):                              # white; prints as it sits, open end down
    top = TOP+LP_UP
    m = U(ex(disc(LP_X, LP_R), ZC0, top-bev), loft(disc(LP_X, LP_R), top-bev-.1, disc(LP_X, LP_R-bev), top), bx(LP_X-1.0, LP_X+1.0, -EAR, EAR, ZC0, LID-.25))
    return D(m, ex(disc(LP_X, LP_R-WALL), ZC0-1, top-SKIN))

def core(SKIN=SKIN, WALL=WALL):                             # clear
    return U(ex(disc(LP_X, LP_R), BFF+LED_H+.35, ZC0-.1), ex(disc(LP_X, LP_R-WALL-.15), ZC0-.2, TOP+LP_UP-SKIN-.1))

# ---- cap ----
def cap5(old):                          # the v2 cap with a new sleeve and hole for the pipe
    m = U(old, ex(pill(13.3), 93.0, 110.0), ex(disc(0, 9.95), 107.9, TOP))
    m = D(m, ex(pill(12.6), 92.9, 93.3), loft(pill(12.6), 93.2, pill(R_CAV), 93.9), ex(pill(R_CAV), 93.8, LID))
    add = []
    for s in (1, -1):
        for x0, x1 in ((-8.1, -3.5), (4.0, 8.0)):
            add += [bx(x0, x1, s*9.15, s*10.95, SEAT, LID+.5), bx((x0+x1)/2-.8, (x0+x1)/2+.8, s*10.8, s*16.0, SEAT, LID+.5)]
        add += [bx(-8.1, -6.7, s*7.0, s*9.3, BFF+.2, LID+.5), bx(10.7, 13.2, s*5.7, s*7.3, BFF+.2, LID+.5)]
    sleeve = D(ex(disc(LP_X, 4.7), 104.2, LID+.5), ex(disc(LP_X, LP_R+.2), 100, LID), bx(LP_X-1.25, LP_X+1.25, -EAR-.25, EAR+.25, 100, LID), bx(0, 8.9, -9, 9, 100, LID))
    m = U(m, *[B.intersection([a, ex(pill(13.5), 90, 111)]) for a in add+[sleeve]])
    return D(m, ex(disc(0, R_BORE), 107, 113), loft(disc(0, R_BORE), TOP-.3, disc(0, R_BORE+.35), TOP+.05),
             ex(disc(LP_X, LP_R+.15), 107, 113), stadium(USB_W+.6, USB_T+.7, 12, 16, USBZ))

# ---- stand-ins for what goes inside: boards, antenna, cable, battery ----
def stack():  # stand-ins for the boards, for the fit check and pictures
    x0 = PINS_X-XL/2
    cr = box(x0+2.5, -XW/2+2.5, x0+XL-2.5, XW/2-2.5).buffer(2.5); bc = ex(box(-5.88, -6.39, 9.82, 6.39).buffer(2.5), BFF-BFF_T, BFF)
    bff = U(bc, bx(-6.01, 6.01, -6.01, 6.01, BFF, BFF+3.6), ex(disc(0, 3.39), BFF, P), bx(LED_X-1.75, LED_X+1.75, -1.75, 1.75, BFF, BFF+LED_H), *[bx(5.9, 7.69, s*2.0, s*3.1, BFF, BFF+1.9) for s in (1, -1)])
    usb = stadium(USB_W, USB_T, x0+XL-5.3, x0+XL+USB_OUT, USBZ)
    xiao = U(ex(cr, XB-1.2, XB), usb, bx(x0+1.8, x0+13.8, -6, 6, CAN, XB-1))
    pins = [bx(PINS_X-8.89, PINS_X+8.89, s*6.35, s*8.89, XB, XB+GAP) for s in (1, -1)]+[bx(PINS_X+2.54*i-.32, PINS_X+2.54*i+.32, s*7.62-.32, s*7.62+.32, XB-1.77-PIN_OUT, XB) for i in range(-3, 4) for s in (1, -1)]
    return bff, xiao, trimesh.util.concatenate(pins)

PIN_TIP = XB-1.77-PIN_OUT               # 91.7

KB, KT = 89.5, 95.0                     # keeper underside, top of the pin strips (1.4 left for solder under the XIAO)

ROD, ROD_L = 17.30, 50.41               # C  battery

ANT_W, ANT_L, COAX = 20.0, 40.0, 1.13   # Seeed data sheet 318020748: FPC 40 x 20 x 0.2, coax 1.13 mm

LEAD = 70.24                            # C  read as solder joint to plug; 20 of it lies on the antenna

def tube(path, r, n=12):
    p = np.asarray(path); m = [trimesh.creation.cylinder(r, segment=(a, b), sections=n) for a, b in zip(p, p[1:])] + [trimesh.creation.icosphere(1, r).apply_translation(q) for q in p[1:-1]]
    return B.union(m)

def wall(s, r=12.45):                   # point on the grip's inner wall, s mm from (r, 0) counter-clockwise
    if s <= 4: return np.array([r, s])
    a = (s-4)/r; return np.array([r*np.cos(a), 4+r*np.sin(a)])

ANT_S0, ANT_Z1 = -2.6, 81.5             # antenna starts beside the +X rib and ends just under the grip's rim

def antenna():
    s = np.linspace(ANT_S0, ANT_S0+ANT_W, 41)
    p = Polygon([*[wall(q) for q in s], *[wall(q, 12.25) for q in s[::-1]]])
    return ex(p, ANT_Z1-ANT_L, ANT_Z1)

def spline(k, n=120):
    from scipy.interpolate import CubicSpline
    k = np.array(k, float); t = np.r_[0, np.cumsum(np.linalg.norm(np.diff(k, axis=0), axis=1)**.5)]
    return CubicSpline(t, k)(np.linspace(0, t[-1], n))

UFL = np.array([PINS_X-XL/2+1.7, 0]); TURN = np.radians(135); ZC = XB-1.77-1.45     # plug turned 45 degrees to the side

def coax():
    d = np.array([np.cos(TURN), np.sin(TURN)]); e = UFL+d*4.6
    ms = wall(ANT_S0+ANT_W/2, 11.4)
    k = [[*e, ZC], [-11.05, 5.4, ZC-.3], [-10.35, 7.7, 93.9], [-8.55, 8.9, 91.7], [-8.3, 8.0, 88.0], [-6.8, 2.2, 84.4], [-3.0, -5.2, 83.4], [3.6, -5.6, 83.4],
         [8.6, 0.0, 83.2], [*ms, ANT_Z1-3], [*ms, ANT_Z1-9], [*ms, ANT_Z1-ANT_L/2]]                       # the spare length makes one loose turn under the keeper
    return spline(k)

def plug():
    d = np.array([np.cos(TURN), np.sin(TURN)])
    b = bx(0, 3.0, -.95, .95, ZC-.75, ZC+.75); b = U(b, bx(2.9, 4.6, -.65, .65, ZC-.65, ZC+.65)); b.apply_transform(trimesh.transformations.rotation_matrix(TURN, [0, 0, 1]))
    b.apply_translation([*UFL, 0]); return U(b, ex(Point(*UFL).buffer(1.35), ZC-.75, XB-1.7))

def xbuttons():                         # B and R buttons on the XIAO, height is a guess
    return trimesh.util.concatenate([bx(-8.35, -5.8, s*2.75, s*6.2, XB-1.77-1.6, XB-1.7) for s in (1, -1)])

ROD_AT = (-0.7, 0.0)                    # widest spot between the grip ribs and the antenna

def battery(): return ex(Point(*ROD_AT).buffer(ROD/2, quad_segs=32), 3.0, 3.0+ROD_L)

WIRE = 1.3                              # G  battery wires, from the BAT pads between the boards (pad spots approximate)

def wires():
    zb = 3.0+ROD_L
    return [spline([[-3.0, s*3.0-.6, XB+.75], [-7.0, y-.1, XB+.85], [-9.0, y, XB+.55], [-9.75, y, 96.5], [-9.6, y, 91.0], [-9.7, y, 84.0], [-8.5, y, 70.0], [-4.0, s*1.5, 58.0], [-1.5, s*2.0, zb]]) for s, y in ((1, -.65), (-1, -2.15))]

# ---- keeper and button ----
SLOT4 = unary_union([box(-14, 1.0, -7.4, 11.2), box(-14, -3.0, -5.6, 5.4)]).buffer(-.6).buffer(.6)

def keeper4():
    m = U(ex(pill(10.4), KB, GRIP+.2), ex(pill(12.35), GRIP+.1, SEAT-.1), bx(-5, 4, -4.5, 4.5, SEAT-.5, CAN-.2),
          B.intersection([bx(-12.4, -8.75, -6.6, -3.3, SEAT-.5, XB+.6), ex(pill(12.35), 89, 105)]))      # one backstop; the cable takes the place of the other
    return D(m, ex(SLOT4, 88, 100), *[bx(PINS_X-8.4, PINS_X+8.4, s*6.5, s*8.75, 88, 95) for s in (1, -1)])

def button4(up=5.0):                     # up = mm above the cap top; v2 was 2.5
    return U(ex(disc(0, R_FL), P, P+FL_T), ex(disc(0, R_BTN), P+.5, TOP+up-.9), loft(disc(0, R_BTN), TOP+up-1, disc(0, R_BTN-.9), TOP+up))

# ---- bee and name etched into the grip (bee = design/buzzair-mark.svg) ----
DEPTH, S, LINE = 0.6, 0.165, 0.8        # etch depth, bee mm per logo unit, thinnest line
Z0, GAPW, CAPH = 6.0, 3.2, 7.2          # start height, gap between bee and name, height of the capitals
S_LINE = lambda w: max(w*S, LINE)/S/2   # half width in logo units

def bez(a, b, c, d): t = np.linspace(0, 1, 30)[:, None]; a, b, c, d = map(np.array, (a, b, c, d)); return LineString((1-t)**3*a+3*(1-t)**2*t*b+3*(1-t)*t*t*c+t**3*d)
ell = lambda x, y, a, b, r=0: af.rotate(af.scale(Point(x, y).buffer(1, quad_segs=48), a, b), r, origin=(x, y))
def arc(x, y, r): h = np.arcsin((y)/r); t = np.linspace(-h, h, 40); cx = x-r*np.cos(h); return LineString(np.c_[cx+r*np.cos(t), 80+r*np.sin(t)])

def bee():
    body = ell(102, 80, 44, 27); w = S_LINE(1.5); head = Point(50, 80).buffer(17, quad_segs=48)
    w1, w2 = ell(82, 50, 25, 15, -18), ell(112, 47, 27, 16, 12)
    ring = lambda e: e.buffer(w).difference(e.buffer(-w))
    wings = unary_union([ring(w1).difference(w2), ring(w2)]).difference(unary_union([body, head]))
    stripes = unary_union([box(x, 40, x+11, 120) for x in (74, 97, 120)]).intersection(body.buffer(-2*w))
    feel = [bez((46, 66), (36, 54), (30, 46), (26, 38)), bez((54, 62), (48, 46), (46, 38), (46, 30))]
    b = unary_union([wings, body.difference(stripes), head, Polygon([(140, 70), (140, 90), (170, 80)])]+[f.buffer(S_LINE(3)) for f in feel]+[Point(p).buffer(4) for p in ((26, 38), (46, 30))]
                    + [arc(178.62, 11.03, 14).buffer(S_LINE(5)), arc(186.62, 21.28, 27).buffer(S_LINE(4)), arc(195.24, 32.31, 41).buffer(S_LINE(3))])
    b = af.scale(b, S, -S, origin=(0, 0)); x0, y0, x1, y1 = b.bounds
    return af.translate(b, -x0, -(y0+y1)/2)

SLANT = 14                              # degrees, for the italic "Air" (Space Grotesk has no italic of its own)
def word(txt='BuzzAir', italic='Air'):
    from fontTools.ttLib import TTFont; from fontTools.varLib.instancer import instantiateVariableFont
    from fontTools.pens.recordingPen import DecomposingRecordingPen
    from matplotlib.path import Path
    f = instantiateVariableFont(TTFont(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'fonts', 'SpaceGrotesk[wght].ttf')), {'wght': 700})
    gs, cm, x, out = f.getGlyphSet(), f.getBestCmap(), 0, []
    from fontTools.pens.basePen import BasePen
    class Pen(BasePen):
        def __init__(s, g): super().__init__(g); s.c = []
        def _moveTo(s, p): s.c.append([p])
        def _lineTo(s, p): s.c[-1].append(p)
        def _curveToOne(s, a, b, c): s.c[-1] += list(bez(s.c[-1][-1], a, b, c).coords)[3::3]
    for ch in txt:
        p = Pen(gs); gs[cm[ord(ch)]].draw(p); g = Polygon()
        for q in p.c: g = g.symmetric_difference(Polygon(q).buffer(0))
        out.append((ch, af.translate(g, x, 0), x)); x += gs[cm[ord(ch)]].width+18
    n = len(txt)-len(italic); x0 = out[n][2] if italic else 0
    out = [g for _, g, _ in out[:n]]+[af.skew(af.translate(g, 25, 0), xs=SLANT, origin=(x0, 0)) for _, g, _ in out[n:]]
    k = CAPH/f['OS/2'].sCapHeight; w = af.scale(unary_union(out), k, k, origin=(0, 0))
    return af.translate(w, -w.bounds[0], -CAPH/2)

def art():
    b = bee(); return unary_union([b, af.translate(word(), b.bounds[2]+GAPW, -.6)])

def cutters():                          # art u runs up the grip (+z), v to the left (+y), seen from the -X side
    a = art(); shell = ex(pill(15.5).difference(pill(15-DEPTH)), 0, 90)
    cuts = []
    for p in getattr(a, 'geoms', [a]):
        m = ex(p.simplify(.01), 0, 8); v = m.vertices.copy(); m.vertices = np.c_[v[:, 2]-17, v[:, 1], v[:, 0]+Z0]; m.fix_normals(); cuts.append(B.intersection([m, shell]))
    return cuts

etched = lambda g: B.difference([g, *cutters()])

# ---- build, save, check ----
rot = trimesh.transformations.rotation_matrix

def load(name): return trimesh.load(os.path.join(HERE, name))

def cap_up(m):                          # print position (lid down) to wand position
    m = m.copy(); m.apply_transform(rot(np.pi, [1, 0, 0])); m.apply_translation([0, 0, TOP-m.bounds[1][2]]); return m

def grip_plain(): return load('source/grip_v8.5.stl').apply_translation([20, 0, 0])

def build():
    return {'Grip_v8.5_etched_v2': etched(grip_plain()), 'Cap_v5': cap5(cap_up(load('source/cap_v6.3.stl'))), 'Button_v4_5mm': button4(5), 'Keeper_v4': keeper4(),
            'LightPipe_v5': pipe5(), 'LightTip_v6': tip(), 'LightCore_v6': core(), 'LightTip_thin_v6': tip(.6, .45, .35), 'LightCore_thin_v6': core(.6, .45)}

def flat(n, m):                         # wand position to print position; only the cap is turned over
    m = m.copy()
    if n.startswith('Cap'): m.apply_transform(rot(np.pi, [1, 0, 0]))
    m.apply_translation([-m.bounds[:, 0].mean(), -m.bounds[:, 1].mean(), -m.bounds[0][2]]); return m

def check(new):
    ok = True
    for n, m in new.items():
        a, b = flat(n, m), flat(n, load(f'BuzzAir_C3BFF_{n}.stl')) if not n.startswith('Cap') else load(f'BuzzAir_C3BFF_{n}.stl')
        d = D(a, b).volume+D(b, a).volume; ok &= d < .5 and m.is_watertight
        print(f'{n}: rebuilt {a.volume:.1f} mm3, saved {b.volume:.1f}, difference {d:.3f}')
    bff, xiao, pins = stack()
    inside = dict(bff=bff, xiao=xiao, pins=pins, plug=plug(), antenna=antenna(), battery=battery())
    I = lambda a, b: sum(B.intersection([q, b]).volume for q in a.split())
    for light in (('LightPipe_v5',), ('LightTip_v6', 'LightCore_v6'), ('LightTip_thin_v6', 'LightCore_thin_v6')):
        printed = {n: new[n] for n in ('Grip_v8.5_etched_v2', 'Cap_v5', 'Button_v4_5mm', 'Keeper_v4')+light}; k = list(printed)
        v = {(a, b): I(printed[a], printed[b]) for i, a in enumerate(k) for b in k[i+1:]}
        v.update({(a, b): I(inside[a], printed[b]) for a in inside for b in k})
        bad = {p: round(x, 3) for p, x in v.items() if x > .1}   # the cap snaps on with a slight preload
        ok &= not bad; print('overlaps with', ' + '.join(light)+':', bad or 'none')
    print('OK' if ok else 'PROBLEM'); return ok

if __name__ == '__main__':
    if len(sys.argv) != 2: sys.exit(__doc__)
    new = build()
    if sys.argv[1] == 'check': sys.exit(not check(new))
    os.makedirs(sys.argv[1], exist_ok=True)
    for n, m in new.items():
        flat(n, m).export(os.path.join(sys.argv[1], f'BuzzAir_C3BFF_{n}.stl')); print(n, m.is_watertight, m.extents.round(2).tolist())
