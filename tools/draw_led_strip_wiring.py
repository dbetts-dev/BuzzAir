"""Draw the controller LED strip wiring on the board photos.

  python tools/draw_led_strip_wiring.py s3 <listing photo> out.png
  python tools/draw_led_strip_wiring.py c3 <Seeed back pinout png> out.png

s3: hardware/esp32-s3-supermini-hw747/photos/listing-dweii-front-back.png
c3: https://files.seeedstudio.com/wiki/XIAO_WiFi/XIAO_ESP32-C3_back_pinout.png
Needs Pillow and the Inter font (apt install fonts-inter).
"""
import sys

from PIL import Image, ImageDraw, ImageFont

W, H = 2000, 1890
RED, BLACK, GREEN, PURPLE = "#dc2626", "#111827", "#15963c", "#7c3aed"
INK, SOFT, RING = "#1f2937", "#6b7280", "#facc15"

kind, src, out = sys.argv[1:4]
img = Image.new("RGB", (W, H), "white")
d = ImageDraw.Draw(img)


def font(size, bold=False):
    return ImageFont.truetype(
        "/usr/share/fonts/opentype/inter/Inter-%s.otf" % ("Bold" if bold else "Regular"), size)


def text(x, y, s, size=24, bold=False, fill=INK, anchor="la"):
    d.text((x, y), s, font=font(size, bold), fill=fill, anchor=anchor)


def wire(color, *pts):
    """White edge first, so a wire that crosses another reads as going over."""
    for width, c in ((17, "white"), (8, color)):
        d.line(pts, fill=c, width=width, joint="curve")


def dot(x, y, color):
    d.ellipse((x - 11, y - 11, x + 11, y + 11), fill=color, outline="white", width=2)


def ring(x, y):
    d.ellipse((x - 27, y - 27, x + 27, y + 27), outline=RING, width=7)


def resistor(x, y, label, vertical=False, lx=0, ly=0, anchor="ma"):
    w, h = (28, 86) if vertical else (86, 28)
    d.rounded_rectangle((x - w // 2, y - h // 2, x + w // 2, y + h // 2), 10,
                        fill="#e7cfa0", outline="#6b4f1d", width=3)
    text(x + lx, y + ly, label, 25, True, anchor=anchor)


# --- Board photo and pads -------------------------------------------------
photo = Image.open(src).convert("RGBA")
flat = Image.new("RGBA", photo.size, "white")
flat.alpha_composite(photo)
photo = flat.convert("RGB")
OX, OY = 170, 235
if kind == "s3":
    title = "Controller LED strip: ESP32-S3 SuperMini"
    box, scale = (650, 850, 1045, 1385), 1.6
    at = lambda x, y: (round(OX + x * 0.8), round(OY + y * 0.8))  # from a 2x crop
    bat, gnd, data, enable = at(313, 157), at(77, 257), at(710, 778), at(710, 878)
    names = ("B+ pad", "GND", "GPIO5", "GPIO6")
else:
    title = "Controller LED strip: XIAO ESP32-C3"
    u = photo.size[0] / 1600
    box, scale = tuple(round(v * u) for v in (683, 203, 914, 492)), 2.9 / u
    at = lambda x, y: (round(OX + (x - 683) * 2.9), round(OY + (y - 203) * 2.9))
    bat, gnd, data, enable = at(853, 355), at(701, 295), at(896, 359), at(701, 359)
    names = ("BAT+ pad", "GND", "D3 (GPIO5)", "D10 (GPIO10)")
part = photo.crop(box)
part = part.resize((round(part.width * scale), round(part.height * scale)), Image.LANCZOS)
img.paste(part, (OX, OY))
edge = OX + part.width

text(W // 2, 38, title, 50, True, anchor="ma")
text(W // 2, 106, "14 x WS2812B, powered from the cell.  Board seen from the BACK, USB-C at the top.",
     28, fill=SOFT, anchor="ma")

# --- Strip ------------------------------------------------------------------
SX, SY = 700, 1300
d.rounded_rectangle((SX, SY, 1920, SY + 190), 10, fill="#f8fafc", outline="#94a3b8", width=3)
rows = {"+5V": SY + 35, "DIN": SY + 95, "GND": SY + 155}
for name, y in rows.items():
    d.rectangle((SX, y - 17, SX + 40, y + 17), fill="#c98f4e")
    text(SX + 50, y, name, 24, True, anchor="lm")
for i in range(14):
    x = 830 + i * 77
    d.rectangle((x, SY + 65, x + 56, SY + 125), fill="white", outline="#475569", width=3)
    d.ellipse((x + 9, SY + 76, x + 47, SY + 114), fill="#fde68a", outline="#d6b34a", width=2)
d.line((1000, SY + 155, 1500, SY + 155), fill=SOFT, width=4)
d.polygon([(1500, SY + 145), (1500, SY + 165), (1524, SY + 155)], fill=SOFT)
text(1540, SY + 155, "arrows point away from the board", 22, fill=SOFT, anchor="lm")

# --- Wires ------------------------------------------------------------------
S, G, D_ = (1200, 440), (1300, 440), (1250, 640)     # P-MOSFET pins
E, B, C = (1530, 800), (1580, 800), (1630, 800)      # NPN pins
BUS = 1185       # ground run
RUN = 1240       # switched + run
BASE_Y = 1115 if kind == "c3" else enable[1]
left = 95

# GND: pad to strip, and the transistor's emitter to the same ground
wire(BLACK, gnd, (left, gnd[1]), (left, rows["GND"]), (SX + 20, rows["GND"]))
wire(BLACK, E, (E[0], BUS), (left, BUS))
# Base drive
if kind == "s3":
    wire(PURPLE, enable, (B[0], BASE_Y), B)
else:
    wire(PURPLE, enable, (left + 38, enable[1]), (left + 38, BASE_Y), (B[0], BASE_Y), B)
wire(PURPLE, (1370, BASE_Y), (1370, BUS)) if kind == "s3" else \
    wire(PURPLE, (B[0], 960), (1760, 960))
if kind == "c3":
    wire(BLACK, (1760, 960), (1880, 960))
# Cell + to the MOSFET source
if kind == "s3":
    wire(RED, bat, (bat[0], 195), (S[0], 195), S)
else:
    mid = (at(896, 327)[1] + data[1]) // 2
    wire(RED, bat, (bat[0] + 42, bat[1]), (bat[0] + 42, mid), (900, mid), (900, 195), (S[0], 195), S)
# Gate, its pull-up, and the NPN's collector
wire("#ea7a0c", G, (G[0], 375), (1760, 375), (1760, 860), (C[0], 860), C)
wire(RED, (S[0], 290), (1370, 290))
wire("#ea7a0c", (1370, 290), (1560, 290), (1560, 375))
# Switched +
wire(RED, D_, (D_[0], RUN), (470, RUN), (470, rows["+5V"]), (SX + 20, rows["+5V"]))
# Data
wire(GREEN, data, (985, data[1]), (985, 1070), (610, 1070), (610, rows["DIN"]), (SX + 20, rows["DIN"]))
# Capacitor: on the cell side of Q1, so switching the strip on does not
# charge it in one gulp and pull the cell down.
CX, CY = 1880, 290
wire(RED, (S[0], 195), (CX, 195), (CX, CY - 24))
wire(BLACK, (CX, CY + 24), (CX, BUS), (E[0], BUS))
d.rounded_rectangle((CX - 38, CY - 28, CX + 38, CY + 28), 8, fill="#1e3a8a", outline=INK, width=2)
d.rectangle((CX - 36, CY + 14, CX + 36, CY + 26), fill="#cbd5e1")
text(CX, CY - 7, "C1", 24, True, "white", "mm")
text(CX - 50, CY - 18, "C1  100-470 uF", 25, True, anchor="rm")
text(CX - 50, CY + 14, "stripe to GND", 22, fill=SOFT, anchor="rm")

for x, y, c in ((left, BUS, BLACK), (S[0], 290, RED), (1560, 375, "#ea7a0c"),
                (S[0], 195, RED), (E[0], BUS, BLACK)):
    dot(x, y, c)
if kind == "s3":
    dot(1370, BASE_Y, PURPLE)
    dot(1370, BUS, BLACK)
else:
    dot(B[0], 960, PURPLE)
    dot(CX, 960, BLACK)
for p in (bat, gnd, data, enable):
    ring(*p)

# --- Parts ------------------------------------------------------------------
for (x, y), up in ((S, True), (G, True), (D_, False)):
    d.rectangle((x - 13, y - (0 if up else 50), x + 13, y + (50 if up else 0)), fill="#9ca3af")
d.rounded_rectangle((1160, 485, 1340, 595), 10, fill="#374151")
text(1250, 524, "Q1", 28, True, "white", "mm")
text(1250, 562, "AO3401A", 24, False, "white", "mm")
text(1185, 452, "S", 26, True, anchor="rm")
text(1322, 452, "G", 26, True, anchor="lm")
text(1272, 624, "D", 26, True, anchor="lm")
text(1140, 526, "P-MOSFET", 24, fill=SOFT, anchor="rm")
text(1140, 556, "(top view)", 22, fill=SOFT, anchor="rm")

for (x, y), n in ((E, "E"), (B, "B"), (C, "C")):
    d.line((x, 740, x, y + 4), fill="#9ca3af", width=9)
    text(x - 9, 772, n, 22, True, anchor="rm")
d.rounded_rectangle((1500, 640, 1660, 745), 14, fill="#374151")
text(1580, 676, "Q2", 28, True, "white", "mm")
text(1580, 714, "2N3904", 24, False, "white", "mm")
text(1580, 608, "flat side toward you", 22, fill=SOFT, anchor="mm")

resistor(1380, 290, "R1  100k", ly=-56)
if kind == "s3":
    resistor(1130, BASE_Y, "R2  10k", ly=-56)
    resistor(1370, 1055, "R3  100k", True, 26, 0, "lm")
else:
    resistor(1130, BASE_Y, "R2  10k", ly=-56)
    resistor(1730, 960, "R3  100k", ly=-56)
resistor(900, 1070, "R4  330", ly=-54)


def tag(x, y, s, color, anchor="lm"):
    f = font(25, True)
    a, b_, c, e = d.textbbox((x, y), s, font=f, anchor=anchor)
    d.rounded_rectangle((a - 12, b_ - 9, c + 12, e + 9), 8, fill=color)
    d.text((x, y), s, font=f, fill="white", anchor=anchor)


tag(edge + 34, data[1] - (42 if kind == "s3" else -44), names[2] + "  data", GREEN)
if kind == "s3":
    tag(edge + 34, enable[1] + 46, names[3] + "  strip power", PURPLE)
    tag(bat[0] + 30, 195, names[0] + "  (board side of the power switch)", RED)
else:
    tag(left + 60, BASE_Y, names[3] + "  strip power", PURPLE)
    tag(930, 195, names[0], RED)
tag(28, gnd[1] - 48, names[1], BLACK)
text(1230, RUN + 14, "switched +", 23, True, RED, "ra")

# --- Notes ------------------------------------------------------------------
notes = [
    "Q1 cuts the strip's power when it is dark; Q2 drives Q1. High on %s = strip on." % names[3],
    "To try it without Q1, Q2, R1, R2, R3: run %s straight to the strip's +5V pad. The strip then" % names[0],
    "   draws an estimated 8-14 mA even when dark, so unplug it when you are done. Keep C1 either way.",
    "Solder to the strip's input end (DIN). Go by the pad labels, not wire colors.",
    ("Leave GPIO4 + GND for the game button. Don't use GPIO3 (battery reading) or feed the strip from 3V3 or 5V."
     if kind == "s3" else
     "The cell's own wires stay on BAT+ and BAT-. D2 is the game button; D1 is kept for battery sense."),
]
y = 1602
for n in notes:
    if not n.startswith(" "):
        d.ellipse((84, y + 11, 96, y + 23), fill=INK)
    text(112, y, n.strip(), 28)
    y += 46
text(84, 1848, "Pad positions are from the seller's picture: check them against the labels on your board. "
     "Not yet built or measured.", 23, fill=SOFT)
img.save(out)
