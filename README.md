# AirBuzz

> **New here? Start with [docs/handover.md](docs/handover.md)** — a fresh AI
> (or a fresh human) can take over from the repo alone, no conversation
> history needed. Project docs: [host ↔ Pi integration](docs/host-pico.md) ·
> [recommendations](docs/recommendations.md) · [plan](docs/plan.md) ·
> [decisions](docs/decisions.md) ·
> [concept of operations](docs/concept-of-operations.md) ·
> [technical brief](docs/technical-brief.md) ·
> [Brian integration](docs/brian-integration.md) ·
> [hardware reference](hardware/README.md).

Drop-in wireless/battery core module retrofitting into customer-owned
hand-controller housings and buttons (RJ45 today), plus a Host that
arbitrates presses fairly and hands them to the game system.

The game system is the configurator and owns game logic. The Host
never decides game logic — it timestamps presses on one clock, ranks
them, and reports them.

**Firmware stack: plain Arduino / ESP-IDF via PlatformIO.**

## Architecture

```
[Controller 1] --ESP-NOW ch 6--\
[Controller 2] --ESP-NOW ch 6---> [Host-A]  --USB serial-->  [Brian's Pi]  <-->  tablet / TV app
[Controller N] --ESP-NOW ch 6--/  one ESP,   JSON lines      game-show server
                                  no Wi-Fi                   (unchanged)
```

**Decided Dec 4, 2026: one Host, serial to Brian's Pi, no Host-B.**
The Host (Host-A, firmware env **`host_pico`**) plugs into the venue
Pi's USB in place of Brian's Buzz Pico and speaks the Pico's serial
protocol exactly, so **nothing changes on Brian's side**. The Pi
already does the network side (tablet, TV, Wi-Fi), so the Wi-Fi
gateway (Host-B) is not needed. The Host has no Wi-Fi at all, so its
radio never stalls on Wi-Fi scans or reconnects — the reason the
original design split the host in two.

Protocol, real capture and bench results: **[docs/host-pico.md](docs/host-pico.md)**.
In short:

- **Host → Pi:** `{"controllerId":"N"}` per press, earliest first;
  `{"event":"CLOCK_EXPIRED"}` when a clock it was told to run ends.
- **Pi → Host:** Brian's judge messages (`WINDOW_STATE`,
  `BUZZ_ACCEPTED`, `RESET`, …) and LED commands (`CLOCK_START`,
  `CLOCK_STOP`, `LED_EFFECT`, …). The Host mirrors them onto the
  controller LEDs and drops presses from `failedControllers`.
- **Diagnostics** are JSON lines with an `"airbuzz"` key; Brian's
  parser ignores them.
- **IDs:** each controller MAC gets a fixed label `"1"`–`"20"`, stored
  in the Host's NVS (survives reset and reflash).

Not done yet: the 320-LED perimeter strip the Buzz Pico drives, and a
test on a real Pi — see `docs/host-pico.md` open items.

### Fairness

Controllers timestamp the press in the button ISR. Controller clocks
are not synchronised, so each press carries `age_us` (time since the
ISR on the controller's own clock) and the Host places it on **its
own** clock: `press_us = host micros() at receive − age_us` (fw 0.3.0;
`PressPacket` in `lib/common/packet.h`). The first press opens a
15 ms window; every press in the window is sent to the Pi earliest
first. Brian's judge accepts the first line it reads, so it agrees
with the Host's ranking. A press held down at ARM is ignored until
the button is released.

### Firmware targets

| Env | Board | Role | Status |
| --- | --- | --- | --- |
| `controller` | C3 SuperMini | controller | bench, fw 0.4.0 |
| `controller_s3` | S3 SuperMini HW-747 | production controller | compiles, not yet flashed |
| **`host_pico`** | C3 SuperMini | **production Host-A**: serial to Brian's Pi | bench, fw 0.4.0 |
| `host_single` | C3 SuperMini | standalone bench hub: ESP-NOW + Wi-Fi REST/WS on one board | bench / test tool |
| `host_single_s3` | S3 SuperMini | same, S3 | compiles |
| `host_a`, `host_a_s3` | C3 / S3 | **superseded** split-host arbiter (UART to Host-B) | compiles, not used |
| `host_b`, `host_b_s3` | C3 / S3 | **superseded** Wi-Fi gateway (Host-B) | compiles, not used |

The production Host-A is the `host_pico` env; the older `host_a` env
is the arbiter half of the dropped two-board design. CI builds all
9 envs on every PR (`.github/workflows/build.yml`).

## Hardware

Bench prototype: 3× ESP32-C3 SuperMini HW-466AB (boards 23, 24, 25 —
MACs and roles in `docs/handover.md`). Production controller:
ESP32-S3 SuperMini HW-747. Datasheets, pin facts and photos live in
[`hardware/`](hardware/README.md).

| | C3 HW-466AB (bench) | S3 HW-747 (production controller) |
| --- | --- | --- |
| Board (PlatformIO) | `esp32-c3-devkitm-1` | `esp32-s3-devkitc-1`, flash 4 MB, PSRAM opi 2 MB |
| Chip | ESP32-C3FH4, 160 MHz | ESP32-S3FH4R2, dual-core 240 MHz |
| Onboard BOOT button | GPIO9 (press after boot) | GPIO0 (press after boot) |
| LED | blue, GPIO8, active-low | WS2812 RGB, GPIO48 |
| Customer button | GPIO4 + GND | GPIO4 + GND |
| Battery | none (USB-powered) | B+/B- pads + TP4054 charger |
| Antenna | ceramic | ceramic (not the PCB antenna originally asked for) |

The Host is USB-powered from the Pi and can stay a C3.

**Controller LED states.** C3 (blue only): slow blink = idle,
solid = armed, fast blink = winner, off = locked out. S3 RGB
placeholder: idle slow-blink blue, armed solid white, winner
fast-blink green, locked out off, brightness 80/255.

**Battery — still a stub.** `read_battery_mv()` in
`src/controller/main.cpp` returns -1, reported as `battery_mv: null`.
No reliable HW-747 schematic exists; measure the BAT node on a real
board, check for a divider to a GPIO, and if none, add one (e.g.
100k + 100k, BAT → ADC1 GPIO1). Do not guess a pin. S3 draws
~88–91 mA receiving; expect ~4.7 h always-armed on 500 mAh.

**S3 arrival checklist — before trusting the batch.** The listing
says "160MHz" (copy-paste error; a real S3 is 240 MHz), and the red
part marked "C3" in the listing photo is the ceramic antenna, not a
chip marking.

1. Chip top marking reads `ESP32-S3FH4R2`.
2. Back silkscreen reads `Super Mini / ESP32-S3` (the ordered DWEII
   listing shows no `HW-747 V0.0.2` line — record what is there).
3. B+/B- pads are present by the USB-C connector.
   Check what the `BAT` pad at the USB end connects to.
4. Flash `controller_s3`; the boot log should say `S3 SuperMini
   HW-747` and the RGB should slow-blink blue. If the winner shows
   red instead of green, the LED is GRB: change `NEO_RGB` to
   `NEO_GRB` in `src/controller/main.cpp`.
5. If they are actually C3s (no pads, no RGB), flash `controller`
   — they work, but are not production boards.

## Radio and telemetry

- **Channel.** `host_pico` has no Wi-Fi and stays on channel 6. Every
  Host beacons its channel every 500 ms; controllers scan 1, 6, 11,
  then the rest at boot (~4 s worst case) and lock on. Power the Host
  first, or tap RST on a controller to re-scan. The beacon also sets
  `BEACON_FLAG_FORWARD_ALL`, so controllers send every press
  (needed for Brian's clock votes).
- **Commands to controllers** (ARM / LOCK / RESET / UNLOCK) are
  ESP-NOW broadcasts without acknowledgement. `host_pico` sends each
  3× 20 ms apart; one was lost on the bench without this.
- **Heartbeat.** Controllers send a HELLO every 5 s (`hello_seq`,
  `uptime_ms`, `press_count`, `channel`, `fw_version`, `battery_mv`).
  `host_pico` uses HELLOs only to assign labels today. Alive / stale /
  offline tracking (15 s / 30 s) and the pre-show `ready` check exist
  only on `host_single` (`GET /api/v1/health`) — not yet on the
  production Host.

## Getting started

### Toolchain

VS Code + **PlatformIO IDE** extension; open this folder. Copy
`lib/common/secrets.example.h` to `lib/common/secrets.h` (gitignored)
and fill it in — only `host_single` uses Wi-Fi and the token. Without
it the build uses placeholders.

### Build

```bash
pio run -e controller
pio run -e host_pico
pio run -e controller_s3
```

### Flash — USB only

Use a **known-good USB-C data cable** (charge-only cables don't show
up as a port at all). The SuperMini has native USB only
(`ARDUINO_USB_CDC_ON_BOOT=1` in `platformio.ini`).

```bash
pio run -t upload -e controller --upload-port COMx   # same binary for every controller
pio run -t upload -e host_pico  --upload-port COMy
```

- A board can stay silent in download mode after flashing — press RST.
- If upload fails ("No serial data received"): hold BOOT, tap RST,
  release BOOT, upload again.
- Force-killing a program that holds the COM port can stall the
  board's USB until RST. Close ports cleanly.

### Test the Host without a Pi

Open the Host's port at 115200 (any serial terminal). At boot:

```json
{"airbuzz":"ready","role":"host_pico","fw":"0.4.0","channel":6,"window_ms":15}
```

Each controller gets a label on its first HELLO or press
(`{"airbuzz":"label",…}`). Play the Pi by pasting Brian's judge
messages, one per line:

```json
{"type":"WINDOW_STATE","timestamp":0,"payload":{"windowId":"t1","windowState":"ARMED","isSteal":false,"earlyBuzzPenalty":false,"failedControllers":[]}}
```

Controllers go solid. Press two of them; the Host prints
`{"controllerId":"N"}` lines earliest first, then an
`{"airbuzz":"window",…}` diagnostic. Then:

```json
{"type":"BUZZ_ACCEPTED","timestamp":0,"payload":{"windowId":"t1","controllerId":"2","elapsedMs":0},"teamColor":[0,255,100]}
{"event":"CLOCK_START","durationMs":3000}
{"type":"RESET","timestamp":0,"payload":{}}
```

Winner fast-blinks and the others go dark; `{"event":"CLOCK_EXPIRED"}`
arrives after 3 s; RESET returns everyone to slow blink. Full capture
and every message type: `docs/host-pico.md`.

Label setup:

```json
{"airbuzz":"labels"}
{"airbuzz":"set_label","mac":"AA:BB:CC:DD:EE:01","id":"3"}
{"airbuzz":"clear_labels"}
```

### On Brian's Pi

Plug the Host into the Pi's USB and run Brian's server with
`HARDWARE_INPUT=1` and `PICO_PORT=/dev/ttyACM0` (or whatever the Host
enumerates as). Not yet tested on a real Pi.

## Install in the housing (production, not for the bench)

1. Flash and test on the bench first.
2. Button: 2 wires, existing button contacts → GPIO4 + GND.
3. Battery: red wire → slide switch → B+ pad, black → B-. Switch ON to
   charge via USB-C.
4. Light pipe over the RGB LED (S3, GPIO48).
5. Through-hole soldering only (wires to holes). No SMD components
   soldered to a PCB.

Controllers are updated over USB; no OTA on show day.

## Working in the repo

- `origin` is `dbetts-dev/airbuzz` (private). Branch → PR → CI green
  → merge.
- Bump `AIRBUZZ_FW_VERSION` in `lib/common/config.h` on behaviour
  changes. Packet-format changes mean reflashing every board together.

## Bench hub API (`host_single` only)

`host_single` is a standalone hub with Wi-Fi, kept as a bench / test
tool (no Pi needed). It is not the production Host and has a known
Wi-Fi jitter caveat. mDNS `airbuzz-host.local`, fallback AP
`AirBuzz-XXXX` at 192.168.4.1; its ESP-NOW channel follows the Wi-Fi
AP's. All REST calls need `X-AirBuzz-Token` (from `secrets.h`).

| Method | Path | Purpose |
| --- | --- | --- |
| GET | `/api/v1/state` | round, state, winner, last lock |
| GET | `/api/v1/players` | known controllers + heartbeat telemetry |
| GET | `/api/v1/health` | pre-show check: `ready`, counts, per-player status |
| POST | `/api/v1/config` | MAC → name / colour / enabled |
| POST | `/api/v1/arm` | `round_id`, `arm_set[]`, `fairness_window_ms` |
| POST | `/api/v1/reset` | back to IDLE |
| POST | `/api/v1/lock` | force lock |
| POST | `/api/v1/unlock` | LOCKED → ARMED, same round; the previous winner sits out until the next ARM/RESET (steal). During COLLECTING: cancels the window |
| WS | `/ws` | `press` / `lock` / `state` / `hello` / `heartbeat` events |

Example round:

```bash
T="X-AirBuzz-Token: <token>"; H=http://airbuzz-host.local/api/v1
curl -H "$T" $H/players
curl -X POST -H "$T" -H "Content-Type: application/json" \
  -d '{"round_id":1,"arm_set":["AA:BB:CC:DD:EE:01","AA:BB:CC:DD:EE:02"],"fairness_window_ms":15}' $H/arm
# press both; /ws sends a lock event with ranked presses
curl -X POST -H "$T" $H/reset
```
