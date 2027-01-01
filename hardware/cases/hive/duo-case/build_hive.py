"""BuzzAir Hive + Bridge cases: two boards in one snap-together case, no screws. One design, four cases.

    pip install trimesh shapely manifold3d mapbox_earcut scipy networkx fonttools
    python build_hive.py OUT_DIR      # build all four, run the fit check, write the STLs

  s3 / c3    : ESP32-S3 SuperMini, or Seeed XIAO ESP32C3 with the A-01 film antenna (40 x 20)
  e2e / side : boards end to end, or side by side and turned half a turn. USB ports are always at opposite ends.

mm. Base prints floor down, lid prints top face down; no supports. Boards lie face up, back of the board 3 mm above the floor.
Each half is drawn as one unit (USB wall at y = 0, board centred on x = 0, outer long wall at -x), the other half is the same turned 180 degrees.
"""
import os, sys
import numpy as np, trimesh
from shapely.geometry import Polygon, box, Point
from shapely import affinity as af
B = trimesh.boolean
def U(*a): return B.union(list(a))
def D(a, *c): return B.difference([a, *c])
def I(*a): return B.intersection(list(a))
def ex(p, z0, z1):
    ms = []
    for g in getattr(p, 'geoms', [p]):
        m = trimesh.creation.extrude_polygon(g, z1-z0); m.apply_translation([0, 0, z0]); ms.append(m)
    return ms[0] if len(ms) == 1 else U(*ms)
def bx(x0, x1, y0, y1, z0, z1): return trimesh.creation.box(bounds=[[x0, y0, z0], [x1, y1, z1]])
def along_x(p, x0, x1):                 # (y, z) profile carried along x
    m = ex(Polygon(p), x0, x1); v = m.vertices.copy(); m.vertices = np.c_[v[:, 2], v[:, 0], v[:, 1]]; return m
def along_y(p, y0, y1):                 # (x, z) profile carried along y
    m = ex(Polygon(p), y0, y1); v = m.vertices.copy(); m.vertices = np.c_[v[:, 0], v[:, 2], v[:, 1]]; m.invert() if m.volume < 0 else None; return m
def turn(m, a=180): m = m.copy(); m.apply_transform(trimesh.transformations.rotation_matrix(np.radians(a), [0, 0, 1])); return m
def move(m, *t): m = m.copy(); m.apply_translation(t); return m

W, FLOOR, LID, R = 1.6, 1.4, 1.6, 3.0   # walls, floor, lid, outside corner radius
UNDER = 3.0                             # under the board: wires, and the 2.64 mm tall power diodes
CL = .25                                # per side, as in the BuzzTouch case (.15 was too tight there)
OUT = 11.0                              # from a board's centre line to its outer wall: leaves room for snap arms and wires beside the board
ZB = FLOOR+UNDER                        # back of the boards
TXT = .5                                # depth of the lettering
ARM_W, ARM_T, HOOK, TG = 7.0, 1.2, .55, .15        # snap arms as in the BuzzTouch case v11, a little shorter

class S3:                               # Dave's calipers; BOOT and RESET places from the listing photo
    L, WD, T, USB_OUT, USB_W, USB_H = 23.55, 17.76, 1.03, 1.68, 8.95, 3.71
    BTN = [(4.51, 8.56), (-4.49, 8.56)]; BTN_H = 1.62                            # BOOT, RESET: x, distance from the USB edge, height
    IN = 9.6; BAY = {'e2e': 31.0, 'side': 30.0}                                 # to the inner side; inside length of one unit
    ARMS = {'e2e': [(8.5, -1), (8.5, 1)], 'side': [(7.5, -1), (17.3, -1)]}         # distance from the USB wall, side
    film = False; FRONT = .7
class C3:                               # Dave's calipers
    L, WD, T, USB_OUT, USB_W, USB_H = 20.92, 17.77, 1.2, 2.14, 8.97, 3.18
    SH = 4.52                           # back of the board to the far side of the USB shell
    BTN = [(4.5, 19.45), (-4.5, 19.45)]; BTN_H = 1.6
    IN = 10.4; BAY = {'e2e': 41.0, 'side': 41.6}
    ARMS = {'e2e': [(5.0, -1), (5.0, 1), (41.0, -1)], 'side': [(5.0, -1), (30.0, -1)]}
    film = True; FRONT = 1.5
S3.SH = S3.T+S3.USB_H
class C3E(C3):                          # C3 end to end: slimmer, blind middle catches, port names on one long wall only
    FLOOR, LID, UNDER, FRONT, REACH, TIP = 1.2, 1.2, 2.9, 1.3, 8.25, .4
    # UNDER: Dave's calipers, top of the can to the lowest solder 5.31 on both boards = 2.28 below the board, plus the .2 film antenna and .4 air
    BLIND = [(41.0, -1)]; NAME = True; VER = 'v4'
for _b in (S3, C3): _b.FLOOR, _b.LID, _b.UNDER, _b.REACH, _b.TIP, _b.BLIND, _b.NAME, _b.VER = FLOOR, LID, UNDER, 8.0, .5, [], False, 'v4' if _b is C3 else 'v2'
def use(b):                             # heights of the case being built
    global FLOOR, LID, UNDER, ZB, ZT, ZW
    FLOOR, LID, UNDER = b.FLOOR, b.LID, b.UNDER; ZB = FLOOR+UNDER
    ZT = FLOOR+.5                        # tips of the snap arms
    ZW = ZT+1.0                          # widest point of the hook

def stad(w, h, y0, y1, x, z):           # flat-sided USB-C shape
    p = box(x-w/2+h/2, z-.005, x+w/2-h/2, z+.005).buffer(h/2, quad_segs=24)
    return along_y(list(p.exterior.coords), y0, y1)

def front(b): return W+b.USB_OUT-W+.1    # y of the board's USB edge: the shell ends .1 inside the outer face of the wall
def top(b): return ZB+b.SH+.3            # rim of the base = underside of the lid

def board(b):                            # stand-in for the fit check and pictures
    f = front(b); r = 2.5 if b.film else .5
    p = [ex(box(-b.WD/2+r, f+r, b.WD/2-r, f+b.L-r).buffer(r), ZB, ZB+b.T)]
    u = stad(b.USB_W, b.USB_H, f-b.USB_OUT, f+5.5, 0, ZB+b.SH-b.USB_H/2)
    btn = [bx(x-1.7, x+1.7, f+y-1.25, f+y+1.25, ZB+b.T-.1, ZB+b.T+b.BTN_H) for x, y in b.BTN]
    can = bx(-6, 6, f+b.L-13.8, f+b.L-2.9, ZB+b.T-.1, ZB+3.03) if b.film else bx(-3.5, 3.5, f+9, f+16, ZB+b.T-.1, ZB+b.T+.9)
    d = {'board': p[0], 'usb': u, 'parts': U(*btn, can)}
    if b.film:                           # solder on 5V, GND, D7 (all at -x) and D6; the wires run over the top of the board, as on Dave's pair #13/#15
        pads = [(-7.62, 2.84), (-7.62, 5.38), (-7.62, 18.08), (7.62, 18.08)]
        d['solder'] = U(*[ex(Point(x, f+y).buffer(1.2), ZB-2.28, ZB+b.T+.8) for x, y in pads])
        zt = ZB+b.T; e = f+b.L            # 1.5 mm wires: 5V and GND side by side along the -x edge, then all four past the back edge; plus the antenna plug
        d['wires'] = U(bx(-9.1, -6.1, f+2.84, e+5, zt+.05, zt+1.55), bx(-9.1, -4.6, e-2, e+5, zt+.05, zt+1.9), bx(4.6, 8.4, e-2.8, e+5, zt+.05, zt+1.55))
        d['plug'] = bx(-2.4, 2.4, e-2.6, e+3.2, zt, zt+2.2); d['joint'] = bx(-3.2, 3.2, e+.3, e+6.5, FLOOR, FLOOR+1.6)
        if b is C3E: d['diodes'] = bx(-9, 9, 42.6-2.5, 42.6, FLOOR+.25, FLOOR+5.45)      # the sleeved pair in the middle, stacked: 5 high (3 when side by side)
    if b.film: d['film'] = bx(-10, 10, 1.95, 41.95, FLOOR, FLOOR+.2)
    else: d['antenna'] = bx(-5.7, 1.2, f+b.L-2.4, f+b.L-.2, ZB+b.T-.1, ZB+b.T+1.1); d['diode'] = bx(-8.7, -3.3, f+4.5, f+7.2, ZB-2.64, ZB-.01)
    return d

def posts(b, lay, s):                    # one unit: what holds the board, on side s (-1 outer, +1 inner)
    f, e = front(b), front(b)+b.L; w = OUT if (s < 0 or lay == 'e2e') else b.IN; w += .3; h = b.WD/2+CL; zt = ZB+b.T+.9
    P = lambda prof, y0, y1: along_y([(s*x, z) for x, z in prof][::s], y0, y1)
    if b.film:                           # brackets that start above the film antenna, beside pads that carry no wire
        zt = ZB+b.T+(.9 if s > 0 else 0)  # low on the wire side (-x)
        q = [P([(w, FLOOR-.2), (10.35, FLOOR+.3), (b.REACH, ZB-b.TIP), (b.REACH, ZB), (h, ZB), (h+.1, zt), (w, zt)], f+9.6, f+13.6)]
        stop = P([(w, FLOOR-.2), (10.35, FLOOR+.3), (7.2, ZB-.5), (7.2, ZB+b.T-.1), (w, ZB+b.T-.1)], e-1.6, e+2.2)     # stop behind the back corner, no higher than the board: the wires pass over it
        r = 2.5; hole = box(-b.WD/2+r, f+r, b.WD/2-r, e-r).buffer(r+CL, quad_segs=24)
        return q+[D(stop, ex(hole, 0, 30))]
    return [bx(*sorted((s*7.2, s*w)), e-2.2, e+CL+1.6, FLOOR-.2, ZB), bx(*sorted((s*h, s*w)), e-2.2, e+CL+1.6, ZB-.1, zt), bx(*sorted((s*7.2, s*w)), e+CL, e+CL+1.6, ZB-.1, zt)]

def unit_add(b, lay):
    f = front(b); m = posts(b, lay, -1)+posts(b, lay, 1); g = f-.0
    for s in (1, -1):                    # ledge under the board's front corners, and a stop in front of them
        d = f+b.FRONT; x = sorted((s*5.7, s*8.7))
        m.append(along_x([(W-.2, ZB), (d, ZB), (d, ZB-.5), (W-.2, ZB-.5-(d-W+.2))], *x))
        if f-.1 > W+.15: m.append(bx(*x, W-.2, f-.1, ZB-.1, ZB+b.T))
    return m
def unit_cut(b, lay):                    # USB opening: open at the top, so the board drops straight in; the lid closes it
    f = front(b); z = ZB+b.SH-b.USB_H/2; w, h = b.USB_W+.5, b.USB_H+.4
    c = [stad(w, h, -1, f, 0, z), bx(-w/2, w/2, -1, W+.01, z, 30)]
    for y, s in b.ARMS[lay]:             # snap windows right through the wall; blind pockets for the middle catches
        if (y, s) in b.BLIND: c.append(bx(*sorted((s*(OUT-.1), s*(OUT+.6))), W+y-ARM_W/2-.3, W+y+ARM_W/2+.3, ZW-.65, ZW+.85)); continue
        c.append(bx(*sorted((s*(OUT-.1), s*(OUT+W+1))), W+y-ARM_W/2-.3, W+y+ARM_W/2+.3, ZW-.65, ZW+.95))
    return c
def arm(b, y, s):
    so = OUT-TG; t = top(b); hook = [(so+HOOK, ZW+.35), (so, ZW+.9)] if (y, s) in b.BLIND else [(so+HOOK, ZW+.75), (so, ZW+.75)]        # blind ones have a sloped back, so they pull out
    p = [(so-ARM_T, t+.2), (so-ARM_T, ZT), (so-.25, ZT), (so+HOOK, ZW), *hook, (so, t+.2)]
    return along_y([(s*x, z) for x, z in p][::-s], W+y-ARM_W/2, W+y+ARM_W/2)

def size(b, lay):
    l = W+b.BAY[lay]
    return (2*(OUT+W), 2*l) if lay == 'e2e' else (2*(OUT+W+b.IN+W/2), l+W)
def place(m, b, lay, k):                 # unit -> case, k = 0 Hive, 1 Bridge
    X, Y = size(b, lay); return turn(move(m, 0 if lay == 'e2e' else -(b.IN+W/2), -Y/2, 0), 180*k)
def rr(x, y, r, d=0): return box(-x/2+r, -y/2+r, x/2-r, y/2-r).buffer(r+d, quad_segs=24)
def slab(p_small, p_big, z_small, z_big, z_end):   # prism with a small bevel at the bed edge
    a, b_ = ex(p_small, z_small, z_small+.01), ex(p_big, *sorted((z_big, z_end)))
    return trimesh.convex.convex_hull(np.vstack([a.vertices, b_.vertices]))

def glyphs(txt, cap, italic=''):         # italic: the part of txt that is slanted, 14 degrees as in the BuzzAir name on the controllers
    from fontTools.ttLib import TTFont; from fontTools.varLib.instancer import instantiateVariableFont; from fontTools.pens.basePen import BasePen
    global _F
    try: f = _F
    except NameError: f = _F = instantiateVariableFont(TTFont(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'fonts', 'SpaceGrotesk[wght].ttf')), {'wght': 700})
    gs, cm, x, out, at = f.getGlyphSet(), f.getBestCmap(), 0, [], []
    class Pen(BasePen):
        def __init__(s, g): super().__init__(g); s.c = []
        def _moveTo(s, p): s.c.append([p])
        def _lineTo(s, p): s.c[-1].append(p)
        def _curveToOne(s, a, b, c):
            o = np.array(s.c[-1][-1]); a, b, c = map(np.array, (a, b, c))
            for t in np.linspace(0, 1, 10)[1:]: s.c[-1].append(tuple((1-t)**3*o+3*(1-t)**2*t*a+3*(1-t)*t*t*b+t**3*c))
    for ch in txt:
        p = Pen(gs); gs[cm[ord(ch)]].draw(p); g = Polygon()
        for q in p.c: g = g.symmetric_difference(Polygon(q).buffer(0))
        out.append(af.translate(g, x, 0)); at.append(x); x += gs[cm[ord(ch)]].width+40
    from shapely.ops import unary_union
    if italic:
        i = txt.index(italic); out = [af.skew(af.translate(g, 25, 0), xs=14, origin=(at[i], 0)) if i <= j < i+len(italic) else af.translate(g, 60*(j >= i+len(italic)), 0) for j, g in enumerate(out)]
    k = cap/f['OS/2'].sCapHeight; g = af.scale(unary_union(out), k, k, origin=(0, 0)); return af.translate(g, -(g.bounds[0]+g.bounds[2])/2, -cap/2)
def etch(txt, cap, x, z, arrow=0, italic=''):       # letters cut into the wall at y = 0, seen from -y; arrow: -1 / +1 adds a triangle pointing to that side
    from shapely.ops import unary_union
    g = glyphs(txt, cap, italic)
    if arrow:
        e = g.bounds[2] if arrow > 0 else g.bounds[0]; t = Polygon([(e+arrow*1.6, -cap*.42), (e+arrow*1.6, cap*.42), (e+arrow*(1.6+cap*.7), 0)]); g = unary_union([g, t]); g = af.translate(g, -(g.bounds[0]+g.bounds[2])/2, 0)
    m = ex(g, 0, 2); v = m.vertices.copy(); m.vertices = np.c_[v[:, 0]+x, TXT-v[:, 2], v[:, 1]+z]; return m

ETCH = .4                               # two layers, on the faces that lie on the bed
def flat(g, z0, z1, a): return ex(af.rotate(g, a, origin=(0, 0)).simplify(.01), z0, z1)
def bee(S, line=.8):                    # the bee of design/buzzair-mark.svg as in controller-c3-bff, S mm per logo unit, no line thinner than `line`
    from shapely.geometry import LineString; from shapely.ops import unary_union
    w_ = lambda w: max(w*S, line)/S/2
    def bez(*p): t = np.linspace(0, 1, 30)[:, None]; a, b, c, d = map(np.array, p); return LineString((1-t)**3*a+3*(1-t)**2*t*b+3*(1-t)*t*t*c+t**3*d)
    ell = lambda x, y, a, b, r=0: af.rotate(af.scale(Point(x, y).buffer(1, quad_segs=48), a, b), r, origin=(x, y))
    def arc(x, y, r): h = np.arcsin(y/r); t = np.linspace(-h, h, 40); cx = x-r*np.cos(h); return LineString(np.c_[cx+r*np.cos(t), 80+r*np.sin(t)])
    body = ell(102, 80, 44, 27); w = w_(1.5); head = Point(50, 80).buffer(17, quad_segs=48); w1, w2 = ell(82, 50, 25, 15, -18), ell(112, 47, 27, 16, 12)
    ring = lambda e: e.buffer(w).difference(e.buffer(-w))
    wings = unary_union([ring(w1).difference(w2), ring(w2)]).difference(unary_union([body, head]))
    stripes = unary_union([box(x, 40, x+11, 120) for x in (74, 97, 120)]).intersection(body.buffer(-2*w))
    b = unary_union([wings, body.difference(stripes), head, Polygon([(140, 70), (140, 90), (170, 80)])]+[f.buffer(w_(3)) for f in (bez((46, 66), (36, 54), (30, 46), (26, 38)), bez((54, 62), (48, 46), (46, 38), (46, 30)))]
                    +[Point(q).buffer(4) for q in ((26, 38), (46, 30))]+[arc(178.62, 11.03, 14).buffer(w_(5)), arc(186.62, 21.28, 27).buffer(w_(4)), arc(195.24, 32.31, 41).buffer(w_(3))])
    b = unary_union([b]+[Polygon(i) for g in getattr(b, 'geoms', [b]) for i in g.interiors if Polygon(i).buffer(-.6/S).is_empty])      # no loose specks under 1.2 mm wide left standing in the etching
    b = af.scale(b, S, -S, origin=(0, 0)); x0, y0, x1, y1 = b.bounds; return af.translate(b, -(x0+x1)/2, -(y0+y1)/2)

def build(b, lay):
    use(b); X, Y = size(b, lay); T = top(b)
    shell = slab(rr(X-1.2, Y-1.2, R-.6), rr(X, Y, R), 0, .6, T)
    cav = ex(rr(X-2*W, Y-2*W, R-W), FLOOR, T+1)
    base = D(shell, cav); add, cut = [], []
    for k in (0, 1):
        add += [place(m, b, lay, k) for m in unit_add(b, lay)]; cut += [place(m, b, lay, k) for m in unit_cut(b, lay)]
    if lay == 'side':                    # wall between the boards, open in the middle for the wires
        o = 5.5 if not b.film else 6
        add += [bx(-W/2, W/2, s*o if s > 0 else -Y/2+.5, Y/2-.5 if s > 0 else s*o, FLOOR-.2, ZB+b.T+.9) for s in (1, -1)]
    base = U(base, *[I(a, slab(rr(X-1.2, Y-1.2, R-.6), rr(X, Y, R), 0, .6, T)) for a in add])
    names = ('HIVE', 'BRIDGE'); zt = T/2
    for k, n in enumerate(names):
        if lay == 'side': cut.append(turn(move(etch(n, 4.4, (b.IN+W/2)+.2, zt), 0, -Y/2, 0), 180*k))
        else:                            # on both long walls, near the port it belongs to, with an arrow to it
            for side in ((1,) if b.NAME else (0, 1) if b.film else (k,)):                # the S3 case is short: one name on each long wall
                d = (18.0 if b.film else 0.01)*(1 if k == side else -1)       # side 0 is read from -x, where the Hive's port is on the right; side 1 from +x, Bridge on the right
                m = move(etch(n, 3.9 if b.film else 4.4, d, zt, np.sign(d)), 0, -X/2, 0); cut.append(turn(m, 90 if side else -90))
    if b.film: cut.append(flat(af.scale(bee(.165 if lay == 'e2e' else .2), -1, 1, origin=(0, 0)), -1, ETCH, 90 if lay == 'e2e' else 0))     # bee on the bottom, mirrored: it is read from below
    base = D(base, *cut)
    # lid
    lid = slab(rr(X-1.2, Y-1.2, R-.6), rr(X, Y, R), T+LID-.01, T+LID-.6, T)
    add, cut = [], []
    lip = ex(rr(X-2*W-2*TG, Y-2*W-2*TG, R-W-TG).difference(rr(X-2*W-2*TG-2.2, Y-2*W-2*TG-2.2, .3)), T-1.6, T+.1)
    for k in (0, 1):
        f, e = front(b), front(b)+b.L; q = []
        if b.film: cut.append(place(bx(-(OUT-1.1), 0, f, W+b.BAY[lay]+1, 0, T), b, lay, k))       # slim lip on the wire side
        for y, s in b.ARMS[lay]:
            q.append(arm(b, y, s)); cut.append(place(bx(*sorted((s*(OUT-3), s*(OUT+1))), W+y-ARM_W/2-.5, W+y+ARM_W/2+.5, 0, T), b, lay, k))
        cut.append(place(bx(-b.USB_W/2-.5, b.USB_W/2+.5, 0, 7.5, 0, T), b, lay, k))
        for s in ((1,) if b.film else (1, -1)):                # holds the board down; on the C3 only beside the free pads, the USB shell under the lid does the rest
            x = sorted((s*7.0, s*8.6))
            q.append(bx(*x, f+10, f+13.2, ZB+b.T+CL, T+.2) if b.film else bx(*x, e-2.0, e-.1, ZB+b.T+CL, T+.2))
        for x, y in b.BTN[:k]:           # one paper-clip hole, over the Bridge's BOOT, with a guide
            q.append(ex(Point(x, f+y).buffer(2.0), ZB+b.T+b.BTN_H+(1.0 if b.film else .5), T+.2)); cut.append(('h', place(U(ex(Point(x, f+y).buffer(.95), 0, T+5), trimesh.convex.convex_hull(np.vstack([ex(Point(x, f+y).buffer(.95), T+LID-.7, T+LID-.69).vertices, ex(Point(x, f+y).buffer(1.7), T+LID, T+LID+.01).vertices]))), b, lay, k)))
        if b.film: q = [D(m, bx(-6.3, 6.3, f+b.L-14.1, f+b.L-2.6, 0, T)) for m in q]                        # the lid stays clear of the metal can
        add += [place(m, b, lay, k) for m in q]
    lip = D(lip, *[c for c in cut if not isinstance(c, tuple)])
    lid = D(U(lid, lip, *add), *[c[1] for c in cut if isinstance(c, tuple)])
    if b.film:                           # "BuzzAir" and "Hive" on the lid, two lines
        a, c, o = (6.0, 5.2, 90) if lay == 'e2e' else (6.8, 9.8, 0)
        lid = D(lid, *[flat(af.translate(glyphs(t, a, i), 0, y), T+LID-ETCH, T+LID+1, o) for t, i, y in (('BuzzAir', 'Air', c), ('Hive', '', -c))])
    return base, lid

def check(b, lay, base, lid):
    bad = []; v = lambda p, q: I(p, q).volume
    for n, m in (('base', base), ('lid', lid)):
        if not m.is_watertight or len(m.split()) != 1: bad.append(f'{n}: watertight {m.is_watertight}, {len(m.split())} bodies')
    o = v(base, lid)
    if o > .01: bad.append(f'base/lid overlap {o:.2f}: {[x.bounds.round(2).tolist() for x in I(base, lid).split()]}')
    for k in (0, 1):
        for n, m in board(b).items():
            m = place(m, b, lay, k)
            for pn, p in (('base', base), ('lid', lid)):
                q = v(p, m)
                if q > .01: bad.append(f'{pn} hits {n}{k}: {q:.2f} at {I(p, m).bounds.round(2).tolist()}')
            if n in ('board', 'usb'):    # straight drop-in: nothing of the base in the way above
                for dz in (1, 2, 4):
                    q = v(base, move(m, 0, 0, dz))
                    if q > .01: bad.append(f'{n}{k} blocked going in at +{dz}: {q:.2f}')
    if b.film:
        for k in (0, 1):                 # nothing within 1.5 mm above the metal can
            f = front(b); q = v(lid, place(bx(-6, 6, f+b.L-13.8, f+b.L-2.9, ZB+3.03, ZB+4.53), b, lay, k))
            if q > .01: bad.append(f'lid within 1.5 mm of the can: {q:.2f}')
    # hooks really catch: lid lifted 1 mm must run into the base
    c = v(base, move(lid, 0, 0, 1.0))
    if c < .5: bad.append(f'hooks do not catch ({c:.2f})')
    return bad, c

if __name__ == '__main__':
    out = sys.argv[1]; os.makedirs(out, exist_ok=True); ok = True
    for n, b in (('S3', S3), ('C3', C3)):
        for lay, ln, b in (('e2e', 'EndToEnd', b), ('side', 'SideBySide', b)):
            if b is C3 and lay == 'e2e': b = C3E
            base, lid = build(b, lay); bad, c = check(b, lay, base, lid); X, Y = size(b, lay)
            print(f'{n} {ln}: {X:.1f} x {Y:.1f} x {top(b)+b.LID:.2f} mm, {(base.volume+lid.volume)*.00124:.0f} g, catch {c:.1f} mm3', 'OK' if not bad else bad); ok &= not bad
            base.export(f'{out}/BuzzAirHive_{n}_{ln}_Base_{b.VER}.stl')
            l = lid.copy(); l.apply_transform(trimesh.transformations.rotation_matrix(np.pi, [1, 0, 0])); l.apply_translation([0, 0, -l.bounds[0][2]]); l.export(f'{out}/BuzzAirHive_{n}_{ln}_Lid_{b.VER}.stl')
    sys.exit(not ok)
