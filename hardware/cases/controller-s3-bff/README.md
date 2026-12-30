# Controller case 3: S3 SuperMini + IoT Button BFF

The [C3 + BFF case](../controller-c3-bff/) for the ESP32-S3 SuperMini. The
S3 hangs under an Adafruit IoT Button BFF (#5666) in the cap, back to back,
with USB-C out of the side. Grip, button and light pipe are the C3 ones; the
cap and the tray are new. 30 x 38 x 113 mm, plus 5 mm of button. Open
`viewer.html` in a browser to turn it, cut it in half or pull it apart.

![Assembled, pulled apart and cut in half](render.png)

**Status: v1, not printed yet.** The S3's sizes come from the listing photo
and three heights are guesses (below). Measure a board before printing.

## The stack

The BFF fits the S3 pin for pin. Start at the USB end and use the S3's first
seven pins on each side; the last two (GPIO6, 7 and 8, 9) stay empty.

| BFF | XIAO C3 | S3 SuperMini |
| --- | --- | --- |
| Button (A2) | GPIO4 | GPIO1 |
| NeoPixel (A3) | GPIO5 | GPIO2 |
| 5V, GND, 3V3 | same place | same place |

Current firmware does not use GPIO1 and GPIO2 for these; it needs its own
build. The S3 has its antenna and battery sensing on board, so there is no
antenna, cable or resistor to fit.

## Print these

Bambu A1, 0.4 mm nozzle, 0.2 mm gap between brim and part.

| File | Part | Material |
| --- | --- | --- |
| `BuzzAir_S3BFF_Cap_v1.stl` | Cap, lid down, no supports | PLA |
| `BuzzAir_S3BFF_Tray_v1.stl` | Tray, on its back, no brim, supports only at the board end | PLA |
| `../controller-c3-bff/BuzzAir_C3BFF_Grip_v13.stl` | Grip | PLA |
| `../controller-c3-bff/BuzzAir_C3BFF_Button_v4_5mm.stl` | Button | PLA |
| `../controller-c3-bff/BuzzAir_C3BFF_LightPipe_v5.stl` | Light pipe | clear PETG |

## Putting it together

1. Solder the battery wires to B+ and B- on the back of the S3 first: the
   BFF covers them. Lead them between the pin rows and out at one of the
   free rear corners. Then solder the BFF on, USB ends together. The LED end
   of the BFF goes to the S3's USB end.
2. Cap upside down: light pipe, then button.
3. Lower the boards in, shifted about 1 mm away from the USB opening, then
   forward for the last 5 mm. They go straight down; the wires go through
   the open side of the tray.
4. Battery and plug in the tray, tray in the grip, cap on.

BOOT and RESET are out of reach with the cap on.

## Sizes it is built around

| What | mm | From |
| --- | --- | --- |
| S3 board | 23.55 x 17.76 | photo, pin pitch as scale |
| USB socket past the board | 1.68 | photo |
| S3 back to far side of the USB shell | 4.4 | guess |
| Board thickness, chip height | 1.2, 0.9 | guess |

There is 0.35 mm around the board, 0.35 mm above and below the USB socket
and 0.2 mm between the tray and the chip.

What differs from the C3 cap: the boards sit 0.6 mm further to the USB side,
which centres the longer S3; the cap is 1 mm taller than cap v6, so untrimmed
pins clear the grip; grooves inside let the S3 pass; the rear posts are
narrower for the battery wires. The USB socket ends 1.5 mm inside the wall, so
the opening is 13.2 x 7.4 mm and takes the plug's body. Just below the socket
it is open to the inside.

## Changing it

`build_case.py` holds the sizes near the top and takes the rest from the C3
script. `python build_case.py check` compares the parts with the saved STLs,
tests that nothing overlaps and that the soldered boards can get into the cap.
