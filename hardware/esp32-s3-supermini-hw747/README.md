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
- Battery runtime on #30: 5.25 h (Dec 10,
  `docs/test-reports/2026-12-10-battery.md`).
- Not yet checked: the back silkscreen (`HW-747` or not), the `BAT`
  pad, the charger current.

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
| Battery sense | GPIO3, 5 V rail through a divider (below) |
| Antenna | ceramic chip antenna |
| Current (plan estimate) | RX ~88–91 mA; ~6.6 h always-armed on 700 mAh |

## Pins and power path

From the published schematic (another seller's, see below), so
**unverified** on ours.

| Where | Pins |
| --- | --- |
| Edge, one side | GPIO7 down to GPIO1, RX (44), TX (43) |
| Edge, other side | GPIO8–13, `3V3`, `GND`, `5V` |
| Back pads | `B+`, `B-`, GPIO14–18, 21, 33–42, 45–48 |

BuzzAir uses GPIO0 (BOOT), 3 (rail sense), 4 (customer button) and 48
(LED).

| Part | Wiring |
| --- | --- |
| Regulator | ME6217C33 3.3 V, fed from the `5V` rail |
| Cell to rail | BAT60B Schottky diode, `B+` to `5V` |
| Charger | TP4054 from the `5V` rail to `B+`; program resistor 10 k (100 mA) |
| Antenna | chip antenna, labeled `ANT-C3` on the schematic too |

**Do not bridge `BOOST` without checking.** On this schematic it puts
1.5 k in parallel with the 10 k, which by the TP4054's formula is about
**770 mA**, not the 300 mA that `docs/decisions.md` and
`docs/operations.md` assume. That is over 1C for a 700 mAh cell.

On #30 the loss from `B+` to `5V` measured about 0.8 V (Dec 10), much
more than a Schottky diode should drop; cause unknown, one board only.

## Power: indicators and battery monitoring

From the [published SuperMini schematic](https://www.nologo.tech/product/esp32/esp32s3/esp32s3supermini/esp32S3SuperMini.html)
(another seller's board; LED behavior matches what we see on ours).
There is no power LED.

| LED | Wired to | Meaning |
| --- | --- | --- |
| Blue | Charger (TP4054) `CHRG` pin, powered from USB | Lit while charging; off when full or without USB. Flickers with USB and no cell (seen on ours). Firmware cannot read it |
| Red | **GPIO48**, with the RGB LED's data line | Not a status light: it flickers when the firmware sends colors (seen on ours) |
| RGB (WS2812) | GPIO48 | Whatever the firmware shows |

The power switch is in series with B+, so it must be **on to charge**.

**Battery sense needs no added parts** (fw 0.13.0). The board has two
100 kΩ resistors from the 5V rail to **GPIO3**, and the cell feeds
that rail through a Schottky diode:

| Rail | Meaning | `battery_mv` |
| --- | --- | --- |
| 4500 mV or more | On USB | `null` |
| Below that | On the cell | rail + 250 mV (diode drop) |

Checked Dec 9: board #31 on USB reads a 5032 mV rail. Checked Dec 10
on a cell: #30's `battery_mv` is about 0.7 V below the meter, so the
250 mV figure is too small for that board. A second board is not yet
checked.
Plugged into a computer, the firmware prints `[power] rail=… mV` every
5 s. Don't use GPIO3 for anything else.

## Files

| File | Source | Downloaded |
| --- | --- | --- |
| `datasheets/esp32-s3_datasheet_en.pdf` | https://www.espressif.com/sites/default/files/documentation/esp32-s3_datasheet_en.pdf | Dec 4, 2026 |

Linked, not committed:

- ESP32-S3 Technical Reference Manual:
  https://www.espressif.com/sites/default/files/documentation/esp32-s3_technical_reference_manual_en.pdf
- ESP32-S3 Hardware Design Guidelines:
  https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/

- Nologo's product page and schematic (the source for the above):
  https://www.nologo.tech/product/esp32/esp32s3/esp32s3supermini/esp32S3SuperMini.html
- TP4054 charger datasheet (distributor copy):
  https://mm.digikey.com/Volume0/opasdata/d220001/medias/docus/6128/TP4054-5272.pdf

## Interim housing

Fleet modules are currently boxed in an off-the-shelf i-BoxIt case
(solid bottom, 3-wire-hole variant) while the custom grip-button
controller housing is in progress — see
`mechanical/interim-standalone-case/README.md`.

## Wanted

- A schematic of our DWEII board (or our own traced one), especially
  the real path from `B+` to `5V`.
- Dimension drawing / 3D model for housing fit and light pipe placement.
- Photos of front, back and silkscreen of one of our boards.
