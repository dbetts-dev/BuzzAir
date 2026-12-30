# Controller case 3: S3 SuperMini by itself

A controller with no button board: the ESP32-S3 SuperMini lies face up in the
cap, the big button presses the board's own BOOT button (B), and a ring of 14
LEDs sits right under the lid, around the button. From outside it has the shape
of the [C3 + BFF case](../controller-c3-bff/) and uses the same grip. 30 x 38 x
115 mm, plus 5 mm of button, the same as the C3 with cap v8.

Open `viewer.html` in a browser: turn it, cut it in half, press the button,
play the light shows, or follow the assembly step by step.

![Cap shown see-through, a light show, and the parts pulled apart](render.png)

**Status: v4, not printed yet.** The board's length, thickness and heights are
measured; its width and the places of BOOT and the LED come from the listing
photo. Parts of older versions do not mix with v4.

## How the button works

BOOT sits 5.6 mm from the middle of the cap, so the button is a lever. An arm
under the lid rests on a post of the tray, and a foot on the other side
stands 0.2 mm above BOOT. RESET is never touched. By lever arms, a press in the
middle puts about 3/4 of its force on BOOT, one at the rim over the arm a bit
under half.

## The LED ring

14 LEDs (WS2812B strip, 160 per metre, 3.0 mm wide) go around the ring, facing
out through the top edge of the cap. The cap's wall is 1.3 mm beside them.
The ring also holds the board down, so print it even without the strip.

- The strip needs the LED firmware: data on GPIO5, power from B+ and B-.
- The cap is white PLA, like the C3's. The LEDs should shine through its thin
  wall as a soft glow; how bright is not tested yet. Clear PETG is brighter.
- Without the strip, little or nothing of the LED on the board shows.
- The strip's three thin wires go in one above the other through a 1.5 mm slot
  in the ring. A ramp on the inside of one side saves them the square bend.
- Cut the strip right behind its last LED, across the solder pads that are not
  used there. That saves about 2 mm and lets 14 LEDs (87.5 mm uncut) pass the
  mouth of the cap: they reach 12.53 mm from the middle, the mouth has 12.6.
  The ring is open at the slot, so it gives a little if it is tight.
- Firmware: the build `controller_s3_leds14` (the plain LED build counts 13).
  Data goes through a 330 ohm resistor.

## Print these

Bambu A1, 0.4 mm nozzle, 0.2 mm gap between brim and part.

| File | Part | Material |
| --- | --- | --- |
| `BuzzAir_S3Solo_Cap_v4.stl` | Cap, lid down, no supports | white PLA |
| `python build_case.py number N DIR` | Writes the cap with controller number N etched in it, same side, size and depth as on the C3 caps | |
| `BuzzAir_S3Solo_Button_v4_pad.stl` | Button, top up, supports under flange and arm (hidden inside). Its foot stands on a one-layer pad: trim that off flush. `Button_v4.stl` is the same without the pad | PLA |
| `BuzzAir_S3Solo_LEDRing_v4.stl` | LED ring, feet up, no supports | white PLA |
| `BuzzAir_S3Solo_Tray_v4.stl` | Tray, on its back, supports only at the board end | PLA |
| `../controller-c3-bff/BuzzAir_C3BFF_Grip_v13.stl` | Grip | PLA |

## Putting it together

1. Solder the Schottky diode from B+ to 5V, flat on the back of the S3 near the
   USB end, its bare lead clear of the other pads. The tray leaves it 4 mm.
   Solder the battery wires to B+ and B-. No pin
   headers: the case holds the board by its bare edges. For the LEDs, solder
   the strip's data wire to GPIO5 and its + and - to B+ and B-, with a few cm
   of wire.
2. Cap upside down: button in, arm between the two guides at one long end.
3. Cut the strip right behind its last LED and stick it around the ring, the end with the wires at the side of the
   slot without the ramp, and lead the wires in along the ramp. Ring into the
   cap, feet up, notch towards the USB opening.
4. Board in, face to the lid, about 1 mm away from the USB opening, then
   forward.
5. Battery and plug in the tray, wires up between its two walls, tray in the
   grip, cap on. The tray's post goes to the side of the button's arm.

RESET is out of reach with the cap on.

## Sizes it is built around

| What | mm | From |
| --- | --- | --- |
| S3 board | 23.55 x 17.76 | length by caliper, width from the photo |
| BOOT position | | photo |
| Back of the board to the top of B | 2.65 | caliper |
| Back of the board to the far side of the USB shell | 4.74 | caliper |
| Front of the board to the far side of the diode | 3.67 | caliper |
| Board thickness | 1.03 | caliper |
| LED strip | 3.0 x 1.4, 6.25 per LED | [S3 + LED case](../controller-s3-led/) |

## Changing it

`build_case.py` holds the sizes near the top and takes the rest from the C3
script. `python build_case.py check` compares the parts with the saved STLs and
tests that nothing overlaps, that the button reaches BOOT and moves freely, and
that the board can get into the cap.
