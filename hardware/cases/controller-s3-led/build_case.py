"""BuzzAir controller case, ESP32-S3 SuperMini + push button + LED strip design.
Rebuilds the lit cap v9.8, holder v9.6 and LED ring v9.10, or checks the saved STLs and the fit.

    pip install trimesh shapely manifold3d mapbox_earcut scipy networkx
    python build_case.py check        # rebuild, compare with the saved STLs, test the fit
    python build_case.py OUT_DIR      # write the three rebuilt STLs to OUT_DIR

Wand coordinates, mm: z 0 = bottom of the grip, z 84 = cap/grip seam, z 112 = top of the cap; long axis = y.
The grip v8.5, cap v6.3 and holder v8.5 exist as STL only, so changes to those start from the mesh.
The etched grip is source/grip_v8.5.stl with the logo cut in by ../controller-c3-bff/build_case.py; both designs use the same one.

  lit cap v9.8 = source/cap_v6.3.stl (a plain cap) with room for the LEDs and a keyed button hole
  holder v9.6  = source/holder_v8.5.stl with two prongs and two posts that take the LED ring
"""
import os
import sys
import numpy as np
import trimesh
from shapely.affinity import rotate
from shapely.geometry import LineString, Point, Polygon, box
from shapely.ops import unary_union

HERE = os.path.dirname(os.path.abspath(__file__))
GRIP, LIT, HOLDER, RING = ("BuzzAir_S3LED_" + n + ".stl" for n in ("Grip_v8.5_etched_v2", "LitCap_v9.8", "Holder_v9.6", "LEDRing_v9.10"))
CAP = "source/cap_v6.3.stl"

# lit cap
R_LIT = 13.7                    # inside of the thin wall beside the LEDs (outside is 15, so 1.3 mm wall)
FLATS, HOLE_R = 15.15, 8.05     # button hole: across the flats, radius
# holder / ring
ZB, SH = 92.05, 93.65           # bottom of the ring; its shelf that the holder's prongs hook over
LEDS, PITCH = 13, 6.25          # 160 LED/m strip, 3.0 mm wide
SEAT = (LEDS*PITCH + 3 - 16)/(2*np.pi) - .125   # half width of the strip's seat: LEDs + 3 mm gap for the wires
NUT_R = 9.5/np.cos(np.pi/6)     # button nut, 19 mm across flats
NUT_TURN, NUT_GAP = 5, .2       # nut may be turned this many degrees from flats-to-the-long-sides; clearance

B = trimesh.boolean
U = lambda *a: B.union(list(a))
D = lambda a, *c: B.difference([a, *c])
I = lambda a, b: B.intersection([a, b]).volume
rot = trimesh.transformations.rotation_matrix
pill = lambda r: LineString([(0, -4), (0, 4)]).buffer(r, quad_segs=48)
ex = lambda p, a, b: trimesh.creation.extrude_polygon(p, b-a).apply_translation([0, 0, a])
bx = lambda x0, x1, y0, y1, z0, z1: ex(box(x0, min(y0, y1), x1, max(y0, y1)), z0, z1)
cyl = lambda r, a, b: trimesh.creation.cylinder(radius=r, height=b-a, sections=96).apply_translation([0, 0, (a+b)/2])


def loft(r0, z0, r1, z1):
    c = [np.array(pill(r).exterior.coords) for r in (r0, r1)]
    return trimesh.convex.convex_hull(np.vstack([np.c_[p, np.full(len(p), z)] for p, z in zip(c, (z0, z1))]))


def load(name):
    return trimesh.load(os.path.join(HERE, name))


# print position <-> wand position
def cap_up(m):                  # caps print lid down
    m = m.copy()
    m.apply_transform(rot(np.pi, [1, 0, 0]))
    m.apply_translation([0, 0, 112-m.bounds[1][2]])
    return m


def holder_up(m):               # the holder prints lying on its back
    m = m.copy()
    m.apply_transform(rot(np.pi/2, [0, 1, 0]))
    m.apply_translation(np.array([-7.6, -15.9, 2.5])-m.bounds[0])
    return m


def ring_up(m):
    m = m.copy()
    m.apply_translation([0, 0, ZB-m.bounds[0][2]])
    return m


def grip_up(m):                 # the grip prints upright, as it sits in the wand
    return m.copy()


def flat(m, angle=0, axis=(1, 0, 0)):
    m = m.copy()
    m.apply_transform(rot(angle, axis))
    m.apply_translation([-m.bounds[:, 0].mean(), -m.bounds[:, 1].mean(), -m.bounds[0][2]])
    return m


def lit_cap():
    pocket = U(loft(12.5, 92.5, R_LIT, 93.7), ex(pill(R_LIT), 93.6, 108.1), loft(R_LIT, 108, 12.4, 110.1))
    pocket = D(pocket, ex(pill(11.4), 108, 112))
    hole = Point(0, 0).buffer(HOLE_R, quad_segs=64).intersection(box(-FLATS/2, -9, FLATS/2, 9))
    collar = ex(Point(0, 0).buffer(8.65, quad_segs=64).difference(hole), 108, 110.4)
    return U(D(cap_up(load(CAP)), pocket), collar)


def holder():
    def prof(pts):
        m = trimesh.creation.extrude_polygon(Polygon(pts), 1.8)
        v = m.vertices.copy()
        m.vertices = np.c_[v[:, 2]-7.6, v[:, 0], v[:, 1]]
        m.fix_normals()
        return m
    h = holder_up(load("source/holder_v8.5.stl"))
    for s in (1, -1):
        h = U(h,
              prof([(s*2.0, 79), (s*3.4, 79), (s*3.4, SH+.05), (s*4.2, SH+.85), (s*3.3, 95.2), (s*2.0, 95.2)]),
              prof([(s*4.4, 79), (s*6.0, 79), (s*6.0, ZB-.05), (s*5.6, ZB-.05), (s*5.6, 93.3), (s*5.3, 93.6),
                    (s*5.1, 93.6), (s*4.8, 93.3), (s*4.8, ZB-.05), (s*4.4, ZB-.05)]))
    return h


def nut(turn, gap):             # everywhere the nut can be, up to `turn` degrees either way
    h = Polygon([(NUT_R*np.cos(a), NUT_R*np.sin(a)) for a in np.radians(np.arange(30, 390, 60))])
    return unary_union([rotate(h, a, origin=(0, 0)) for a in np.linspace(-turn, turn, 33)]).buffer(gap).simplify(.003)


def ring():
    m = U(ex(pill(9.8), ZB, 103), ex(pill(12.35), ZB, 93.2), loft(9.8, 101.4, SEAT+.5, 103.3),
          ex(pill(SEAT+.5), 103.2, 104.4), ex(pill(SEAT), 104, 107.85))
    m = D(m, ex(pill(8.4), 92, 110), ex(pill(SEAT-1.2).union(nut(NUT_TURN, NUT_GAP)), 104.6, 110),
          bx(-20, -5, -1.6, 1.6, 94, 110), bx(-10.6, -5, -1.6, 1.6, 92, 95))
    m = U(m, ex(pill(9).intersection(box(-9.5, -6.55, -4.5, 6.55)), ZB, SH))
    m = D(m, bx(-7.85, 0, -3.5, 3.5, 91, 96), cyl(6.3, 91, 96), bx(-20, -5, -1.6, 1.6, 94, 97), bx(-10.6, -5, -1.6, 1.6, 91, 95))
    for s in (1, -1):           # openings for the holder's arms, prongs and posts, with room for the first layers' spread
        m = D(m, bx(-8.1, -3.1, s*9, s*14, 91, 98.6), bx(-7.85, -5.6, s*4.6, s*5.8, 91, 96), bx(-8.1, -3.1, s*6.6, s*14, 91, 98.6),
              bx(-8.1, -3.1, s*5.8, s*14, 94.2, 98.6), bx(-7.85, -5.5, s*3.5, s*4.4, SH, 96),
              bx(-7.85, -7.2, s*3, s*3.75, 91, 96), bx(-7.85, 0, s*3, s*3.8, 91, 92.45), bx(-7.85, -5.6, s*4.4, s*6.0, 91, 92.45))
    return m


def check(new):
    ok = True
    for name, up in ((LIT, cap_up), (HOLDER, holder_up), (RING, ring_up)):
        saved = up(load(name))
        d = D(saved, new[name]).volume + D(new[name], saved).volume
        ok &= d < .5 and new[name].is_watertight
        print(f"{name}: rebuilt {new[name].volume:.1f} mm3, saved {saved.volume:.1f}, difference {d:.3f}")
    parts = {"grip": grip_up(load(GRIP)), "holder": holder_up(load(HOLDER)), "ring": ring_up(load(RING)), "cap": cap_up(load(LIT))}
    k = list(parts)
    v = {f"{a}/{b}": round(float(I(parts[a], parts[b])), 3) for i, a in enumerate(k) for b in k[i+1:]}
    ok &= max(v.values()) < .1   # the cap snaps on with a slight preload
    print("overlap in mm3:", v)
    print("OK" if ok else "PROBLEM")
    return ok


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    new = {LIT: lit_cap(), HOLDER: holder(), RING: ring()}
    if sys.argv[1] == "check":
        sys.exit(not check(new))
    os.makedirs(sys.argv[1], exist_ok=True)
    for name, m in ((LIT, flat(new[LIT], np.pi)), (HOLDER, flat(new[HOLDER], -np.pi/2, (0, 1, 0))), (RING, flat(new[RING]))):
        m.export(os.path.join(sys.argv[1], name))
        print(name, m.is_watertight, m.extents.round(2).tolist())
