# ESP32-C3 SuperMini HW-466AB (bench prototype)

Role: bench prototype for controllers and the hub. Boards 23, 24, 25
(MACs in `docs/handover.md`), from a 4-pack, 1 spare. USB-powered,
no battery.

## Known facts (verified on our boards unless noted)

| | |
| --- | --- |
| Chip | ESP32-C3FH4, single-core RISC-V 160 MHz, 4 MB in-package flash |
| PlatformIO board | `esp32-c3-devkitm-1` |
| USB | USB-C, native USB-Serial/JTAG (`303A:1001`), no USB-serial chip |
| BOOT button | GPIO9, active-low, strapping pin — press after boot only |
| LED | blue, GPIO8, active-low (no RGB) |
| Customer button | GPIO4 + GND |
| Host UART RX (split hub) | GPIO20 |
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

## Wanted

- Board schematic and dimension drawing (none from the seller yet).
- Photos of front, back and silkscreen of one of our boards.
