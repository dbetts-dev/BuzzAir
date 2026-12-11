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

Case models (STL) and renders: [`mechanical/`](mechanical/README.md)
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
| Charger | XC6802 on the schematic, BAT pads; the wiki gives 380 mA. Unused by BuzzAir |
| LEDs | charge LED only; no LED the firmware can use |
| Buttons | BOOT (GPIO9), RESET |

## Pins

| Pad | D0 | D1 | D2 | D3 | D4 | D5 | D6 | D7 | D8 | D9 | D10 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| GPIO | 2 | 3 | 4 | 5 | 6 | 7 | 21 | 20 | 8 | 9 | 10 |

Also `5V`, `GND`, `3V3`. GPIO2, 8 and 9 are strapping pins. The planned
status light (`docs/roadmap.md`) uses `5V`, `GND` and D10.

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
