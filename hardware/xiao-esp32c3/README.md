# Seeed Studio XIAO ESP32-C3 (BuzzAirHive)

Role: BuzzAirHive and its spare. Firmware env `buzzair_hive`; USB and
radio only, no GPIOs, USB-powered by the Pi (or the laptop).

## Our boards

| Board | Antenna | Role |
| --- | --- | --- |
| 13 | external, A-01 | BuzzAirHive |
| 14 | external, whip | spare Hive, kept unplugged |
| 15 | not recorded | candidate in `docs/roadmap.md`; runs something else today |

MACs and ports: `docs/operations.md`. Never power two Hives at once.

## Enclosure

Case models (STL) and renders: [`../cases/hive/`](../cases/hive/README.md)
— current design is a dual back-to-back unit (v4) housing two of
these boards sharing one printed shell.

## Facts

From Seeed's wiki and v1.3 schematic; our boards' revision is not
recorded.

| | |
| --- | --- |
| Chip | ESP32-C3FH4, single-core RISC-V 160 MHz, 4 MB flash |
| PlatformIO board | `esp32-c3-devkitm-1` (generic; works as built) |
| USB | USB-C, native USB-Serial/JTAG |
| Antenna | U.FL connector only, no onboard antenna; connect one before using the radio |
| Regulator | TLV75733, 3.3 V (700 mA on the schematic) |
| Charger | XC6802 on the schematic, BAT pads; the wiki gives 380 mA. Charges the controller cell |
| LEDs | charge LED only; no LED the firmware can use |
| Buttons | BOOT (GPIO9), RESET |

## Pins

| Pad | D0 | D1 | D2 | D3 | D4 | D5 | D6 | D7 | D8 | D9 | D10 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| GPIO | 2 | 3 | 4 | 5 | 6 | 7 | 21 | 20 | 8 | 9 | 10 |

Also `5V`, `GND`, `3V3`. GPIO2, 8 and 9 are strapping pins. The planned
status light (`docs/roadmap.md`) uses `5V`, `GND` and D10.

## Controller use and battery sense

Board #14 also runs as a controller (env `controller`, id 10); the XIAO
C3 is the likely production controller (Dec 19). Game button on D2
(GPIO4) + GND, BOOT works too.

The board has no battery sense. Fit a divider (fw 1.9.2 reads it):

- R1 220k (or 200k) from the **BAT+** pad (back) to **D1** (GPIO3, A1).
- R2, same value, from D1 to the **BAT−** pad (or GND).
- Optional 100 nF from D1 to BAT−, close to D1.
- Sleeve the legs; don't use A0/GPIO2 (strapping pin) or D2 (button).

D1 then reads half the cell (2.10 V full, 1.68 V at the 3.35 V
cut-off) and the divider draws about 10 µA. The firmware checks for the
divider at boot with the pin's pull-down (`[batt] C3 divider on GPIO3`
on serial); without it, battery reads as not present. With it, the C3
gets the same low-battery sleep as the S3 and C5 (3.35 V for 60 s).
On USB it reads the charger's ~4.2 V.

![battery sense wiring](photos/battery-sense-wiring.png)

## Links

- Wiki: https://wiki.seeedstudio.com/XIAO_ESP32C3_Getting_Started/
- Schematic, v1.3 (marked CC BY-SA 4.0):
  https://files.seeedstudio.com/wiki/XIAO_WiFi/Resources/XIAO_ESP32C3_v1.3_SCH_260116.pdf
- KiCad project:
  https://files.seeedstudio.com/wiki/XIAO_WiFi/Resources/XIAO_ESP32C3_v1.3_KiCad_260116.zip
- Pinout sheet:
  https://files.seeedstudio.com/wiki/XIAO_WiFi/Resources/XIAO-ESP32C3-pinout_sheet.xlsx
- 3D model: https://grabcad.com/library/seeed-studio-xiao-esp32-c3-1
- Chip datasheet: in `../esp32-c3-supermini-hw466ab/datasheets/`
