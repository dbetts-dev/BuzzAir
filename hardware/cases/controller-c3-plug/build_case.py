"""BuzzAir controller case, XIAO ESP32C3 standing at the bottom of the grip, USB-C out of the bottom for a drop-in charger.
Cap: 16 mm push button (Adafruit 1445) and a ring of 14 LEDs, one 4-pin 1.25 mm plug. Tray: board, battery, antenna and the other half of that plug.

    pip install trimesh shapely manifold3d mapbox_earcut scipy networkx fonttools matplotlib
    python build_case.py check        # rebuild, compare with the saved STLs, test the fit
    python build_case.py OUT_DIR      # write the rebuilt STLs to OUT_DIR

Coordinates, mm: z 0 = bottom of the grip, z 84 = cap/grip seam, z 92 = rim of the grip, z 112 = top of the cap; long axis = y. The antenna faces +X.
Cap and grip start from the parts of ../controller-s3-led and ../controller-c3-bff, so the outside is the same.
"""
import importlib.util
import os
import sys
import numpy as np
import trimesh
from shapely.affinity import rotate, translate
from shapely.geometry import LineString, Point, Polygon, box
from shapely.ops import unary_union

HERE = os.path.dirname(os.path.abspath(__file__))
def other(name, folder):
    s = importlib.util.spec_from_file_location(name, os.path.join(HERE, '..', folder, 'build_case.py')); m = importlib.util.module_from_spec(s); s.loader.exec_module(m); return m
c, led = other('c3', 'controller-c3-bff'), other('s3led', 'controller-s3-led')
B, U, D, ex, bx, disc, pill, loft = c.B, c.U, c.D, c.exs, c.bx, c.disc, c.pill, c.loft
I = lambda *a: B.intersection(list(a))
def slab(w, h, r=None):                 # rounded slot, long side along y
    return LineString([(0, -(w-h)/2), (0, (w-h)/2)]).buffer(h/2, quad_segs=24)

# ---- XIAO ESP32C3 (K = Seeed's KiCad board file v1.3, C = Dave's calipers, G = guess to check) ----
XL, XW, XT, XR = 20.955, 17.78, 1.6, 2.5 # K  board, thickness, corner radius
USB_OUT, USB_W, USB_T = 2.14, 8.97, 3.18 # C  shell past the board, width, height
USB_MID = 4.52-USB_T/2                  # C  back of the board to the middle of the shell
CAN = 3.03                              # C  back of the board to the metal can
RECESS = .5                             # socket's face above the grip's bottom (agreed with the charging dock)
BACK_X = -USB_MID; FRONT_X = BACK_X+XT  # back of the board faces -X, parts face +X; the middle of the socket is at x 0, y 0
ZB = RECESS+USB_OUT; ZT = ZB+XL         # lower and upper edge of the board
at = lambda k: (ZB+ZT)/2-k              # K  board file x (from the middle, USB side positive) to z; board file y is -y here, so D0 to D6 and BAT are on the +Y side

def board():
    pcb = ex(box(-XL/2+XR, -XW/2+XR, XL/2-XR, XW/2-XR).buffer(XR), 0, XT)
    v = pcb.vertices.copy(); pcb.vertices = np.c_[v[:, 2]+BACK_X, v[:, 1], (ZB+ZT)/2-v[:, 0]]; pcb.invert() if pcb.volume < 0 else None
    usb = ex(slab(USB_W, USB_T), RECESS, RECESS+7.35)
    btn = [bx(FRONT_X-.1, FRONT_X+1.6, s*2.4, s*6.5, at(-7.8), at(-10.2)) for s in (1, -1)]        # BOOT and RESET, height G
    can = bx(FRONT_X-.1, BACK_X+CAN, -6, 6, at(3.4), at(-7.0))
    ufl = bx(FRONT_X-.1, FRONT_X+2.4, -1.5, 1.5, at(-7.2), at(-10.0))                              # antenna socket with its plug on
    sold = [bx(BACK_X-1.3, FRONT_X+1.3, s*6.8, s*8.85, at(k)-.85, at(k)+.85) for s in (1, -1) for k in np.arange(-3, 4)*2.54]      # solder and wires on every pad, both sides
    pads = bx(BACK_X-1.6, BACK_X+.1, 3.1, 5.7, at(3.0), at(-.6))                                  # BAT+ and BAT- with wires
    return pcb, usb, trimesh.util.concatenate([*btn, can, ufl, *sold, pads])

# ---- battery with its plug, 4-pin plug, antenna ----
CELL_R, STRIP, CELL_L = 7.135, 17.51, 50.41         # C  14.27 round, 17.51 over the bump
CX, CY, CZ, BORE = -.7, -6.3, 28.4, 7.45
S_DIR = np.radians(135)                 # the raised strip points away from the plate, towards the battery plug
STRIP_HALF = 4.0                       # G  half the width of the raised strip
def cell_2d():                          # the sleeve is stretched over the strip, so its flanks are straight
    p = Point(0, 0).buffer(CELL_R, quad_segs=48).union(box(0, -STRIP_HALF, STRIP-CELL_R, STRIP_HALF).intersection(Point(0, 0).buffer(STRIP-CELL_R, quad_segs=96))).convex_hull
    return translate(rotate(p, np.degrees(S_DIR), origin=(0, 0)), CX, CY)
def cell(): return ex(cell_2d(), CZ, CZ+CELL_L)
BP = (25.54, 11.52, 8.94); BPX, BPY, BPZ = -.45, 3.9, 48.3     # C  battery plug, connected
def bplug(): return bx(BPX-BP[1]/2, BPX+BP[1]/2, BPY, BPY+BP[2], BPZ, BPZ+BP[0])
J_W, J_T, J_L = 7.09, 3.37, 8.0         # 4-pin 1.25 mm plug: width, thickness C; length G, open at the top
JX, JY, JZ = -1.8, 10.7, 78.2           # middle of the tray's half, its lower end
def jst(): return bx(JX-J_W/2, JX+J_W/2, JY-J_T/2, JY+J_T/2, JZ, JZ+J_L), bx(JX-J_W/2, JX+J_W/2, JY-J_T/2, JY+J_T/2, JZ+J_L, JZ+J_L+7)      # tray's half, cap's half plugged in
BACK = 7.6                              # flat face of the tray: prints on it, antenna sticks to it
ANT_Z = 31.0
def ant(): return bx(BACK+.02, BACK+.32, -10, 10, ANT_Z, ANT_Z+40)

# ---- 16 mm button ----
RIM = 110.4                             # the button's rim sits in the lid here
def push_button(): return U(ex(disc(0, 9.45), RIM, RIM+2), ex(disc(0, 7.9).intersection(box(-7.45, -9, 7.45, 9)), RIM-18.7, RIM+.1), ex(disc(0, 6), RIM+1, RIM+5),
                            *[bx(-1.5, 1.5, s*3.5-.5, s*3.5+.5, 86, RIM-18) for s in (1, -1)])      # 29.4 long overall (Adafruit); where the tabs sit is G

# ---- cap: the S3 LED design's cap, lid 1.6 instead of 2.4 around the button, 1.3 mm wall beside the LEDs ----
LID = 108.8                             # .8 higher than there, 1.6 left under the button's rim: its thread is 7.5 long
def cap(): return D(led.lit_cap(), ex(pill(11.6), 107, LID))

# ---- LED ring: a cup that the button's own nut clamps against the lid ----
LEDS, PITCH, TRIM, WIRE_GAP = 14, 6.25, 2.0, 1.2    # as in ../controller-s3-solo: strip cut off right behind its last LED
S_IN = (LEDS*PITCH-TRIM+WIRE_GAP-16)/(2*np.pi)-.125; R_IN = S_IN-1.2
STRIP_W, STRIP_T = 3.0, 1.4
FL1 = LID-.05-STRIP_W; FL0 = FL1-1.0    # shelf under the strip, its underside (the nut presses here)
NUT0 = FL0-2.2; THREAD = 7.5            # C  usable thread below the button's rim
def ring():
    m = U(ex(pill(12.4).difference(disc(0, 8.15)), FL0, FL1), ex(pill(S_IN).difference(pill(R_IN)), FL1-.01, LID))
    return D(m, bx(-1.7, 1.7, -20, -12, FL1, 120),                                                 # the strip's wires turn inwards through the wall here
             ex(box(-2.6, -13.5, 2.6, -11.6).buffer(-.5).buffer(.5), 90, FL1+.01))                 # and go down here, outside the nut's reach
def nut(): return ex(disc(0, led.NUT_R), NUT0, FL0)                                                # anywhere it turns
def strip(): return ex(pill(S_IN+STRIP_T).difference(pill(S_IN+.02)).difference(box(-WIRE_GAP/2, -20, WIRE_GAP/2, 0)), FL1+.02, FL1+.02+STRIP_W)

# ---- grip: grip v13 outside, new inside ----
BOREG, LIM = 11.0, 10.75                # neck of the grip (v13: 10.7), limit of everything that slides through it
STEP = 82.5                             # flat step the tray's two arms click under
def grip():
    g = D(c.grip13(), ex(pill(12.6), 2.4, 82.1), ex(pill(BOREG), 80, 95), loft(pill(BOREG), 90.6, pill(BOREG+.7), 92.01))
    ribs = [I(ex(pill(12.8).difference(pill(BOREG)).intersection(q), 2.3, 26), U(ex(pill(20), 0, 24), loft(pill(20), 23.9, pill(12.7), 26.1)))
            for s in (1, -1) for q in (box(2, min(s*12, s*18), 4, max(s*12, s*18)), box(8, min(s*7.5, s*9.3), 14, max(s*7.5, s*9.3)))]
    hooks = [ex(pill(12.6).intersection(box(3.6, min(s*6, s*20), 12.6, max(s*6, s*20))), 79, STEP) for s in (1, -1)]
    steps = [ex(pill(12.9).difference(pill(BOREG)).intersection(box(3.6, min(s*6, s*20), 12.9, max(s*6, s*20))), STEP, 84.0) for s in (1, -1)]
    return D(U(D(U(g, *ribs), *hooks), *steps), ex(slab(USB_W+.3, USB_T+.3), RECESS, 3), loft(slab(9.72, 3.87), -.01, slab(8.55, 2.70), RECESS+.01), ex(box(-20, -25, 20, 25), -1, .4).difference(loft(pill(14.6), -1.01, pill(14.6), 0).union(loft(pill(14.6), -.01, pill(15.001), .401))))

# ---- tray ----
Z0 = 2.5; ARM0, ARM_X, ARM_T = 58.0, 5.4, 1.3; HOOK = 11.9
TIE = (71.7, 74.5)                      # room for one 2.5 mm cable tie around battery and plug, above the antenna
FT, FW, CATCH = 1.0, 6.0, .45           # the board's spring: thickness, width, how far it reaches over the board
def yz(s, a, b): return sorted((s*a, s*b))
def prism_xz(p, y0, y1):
    w = ex(Polygon(p), 0, y1-y0); v = w.vertices.copy(); w.vertices = np.c_[v[:, 0], y1-v[:, 2], v[:, 1]]; w.invert() if w.volume < 0 else None; return w

def spring():                           # thumb tab over the middle of the board's top edge: push the board in and it clicks
    z = ZT+.12; x = BACK_X-.08
    return U(prism_xz([(BACK, z), (x-3.2, z), (x-3.2, z+FT), (BACK-2, z+FT), (BACK-1, z+FT+1), (BACK, z+FT+1)], -FW/2, FW/2), prism_xz([(x, z+.1), (x, ZT-CATCH), (x-.5, ZT-CATCH), (x-1.9, z+.1)], -FW/2, FW/2))

def tray():
    circ = lambda r: Point(CX, CY).buffer(r, quad_segs=48)
    parts = [ex(box(BACK-1.0, -14, BACK, 14).intersection(pill(LIM)), Z0, ARM0), bx(BACK-1.0, BACK, -10.05, 10.05, ARM0-.1, TIE[0]), bx(BACK-1.0, BACK, -7.4, 7.4, TIE[0]-.1, 87)]
    shell = pill(LIM).difference(pill(LIM-ARM_T))
    parts.append(ex(shell.intersection(box(1, -20, BACK, 20)), Z0, 27))                            # foot, guided by the grip's ribs
    for s in (1, -1):
        parts += [bx(BACK_X-1.3, BACK, *yz(s, XW/2+.15, XW/2+1.5), Z0, CZ-1.2),                    # cheeks beside the board
                  ex(pill(LIM).intersection(box(4, min(s*9, s*20), BACK, max(s*9, s*20))), 14, 16), # ties foot and cheek together
                  bx(FRONT_X+.08, BACK, *yz(s, 7.0, XW/2+.2), ZB+.9, at(7.62)-1.0),                   # the board's corners lie on these
                  bx(FRONT_X+.08, BACK, *yz(s, 7.0, XW/2+.2), at(-7.62)+1.0, ZT+.1),
                  prism_xz([(BACK_X-.08, Z0), (BACK_X-1.3, Z0), (BACK_X-1.3, ZB+1.9), (BACK_X-.5, ZB+1.9), (BACK_X-.08, ZB+.7)], *yz(s, 6.5, XW/2+.2)),    # and hook under these
                  bx(BACK_X-.3, BACK, *yz(s, FW/2+.5, XW/2+.2), ZT+.08, ZT+2.2),                   # solid stop: takes the push of the plug
                  ex(shell.intersection(box(ARM_X, min(s*6, s*20), BACK, max(s*6, s*20))), 26, 90.5)]
        parts.append(I(ex(shell.union(pill(HOOK).difference(pill(LIM-.5))).intersection(box(ARM_X, min(s*6, s*20), BACK, max(s*6, s*20))), 78.5, STEP-.35), U(ex(pill(LIM), 70, 90), loft(pill(LIM-.1), 78.5, pill(HOOK), 81.2), ex(pill(HOOK), 81.19, 90))))
    # battery: floor, trough, one lip on the -Y side up to the arms
    trough = circ(BORE+1.1).intersection(box(CX, -20, BACK, 3.4)).intersection(pill(LIM))
    a = np.radians(20); lip = circ(BORE+1.1).intersection(box(CX-BORE*np.sin(a), -20, CX+.1, CY)).intersection(pill(LIM))
    parts += [ex(box(-7, -14, BACK, 9).intersection(pill(LIM)).intersection(box(-7, -12.2, BACK, 9)), CZ-1.3, CZ-.1), ex(trough, CZ-.2, ARM0), ex(lip, CZ+1, CZ+9), ex(lip, 47, 56),
              ex(trough.intersection(box(CX, -4, BACK, 3.4)), ARM0-.1, 79),
              bx(-5, BACK, 4.5, 11.2, BPZ-1.5, BPZ-.2)]                                            # shelf under the battery plug
    # 4-pin plug
    jw = 1.1; x0, x1, y0, y1 = JX-J_W/2-.2, JX+J_W/2+.2, JY-J_T/2-.2, JY+J_T/2+.2
    blk = box(x0-1.0, y0-jw, x1+jw, y1+jw).intersection(pill(LIM))                                # open to the front: no roof to print
    nub = Polygon([(x0, y0-.1), (x0-.45, y0+.45), (x0-.6, y0+.45), (x0-1.0, y0-.1)])               # the plug clicks in behind this
    web = box(x1, 4.5, BACK, 20).intersection(pill(LIM-ARM_T-1.2))
    lean = Polygon([(ARM_X-.4, 10.56), (-20, 10.56+ARM_X-.4+20), (-20, 60), (ARM_X-.4, 60)])          # grows out of the web at 45 degrees, so it prints without support
    parts.append(ex(blk.union(web).difference(lean), JZ-1.3, JZ+J_L-.2))
    m = U(*[I(p, ex(pill(HOOK+.01), 0, 100)) for p in parts])
    m = D(m, ex(circ(BORE).intersection(box(-20, -20, 20, 4)), CZ-.1, 90),
          ex(unary_union([translate(cell_2d().buffer(.2), -q) for q in np.arange(0, 12, .25)]).intersection(box(-20, CY, 20, 4)), CZ-.1, 90),      # room for the strip, open to the front
          ex(box(x0-5, y0, x1, y1).difference(nub), JZ, 100), bx(x0-5, JX+2.6, JY-1.0, JY+1.0, JZ-3, JZ+.1),     # the plug is pressed in from the front, its wires lie in the slot of the floor
          *[bx(ARM_X-.4, BACK+1, *yz(s, 10.05, 10.9), ARM0, 100) for s in (1, -1)],                 # slits that free the arms
          *[ex(box(ARM_X-.5, min(s*4, s*10.9), BACK+1, max(s*4, s*10.9)).difference(pill(LIM-ARM_T-1.2)), TIE[0], 100) for s in (1, -1)],
          bx(-20, -2.5, 4.4, 20, CZ-2, CZ),                                                        # the board's wires come up here
          bx(BACK-1.5, BACK+1, -5.6, 5.6, 8.5, ZT-1.2),                                            # window: antenna cable out, BOOT and RESET in reach
          *[bx(BACK-.35, BACK+1, s*10.1-.2, s*10.1+.2, ANT_Z-.2, ANT_Z+4) for s in (1, -1)], bx(BACK-.35, BACK+1, -10.3, 10.3, ANT_Z-.5, ANT_Z-.1))     # marks for the antenna's lower corners
    return U(m, spring())

NEW = ('Cap_v2', 'LEDRing_v3', 'Tray_v3', 'Grip_v1')
def build(): return dict(zip(NEW, (cap(), ring(), tray(), grip())))
def flat(n, m):                         # to print position
    return {'Cap_v2': lambda: led.flat(m, np.pi), 'LEDRing_v3': lambda: led.flat(m), 'Grip_v1': lambda: led.flat(m), 'Tray_v3': lambda: led.flat(m, np.pi/2, (0, 1, 0))}[n]()

vol = lambda a, b: I(a, b).volume
def check(new, saved=True):
    ok = True
    for n, m in new.items():
        k = len(m.split()); ok &= m.is_watertight and k == 1; f = flat(n, m); print(f'{n}: {m.volume:.0f} mm3, {k} piece, watertight {m.is_watertight}, prints as {f.extents.round(1).tolist()}')
        if saved:
            b = trimesh.load(os.path.join(HERE, f'BuzzAir_C3Plug_{n}.stl')); d = D(f, b).volume+D(b, f).volume; ok &= d < .5; print(f'   difference to the saved file {d:.3f}')
    cap_, rng, trY, grp = (new[n] for n in NEW); grab = THREAD-(RIM-FL0); ok &= grab > 1.5; print(f'nut: {grab:.2f} of its 2.2 mm on the thread'); pcb, usb, bits = board(); j1, j2 = jst(); loose = bits.split(only_watertight=False)
    ins = {'pcb': pcb, 'usb': usb, 'cell': cell(), 'battery plug': bplug(), '4-pin, tray': j1, '4-pin, cap': j2, 'antenna': ant(), 'button': push_button(), 'nut': nut(), 'strip': strip()}
    v = {}
    for i, a in enumerate(NEW):
        for b in NEW[i+1:]: v[a, b] = vol(new[a], new[b])
        for b, m in ins.items(): v[b, a] = vol(m, new[a])
        v['board parts', a] = sum(vol(p, new[a]) for p in loose)
    k = list(ins)
    for i, a in enumerate(k):
        for b in k[i+1:]: v[a, b] = vol(ins[a], ins[b])
        if a not in ('pcb', 'usb'): v['board parts', a] = sum(vol(p, ins[a]) for p in loose)
    v.pop(('pcb', 'usb')); v.pop(('button', 'nut')); mv = lambda m, z: m.copy().apply_translation([0, 0, z])
    armbox = U(*[bx(ARM_X-.2, 13, *yz(s, 10.89, 20), ARM0, 95) for s in (1, -1)])
    load = U(D(trY, armbox), pcb, ins['cell'], ins['battery plug'], j1, ant()); v['loaded tray into the grip, all but the arms'] = max(vol(mv(load, z), grp) for z in range(0, 92, 4))
    arms = I(trY, armbox); sq = [p.apply_translation([0, -np.sign(p.centroid[1])*1.1, 0]) for p in arms.split(only_watertight=False) if p.is_volume and p.volume > 20]; ok &= len(sq) == 2; hooks = [I(p, bx(-30, 30, -30, 30, 75, 92)) for p in sq]
    v['hooks squeezed 1.1 through the neck'] = max(vol(mv(h, z), grp) for h in hooks for z in (4, 8, 12)); v['squeezed hooks against what is beside them'] = max(vol(h, q) for h in hooks for q in (ins['cell'], j1, j2, D(trY, armbox)))
    capset = U(cap_, rng, push_button(), nut(), strip()); v['cap lowered on'] = max(vol(mv(D(capset, cap_), z), U(grp, trY, j1, ins['cell'])) for z in (0, 2, 4, 8, 12, 20))
    v['ring with strip into the cap'] = max(vol(mv(U(rng, strip()), -z), cap_) for z in range(0, 24, 2))
    lift = vol(mv(trY, .6), grp); ok &= lift > 1; print(f'tray pushed up .6: hooks meet the grip with {lift:.1f} mm3')
    up = vol(mv(pcb, .4), D(trY, bx(-20, BACK-1, -FW/2, FW/2, 0, 40))); ok &= up > 3; print(f'board pushed up .4: solid stop, {up:.1f} mm3')
    out = vol(pcb.copy().apply_translation([-.5, 0, 0]), trY); ok &= out > .5; print(f'board pulled out .5: hooks {out:.2f} mm3')
    brd = D(U(pcb, usb), ex(box(-20, -20, 20, 20), ZT-1.2, 50)); w = []                         # bottom edge in first, then turned in; the top edge only has to pass the spring
    for a in (2, 5, 9, 14, 20):
        m = brd.copy(); m.apply_transform(c.rot(-np.radians(a), [0, 1, 0], [BACK_X, 0, ZB+.7])); w.append(min(vol(m.copy().apply_translation([x, 0, z]), trY) for x in (-.05, 0, .05) for z in (0, .1, .25, .5)))
    v['board hooked in at the bottom and turned in'] = max(w); print('   turning the board in, 2 to 20 degrees:', np.round(w, 2).tolist())
    bad = {p: round(float(x), 2) for p, x in v.items() if x > .12}; ok &= not bad; print('overlaps:', bad or 'none'); print('OK' if ok else 'PROBLEM'); return ok

if __name__ == '__main__':
    if len(sys.argv) != 2: sys.exit(__doc__)
    new = build()
    if sys.argv[1] in ('check', 'try'): sys.exit(not check(new, sys.argv[1] == 'check'))
    os.makedirs(sys.argv[1], exist_ok=True)
    for n, m in new.items(): flat(n, m).export(os.path.join(sys.argv[1], f'BuzzAir_C3Plug_{n}.stl')); print(n, m.is_watertight)
