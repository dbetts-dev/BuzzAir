# Adafruit INA228 power monitor, product 5832 (AirMeter)

Role: the current sensor in the AirMeter (power meter, board #17), in
the controller's battery lead. See `docs/power-meter.md`; the case is
`hardware/cases/airmeter/`.

## Facts

| | |
| --- | --- |
| Chip | TI INA228, 20-bit, I2C `0x40` (A0/A1 jumpers on the back) |
| Shunt | R1, 15 mΩ, 2 W |
| Board | 1.00 x 0.80 in (25.4 x 20.32 mm), fab print in `mechanical/` |
| Mounting holes | two, 0.10 in in from the corners on the terminal-block edge, 0.80 in apart |
| Terminal block | X1, 3.5 mm, 3 pins on the top edge: 1 VIN−, 2 VBUS, 3 VIN+; top 8.6 mm above the PCB (measured Dec 16) |
| STEMMA QT | two, on the short edges (wired in parallel: GND, V+, SDA, SCL) |
| Header JP2 (8) | 1 VCC, 2 GND, 3 SCL, 4 SDA, 5 VBUS, 6 VIN−, 7 VIN+, 8 ALERT |
| VBUS jumper | SJ1 on the back: closed joins VBUS to VIN+ (high-side voltage reading); open by default |
| Power | 3–5.5 V (VCC), green ON LED |

On #17 no header pins are fitted (nothing sticks out underneath).

## Source

Fab print and schematic (Rev C, 9/25/2023) are Adafruit's, from the
product's Learn guide ("Adafruit INA228 I2C Power Monitor",
learn.adafruit.com), shared by Adafruit under CC BY-SA. Kept here for
reference with that attribution.
