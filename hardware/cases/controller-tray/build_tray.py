"""BuzzAir 10-controller tray v1. One piece, printed deck-down (as the STL lies), no supports.
  python build_tray.py [DIR]   write the tray and the one-socket fit test
  python build_tray.py check   compare with the saved STLs and test the fit of the grip
Needs numpy scipy trimesh manifold3d shapely networkx mapbox_earcut matplotlib fonttools.
Controllers stand grip-down; z here is print height: 0 = top face of the deck, H = table."""
import os, sys, tempfile, numpy as np, trimesh
from shapely.geometry import Polygon, box
from shapely.affinity import translate, scale, rotate
from shapely.ops import unary_union
from matplotlib.textpath import TextPath
from matplotlib.font_manager import FontProperties
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

HERE = os.path.dirname(os.path.abspath(__file__))
C3   = os.path.join(HERE, '..', 'controller-c3-bff')   # the font comes from there
CLEAR  = 0.5   # gap per side around the 30 x 38 grip
WALL   = 1.6   # socket and rim wall
DECK   = 2.0
DEPTH  = 26.0  # straight part of the socket
SEAT   = 3.0   # 45 degree seat: carries the grip's bottom edge and centers it
FOOT   = 1.0
H      = DEPTH + SEAT + FOOT
PX, PY = 45.0, 38.0
MARGIN = 10.0  # deck in front of the sockets, for the numbers
SIDE   = 7.0
RIM    = 10.0
R      = 16.0  # deck corner

grip = trimesh.load(f'{HERE}/../controller-s3-led/source/grip_v8.5.stl').apply_translation([20,0,0])
s = grip.section([0,0,1],[0,0,5]).to_2D(to_2D=trimesh.transformations.translation_matrix([0,0,-5]))[0]
outline = max((Polygon(p.exterior) for p in s.polygons_full), key=lambda p: p.area)
outline = rotate(outline.simplify(.02), 90, origin=(0,0))   # 38 along the row, number/USB faces out

def ex(p, z0, z1):
    ps = p.geoms if hasattr(p,'geoms') else [p]
    ms = [trimesh.creation.extrude_polygon(q, z1-z0) for q in ps]
    m = trimesh.util.concatenate(ms) if len(ms)>1 else ms[0]
    m.apply_translation([0,0,z0]); return m
def loft(a, b, z0, z1):
    return trimesh.convex.convex_hull(np.vstack([np.c_[np.array(p.exterior.coords), np.full(len(p.exterior.coords), z)] for p,z in((a,z0),(b,z1))]))
U = lambda ms: trimesh.boolean.union(ms, engine='manifold')
D = lambda a, bs: trimesh.boolean.difference([a]+bs, engine='manifold')

pocket = outline.buffer(CLEAR, quad_segs=16)
shell  = pocket.buffer(WALL, quad_segs=16)

def pocket_cut():
    c = .8
    return [ex(pocket, -1, DEPTH), loft(pocket.buffer(c), pocket, -.001, c),
            loft(pocket, pocket.buffer(-SEAT), DEPTH-.001, DEPTH+SEAT),
            ex(pocket.buffer(-SEAT), DEPTH+SEAT-.01, H+1)]
def relief():
    """Room for the glue-on name and bee, which stand up to 0.4 proud of the grip."""
    return [ex(box(-10,-15.5-.5,10,15.5+.5),-1,10)]
def windows():
    """One opening in each side of the socket; 45 degree peak, so it prints without support."""
    out = []
    for w, ang in ((22,0),(14,90)):
        z0, z1 = 9.0, 24.0
        prof = Polygon([(-w/2,z0),(w/2,z0),(w/2,z1-w/2+1),(1,z1),(-1,z1),(-w/2,z1-w/2+1)])
        m = trimesh.creation.extrude_polygon(prof, 60); m.apply_translation([0,0,-30])
        m.apply_transform(trimesh.transformations.rotation_matrix(np.pi/2,[1,0,0]))
        m.apply_transform(trimesh.transformations.rotation_matrix(np.radians(ang),[0,0,1]))
        out.append(m)
    return out

tt = TTFont(f'{C3}/fonts/SpaceGrotesk[wght].ttf'); instantiateVariableFont(tt, {'wght':700}, inplace=True); FONT = os.path.join(tempfile.mkdtemp(), 'sg700.ttf'); tt.save(FONT)
def text(t, h):
    g = Polygon()
    for q in TextPath((0,0), t, size=20, prop=FontProperties(fname=FONT)).to_polygons():
        if len(q)>3: g = g.symmetric_difference(Polygon(q).buffer(0))
    x0,y0,x1,y1 = g.bounds; k = h/(y1-y0)
    return scale(translate(g, -(x0+x1)/2, -(y0+y1)/2), k, k, origin=(0,0))

def tray(nx, ny, numbers):
    pos = [((i-(nx-1)/2)*PX, (j-(ny-1)/2)*PY) for j in range(ny) for i in range(nx)]
    L = (nx-1)*PX + 39 + 2*SIDE;  W = (ny-1)*PY + 31 + 2*MARGIN
    plate = box(-L/2+R,-W/2+R,L/2-R,W/2-R).buffer(R, quad_segs=24)
    solid = [ex(plate,0,DECK), ex(plate.difference(plate.buffer(-WALL)),0,RIM)]
    cut = []
    for x,y in pos:
        solid.append(ex(translate(shell,x,y),0,H))
        for m in pocket_cut()+windows()+relief(): m.apply_translation([x,y,0]); cut.append(m)
    if numbers:
        # 1-5 read from the front, 6-10 from the back. The deck is turned over for printing, so mirror in x.
        for k,(x,y) in enumerate(pos):
            front = k < nx; n = k+1 if front else 2*nx - (k-nx)
            t = text(str(n), 7)
            t = t if front else rotate(t,180,origin=(0,0))
            yy = y + (-1 if front else 1)*(15.5+.8+(MARGIN-.8)/2)
            q = scale(translate(t,x,yy),-1,1,origin=(0,0)); cut.append(ex(q,-1,.6))
    m = D(U(solid), cut); m.merge_vertices(); return m, pos, (L,W)

def fit_test():
    f = U([ex(shell.buffer(3),0,DECK), ex(shell,0,H)])
    return D(f, pocket_cut()+windows()+relief())

def check(parts, pos):
    ok = True
    for name, m in parts.items():
        old = trimesh.load(f'{HERE}/{name}'); diff = D(m,[old]).volume + D(old,[m]).volume
        good = m.is_watertight and m.body_count == 1 and diff < 1; ok &= good
        print(name, 'matches' if good else 'DIFFERS', f'{diff:.3f} mm3')
    up = parts['BuzzAir_Tray10_v1.stl'].copy()
    up.apply_transform(trimesh.transformations.rotation_matrix(np.pi,[0,1,0])); up.apply_translation([0,0,H])
    for turn in (90,-90):
        worst = 0
        for x,y in pos:
            g = grip.copy(); g.apply_transform(trimesh.transformations.rotation_matrix(np.radians(turn),[0,0,1]))
            g.apply_translation([x,y,H-DEPTH-CLEAR+.02]); worst = max(worst, trimesh.boolean.intersection([up,g],engine='manifold').volume)
        good = worst < .01; ok &= good
        print('grip in all ten sockets, turned', turn, 'clear' if good else f'OVERLAPS {worst:.2f} mm3')
    return ok

if __name__ == '__main__':
    t,pos,_ = tray(5,2,True); parts = {'BuzzAir_Tray10_v1.stl': t, 'BuzzAir_Tray_fit_test_v1.stl': fit_test()}
    if sys.argv[1:] == ['check']: sys.exit(not check(parts, pos))
    out = sys.argv[1] if len(sys.argv) > 1 else HERE
    for name, m in parts.items(): m.export(os.path.join(out, name)); print(name, m.extents.round(2), 'mm')
