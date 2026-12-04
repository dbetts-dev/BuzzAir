# AirBuzz — Controller Plan (Rev 2)

Source: the Game Show Controller Plan web artifact (`game-show-controller-plan`,
Rev 2, Dec 2, 2026) and the 10-page technical brief
(`game-show-controller-slick-sheet`). This file is the Markdown version of
that plan. Where this file and the repo code disagree, the repo is current —
see "Conflicts with the repo" at the end. Firmware, API, telemetry and
channel-discovery details live in `../README.md`, not here.

## The product

AirBuzz is a drop-in wireless/battery core module for hand-controller
housings and buttons the customer already owns (RJ45 cables today), plus a
Host box with a Secure/Fair state machine and a REST + WebSocket API.

- **You keep:** housings, buttons, player feel, the gaming system's
  client/server software (tablet control, TV web app, scoring).
- **You replace:** the RJ45 lead inside each controller, and the wired hub.
- **You get:** wireless buzzers, a fair state machine, and a timestamped,
  arbitrated, auditable record of who pressed first.

Audience: the game-system creator — heavily technical, more software than
hardware. The gaming system is the configurator; the Host never decides
game logic, it arbitrates presses and reports them.

## Controller core module (Rev 2)

- Board: ESP32-S3 SuperMini HW-747 (ESP32-S3FH4R2, 4 MB flash + 2 MB PSRAM,
  dual-core 240 MHz). ACEIRMC 10-pack, $35.98/10 = $3.60/board.
- No display. Only the onboard WS2812 RGB LED (GPIO48), made visible with
  a light pipe, plus static LED states.
- Button: the customer's existing button, 2 wires to GPIO4 + GND.
  (Bench test uses the onboard BOOT button: GPIO0 on S3, GPIO9 on C3.)
- Battery: 500 mAh LiPo (602535, 6.0 x 25 x 35 mm, ~10 g), B+/B- pads,
  integrated TP4054 charger on the board. Charge via USB-C; a miniature
  slide switch in series with the red battery wire to B+ must be ON to
  charge. Power is visible via the RGB light pipe and a 2 mm hole over
  the onboard power LED near USB-C.
- Radio: ESP-NOW broadcast, private network, no public Wi-Fi/internet
  for buzzers. Fixed channel in production (Host-A, channel 6);
  `host_single` follows the venue Wi-Fi channel — see `../README.md`.
- Soldering: wires to through-holes / connectors only. No surface-mount
  components soldered to a PCB.

## Fleet and cost (prototype volumes)

- 16 controllers, ~$16 each, ~$255 fleet (module + battery + switch +
  light pipe; housings and buttons are the customer's and are not
  included). 20 boards cover 16 controllers + 2 host ESPs + 2 spares,
  from 2x ACEIRMC 10-packs.
- Always-armed draw on S3 is ~90 mA, so 500 mAh is ~4.7 h; polling
  ~22 mA is ~19 h. Charge at 100 mA is ~5 h, at 300 mA ~1.7 h plus
  CV taper. Current draw / lifetime is secondary to cost, per Dave.

## Host

**Updated Dec 4, 2026:** the production Host is one ESP with no
Wi-Fi (Host-A, env `host_pico`), on USB serial to Brian's Pi in place
of his Buzz Pico. No Host-B — the Pi does the network side. See
`docs/decisions.md` and `docs/host-pico.md`. The original two-ESP
plan below is superseded.

Original plan — production host is two ESPs:

- **Host-A** — dedicated ESP-NOW arbiter, no Wi-Fi. Decides the winner
  and lock in 1–3 ms.
- **Host-B** — dedicated Wi-Fi gateway, no ESP-NOW. Serves REST +
  WebSocket, token-authenticated.
- Link: UART TX/RX crossed, common GND, 921600 baud, JSON lines, <1 ms.
- Host is API-only: no local buttons, no RGB/status LEDs, only a power
  LED through a pinhole, USB-C power in, BOOT/RST hidden inside.
- Discovery: mDNS `airbuzz-host.local`, fallback AP `AirBuzz-XXXX` at
  192.168.4.1, USB-serial JSON fallback.
- Prototype host is `host_single`: Host-A + Host-B on one board, for
  bench testing only — it has the shared-radio Wi-Fi jitter caveat.
  Do not ship it as production.

## Arbitration

- Gate: presses count only from controllers the gaming system has
  armed, only while the round is armed.
- Timestamp: press timestamped in the button ISR (`micros()`).
- Fairness window: 15 ms (configurable per round), collected and
  ranked by timestamp, not arrival order — see
  `docs/technical-brief.md` and `../README.md`.
- Lock: when the window closes the host locks, broadcasts the winner
  to the controllers, and sends the full ranked lock event
  (player, timestamp, delta from winner, rank) on `/ws` / UART.
- Edge cases: early press ignored; button held at arm ignored until
  release, then a fresh press in the same round counts; contact
  bounce debounced (20 ms) and de-duplicated; non-armed press logged,
  never locks; controller dropping out mid-round is noted at the next
  heartbeat, the round continues for the rest.

## Configuration model

The gaming system configures everything that varies — per system, per
round, per controller, per state — with no firmware change:

- Per controller: name, enabled, brightness, team/group, and a
  per-state colour map (`idle`, `armed`, `winner`, `locked_out`,
  `early`, `low_battery`, `offline`, `charging`).
- Per round (`POST /api/v1/arm`): `round_id`, `arm_set[]` (arm
  individual controllers, or all), `fairness_window_ms`,
  `early_press_rule` (ignore / foul_out), `held_button_rule`
  (require_repress), `lockout_scope`.
- Config is versioned and readable: `GET /api/v1/players` returns the
  config the Host is actually running. Push config at load-in and
  read it back to diff it.

Full API and config JSON examples: `docs/technical-brief.md`;
live API reference: `../README.md`.

## Prototype (on hand, Dec 2026)

3 of Dave's 4 ESP32-C3 SuperMini HW-466AB boards (ESP32-C3FH4, USB-C,
BOOT/RST, Amazon X004CWS5ZP), 1 spare. USB-powered, no battery.
2 controllers + 1 host (`host_single`), BOOT GPIO9, blue LED GPIO8
blink patterns (no RGB on C3). Same packets, same API as the S3
production board — a board change, not a rewrite.

## Conflicts with the repo (repo is current)

- The brief's state machine locks on the first press with "no batching
  window before the lock". The repo now has a `COLLECTING` state: the
  first valid press *starts* the 15 ms window; the lock is sent only
  when the window closes (`finalize_lock()`). This was a bug fix
  (Dec 3, 2026) — without it the lock event could only ever list the
  winner.
- The brief says presses are stamped with Host-A's monotonic clock
  and "controller-side clocks are never trusted". Since fw 0.3.0 the
  repo agrees: it ranks on the host clock (`press_us` = receive time
  − `age_us`), using the controller clock only to measure the short
  ISR-to-send delay. (Before 0.3.0 it ranked on raw controller
  `ts_us`, which was wrong across controllers.)
- The brief's API auth is `Authorization: Bearer <token>`. The repo
  implements `X-AirBuzz-Token: <token>`.
- The brief shows 3 firmware targets. The repo has 4 roles x 2 boards
  = 8 PlatformIO envs (C3 + S3). Host-B's `espnow_channel` in
  `/api/v1/health` is `null` (Host-B has no ESP-NOW radio).
- The brief's per-state colour map is the target config model. The
  repo's `POST /api/v1/config` currently accepts `mac`, `name`,
  `color`, `enabled` only; per-state colours are stored per
  controller as a single colour, not the full state map yet.
