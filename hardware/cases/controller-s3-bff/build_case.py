"""BuzzAir controller case, ESP32-S3 SuperMini + Adafruit IoT Button BFF (#5666) design. Builds the cap and tray, or checks the saved STLs and the fit.

    pip install trimesh shapely manifold3d mapbox_earcut scipy networkx fonttools matplotlib
    python build_case.py check        # rebuild, compare with the saved STLs, test the fit
    python build_case.py OUT_DIR      # write the rebuilt STLs to OUT_DIR

Same wand, grip, button and light pipe as ../controller-c3-bff, whose build_case.py this one starts from. Coordinates as there: mm, z up, grip top at 92, cap top at 112, USB faces +X.
The S3 hangs under the BFF back to back, like the XIAO. Its first seven pins on each side, counted from the USB end, line up with the BFF's.
"""
import importlib.util
import itertools
import os
import sys
import numpy as np
from shapely.geometry import Point, box

HERE = os.path.dirname(os.path.abspath(__file__))
C3 = os.path.join(HERE, '..', 'controller-c3-bff')
_s = importlib.util.spec_from_file_location('c3', os.path.join(C3, 'build_case.py')); c = importlib.util.module_from_spec(_s); _s.loader.exec_module(c)
B, U, D, ex, bx, disc, pill, loft = c.B, c.U, c.D, c.ex, c.bx, c.disc, c.pill, c.loft
BFF, XB, LID, SEAT, GRIP = c.BFF, c.XB, c.LID, c.SEAT, c.GRIP

# ---- ESP32-S3 SuperMini (P = read from the listing photo, pin pitch as scale, about 0.1; G = guess, check with calipers) ----
SL, SW = 23.55, 17.76                   # P  board
PIN1 = 1.65                             # P  USB end of the board to the first pins
S_OUT = 1.68                            # P  USB shell past the board
S_USBW = 8.95                           # P  shell width
S_T = 1.2                               # G  board thickness
S_USBH = 3.2                            # G  shell height
S_CHIP = .9                             # G  chip height
S_BTN = 2.0                             # G  BOOT and RESET height
DX = .6                                 # both boards sit this much further to the USB side than in the C3 case, which centres the longer S3; button and light pipe stay where they were
EDGE = c.PINS_X+7.62+PIN1+DX; FAR = EDGE-SL; TIP = EDGE+S_OUT       # USB end, other end, face of the USB socket
S_USBZ = XB-S_T-S_USBH/2
CHIPX = EDGE-15.46; CHIPZ = XB-S_T-S_CHIP                          # P  middle of the chip, turned 45 degrees; its face
SKIN = 13.7                             # the plug's body goes into the wall as far as this
PLUG_W, PLUG_H = 13.2, 7.4              # opening for the plug's body (USB-C allows 12.35 x 6.5)
UP = 1.0                                # this cap is 1 mm taller than cap v6, added just above the grip: keeps the untrimmed pins off the grip's rim
up = lambda m: m.copy().apply_translation([0, 0, UP])
mvx = lambda m, x: m.copy().apply_translation([x, 0, 0])

# ---- stand-ins ----
def s3():
    d = Point(CHIPX, 0).buffer(4.95, quad_segs=1)
    return U(bx(FAR, EDGE, -SW/2, SW/2, XB-S_T, XB), c.stadium(S_USBW, S_USBH, EDGE-5.7, TIP, S_USBZ), ex(d, CHIPZ, XB-1),
             *[bx(EDGE-9.8, EDGE-7.4, s*2.5, s*6.6, XB-S_T-S_BTN, XB-1) for s in (1, -1)], bx(EDGE-23.2, EDGE-21, -5.8, 1.2, XB-S_T-1.1, XB-1))

def stack():
    bff, _, pins = c.stack()
    bumps = U(*[ex(Point(c.PINS_X+2.54*i, s*7.75).buffer(1.1), BFF-.1, BFF+1) for i in range(-3, 4) for s in (1, -1)])
    return {'bff': up(mvx(bff, DX)), 's3': up(s3()), 'pins': up(mvx(pins, DX)), 'bumps': up(mvx(bumps, DX))}

W = 1.6                                 # battery wire
def wires():                            # from the plug up the open +Y side of the tray, around the free rear corner of the S3 and along its back to B+ and B-
    out, Z = [], XB+UP
    for s in (1, -1):
        x = -8.85+.95*s
        out.append(c.spline([[-2.6, c.CY+1.2*s, c.CZ0+.2], [-3.4, c.CY+1.2*s, 56.8], [-6.2, c.CY+1.1*s, 56.9], [-8.2, 1.0+1.0*s, 60], [-8.4, .4+1.0*s, 72], [-8.4, .6+1.0*s, 82], [-7.4+.9*s, 3.6, 88.5],
                             [-7.6+.95*s, 7.0, 92.6], [x, 10.6, 95.6], [x, 11.0, 98.6], [x, 9.4, Z+1.2], [x+.6, 6.0, Z+1.1], [-4.5, 1.9*s+1, Z+1.0], [0, 1.85*s, Z+1.0], [EDGE-3.4, 1.85*s, Z+.95]]))
    return out

# ---- cap: the outside, lid, button hole and light pipe of the C3 cap v6, new inside for the S3 ----
def stretch(m, z=94.0):                 # everything above z moves up by UP
    s = m.section(plane_origin=[0, 0, z], plane_normal=[0, 0, 1]).to_2D(to_2D=np.array([[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, -z], [0, 0, 0, 1.]]))[0]
    return U(B.intersection([m, ex(pill(40), 0, z+.01)]), c.exs(c.unary_union(s.polygons_full), z, z+UP), up(B.intersection([m, ex(pill(40), z-.01, 200)])))

def cap(old):
    m = U(old, ex(pill(13.3), 93.0, 110.0), ex(disc(0, 9.95), 107.9, c.TOP))
    m = U(m, ex(pill(15.0).difference(pill(c.R_CAV)).intersection(box(12, -7, 16, 7)), 92.9, 99.5))
    m = D(m, ex(pill(12.6), 92.9, 93.3), loft(pill(12.6), 93.2, pill(c.R_CAV), 93.9), ex(pill(c.R_CAV), 93.8, LID))
    add = []
    for s in (1, -1):
        for x0, x1, y in ((-5.9, -3.5, c.POST_R), (4.0, 8.0, c.POST_F)):                        # posts beside the boards; the rear ones leave the corner free for the battery wires
            add += [bx(x0, x1, s*y, s*10.95, SEAT, LID+.5), bx((x0+x1)/2-.8, (x0+x1)/2+.8, s*10.8, s*16.0, SEAT, LID+.5), bx(x0, x1, s*9.15, s*10.95, BFF+.15, LID+.5)]
        add += [bx(-8.1, -6.65, s*7.0, s*9.3, BFF+.2, LID+.5), bx(-6.4, -3.5, s*9.15, s*10.95, BFF+.2, LID+.5),       # rear corner supports, tied to the posts
                bx(c.SUP_X+DX, 13.2, s*(c.SUP_Y-c.SUP_W/2), s*(c.SUP_Y+c.SUP_W/2), BFF+.2, LID+.5)]                      # front supports beside the light
    x, r, e = c.LP_X, c.LP_R, c.EAR
    add.append(D(ex(disc(x, 4.7), 104.2, LID+.5), ex(disc(x, r+.2), 100, LID), bx(x-1.25, x+1.25, -e-.25, e+.25, 100, LID), bx(0, 8.9, -9, 9, 100, LID)))
    m = U(m, *[B.intersection([a, ex(pill(13.5), 90, 111)]) for a in add])
    far = lambda q, d: q.buffer(d, join_style=2)
    bff = box(-5.88+DX, -6.39, 9.82+DX, 6.39).buffer(2.5, quad_segs=24)
    m = D(m, ex(disc(0, c.R_FL+.55), 107.4, LID),
             ex(disc(0, c.R_BORE), 107, 113), loft(disc(0, c.R_BORE), c.TOP-.3, disc(0, c.R_BORE+.35), c.TOP+.05), ex(disc(x, r+.15), 107, 113),
             ex(bff.buffer(.3), BFF-c.BFF_T-.5, BFF+.2))                                         # the BFF's corners on the USB side
    return D(stretch(m), ex(far(box(FAR, -SW/2, EDGE, SW/2), .35), 83, XB+UP+.5),                               # the S3's four corners, all the way down so that it can go in
             bx(FAR-1.0, 0, -SW/2-.35, SW/2+.35, 83, 94),                                        # more room at the far end while it goes in tilted
             bx(12, TIP+.1, -S_USBW/2-.35, S_USBW/2+.35, 83, S_USBZ+UP),                         # the USB socket's way up to its hole: no sliding, so the far wall can stop the boards when a plug goes in
             bx(12, SKIN+.1, -S_USBW/2-.35, S_USBW/2+.35, S_USBZ+UP-PLUG_H/2, S_USBZ+UP),        # open below the socket, where only a film would be left
             c.stadium(S_USBW+.6, S_USBH+.7, 12, 16, S_USBZ+UP), c.stadium(PLUG_W, PLUG_H, SKIN, 16, S_USBZ+UP))

# ---- tray: battery and plug bays of the C3 tray v11, new top ----
def plate():
    m = U(ex(pill(c.NECK-.05), c.TB, GRIP+.2), ex(pill(12.35), GRIP+.1, SEAT-.1), bx(1.0, 8.2, -4.2, 4.2, SEAT-.5, XB+UP-S_T-S_USBH-.2))
    m = D(m, ex(c.SLOT4, c.TB-1, 100), *[bx(c.PINS_X-8.4, 14, s*6.5, s*8.75, c.PINF, 95) for s in (1, -1)], bx(c.BACK, 20, -20, 20, 80, 110))
    m = B.intersection([m, U(bx(-5, c.BACK, -5.2, 5.2, 80, 110), bx(-13, -4, -6.6, -3.0, 80, 110), bx(1.5, c.BACK, -20, 20, 80, 110))])
    # pad under the chip, on a 45 degree foot
    from shapely.geometry import Polygon
    w = ex(Polygon([(1.6, c.TB), (1.6, CHIPZ+UP-.2), (-2.4, CHIPZ+UP-.2), (-2.4, CHIPZ+UP-2), (1.0, CHIPZ+UP-5.4), (1.0, c.TB)]), 0, 5.2)
    v = w.vertices.copy(); w.vertices = np.c_[v[:, 0], 2.6-v[:, 2], v[:, 1]]; w.fix_normals()
    return U(m, w)

def tray():                             # as tray11() in the C3 script, with this plate
    K = c.BACK
    t = D(c.bays(), bx(-3, K-1.2, -2.7, 2.7, c.ZP1+1.45, 95), bx(K-1.3, K+1, -2.7, 2.7, 85, 95), bx(-20, 20, 5.5, 20, 85, 95), bx(5.4, K+1, 5.9, 14.5, 85, 95))
    link = [bx(-5, K, -7.4, -5.2, 82, c.TB+.1), bx(5.5, K, -14, -6, 83, c.TB+.1), bx(4.6, K, -1.2, 1.2, 84, c.TB+.1)]
    return U(plate(), B.intersection([U(t, *link), ex(pill(c.NECK), 0, 95)]))

SHARED = {'Grip_v13': 'BuzzAir_C3BFF_Grip_v13.stl', 'Button_v4_5mm': 'BuzzAir_C3BFF_Button_v4_5mm.stl', 'LightPipe_v5': 'BuzzAir_C3BFF_LightPipe_v5.stl'}      # printed as they are
def build(): return {'Cap_v1': cap(c.cap_up(c.load('source/cap_v6.3.stl'))), 'Tray_v1': tray()}
def shared(): return {'Grip_v13': c.grip13(), 'Button_v4_5mm': up(c.button4(5)), 'LightPipe_v5': up(c.pipe5())}

vol = lambda a, b: B.intersection([a, b]).volume
def tilt(m, a, x, z):                   # turned a degrees about y at the middle of the S3, USB end up, then moved
    m = m.copy(); m.apply_transform(c.rot(np.radians(-a), [0, 1, 0], [0, 0, XB])); m.apply_translation([x, 0, z]); return m

def clear(q):                           # one position: do the boards touch the cap there?
    return vol(tilt(_st, *q), _cap) < .02
def _init(a, b):
    global _cap, _st; _cap, _st = a, b

def path_in(cap_, st):                  # is there a free way in for the soldered boards, from below the cap to home? Small steps in tilt, shift and height
    from multiprocessing import Pool
    A, X, Z = np.arange(-16, 5, 4), np.arange(-1.6, .61, .2), (-16, -13, -11, -9, -7, -6, -5, -4, -3, -2.2, -1.5, -1, -.6, -.3, 0)
    Q = [(float(a), float(x), z) for z in Z for a in A for x in X]
    with Pool(4, _init, (cap_, U(*st.values()))) as p: F = np.array(p.map(clear, Q, 16)).reshape(len(Z), len(A), len(X))
    from scipy.ndimage import binary_dilation, binary_propagation
    s = F[0]
    for z, f in zip(Z, F):
        s = binary_propagation(binary_dilation(s) & f, mask=f)
        print(f'  boards {-z:4.1f} below home: {int(s.sum())} free positions,', ' '.join(f'({A[i]:g} deg, {X[j]:.1f})' for i, j in np.argwhere(s)[:4]))
        if not s.any(): return False
    return bool(s[list(A).index(0), np.argmin(abs(X))])

def check(new):
    ok = True
    for n, m in new.items():
        a, b = c.flat(n, m), c.trimesh.load(os.path.join(HERE, f'BuzzAir_S3BFF_{n}.stl')); d = D(a, b).volume+D(b, a).volume
        ok &= d < .5 and m.is_watertight and len(m.split()) == 1; print(f'{n}: {a.volume:.1f} mm3, difference to the saved file {d:.3f}, {len(m.split())} piece')
    st = stack(); parts = {**new, **shared()}; k = list(parts)
    ins = {**st, 'battery': c.cell(), 'connector': c.bplug(), **{f'wire {i}': c.tube(w[::4], W/2, 8) for i, w in enumerate(wires())}}
    v = {(a, b): vol(parts[a], parts[b]) for i, a in enumerate(k) for b in k[i+1:]}
    v.update({(a, b): vol(ins[a], parts[b]) for a in ins for b in k})
    v.update({(a, b): vol(ins[a], ins[b]) for a in ins if a[:4] == 'wire' for b in ('bff', 's3', 'pins')})
    load_ = U(new['Tray_v1'], ins['battery'], ins['connector'])
    v['loaded tray slid into the grip'] = max(vol(load_.copy().apply_translation([0, 0, z]), parts['Grip_v13']) for z in range(0, 91, 6))
    bad = {p: round(float(x), 3) for p, x in v.items() if x > .1}; ok &= not bad; print('overlaps:', bad or 'none')
    p = path_in(new['Cap_v1'], st); ok &= p; print('way in for the boards:', 'yes' if p else 'NO')
    print('OK' if ok else 'PROBLEM'); return ok

if __name__ == '__main__':
    if len(sys.argv) != 2: sys.exit(__doc__)
    new = build()
    if sys.argv[1] == 'check': sys.exit(not check(new))
    os.makedirs(sys.argv[1], exist_ok=True)
    for n, m in new.items():
        c.flat(n, m).export(os.path.join(sys.argv[1], f'BuzzAir_S3BFF_{n}.stl')); print(n, m.is_watertight, m.extents.round(2).tolist())
