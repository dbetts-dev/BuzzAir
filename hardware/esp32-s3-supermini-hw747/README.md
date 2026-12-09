# ESP32-S3 SuperMini HW-747 (production controller board)

Role: production controller core module.

## Order

| | |
| --- | --- |
| Ordered | Dec 4, 2026, Amazon, 1× 10-pack |
| Listing | "10PCS ESP32 S3 mini Development Board USB-C, ESP32-S3 Supermini … ESP32-S3FH4R2", brand **DWEII** |
| Price | $35.99 / 10 = $3.60/board |
| Status | arrived Dec 5, 2026; all 10 work, boards 30–39 = controllers `"1"`–`"10"` |

This is a different seller from the ACEIRMC 10-pack in the original
plan; same board family, same price. 10 boards covers the pilot; a
16–20 controller fleet needs a second pack (checklist for new boards:
`hardware/README.md`).

## Verified on our boards (Dec 5–7, 2026)

- Boots as an ESP32-S3 with 4 MB flash and quad PSRAM; flash images
  must use `dio` mode (a `qio` header boot-loops it).
- MAC from eFuse; native USB `303A:1001`, USB serial number = MAC.
- WS2812 on GPIO48 is GRB order. BOOT on GPIO0 works.
- Shipped firmware boot-loops until flashed.
- Two MAC families in one pack: `90:DA:72…` (8 boards) and
  `D4:05:92…` (2). The `90:DA` boards lost broadcast HELLOs on a
  crowded USB hub (fixed in fw 0.7.1 by sending them unicast; cause
  unknown).
- Not yet checked: the back silkscreen (`HW-747` or not), the `BAT`
  pad, the charger, battery runtime.

Listing photos: `photos/listing-dweii-10pack.png`,
`photos/listing-dweii-front-back.png`.

### What the listing photos show

- Chip marking `ESP32-S3 FH4R2`.
- Back silkscreen `Super Mini / ESP32-S3` — **no `HW-747` marking
  visible** in the photo. Record what the real board says and rename
  this folder if it is a different variant.
- B+ / B- pads on the back by the USB-C connector.
- Small SOT-23 part marked `LTH7` near the RESET button — the usual
  marking for a 4054-type single-cell LiPo charger, consistent with
  the TP4054 in the plan.
- An RGB LED next to the `48` label (WS2812 on GPIO48, as expected).
- Edge pins: left `TX, RX, 1–7`; right `5V, GND, 3V3, 13–8`. Labels
  `48` and `BAT` at the USB end. **`BAT` may be a battery pad or a
  battery-sense point — check it with a meter; it could settle the
  battery-sense question.**
- Extra inner pads on the back: `34 33 21 18 17 16 15 14`,
  `38 37 36 35`, `48 47 46 45 42 41 40 39`.
- GPIO4 (customer button) and GPIO11 are on the edge pins.
- Red ceramic antenna marked `C3` (not a chip marking).

## Specs (from listing / plan; see "Verified" above)

| | |
| --- | --- |
| Chip | ESP32-S3FH4R2, dual-core 240 MHz, 4 MB flash + 2 MB PSRAM |
| PlatformIO board | `esp32-s3-devkitc-1`, flash 4 MB, PSRAM quad (`qio_qspi`) 2 MB |
| Silkscreen (expected) | `Super Mini / ESP32-S3 / HW-747 V0.0.2` |
| USB | USB-C, native USB |
| BOOT button | GPIO0 — press after boot only |
| LED | WS2812 RGB, GPIO48, GRB pixel order (checked Dec 5, 2026 on a DWEII board) |
| Customer button | GPIO4 + GND |
| Battery | B+/B- pads, TP4054 LiPo charger on board |
| Battery sense | **unknown** — no reliable schematic; measure the BAT node, do not guess a pin |
| Antenna | ceramic chip antenna |
| Current (plan estimate) | RX ~88–91 mA; ~6.6 h always-armed on 700 mAh |

## Power: indicators and battery monitoring

| Indicator | What it tells you |
| --- | --- |
| Red power LED | The board has 3.3 V (USB, or battery with the switch on). Nothing about charge level |
| Charge LED (4054-type charger) | Usually lit while charging, off when full (not yet confirmed on our boards). Firmware cannot read it |
| RGB LED (GPIO48) | Whatever the firmware shows; nothing about power yet |

The power switch is in series with B+, so it must be **on to charge**.

To add battery monitoring (planned, not yet fitted; no firmware yet):

| Reading | Wiring | Gives |
| --- | --- | --- |
| Battery voltage | Two 100 kΩ in series from B+ (board side of the switch) to GND, midpoint to **GPIO1**; 100 nF from GPIO1 to GND | `battery_mv` within about 2–3 %. About 20 µA, none with the switch off |
| On charger | Two 100 kΩ from the **5V** pin to GND, midpoint to **GPIO2** | Plugged into any charger or computer |

Together: on the charger below about 4.15 V = charging, at 4.15 V or
more = full, off the charger = on battery. No wire to the charge LED
is needed. The `BAT` label is still unchecked: use B+, or meter `BAT`
first.

![Back of the board: GPIO1, GPIO2, 5V, GND and B+ marked](photos/pinout-s3-back.png)

Marked on the seller's photo; check the printed numbers on the real
board before soldering.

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
- Photos of front, back and silkscreen of one of our boards.
- Measured battery runtime over a show length.
