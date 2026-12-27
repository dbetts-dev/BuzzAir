# WS2812B LED strip (planned use)

On hand: BTF-LIGHTING WS2812B strip, 160 LEDs/m, 5 V only. Nothing is
wired or built yet.

Prototype wiring for 14 pixels on a controller, S3 and XIAO C3:
`docs/controller-leds.md`.

Planned (`docs/roadmap.md`): 1–3 pixels cut from the input end as a
BuzzAirHive status light, keeping the factory wires.

| Strip wire | XIAO pad |
| --- | --- |
| red (5 V) | `5V`, not `3V3` |
| white (GND) | `GND` |
| green (data) | D10 (GPIO10) |

The wire colors are those of our strip as noted in the roadmap; check
them against the pad labels. 3.3 V data on a 5 V strip is marginal: if
unreliable, put a diode in the red wire. Limit brightness (about 60 mA
per pixel at full white).

The onboard RGB LEDs on the S3 SuperMini (GPIO48) and Feather (GPIO33)
are WS2812-type too. Brian's 320-LED perimeter strip is his, on hold
(`docs/led-strip-plan.md`).

## Links

- WS2812B datasheet (distributor copy):
  https://mm.digikey.com/Volume0/opasdata/d220001/medias/docus/8880/WS2812B.pdf
- Listing URL for our strip: none recorded.
