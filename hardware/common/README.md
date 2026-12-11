# Common parts

Parts that aren't tied to one board.

| Part | Spec | Docs |
| --- | --- | --- |
| Battery, power switch | 700 mAh Li-ion cell; self-locking push switch in series with B+ | [battery-and-switch/](battery-and-switch/README.md) |
| LED strip | WS2812B, 160/m, 5 V; planned Hive status light | [ws2812b-strip/](ws2812b-strip/README.md) |
| Light pipe | over the S3's WS2812 (GPIO48) | not chosen |
| Customer button | existing button, 2 wires to GPIO4 + GND | — |
| Controller housing | Brian's existing housings (RJ45 cable today); no CAD in his repo as of Dec 4, 2026 — ask him | — |
| Hive Bridge to Hive cable | USB; read the USB host note on the [Feather page](../adafruit-esp32-s3-feather-5323/README.md) first | not chosen |
| Hive Bridge to Pico cable | USB-C host side to micro-USB | not chosen |

## Brian's hardware (not ours)

| Part | Use | Docs |
| --- | --- | --- |
| Venue Raspberry Pi | runs the game server; BuzzAirHive plugs into its USB; model not recorded | https://www.raspberrypi.com/documentation/computers/ |
| Raspberry Pi Pico 2 WH ("Buzz Pico") | wired buzzers GP0–GP19, strip on GP20; BuzzAirHive replaces it (`docs/brian-integration.md`) | https://datasheets.raspberrypi.com/picow/pico-2-w-datasheet.pdf |
