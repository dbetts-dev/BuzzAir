# Controller case 3: S3 SuperMini by itself

A controller with no button board: the ESP32-S3 SuperMini lies face up under
the lid, the big button presses the board's own BOOT button (B), and a light
pipe stands over the board's LED. From outside it looks like the
[C3 + BFF case](../controller-c3-bff/) and uses the same grip. 30 x 38 x
112 mm, plus 5 mm of button. Open `viewer.html` in a browser to turn it, cut it
in half or pull it apart.

![Assembled, without cap and grip, cut in half](render.png)

**Status: v1, not printed yet.** The outline of the S3 comes from the listing
photo and the heights are guesses (below). Measure a board before printing.

Firmware stays as it is: BOOT already counts as a press, and the LED is the
one the controllers use now.

## How the button works

BOOT sits 5.6 mm from the middle of the cap, so the button is a lever. An arm
under the lid rests on a post of the tray, and a foot on the other side
stands 0.2 mm above BOOT. RESET is never touched. By lever arms, a press in the
middle puts about 3/4 of its force on BOOT, one at the rim over the arm a bit
under half.

The LED is too close to the middle for a pipe straight above it, so the pipe
stands 1.8 mm further out and its foot reaches back over the LED.

## Print these

Bambu A1, 0.4 mm nozzle, 0.2 mm gap between brim and part.

| File | Part | Material |
| --- | --- | --- |
| `BuzzAir_S3Solo_Cap_v1.stl` | Cap, lid down, no supports | PLA |
| `BuzzAir_S3Solo_Button_v1.stl` | Button, top up, supports under flange and arm (hidden inside) | PLA |
| `BuzzAir_S3Solo_LightPipe_v1.stl` | Light pipe, foot down | clear PETG |
| `BuzzAir_S3Solo_Tray_v1.stl` | Tray, on its back, supports only at the board end | PLA |
| `../controller-c3-bff/BuzzAir_C3BFF_Grip_v13.stl` | Grip | PLA |

## Putting it together

1. Solder the battery wires to B+ and B- on the back of the S3. No pin
   headers: the case holds the board by its bare edges.
2. Cap upside down: light pipe, then button, arm towards the long end next to
   the pipe.
3. Board in, face to the lid, shifted a little away from the USB opening, then
   forward.
4. Battery and plug in the tray, wires up between its two walls, tray in the
   grip, cap on. The tray's post goes to the side of the button's arm.

RESET is out of reach with the cap on.

## Sizes it is built around

| What | mm | From |
| --- | --- | --- |
| S3 board | 23.55 x 17.76 | photo, pin pitch as scale |
| BOOT and LED positions | | photo |
| Back of the board to the top of B | 3.2 | guess; 2.7 to 3.4 should work |
| Back of the board to the far side of the USB shell | 4.4 | guess |
| Board thickness, LED height | 1.2, 0.9 | guess |

## Changing it

`build_case.py` holds the sizes near the top and takes the rest from the C3
script. `python build_case.py check` compares the parts with the saved STLs and
tests that nothing overlaps, that the button reaches BOOT and moves freely, and
that the board can get into the cap.
