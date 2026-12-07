# BuzzAir — Controller Plan (Rev 2)

Source: the Game Show Controller Plan web artifact (`game-show-controller-plan`,
Rev 2, Dec 2, 2026) and the 10-page technical brief
(`archive/technical-brief.md`), updated Dec 4, 2026 for BuzzAirHost (one
ESP on USB serial to Brian's Pi; the original two-host Wi-Fi design is
dropped). Where this file and the repo code disagree, the repo is current.
Firmware, protocol and telemetry details live in `../README.md` and
`buzzair-host.md`.

## The product

BuzzAir is a drop-in wireless/battery core module for hand-controller
housings and buttons the customer already owns (RJ45 cables today), plus
BuzzAirHost, which arbitrates presses and hands them to the game system
over USB serial.

- **You keep:** housings, buttons, player feel, the gaming system's
  client/server software (tablet control, TV web app, scoring).
- **You replace:** the RJ45 lead inside each controller, and the wired hub.
- **You get:** wireless buzzers, a fair state machine, and a timestamped,
  arbitrated, auditable record of who pressed first.

Audience: the game-system creator — heavily technical, more software than
hardware. The gaming system is the configurator; BuzzAirHost never decides
game logic, it arbitrates presses and reports them.

## Controller core module (Rev 2)

- Board: ESP32-S3 SuperMini (ESP32-S3FH4R2, 4 MB flash + 2 MB PSRAM,
  dual-core 240 MHz). DWEII 10-pack, $35.99/10 = $3.60/board; the first
  pack arrived Dec 5, 2026 and all 10 run as controllers (see
  `../hardware/esp32-s3-supermini-hw747/`).
- No display. Only the onboard WS2812 RGB LED (GPIO48), made visible with
  a light pipe, plus static LED states.
- Button: the customer's existing button, 2 wires to GPIO4 + GND.
  (Bench test uses the onboard BOOT button: GPIO0 on S3, GPIO9 on C3.)
- Battery: 500 mAh LiPo (602535, 6.0 x 25 x 35 mm, ~10 g), B+/B- pads,
  integrated 4054-type charger on the board. Charge via USB-C; a miniature
  slide switch in series with the red battery wire to B+ must be ON to
  charge. Power is visible via the RGB light pipe and a 2 mm hole over
  the onboard power LED near USB-C. Roadmap: replace the switch with a
  soft power latch (`roadmap.md`, R1).
- Radio: ESP-NOW, private network, no Wi-Fi/internet for buzzers.
  Presses go unicast and are acknowledged and resent; game state rides
  in BuzzAirHost's beacon. Channel chosen per venue with a survey
  (default 6); controllers follow the beacon — see `../README.md` and
  `radio-reliability.md`.
- Soldering: wires to through-holes / connectors only. No surface-mount
  components soldered to a PCB.

## Fleet and cost (prototype volumes)

- 16 controllers, ~$16 each, ~$255 fleet (module + battery + switch +
  light pipe; housings and buttons are the customer's and are not
  included). 20 S3 boards cover 16 controllers + 4 spares, from 2x
  10-packs. BuzzAirHost is a C3 (bench boards on hand).
- Always-armed draw on S3 is ~90 mA, so 500 mAh is ~4.7 h; polling
  ~22 mA is ~19 h. Charge at 100 mA is ~5 h, at 300 mA ~1.7 h plus
  CV taper. Current draw / lifetime is secondary to cost, per Dave.

## BuzzAirHost

- One ESP32-C3, **no Wi-Fi**, USB-powered by Brian's venue Pi and
  connected to it over USB serial in place of his Buzz Pico. Speaks the
  Pico's JSON-lines protocol, so nothing changes on Brian's side. The
  Pi does the network side (tablet, TV).
- ESP-NOW only, so the radio never stalls on Wi-Fi activity — the
  15 ms fairness window holds.
- No local buttons or status LEDs other than power; BOOT/RST hidden.
- Protocol and bench results: `buzzair-host.md`.

## Arbitration

- Gate: Brian's judge decides early / locked / clock-vote presses;
  BuzzAirHost forwards every press and drops only those from
  controllers the judge lists as failed (lockout).
- Timestamp: press timestamped in the button ISR (`micros()`).
  BuzzAirHost re-stamps each press on its own clock
  (`receive time − age_us`).
- Fairness window: 15 ms, collected and ranked by timestamp, not
  arrival order; sent to the Pi earliest first, so Brian's judge (which
  locks on the first line) agrees.
- Lock: Brian's judge locks and sends `BUZZ_ACCEPTED`; BuzzAirHost
  mirrors it onto the controller LEDs.
- Edge cases: early presses go to Brian's judge, which applies its own
  early-buzz rule; one press per button edge, so a held button never
  repeats; contact bounce debounced (20 ms); a controller dropping out
  mid-round doesn't stop the round for the rest, and BuzzAirHost
  reports it stale / offline (fw 0.5.0).

## Configuration model

The gaming system configures what varies — today through Brian's
existing judge messages (arming, lockout, winner, team color). Per-
controller identity is a fixed label `"1"`–`"20"` per MAC, stored on
BuzzAirHost. Per-state / team colors on the S3 RGB LED are a future
item (Brian's `BUZZ_ACCEPTED` already carries `teamColor`).

## Prototype (on hand, Dec 2026)

- 10 S3 SuperMinis (the production board) as controllers `"1"`–`"10"`,
  USB-powered on the bench, no battery yet.
- 4 ESP32-C3 SuperMini HW-466AB boards (Amazon X004CWS5ZP) as
  controllers `"11"`–`"14"`: BOOT GPIO9, blue LED GPIO8 (no RGB).
- BuzzAirHost on a Seeed XIAO ESP32-C3 with an external antenna.

C3 and S3 controllers run the same code and packets; the board is a
build option. Board list: `operations.md`.
