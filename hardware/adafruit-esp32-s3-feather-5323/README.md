# Adafruit ESP32-S3 Feather w/ STEMMA QT, product 5323 (Hive Bridge)

Role: Hive Bridge, the planned replacement for Brian's Pi (board #10;
#11 is the same part, a spare). Firmware env `hive_bridge`, on the
`hive-bridge-phase1` branch, not on `main` yet; design and phases are
in `docs/hive-bridge.md` on that branch.

## Facts

| | |
| --- | --- |
| Module | ESP32-S3-MINI-1 (N8): dual-core 240 MHz, 8 MB flash, **no PSRAM**, PCB antenna |
| PlatformIO board | `adafruit_feather_esp32s3_nopsram` |
| USB | USB-C, native USB (`239A:8113` in the Arduino variant) |
| Charger | LiPo, charges from USB-C; cell on the 2-pin JST PH jack, 250 mAh or larger |
| Battery gauge | MAX17048, I2C `0x36` (seen on our board) |
| 3.3 V | 500 mA peak |

Product ID confirmed on the bench. The 4 MB + 2 MB PSRAM version is a
different product (5477); the w.FL antenna version is 5885.

## Pins

From the Arduino core's variant file and Adafruit's pinout page.

| Function | GPIO | Used by BuzzAir |
| --- | --- | --- |
| I2C SDA / SCL (also STEMMA QT) | 3 / 4 | OLED; the battery gauge shares the bus |
| I2C and STEMMA QT power enable | 7 (high = on) | on |
| NeoPixel data / power | 33 / 21 (high = on) | yellow while running |
| BOOT button | 0 | press just after power-on to forget Wi-Fi |
| Red LED (D13) | 13 | no |
| TX / RX | 39 / 38 | no |
| SPI SCK / MOSI / MISO | 36 / 35 / 37 | no |
| A0–A5 | 18, 17, 16, 15, 14, 8 | no |
| D5, D6, D9–D12 | 5, 6, 9–12 | no |

The core's variant sets GPIO7 and GPIO21 high before `setup()`.
Holding BOOT while powering on or resetting starts the ROM
bootloader instead of the firmware.

## USB host: check before phase 2

On Adafruit's published schematic both USB-C CC pins have 5.1 k
resistors to ground (a device, not a host), and nothing on the board
makes 5 V for the port from a cell. The XIAO's schematic (BuzzAirHive)
shows the same CC resistors. So a plain USB-C coupler between the two,
as `docs/hive-bridge.md` plans, would likely leave the Hive without
power. Expect to need a host (OTG) adapter or hub that supplies 5 V.
**Read from schematics, not tested on the bench.**

## Schematic revision

The published schematic ("ESP32-S3 8MB Rev C", dated 22/3/22) shows
the older LC709203F gauge. Adafruit changed to the MAX17048 in Feb
2023. As read from that drawing, so **unverified** on our board:
MCP73831 charger with a 5.1 k program resistor (about 200 mA),
AP2112/RT9080 regulator, a second one for STEMMA QT, no ADC pin on the
battery.

## Links

- Product: https://www.adafruit.com/product/5323
- Guide: https://learn.adafruit.com/adafruit-esp32-s3-feather
- Pinout: https://learn.adafruit.com/adafruit-esp32-s3-feather/pinouts
- Schematic, fab print and downloads:
  https://learn.adafruit.com/adafruit-esp32-s3-feather/downloads
- PCB files (CC BY-SA):
  https://github.com/adafruit/Adafruit-Feather-ESP32-S3-PCB
- Arduino pin file:
  https://github.com/espressif/arduino-esp32/blob/master/variants/adafruit_feather_esp32s3_nopsram/pins_arduino.h
- Module datasheet:
  https://cdn-shop.adafruit.com/product-files/5323/ESP32_S3_MINI-1_1U_Datasheet__EN_v0.6.pdf
- MCP73831 charger datasheet:
  https://ww1.microchip.com/downloads/en/DeviceDoc/MCP73831-Family-Data-Sheet-DS20001984H.pdf
- MAX17048 product page (**not opened**: the site did not answer):
  https://www.analog.com/en/products/max17048.html
