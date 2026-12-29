"""Etches the bee and the BuzzAir name into the plain grip of the S3 + LED strip controller.

    pip install trimesh shapely manifold3d mapbox_earcut scipy networkx fonttools matplotlib
    python etch_grip.py check         # rebuild and compare with the saved STL
    python etch_grip.py OUT.stl       # write the etched grip

The grip stands on its floor, mm. The logo goes on the -X side. The font is in ../controller-c3-bff/fonts.
"""
import os
import sys
import numpy as np
import trimesh
from shapely import affinity as af
from shapely.geometry import LineString, Point, Polygon, box
from shapely.ops import unary_union

HERE = os.path.dirname(os.path.abspath(__file__))
B = trimesh.boolean
pill = lambda r: LineString([(0, -4), (0, 4)]).buffer(r, quad_segs=48)
ex = lambda p, a, b: trimesh.creation.extrude_polygon(p, b-a).apply_translation([0, 0, a])

# ---- bee and name etched into the grip (bee = design/buzzair-mark.svg) ----
DEPTH, S, LINE = 0.6, 0.165, 0.8        # etch depth, bee mm per logo unit, thinnest line
Z0, GAPW, CAPH = 6.0, 3.2, 7.2          # start height, gap between bee and name, height of the capitals

def bez(a, b, c, d): t = np.linspace(0, 1, 30)[:, None]; a, b, c, d = map(np.array, (a, b, c, d)); return LineString((1-t)**3*a+3*(1-t)**2*t*b+3*(1-t)*t*t*c+t**3*d)
ell = lambda x, y, a, b, r=0: af.rotate(af.scale(Point(x, y).buffer(1, quad_segs=48), a, b), r, origin=(x, y))
def arc(x, y, r): h = np.arcsin((y)/r); t = np.linspace(-h, h, 40); cx = x-r*np.cos(h); return LineString(np.c_[cx+r*np.cos(t), 80+r*np.sin(t)])

def bee(S=S, LINE=LINE):                # also used, larger, by ../controller-c3-bff/build_case.py
    S_LINE = lambda w: max(w*S, LINE)/S/2   # half width in logo units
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
    f = instantiateVariableFont(TTFont(os.path.join(HERE, '..', 'controller-c3-bff', 'fonts', 'SpaceGrotesk[wght].ttf')), {'wght': 700})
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

def grip():
    return B.difference([trimesh.load(os.path.join(HERE, 'source', 'grip_v8.5.stl')).apply_translation([20, 0, 0]), *cutters()])

def flat(m): return m.copy().apply_translation([-m.bounds[:, 0].mean(), -m.bounds[:, 1].mean(), -m.bounds[0][2]])

if __name__ == '__main__':
    if len(sys.argv) != 2: sys.exit(__doc__)
    g = flat(grip())
    if sys.argv[1] != 'check': g.export(sys.argv[1]); sys.exit()
    s = flat(trimesh.load(os.path.join(HERE, 'BuzzAir_S3LED_Grip_v8.5_etched_v2.stl')))
    d = B.difference([g, s]).volume+B.difference([s, g]).volume
    print(f'rebuilt {g.volume:.1f} mm3, saved {s.volume:.1f}, difference {d:.3f}'); sys.exit(d > .5)
