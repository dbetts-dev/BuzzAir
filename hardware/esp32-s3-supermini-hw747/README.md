# ESP32-S3 SuperMini HW-747 (production controller board)

Role: production controller core module. ACEIRMC 10-pack,
$35.98/10 ($3.60/board). **Not yet ordered or verified on a real
board** — everything below comes from the listing and the plan until
the arrival checklist in the top-level `README.md` is done.

## Known facts (from listing / plan — unverified)

| | |
| --- | --- |
| Chip | ESP32-S3FH4R2, dual-core 240 MHz, 4 MB flash + 2 MB PSRAM |
| PlatformIO board | `esp32-s3-devkitc-1`, flash 4 MB, PSRAM opi 2 MB |
| Silkscreen (expected) | `Super Mini / ESP32-S3 / HW-747 V0.0.2` |
| USB | USB-C, native USB |
| BOOT button | GPIO0 — press after boot only |
| LED | WS2812 RGB, GPIO48 (if red/green are swapped, it is GRB not RGB) |
| Customer button | GPIO4 + GND |
| Host UART RX (split hub) | GPIO11 (GPIO19/20 are native USB) |
| Battery | B+/B- pads, TP4054 LiPo charger on board |
| Battery sense | **unknown** — no reliable schematic; measure the BAT node, do not guess a pin |
| Antenna | ceramic chip antenna |
| Current (plan estimate) | RX ~88–91 mA; ~4.7 h always-armed on 500 mAh |

## Files

| File | Source | Downloaded |
| --- | --- | --- |
| `datasheets/esp32-s3_datasheet_en.pdf` | https://www.espressif.com/sites/default/files/documentation/esp32-s3_datasheet_en.pdf | Dec 4, 2026 |

Linked, not committed:

- ESP32-S3 Technical Reference Manual:
  https://www.espressif.com/sites/default/files/documentation/esp32-s3_technical_reference_manual_en.pdf
- ESP32-S3 Hardware Design Guidelines:
  https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/

## Wanted

- TP4054 charger datasheet.
- Board schematic (or our own traced one), especially the BAT node,
  any divider to a GPIO, and the power LED.
- Dimension drawing / 3D model for housing fit and light pipe placement.
- Photos of front, back and silkscreen when the first board arrives.
- Measured battery runtime over a show length.
