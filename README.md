# AirBuzz

> **New here? Start with [docs/handover.md](docs/handover.md)** — a fresh AI
> (or a fresh human) can take over from the repo alone, no conversation
> history needed. Project docs: [plan](docs/plan.md) ·
> [decisions](docs/decisions.md) ·
> [concept of operations](docs/concept-of-operations.md) ·
> [technical brief](docs/technical-brief.md) ·
> [Brian integration](docs/brian-integration.md).

Drop-in wireless/battery core module retrofitting into customer-owned
hand-controller housings and buttons (RJ45 today), plus a Host box with
a Secure/Fair state machine and REST API.

The game system is the configurator: player names/colours, which
controllers are armed, round rules. The Host never decides game logic —
it arbitrates presses and reports them.

**Firmware stack: plain Arduino / ESP-IDF via PlatformIO. NOT ESPHome.**
ESPHome's web server is a fixed entity page and its native API talks
to Home Assistant — it cannot serve this custom REST + WebSocket API,
and its loop adds jitter to the timing path.

## Prototype hardware (on hand)

3× ESP32-C3 SuperMini HW-466AB, from a 4-pack (1 spare). USB-powered,
**no battery for now**.

- 2× controller, 1× host (`host_single` target, see below)
- Button: onboard BOOT button, GPIO9, active-low. Press **after**
  boot only — GPIO9 is a boot strapping pin.
- LED: onboard **blue** LED, GPIO8, active-low (LOW = on).
  **No RGB on this board.** Use blink patterns for states:
  slow blink = idle, solid = armed, fast blink = winner/locked,
  off = locked-out. Per-state *colours* are a game config concept
  for the S3 production board (WS2812 on GPIO48), not this prototype.
- Power: USB-C 5V only. No B+/B- battery pads, no charger here.
- Radio: ESP-NOW broadcast, private, no internet. Default channel 6.
  The host beacons its channel every 500 ms and controllers scan for
  that beacon at boot, so a host on a venue Wi-Fi channel still works
  — see "Channel discovery" below.

Production board is the ESP32-S3 SuperMini HW-747 (ACEIRMC 10-pack,
$35.98/10 = $3.60/board). That is a board change, not a rewrite —
same packet format, same API. See "ESP32-S3 SuperMini HW-747" below
for the S3 build targets, pin differences, and the arrival check.

## Architecture

```
[Controller A] --ESP-NOW ch 6-->            [Gaming system]
[Controller B] --ESP-NOW ch 6-->  HOST  <--REST + WS-->  tablet / TV app
                                  (Host-A arbiter + Host-B gateway)
```

Production host is **two ESPs** (Host-A ESP-NOW only, Host-B Wi-Fi
only, UART 921600 baud, JSON lines, TX/RX crossed, common GND).
A single shared radio can stall 20–50 ms on Wi-Fi scan / DHCP /
reconnect — that breaks the 15 ms fairness window.

**Prototype host is `host_single`:** Host-A + Host-B on one C3 board,
so the bench test needs only 3 boards. It has the known Wi-Fi
jitter caveat. Do not ship it as production. The code is structured
so Host-A arbitration and Host-B API are separate files/targets —
splitting later is a flash choice.

Arbitration (Host-A / host_single): gate (only count when armed),
timestamp in the button ISR (`micros()`), then a 15 ms fairness
window. Controller clocks are not synchronised, so the controller
sends `age_us` (time since the ISR, on its own clock) and the host
places each press on **its own** clock: `press_us = host micros() at
receive − age_us` (fw 0.3.0; see `PressPacket` in `packet.h`). The
first valid press starts the window — it does **not** lock the
round. All valid presses inside the window are collected and ranked
by `press_us`, not arrival order; the earliest press wins. When the window closes the host locks, broadcasts the winner
to the controllers (winner fast-blinks, losers go dark), and sends
the full ranked lock event on `/ws` / UART. Ignore non-armed and
early presses. A press held at ARM is ignored only until the button
is released — after release a fresh press in the same round counts,
no reset / re-arm needed.

## Channel discovery

ESP-NOW and Wi-Fi share one radio, so host and controllers must be
on the same channel. Host-A has no Wi-Fi and stays on channel 6.
`host_single` joins venue Wi-Fi first, so its ESP-NOW channel
**follows the venue AP's channel** (`WiFi.channel()` after connect);
in AP-fallback mode the AP is forced to channel 6. The host
broadcasts a beacon every 500 ms on its ESP-NOW channel, and each
controller scans channels 1, 6, 11, then the rest, at boot
(~300 ms per channel, ~4 s worst case if the host is off) and locks
onto the beacon channel. Practical rules:

- Power the host first, then the controllers (or tap RST on a
  controller to re-scan).
- The host logs its channel at boot, e.g. `ESP-NOW ch 11`, and
  `GET /api/v1/state` reports `espnow_channel`.
- No manual channel config is needed on the controllers.

## Heartbeat / still-alive telemetry (fw 0.2.0)

Every controller sends a HELLO every 5 s (packet v2 — first 9 bytes
unchanged from v1, telemetry fields appended; reflash host +
controllers together). HELLO carries: `hello_seq` (increments per
HELLO — gaps count as `missed_hellos`), `uptime_ms`, `press_count`,
`channel` (the ESP-NOW channel it is actually on), `fw_version`
(`"0.2.0"`), and `battery_mv`. A press also proves liveness — the
host updates `last_seen` / RSSI / press count on every press, not
just on HELLO.

The host tracks, per controller: `last_seen_ms`, `rssi_dbm` (ESP-NOW
receive signal), `last_hello_seq`, `missed_hellos`, `uptime_s`,
`press_count`, `channel`, `battery_mv`, `fw_version`, and a computed
`status`:

- `alive` — seen within 15 s
- `stale` — seen 15–30 s ago
- `offline` — not seen for over 30 s

A controller seen once does **not** stay alive forever. The host
sweeps status every second, so a controller whose USB is unplugged
goes `alive -> stale` at ~15 s, then `stale -> offline` at ~30 s,
with no new packet needed.

**Battery — C3 prototype has none.** The C3 board is USB-powered
with no battery pads, so `battery_mv` is `null` and is never faked.
Production S3 SuperMini: `read_battery_mv()` in
`src/controller/main.cpp` is a stub returning `-1` — replace it
with an ADC read of the board's battery divider (check the HW-747
schematic for pin / divider ratio) returning millivolts.

### Pre-show check — GET /api/v1/health

```bash
curl -H "X-AirBuzz-Token: changeme" http://airbuzz-host.local/api/v1/health
```

```json
{"host":"airbuzz-host","fw_version":"0.2.0","state":"idle","round_id":0,
 "espnow_channel":6,"uptime_s":1234,"ready":true,
 "counts":{"expected":2,"alive":2,"stale":0,"offline":0},
 "players":[{"player_id":"AA:BB:CC:DD:EE:01","name":"Red","color":"#FF0000",
   "enabled":true,"seen":true,"status":"alive","last_seen_age_s":2,
   "rssi_dbm":-52,"uptime_s":1200,"hello_seq":240,"missed_hellos":0,
   "press_count":3,"channel":6,"battery_mv":null,"fw_version":"0.2.0"}]}
```

`ready` is true only when at least one controller is known and
every known controller is `alive`. `expected` is the number of
known controllers (MACs added via `POST /config`). On production
Host-B, `espnow_channel` is `null` — Host-B has no ESP-NOW radio;
Host-A is fixed to channel 6.

`GET /api/v1/players` returns the same per-player objects as
`health.players`. On `/ws`, `hello` is sent only on first sighting
or on `offline -> alive` — never every 5 s — and a `heartbeat`
event is sent only when a player's status changes
(`alive -> stale`, `stale -> offline`, `offline -> alive`), with
`last_seen_age_s` / `rssi_dbm` included.

## ESP32-S3 SuperMini HW-747 (production board)

The S3 targets live alongside the C3 ones — same four roles, `_s3`
suffix, same packets (HELLO v2, fw 0.2.0), same fairness/COLLECTING
logic, same beacon channel discovery, same heartbeat telemetry,
same REST/WS API. The C3 envs are untouched and still build.

```bash
pio run -e controller_s3
pio run -e host_a_s3
pio run -e host_b_s3
pio run -e host_single_s3
```

Flash the first S3 board the same way as a C3, with the S3 env:

```bash
pio run -t upload -e controller_s3   # flash to BOTH S3 controllers
pio run -t upload -e host_single_s3  # flash to the S3 host board
```

Pin differences vs C3 (selected by `-D AIRBUZZ_S3` in the `_s3`
envs, see `lib/common/config.h`):

| | C3 HW-466AB | S3 HW-747 |
| --- | --- | --- |
| Board (PlatformIO) | `esp32-c3-devkitm-1` | `esp32-s3-devkitc-1`, flash 4 MB, PSRAM opi 2 MB |
| Chip | ESP32-C3FH4, 160 MHz | ESP32-S3FH4R2, dual-core 240 MHz |
| Onboard BOOT button | GPIO9 | GPIO0 (press after boot, both boards) |
| LED | blue, GPIO8, active-low | WS2812 RGB, GPIO48 |
| Battery | none | B+/B- pads + TP4054 charger |
| Host UART RX | GPIO20 | GPIO11 — GPIO19/20 are native USB on the S3 |
| Antenna | ceramic | ceramic (not the PCB antenna originally asked for) |

Production customer button is GPIO4 + GND on both boards (README
§9) — the onboard BOOT button is bench-test only.

RGB mapping (placeholder — per-state colours are game-configured
in production via `POST /api/v1/config`; this is only so the bench
test has something visible): idle = slow blink blue, armed = solid
white, winner = fast blink green, locked-out = off. Brightness 80/255.

**Battery status — still a stub on S3.** `read_battery_mv()` returns
-1 and the host reports `battery_mv: null`. The B+/B- pads and
TP4054 charger are real, but no reliable HW-747 schematic /
battery-sense ADC pin or divider ratio was found (web search
Dec 3, 2026 — sellers publish no schematic, pinout guides say
"verify before use"). Before relying on `battery_mv` on S3:
measure the BAT node on the actual board, check whether any GPIO
is tied to a divider, and if there is none, add an external
divider (e.g. 100k + 100k, BAT -> ADC1 GPIO1) and implement
`read_battery_mv()` with that pin/ratio. Do not guess a pin.

**Arrival verification checklist — do this before trusting the
batch.** The ACEIRMC listing copy says "160MHz" — a factory
copy-paste error (a real S3 is dual-core 240 MHz). Note: the small
red component marked "C3" in the listing photo is the ceramic
antenna, not a chip marking — do not use it to judge the chip.
Verify on the actual boards:

1. Chip top marking reads `ESP32-S3FH4R2`.
2. Back silkscreen reads `Super Mini / ESP32-S3 / HW-747 V0.0.2`.
3. B+/B- pads are present by the USB-C connector.
4. Flash one board with `controller_s3` and check the boot log:
   it should say `S3 SuperMini HW-747`, and the RGB LED should
   slow-blink blue when idle. If the winner LED shows red instead
   of green, your variant is GRB, not RGB: change `NEO_RGB` to
   `NEO_GRB` in `src/controller/main.cpp` and reflash.
5. If the boards are actually C3s (no B+/B- pads, no RGB), they
   still work as C3 prototype controllers — flash the plain
   `controller` env — but they have no charger and no RGB, so
   they are not production boards.

S3 is thirstier than C3 (RX ~88–91 mA vs ~84–87 mA); on a 500 mAh
cell expect ~4.7 h always-armed. See the earlier battery tables
in the project notes for the full lifetime / charge-time table.

## 1. GitHub — create the repo

Web UI, or from this folder:

```bash
gh repo create airbuzz --private --source=. --remote=origin --push
```

Web-UI alternative:

```bash
git remote add origin https://github.com/<owner>/airbuzz.git
git branch -M main
git push -u origin main
```

Repo layout:

```
airbuzz/
  README.md
  docs/                  # plan, decisions, con-ops, technical brief, Brian integration, handover
    handover.md
    plan.md
    decisions.md
    concept-of-operations.md
    technical-brief.md
    brian-integration.md
    host-pico.md         # Buzz Pico replacement: protocol, capture, results
  platformio.ini         # 4 roles x C3 + S3, plus host_pico (C3)
  lib/common/config.h    # channel, pins, Wi-Fi, token — edit here
  lib/common/packet.h    # ESP-NOW packet structs (HELLO v2)
  lib/common/telemetry.h # alive/stale/offline thresholds + helpers
  src/controller/main.cpp
  src/host_a/main.cpp
  src/host_b/main.cpp
  src/host_single/main.cpp
  src/host_pico/main.cpp # Buzz Pico drop-in for Brian's Pi (docs/host-pico.md)
  .vscode/extensions.json
```

## 2. Toolchain — VS Code + PlatformIO

VS Code is already installed. In VS Code:

1. Extensions → install **PlatformIO IDE**.
2. Open this folder: `File > Open Folder > airbuzz`.
3. PlatformIO will prompt to install the ESP32 platform on first build.
   If it does not, run in the PlatformIO terminal:

```bash
pio pkg install
```

Success looks like: PlatformIO sidebar appears, no platform errors.

Set secrets before a real show: copy `lib/common/secrets.example.h` to
`lib/common/secrets.h` (gitignored) and fill in the Wi-Fi SSID and
password, fallback AP password and API token. Never commit real values;
without `secrets.h` the build uses the placeholders (token `changeme`).

## 3. Build all targets

```bash
pio run -e controller
pio run -e host_a
pio run -e host_b
pio run -e host_single
```

S3 production board — same four roles, `_s3` envs:

```bash
pio run -e controller_s3
pio run -e host_a_s3
pio run -e host_b_s3
pio run -e host_single_s3
```

Success looks like: `SUCCESS` for each env, with flash/RAM use
reported. `controller` has no extra libraries; `host_b` /
`host_single` pull in ESPAsyncWebServer + ArduinoJson on first build.
`controller_s3` also pulls in Adafruit NeoPixel for the GPIO48 RGB LED.

## 4. First flash — USB only

Use a **known-good USB-C data cable** (charge-only cables fail here).
The SuperMini has no USB-serial chip — native USB only. That is why
`platformio.ini` sets `ARDUINO_USB_CDC_ON_BOOT=1`. Without it,
Serial is blank and flashing is flaky.

Flash the prototype (3 boards, 3 USB ports / one at a time):

```bash
pio run -t upload -e controller   # flash this binary to BOTH controllers
pio run -t upload -e host_single  # flash to the host board
```

If a board will not enter download mode: hold BOOT, tap RST,
release BOOT, then upload. All controllers flash the **same**
binary — identity is the MAC address.

Success looks like: `Hard resetting via RTS pin...` and no upload errors.

## 5. Monitor — what the boot log should say

```bash
pio device monitor -e controller
pio device monitor -e host_single
```

Controller, expected:

```
[airbuzz] controller starting
[airbuzz] MAC=AA:BB:CC:DD:EE:01 channel=6
[airbuzz] controller ready — waiting for ARM
```

Host, expected:

```
[airbuzz] host_single starting — PROTOTYPE ONLY
[airbuzz] STA connected, IP=192.168.1.XX channel=11
[airbuzz] NOTE: ESP-NOW follows STA channel 11 (not default 6) — controllers find it via beacon
[airbuzz] host_single ready — REST :80, WS /ws, ESP-NOW ch 11
```

The channel in that log is the ESP-NOW channel. Controllers log
`host beacon on ch=11` (or `no host beacon — defaulting to ch 6`)
at boot. If STA fails, the host falls back to AP `AirBuzz-XXXX` at
`192.168.4.1` on channel 6. Join that AP from a laptop to provision it.

## 6. Provision Wi-Fi and players

Get the players the host has seen (controllers send HELLO on boot
and every 5 s). Token header is `X-AirBuzz-Token: changeme`
until you change it in `config.h`.

```bash
# Host on your Wi-Fi (or 192.168.4.1 on the fallback AP)
curl -H "X-AirBuzz-Token: changeme" http://airbuzz-host.local/api/v1/players
```

Note the two MAC addresses. Name them:

```bash
curl -X POST -H "X-AirBuzz-Token: changeme" \
  -H "Content-Type: application/json" \
  -d '{"mac":"AA:BB:CC:DD:EE:01","name":"Red","color":"#FF0000","enabled":true}' \
  http://airbuzz-host.local/api/v1/config

curl -X POST -H "X-AirBuzz-Token: changeme" \
  -H "Content-Type: application/json" \
  -d '{"mac":"AA:BB:CC:DD:EE:02","name":"Blue","color":"#0000FF","enabled":true}' \
  http://airbuzz-host.local/api/v1/config
```

No hardcoded IDs anywhere — MAC is the ID, the game assigns
names/colours. On the C3 prototype the colour is stored and
reported, not displayed (blue LED only); on the S3 it drives the
WS2812 per state.

## 7. Test a round

In one terminal, watch the WebSocket (use `websocat`, a browser,
or the gaming system client):

```
ws://airbuzz-host.local/ws
```

Then arm, press, check:

```bash
# Arm both controllers for round 1
curl -X POST -H "X-AirBuzz-Token: changeme" \
  -H "Content-Type: application/json" \
  -d '{"round_id":1,"arm_set":["AA:BB:CC:DD:EE:01","AA:BB:CC:DD:EE:02"],"fairness_window_ms":15}' \
  http://airbuzz-host.local/api/v1/arm
```

Both controller LEDs should go solid (armed). Press BOOT on
controller 1, then quickly on controller 2.

Expected on `/ws`, a `lock` event like:

```json
{"type":"lock","round_id":1,"winner":"AA:BB:CC:DD:EE:01",
 "presses":[{"player_id":"AA:BB:CC:DD:EE:01","delta_ms":0,"rank":1},
            {"player_id":"AA:BB:CC:DD:EE:02","delta_ms":7,"rank":2}]}
```

Winner LED fast-blinks, loser LED goes off. Check state:

```bash
curl -H "X-AirBuzz-Token: changeme" http://airbuzz-host.local/api/v1/state
```

Reset for the next round:

```bash
curl -X POST -H "X-AirBuzz-Token: changeme" \
  http://airbuzz-host.local/api/v1/reset
```

Try the edge cases: press before ARM (ignored), hold BOOT at ARM
(release it, then press again in the same round — the fresh press
counts), press both controllers within 15 ms (both appear in the
lock event, ranked by timestamp, winner rank 1), arm only one
controller via `arm_set` (the other stays slow-blinking, its press
is ignored).

## 8. OTA — after first flash only

Host-B / host_single can be updated over Wi-Fi after the first USB
flash. Controllers in the pilot are updated by USB — do not depend
on an untested OTA path on show day. Production Host-A is updated
via UART/USB from Host-B.

## 9. Install in the housing (production step, not for this bench test)

1. Flash and test on the bench first, then install.
2. Button: 2 wires, existing button contacts → GPIO4 + GND
   (prototype uses onboard BOOT on GPIO9; production uses the
   customer's button).
3. Battery (production): red wire → slide switch → B+ pad,
   black → B-. Switch ON to charge via USB-C.
4. Light pipe over the RGB LED (S3, GPIO48). On the C3 prototype
   there is no light pipe — the blue LED is on the board face.
5. Through-hole soldering only (wires to holes). No SMD components
   soldered to a PCB.

## API reference (Host-B / host_single)

| Method | Path | Purpose |
| --- | --- | --- |
| GET | `/api/v1/state` | round, state, winner, last lock |
| GET | `/api/v1/players` | known controllers + heartbeat telemetry |
| GET | `/api/v1/health` | pre-show check: ready, counts, per-player status |
| POST | `/api/v1/config` | MAC → name / colour / enabled |
| POST | `/api/v1/arm` | `round_id`, `arm_set[]`, `fairness_window_ms` |
| POST | `/api/v1/reset` | back to IDLE |
| POST | `/api/v1/lock` | force lock |
| POST | `/api/v1/unlock` | LOCKED → ARMED, same round, new fairness window; the previous winner sits out until the next ARM/RESET (steal). During COLLECTING: cancels the window |
| WS | `/ws` | `press` / `lock` / `state` / `hello` / `heartbeat` events |

`heartbeat` is sent only on a status change, never every 5 s.

All REST calls need `X-AirBuzz-Token`. Change the token in
`lib/common/config.h` before a real show.
