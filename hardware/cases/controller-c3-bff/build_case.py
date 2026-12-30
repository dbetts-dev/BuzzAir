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
SEAT = 93.6                             # board plate stops here going up

def stadium(w, h, x0, x1, z):           # slot through the +X wall
    m = ex(LineString([(-(w-h)/2, 0), ((w-h)/2, 0)]).buffer(h/2, quad_segs=24), 0, x1-x0)
    v = m.vertices.copy(); m.vertices = np.c_[v[:, 2]+x0, v[:, 0], v[:, 1]+z]; m.fix_normals(); return m

# ---- light: an all-clear pipe ----
LP_X, LP_R, LP_UP = 10.45, 2.4, 1.0     # as big as fits between the button's hole and the cap wall

EAR = 3.4                               # two ears along y keep the pipe from being pulled out

def pipe5():
    z0, z1 = BFF+LED_H+.35, LID-.25
    return U(ex(disc(LP_X, LP_R), z0, TOP+LP_UP-.6), loft(disc(LP_X, LP_R), TOP+LP_UP-.7, disc(LP_X, LP_R-.7), TOP+LP_UP),
             bx(LP_X-1.0, LP_X+1.0, -EAR, EAR, z0, z1))

# ---- cap ----
def cap5(old):                          # plain cap plus ribs, sleeve and holes; cap6 below reshapes the four supports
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

SUP_X, SUP_Y, SUP_W = 6.6, 4.875, 1.8    # C  front supports: inner end, 9.75 centre to centre, width

def cap6(old):
    m = cap5(old)
    m = D(m, *[B.intersection([bx(10.5, 13.3, s*5.3, s*7.6, BFF-.5, LID), ex(pill(R_CAV), 90, LID)]) for s in (1, -1)],   # the short front supports ran into the last solder bumps
          *[bx(-6.95, -6.6, s*6.9, s*9.15, BFF-.5, LID) for s in (1, -1)])                                             # rear corner supports: clear of the last bump once slid home
    # long front supports, on bare board between the light and the solder: they hold the boards level before the slide, and stop 0.6 short of the button housing after it
    f = [D(B.intersection([bx(SUP_X, 13.2, s*(SUP_Y-SUP_W/2), s*(SUP_Y+SUP_W/2), BFF+.2, LID+.5), ex(pill(13.5), 90, 111)]), ex(disc(0, 7.75), 90, LID)) for s in (1, -1)]
    return D(U(m, *f), ex(disc(0, R_FL+.55), 107.4, LID))

# ---- stand-ins for what goes inside: boards, battery, antenna, cables ----
def stack():  # stand-ins for the boards, for the fit check and pictures
    x0 = PINS_X-XL/2
    cr = box(x0+2.5, -XW/2+2.5, x0+XL-2.5, XW/2-2.5).buffer(2.5); bc = ex(box(-5.88, -6.39, 9.82, 6.39).buffer(2.5), BFF-BFF_T, BFF)
    bff = U(bc, bx(-6.01, 6.01, -6.01, 6.01, BFF, BFF+3.6), ex(disc(0, 3.39), BFF, P), bx(LED_X-1.75, LED_X+1.75, -1.75, 1.75, BFF, BFF+LED_H), *[bx(5.9, 7.69, s*2.0, s*3.1, BFF, BFF+1.9) for s in (1, -1)])
    usb = stadium(USB_W, USB_T, x0+XL-5.3, x0+XL+USB_OUT, USBZ)
    xiao = U(ex(cr, XB-1.2, XB), usb, bx(x0+1.8, x0+13.8, -6, 6, CAN, XB-1))
    pins = [bx(PINS_X-8.89, PINS_X+8.89, s*6.35, s*8.89, XB, XB+GAP) for s in (1, -1)]+[bx(PINS_X+2.54*i-.32, PINS_X+2.54*i+.32, s*7.62-.32, s*7.62+.32, XB-1.77-PIN_OUT, XB) for i in range(-3, 4) for s in (1, -1)]
    return bff, xiao, trimesh.util.concatenate(pins)

PIN_TIP = XB-1.77-PIN_OUT               # 91.7

KT = 95.0                               # top of the pin strips (1.4 left for solder under the XIAO)

ANT_W, ANT_L, COAX = 20.0, 40.0, 1.13   # Seeed data sheet 318020748: FPC 40 x 20 x 0.2, coax 1.13 mm

LEAD = 70.24                            # C  read as solder joint to plug; 20 of it lies on the antenna

def tube(path, r, n=12):
    p = np.asarray(path); m = [trimesh.creation.cylinder(r, segment=(a, b), sections=n) for a, b in zip(p, p[1:])] + [trimesh.creation.icosphere(1, r).apply_translation(q) for q in p[1:-1]]
    return B.union(m)

def spline(k, n=120):
    from scipy.interpolate import CubicSpline
    k = np.array(k, float); t = np.r_[0, np.cumsum(np.linalg.norm(np.diff(k, axis=0), axis=1)**.5)]
    return CubicSpline(t, k)(np.linspace(0, t[-1], n))

UFL = np.array([PINS_X-XL/2+1.7, 0]); TURN = np.radians(135); ZC = XB-1.77-1.45     # plug turned 45 degrees to the side

def plug():
    d = np.array([np.cos(TURN), np.sin(TURN)])
    b = bx(0, 3.0, -.95, .95, ZC-.75, ZC+.75); b = U(b, bx(2.9, 4.6, -.65, .65, ZC-.65, ZC+.65)); b.apply_transform(trimesh.transformations.rotation_matrix(TURN, [0, 0, 1]))
    b.apply_translation([*UFL, 0]); return U(b, ex(Point(*UFL).buffer(1.35), ZC-.75, XB-1.7))

def xbuttons():                         # B and R buttons on the XIAO, height is a guess
    return trimesh.util.concatenate([bx(-8.35, -5.8, s*2.75, s*6.2, XB-1.77-1.6, XB-1.7) for s in (1, -1)])

# ---- resistor, cable slot and button ----
SLOT4 = unary_union([box(-14, 1.0, -7.4, 11.2), box(-14, -3.0, -5.6, 5.4)]).buffer(-.6).buffer(.6)

RES_X, RES_Y = 5.8, .65                 # resistor across the back of the XIAO, read from a photo with the pins as scale (about 0.5)

def resistor():                         # body as high as it can sit, on the metal can; leads to the second pins from the USB end
    r, z = 1.2, CAN-1.2
    lead = [[7.05, -7.9, XB-1.9], [6.4, -6.9, z+.3], [RES_X, RES_Y-3.2, z], [RES_X, RES_Y+3.2, z], [6.4, 6.9, z+.3], [7.05, 7.9, XB-1.9]]
    return U(trimesh.creation.cylinder(r, segment=([RES_X, RES_Y-3.2, z], [RES_X, RES_Y+3.2, z])), tube(lead, .3, 8))

def button4(up=5.0):                     # up = mm above the cap top; v2 was 2.5
    return U(ex(disc(0, R_FL), P, P+FL_T), ex(disc(0, R_BTN), P+.5, TOP+up-.9), loft(disc(0, R_BTN), TOP+up-1, disc(0, R_BTN-.9), TOP+up))

# ---- tray for the battery, its connector and the antenna, with the plate that holds the boards up; drops into the grip ----
CELL_R, STRIP, CELL_L = 7.25, 17.30, 50.41      # elxjar 14.5 round; C 17.30 across the raised strip; C length
BACK, NECK = 8.2, 10.4                          # antenna face; the grip's neck is pill(10.7)
Z0H, ZTOP = 2.6, 89.2                           # grip floor is at 2.4
CX, BORE = -.15, 7.45                           # cell centre, bore
ZC0_, ZC1_ = 4.0, 55.0                          # cell bay
ZP0, ZP1, PX = 57.0, 83.2, 1.0                  # plug bay, ledge the plug lies on
AZ0, AZ1 = 44.5, 84.5                           # antenna
CLIP = ((13, 21), (42, 50)); FIN = 11.5
circ = lambda r: Point(CX, 0).buffer(r, quad_segs=48)
envelope = ex(pill(NECK), 0, 95)

def bays():                              # battery clips, plug bay, antenna face
    h = box(-7.4, -9.05, BACK, 9.05)
    trough = unary_union([circ(9.05).intersection(box(CX, -20, BACK, 20)), box(2.5, -9.05, BACK, 9.05), box(BACK-1.4, -11, BACK, 11)])
    a = np.radians(20); lip = circ(BORE+1.4).intersection(box(CX-BORE*np.sin(a), -20, CX+.1, 20))
    parts = [ex(trough, Z0H, ZC1_+1.4), ex(h.intersection(box(-7.4, -7, BACK, 7)), Z0H, ZC0_), ex(box(2.0, -9.05, BACK, 9.05), ZC1_, ZC1_+1.4),
             *[ex(lip, z0, z1) for z0, z1 in CLIP]]
    for s in (1, -1):
        fin = Polygon([(BACK, 7*s), (BACK, 10.6*s), (5.6, 11.75*s), (3.0, 11.75*s), (3.0, 12.7*s), (1.6, 14.6*s), (-7.65, 14.6*s), (-7.65, 9.3*s), (0, 9.0*s)])
        parts.append(ex(fin, Z0H, FIN))
        yb = lambda a_, b_: sorted((s*a_, s*b_))
        q = yb(6.0, 7.4); parts.append(bx(-8.2, BACK, *q, ZC1_, 86))                                       # plug bay walls
        q = yb(4.6, 6.1); parts.append(bx(PX, BACK, *q, ZC1_, ZP1+1.4))                                     # ledge
        for z in (62, 76):                                                                                  # small lips over the plug
            w = Polygon([(-6.8, 7.4*s), (-9.2, 7.4*s), (-9.2, 4.6*s), (-8.2, 4.6*s), (-6.8, 6.0*s)]); parts.append(ex(w, z, z+5))
        q = yb(6.0, 14.0); parts.append(bx(5.5, BACK, *q, 83, ZTOP))                                        # shoulders under the plate
        q = yb(6.0, 7.4); parts.append(bx(-11, -8, *q, 82.4, 88))                                          # pads that centre the tray in the neck
        parts.append(bx(-8.2, -5, *q, 85, 88))
    parts.append(bx(BACK-1.2, BACK, -10.6, 10.6, ZC1_, 85.0))
    parts += [bx(PX+.3, BACK, -1.2, 1.2, 66, 86)]
    m = B.intersection([U(*parts), envelope])
    cut = [ex(circ(BORE), ZC0_, ZC1_)]
    cut += [bx(BACK-.4, BACK+1, -10.6, 10.6, AZ0-.8, AZ0)]                                                  # line on the back: antenna's lower edge
    for s in (1, -1): c = Polygon([(BACK+.01, s*(10.6-.25)), (BACK+.01, s*11), (BACK-.25, s*11)]); cut.append(ex(c, 0, 95))   # eases the bed edges
    return D(m, *cut)


TB, PINF = 88.8, 91.0                           # underside of the board plate, bottom of the pin slots (0.7 below the pins)
def plate():                                    # only what touches the boards (pad, backstop) and the grip rim (three tabs)
    m = U(ex(pill(NECK-.05), TB, GRIP+.2), ex(pill(12.35), GRIP+.1, SEAT-.1), bx(-5, 4, -4.5, 4.5, SEAT-.5, CAN-.2),
          B.intersection([bx(-12.4, -8.75, -6.6, -3.3, SEAT-.5, XB+.6), ex(pill(12.35), 89, 105)]))      # one backstop; the cable takes the place of the other
    m = D(m, ex(SLOT4, TB-1, 100), *[bx(PINS_X-8.4, 14, s*6.5, s*8.75, PINF, 95) for s in (1, -1)],
          bx(3.4, 14, RES_Y-4.6, RES_Y+4.6, 91.2, 96), bx(3.4, 14, -9, 9, 92.4, 96),                     # pocket for the resistor, shallow channel for its leads
          bx(BACK, 20, -20, 20, 80, 110))                                                                # flat on the USB side: prints lying on its back
    return B.intersection([m, U(bx(-5, BACK, -5.2, 5.2, 80, 110),        # pad under the metal can
                                bx(-13, -4, -6.6, -3.0, 80, 110),        # arm to the backstop, and the front rim tab
                                bx(1.5, BACK, -20, 20, 80, 110))])       # cross bar under the pins, a rim tab at each end

def tray11():                                   # bays and plate in one piece, so no wire can get pinched between them
    t = D(bays(), bx(-3, BACK-1.2, -2.7, 2.7, ZP1+1.45, 95), bx(BACK-1.3, BACK+1, -2.7, 2.7, 85, 95),
          bx(-20, 20, 5.5, 20, 85, 95), bx(5.4, BACK+1, 5.9, 14.5, 85, 95))                              # +Y side stays open: the antenna cable is laid in from there
    link = [bx(-5, BACK, -7.4, -5.2, 82, TB+.1), bx(5.5, BACK, -14, -6, 83, TB+.1), bx(4.6, BACK, -1.2, 1.2, 84, TB+.1)]   # the -Y side carries the plate
    return U(plate(), B.intersection([U(t, *link), ex(pill(NECK), 0, 95)]))

def cell():
    return U(ex(circ(CELL_R), ZC0_+.1, ZC0_+.1+CELL_L), bx(CX+CELL_R-STRIP, CX-5, -4, 4, ZC0_+.1, ZC0_+.1+CELL_L))      # strip width is a guess
CZ0, CZ1, CY = 59.0, 83.0, 1.7                  # connector, read from photos: about 24 long, 6 to 8 wide, 10 over the latch
def bplug():
    return U(bx(-5.5, 1.0, CY-3.0, CY+3.0, CZ0, CZ1), bx(-5.5, 1.0, CY-4.0, CY+4.0, CZ0+10, CZ1-3), bx(-4.2, -.4, CY-4.9, CY-3.5, CZ0+2, CZ0+11))
W7 = 1.8                                        # wire
def wires():                                   # battery leads run up beside the connector and turn back into its top; board leads leave at its bottom and run up in front
    out = []
    for s in (1, -1):
        out.append(spline([[-4.0-1.0*s, -2.5, ZC1_-.4], [-3.0-1.0*s, -4.6, 60], [-3.0-1.0*s, -4.9, 74], [-3.6-1.0*s, -4.4, 82.5], [-4.2-.9*s, -1.6, 86.8], [-4.2-.9*s, 1.6, 86.6], [-3.0-1.0*s, CY, CZ1-.2]]))
        y = -.65 if s > 0 else -2.15
        out.append(spline([[-2.6, CY+1.2*s, CZ0+.2], [-3.4, CY+1.2*s, 56.8], [-6.2, CY+1.1*s, 56.9], [-8.2, 1.0+1.0*s, 60], [-8.4, .4+1.0*s, 72], [-8.6, .2+1.0*s, 82], [-9.3, -.6+1.0*s, 88], [-9.7, y, 92], [-9.75, y, 96.5], [-9.0, y, XB+.55], [-7.0, y-.1, XB+.85], [-3.0, s*3.0-.6, XB+.75]]))
    return out
def ant(): return bx(BACK+.05, BACK+.35, -ANT_W/2, ANT_W/2, AZ0, AZ1)

def coax():
    d = np.array([np.cos(TURN), np.sin(TURN)]); e = UFL+d*4.6
    k = [[*e, ZC], [-11.05, 5.4, ZC-.3], [-10.6, 5.6, 93.6], [-9.3, 4.9, 91.0], [-7.4, 4.5, 88.4], [-4.0, 4.4, 87.4], [0.0, 4.4, 86.8], [5.0, 4.0, 86.6], [8.0, 3.8, 86.5], [9.2, 3.6, 84.0], [9.2, 2.6, 78.0], [9.2, 1.8, 64.5]]
    return spline(k)

# ---- taller cap with the antenna on the inside of its wall, above the hand ----
UP = 3.0                                # taller than cap v6 by this; the 20 mm wide antenna needs it
ANT_Z0 = 92.4                           # lower edge of the antenna, just above the grip's rim
ANT_S = 15.2                            # middle of the antenna, mm along the wall from the -Y end towards -X: away from the USB socket, 4 mm or more from the boards
R_ANT = 12.9                            # radius the antenna lies on

def arc(a, b, r, w):                    # strip w thick along the wall at radius r, from a to b mm (measured at R_ANT) from the -Y end towards -X
    from shapely.ops import substring
    pts = [(r*np.sin(t), -4-r*np.cos(t)) for t in np.radians(np.linspace(90, -90, 361))]
    pts += [(-r*np.cos(t), 4+r*np.sin(t)) for t in np.radians(np.linspace(0, 90, 181))]
    l = LineString(pts); mid = l.project(Point(0, -4-r)); return substring(l, mid+a, mid+b).buffer(w/2, cap_style=2, quad_segs=16)

def exs(p, a, b): return U(*[ex(q, a, b) for q in getattr(p, 'geoms', [p]) if q.area > .05])

def ant7(): return ex(arc(ANT_S-ANT_L/2, ANT_S+ANT_L/2, R_ANT, .3), ANT_Z0, ANT_Z0+ANT_W)

def cap7(old):                          # cap v6 made 3 mm longer just above the grip: lid, button, light pipe and boards all sit 3 mm higher, unchanged
    m, top, cut = cap6(old), LID+UP, 94.0
    m = U(m, ex(pill(15.0).difference(pill(R_CAV)).intersection(box(12, -7, 16, 7)), 92.9, 98.5))      # closes the USB slot; it is cut again higher up
    sec = m.section(plane_origin=[0, 0, cut], plane_normal=[0, 0, 1]).to_2D(to_2D=np.array([[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, -cut], [0, 0, 0, 1.]]))[0]
    m = U(B.intersection([m, ex(pill(40), 0, cut+.01)]), exs(unary_union(sec.polygons_full), cut, cut+UP), B.intersection([m, ex(pill(40), cut-.01, 200)]).apply_translation([0, 0, UP]))
    m = D(m, stadium(USB_W+.6, USB_T+.7, 12, 16, USBZ+UP))
    a, b = ANT_S-ANT_L/2, ANT_S+ANT_L/2; room = pill(R_CAV).difference(pill(R_CAV-1.2))
    m = D(m, ex(arc(a-.6, b+.6, 12.8, .6), ANT_Z0-.2, 94.5),                                   # the antenna's lower edge reaches past the ring over the grip
          exs(room.intersection(box(-9, -20, -4, -9)), 90, top),                               # rear rib on the -Y side stands free of the wall: the antenna goes behind it
          exs(pill(R_CAV).difference(pill(10.6)).intersection(box(-7.2, 9, -4.5, 20)), 90, 107))     # opening in the rear rib on the +Y side for the spare cable
    rib = exs(pill(R_CAV-1.2).difference(pill(R_CAV-2.4)).intersection(box(-8.1, -20, -3.5, -9)), SEAT, top+.5)     # stiffens the free rib, holds the antenna to the wall
    stop = [ex(arc(e, f, R_ANT-.05, .7), 95, top+.5) for e, f in ((a-1.5, a-.5), (b+.5, b+1.5))]          # a small stop at each end shows where the antenna goes
    return U(m, rib, *stop)

def tray12():                           # tray v11 with its pad and backstop 3 mm taller, for cap v7
    return U(tray11(), bx(-5, 3.4, -4.5, 4.5, SEAT-.5, CAN-.2+UP), B.intersection([bx(-12.4, -8.75, -6.6, -3.3, SEAT-.5, XB+.6+UP), ex(pill(12.35), 89, 105)]))

up7 = lambda m: m.copy().apply_translation([0, 0, UP])      # what moves up with the lid

def coax7():                            # leaves the antenna's end near the plug, lies in the pocket at the +Y end and comes back
    d = np.array([np.cos(TURN), np.sin(TURN)]); e = UFL+d*4.6; w = lambda t, r=12.0: [-r*np.cos(t), 4+r*np.sin(t)]
    k = [[-12.05, -4.0, 102.4], [-12.05, 2.0, 102.4], [*w(.35), 102.4], [*w(.8), 102.4], [*w(1.15), 101.8], [*w(1.6, 11.8), 101.4], [*w(1.97, 11.7), 98.3], [*w(1.6, 11.7), 95.3], [*w(1.1, 11.8), 95.0], [*w(.7, 11.9), 94.8], [*w(.35, 12.0), 94.7], [*e, ZC]]
    return spline(k)+[0, 0, UP]

# ---- grip: closed floor, name etched into the side ----
DEPTH, CAPH, MID = 0.6, 11.4, 43.0      # etch depth, height of the capitals, middle of the name

def bez(a, b, c, d): t = np.linspace(0, 1, 30)[:, None]; a, b, c, d = map(np.array, (a, b, c, d)); return LineString((1-t)**3*a+3*(1-t)**2*t*b+3*(1-t)*t*t*c+t**3*d)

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

BEE_S, BEE_LINE = .26, 1.2               # bee: mm per logo unit (about 50 x 23 mm), thinnest line
def bee():
    sys.path.insert(0, os.path.join(HERE, '..', 'controller-s3-led')); import etch_grip
    return etch_grip.bee(BEE_S, BEE_LINE).buffer(.45).buffer(-.45)       # closes gaps too thin to print

def cutters(art):                       # u runs up the grip (+z), v to the left (+y), seen from the -X side
    w = af.translate(art, -(art.bounds[0]+art.bounds[2])/2, 0); shell = ex(pill(15.5).difference(pill(15-DEPTH)), 0, 90)
    cuts = []
    for p in w.geoms:
        m = ex(p.simplify(.01), 0, 9); v = m.vertices.copy(); m.vertices = np.c_[v[:, 2]-17, v[:, 1], v[:, 0]+MID]; m.fix_normals(); cuts.append(B.intersection([m, shell]))
    return cuts

def usb_side(ms):                       # the same cutters on the +X side
    ms = [m.copy() for m in ms]; [m.apply_transform(trimesh.transformations.rotation_matrix(np.pi, [0, 0, 1])) for m in ms]; return ms

RIB0, RIB1 = 12.0, 27.0                 # the two short tray guides: full below RIB0 (just above the tray's feet), top at RIB1
def ramps():                            # cuts their flat tops into slopes, so the tray's feet slide past instead of landing on them
    out, room = [], ex(pill(12.6), 0, 40)
    for s in (1, -1):
        a = ex(Polygon([(3.2, RIB0), (3.3, RIB0), (5.1, RIB1), (5.1, RIB1+.1), (3.2, RIB1+.1)]), 0, 6)                         # side slope, x-z
        v = a.vertices.copy(); a.vertices = np.c_[v[:, 0], s*(11.9+v[:, 2]), v[:, 1]]; a.fix_normals()
        b = ex(Polygon([(11.9, RIB0), (12.0, RIB0), (16.2, RIB1), (16.2, RIB1+.1), (11.9, RIB1+.1)]), 0, 2.05)                  # inner slope, y-z
        v = b.vertices.copy(); b.vertices = np.c_[3.1+v[:, 2], s*v[:, 0], v[:, 1]]; b.fix_normals()
        out += [B.intersection([a, room]), B.intersection([b, room])]
    return out

def grip13(): return D(U(grip_plain(), ex(pill(13.5), 0, 2.4)), *ramps(), *cutters(word()), *usb_side(cutters(bee())))      # name on one flat side, bee on the USB side

NUM_TOP, NUM_SIDE = 6.5, 15.0          # height of the number on the top and on the side opposite the USB socket
def numbered(m, n):                     # etches a controller number into cap v7: top (reads from the same side as the big one) and the flat side opposite the USB socket
    def glyph(h):
        w = word(str(n), ''); w = af.translate(w, -(w.bounds[0]+w.bounds[2])/2, -(w.bounds[1]+w.bounds[3])/2); return af.scale(w, h/CAPH, h/CAPH, origin=(0, 0))
    top = glyph(NUM_TOP)               # printed face down, so the middles of the 4 and the 6 get a 1.2 mm bridge to the rest, like a stencil
    for p in getattr(top, 'geoms', [top]):
        for q in p.interiors: c = Polygon(q).centroid; top = top.difference(box(c.x-.6, -NUM_TOP, c.x+.6, c.y))
    t = af.translate(af.rotate(top, -90, origin=(0, 0)), 0, 11.9)      # up is +X
    a = exs(glyph(NUM_SIDE), 0, 9); v = a.vertices.copy(); a.vertices = np.c_[v[:, 2]-17, -v[:, 0], v[:, 1]+99.5]; a.fix_normals()
    shell = ex(pill(15.5).difference(pill(15-DEPTH)), 84, 115)
    return D(m, exs(t, TOP+UP-DEPTH, TOP+UP+1), B.intersection([a, shell]))

# ---- build, save, check ----
rot = trimesh.transformations.rotation_matrix

def load(name): return trimesh.load(os.path.join(HERE, name))

def cap_up(m):                          # print position (lid down) to wand position
    m = m.copy(); m.apply_transform(rot(np.pi, [1, 0, 0])); m.apply_translation([0, 0, TOP-m.bounds[1][2]]); return m

def grip_plain(): return load('source/grip_v8.5.stl').apply_translation([20, 0, 0])

NUMS = [f'Cap_v7_no{n}' for n in range(1, 7)]
def build():
    c7 = cap7(cap_up(load('source/cap_v6.3.stl')))
    return {'Grip_v13': grip13(), 'Cap_v6': cap6(cap_up(load('source/cap_v6.3.stl'))), 'Button_v4_5mm': button4(5), 'LightPipe_v5': pipe5(),
            'Tray_v11': tray11(),
            'Cap_v7_antenna': c7, 'Tray_v12': tray12(), **{k: numbered(c7, i+1) for i, k in enumerate(NUMS)}}      # taller cap with the antenna in it, and its tray

def flat(n, m):                         # wand position to print position: the cap goes lid down, the tray on its back
    m = m.copy()
    if n.startswith('Cap'): m.apply_transform(rot(np.pi, [1, 0, 0]))
    if n.startswith('Tray'): m.apply_transform(rot(np.pi/2, [0, 1, 0]))
    m.apply_translation([-m.bounds[:, 0].mean(), -m.bounds[:, 1].mean(), -m.bounds[0][2]]); return m

def check(new):
    ok = True
    for n, m in new.items():
        a, b = flat(n, m), load(f'BuzzAir_C3BFF_{n}.stl')
        d = D(a, b).volume+D(b, a).volume; ok &= d < .5 and m.is_watertight
        print(f'{n}: rebuilt {a.volume:.1f} mm3, saved {b.volume:.1f}, difference {d:.3f}')
    I = lambda a, b: sum(B.intersection([q, b]).volume for q in a.split()); mv = lambda m, x=0, z=0: m.copy().apply_translation([x, 0, z])
    bff, xiao, pins = stack()
    bumps = U(*[ex(Point(PINS_X+2.54*i, s*7.75).buffer(1.1), BFF-.1, BFF+1) for i in range(-3, 4) for s in (1, -1)])   # solder on top of the BFF
    inside = dict(bff=bff, xiao=xiao, pins=pins, bumps=bumps, plug=plug(), antenna=ant(), battery=cell(), connector=bplug(), coax=tube(coax(), COAX/2), resistor=resistor())
    v, hi = {}, lambda d, *n: {k: up7(m) if k in n else m for k, m in d.items()}
    sets = {'cap v6': (new, inside, ('Cap_v7_antenna', 'Tray_v12', *NUMS)),
            'cap v7': (hi(new, 'Button_v4_5mm', 'LightPipe_v5'), hi({**inside, 'antenna': ant7(), 'coax': tube(coax7(), COAX/2)}, 'bff', 'xiao', 'pins', 'bumps', 'plug', 'resistor'), ('Cap_v6', 'Tray_v11', *NUMS))}
    for s, (parts, ins, out) in sets.items():      # each cap with its own tray and antenna place
        k = [n for n in parts if n not in out]
        v.update({(s, a, b): I(parts[a], parts[b]) for i, a in enumerate(k) for b in k[i+1:]})
        v.update({(s, a, b): I(ins[a], parts[b]) for a in ins for b in k})
    cap, load_ = new['Cap_v6'], U(new['Tray_v11'], inside['battery'], inside['connector'], inside['antenna'])
    for c, cap in (('v6', cap), ('v7', U(new['Cap_v7_antenna'], ant7()).apply_translation([0, 0, -UP]))): v[f'cap {c}: boards lowered in 2 to 3 mm back, then slid home'] = max([I(mv(p, -x, z), cap) for p in (bff, xiao, pins) for x in (2, 2.5, 3) for z in (-12, -6, -3, -1, 0)]+[I(mv(p, -x), cap) for p in (bff, xiao, pins) for x in (.5, 1, 1.5)])
    v['loaded tray slid into the grip'] = max(I(mv(load_, z=z), new['Grip_v13']) for z in range(0, 91, 6))      # tray v12 is the same below the rim
    ok &= all(0 < D(new['Cap_v7_antenna'], new[k]).volume < 100 and D(new[k], new['Cap_v7_antenna']).volume < .01 for k in NUMS)      # the numbers only take material away
    bad = {p: round(x, 3) for p, x in v.items() if x > .1}       # the cap snaps on with a slight preload
    ok &= not bad; print('overlaps:', bad or 'none')
    print('OK' if ok else 'PROBLEM'); return ok

if __name__ == '__main__':
    if len(sys.argv) != 2: sys.exit(__doc__)
    new = build()
    if sys.argv[1] == 'check': sys.exit(not check(new))
    os.makedirs(sys.argv[1], exist_ok=True)
    for n, m in new.items():
        flat(n, m).export(os.path.join(sys.argv[1], f'BuzzAir_C3BFF_{n}.stl')); print(n, m.is_watertight, m.extents.round(2).tolist())
