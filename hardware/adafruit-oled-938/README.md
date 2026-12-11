# Adafruit 1.3" 128x64 monochrome OLED, STEMMA QT, product 938 (Hive Bridge)

Role: Hive Bridge's status screen, on the Feather's STEMMA QT
connector (JST SH 4-pin cable, sold separately).

## Facts

| | |
| --- | --- |
| Controller | **SSD1306** (the first build assumed SH1107; the screen stayed dark) |
| Pixels | 128 x 64, white; active area 29.4 x 14.7 mm |
| I2C address | `0x3D` as shipped (what we use); `0x3C` by jumper |
| Power | 3–5 V in, onboard 3.3 V regulator and level shifters; about 25–40 mA, depending on lit pixels |
| Reset | automatic on board; no reset pin needed |
| Board | 35.6 x 33 x 6.2 mm; mounting holes 30.5 x 28 mm, 2.5 mm |
| Libraries | Adafruit SSD1306 and Adafruit GFX |

## Connections

| Connector | Pins |
| --- | --- |
| STEMMA QT (two, wired together) | GND, V+, SDA, SCL |
| 8-pin header | SDA, SCL, DC/SA0, RST, CS, 3V3, VCC, GND (unused) |

In firmware: `Adafruit_SSD1306(128, 64, &Wire, -1)`,
`begin(SSD1306_SWITCHCAPVCC, 0x3D)`. Wait about 250 ms after power-on:
the panel ignores I2C until then. `begin()` succeeds with no panel, so
check for an I2C acknowledge.

## Links

- Product: https://www.adafruit.com/product/938
- Guide: https://learn.adafruit.com/monochrome-oled-breakouts
- Schematic, fab print and downloads:
  https://learn.adafruit.com/monochrome-oled-breakouts/downloads
- PCB files (CC BY-SA):
  https://github.com/adafruit/Adafruit-1.3inch-128x64-Mono-OLED-PCB
- SSD1306 datasheet: https://www.adafruit.com/datasheets/SSD1306.pdf
- Panel datasheet (UG-2864HSWEG01, the part on the published
  schematic): https://www.adafruit.com/datasheets/UG-2864HSWEG01.pdf
