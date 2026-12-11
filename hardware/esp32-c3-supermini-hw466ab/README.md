# ESP32-C3 SuperMini HW-466AB (bench prototype)

Role: bench controllers. Boards 23–26, the whole 4-pack, now
controllers `"11"`–`"14"` (MACs in `docs/operations.md`; board 24 was
BuzzAirHive Dec 4–5). USB-powered, no battery.

## Known facts (verified on our boards unless noted)

| | |
| --- | --- |
| Chip | ESP32-C3FH4, single-core RISC-V 160 MHz, 4 MB in-package flash |
| PlatformIO board | `esp32-c3-devkitm-1` |
| USB | USB-C, native USB-Serial/JTAG (`303A:1001`), no USB-serial chip |
| BOOT button | GPIO9, active-low, strapping pin — press after boot only |
| LED | blue, GPIO8, active-low (no RGB) |
| Customer button | GPIO4 + GND |
| Power | USB-C 5 V only; no battery pads, no charger |
| Antenna | ceramic chip antenna |

## Files

| File | Source | Downloaded |
| --- | --- | --- |
| `datasheets/esp32-c3_datasheet_en.pdf` | https://www.espressif.com/sites/default/files/documentation/esp32-c3_datasheet_en.pdf | Dec 4, 2026 |

Linked, not committed:

- ESP32-C3 Technical Reference Manual:
  https://www.espressif.com/sites/default/files/documentation/esp32-c3_technical_reference_manual_en.pdf
- ESP32-C3 Hardware Design Guidelines:
  https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32c3/

- Product page of the generic design (Nologo), with pinout, dimension
  and schematic images; **not checked against our boards**, and its
  schematic image was not reviewed:
  https://www.nologo.tech/product/esp32/esp32c3/esp32c3supermini/esp32C3SuperMini.html

## Wanted

- A schematic and dimension drawing for our boards (none from the
  seller).
- Photos of front, back and silkscreen of one of our boards.
