# BuzzAir

> **New here? Start with [docs/handover.md](docs/handover.md)** — a fresh AI
> (or a fresh human) can take over from the repo alone, no conversation
> history needed. Project docs: [BuzzAirHost ↔ Pi protocol](docs/buzzair-host.md) ·
> [recommendations](docs/recommendations.md) · [plan](docs/plan.md) ·
> [roadmap](docs/roadmap.md) · [radio reliability](docs/radio-reliability.md) ·
> [integrity tests](docs/integrity-tests.md) ·
> [decisions](docs/decisions.md) ·
> [concept of operations](docs/concept-of-operations.md) ·
> [Brian integration](docs/brian-integration.md) ·
> [hardware reference](hardware/README.md).

> **Name:** BuzzAir was called AirBuzz until Dec 6, 2026. The code still
> uses the old name (`airbuzz_host`, `tools/airbuzz_cli.py`, the
> `"airbuzz"` JSON key, the `dbetts-dev/airbuzz` repo) until it is
> renamed too.

Drop-in wireless/battery core module retrofitting into customer-owned
hand-controller housings and buttons (RJ45 today), plus **BuzzAirHost**,
which arbitrates presses fairly and hands them to the game system.

The game system owns game logic. BuzzAirHost never decides game logic
— it timestamps presses on one clock, ranks them, and reports them.

**Firmware stack: plain Arduino / ESP-IDF via PlatformIO.**

## Architecture

```
[Controller 1] --ESP-NOW--\
[Controller 2] --ESP-NOW---> [BuzzAirHost] --USB serial--> [Brian's Pi] <--> tablet / TV app
[Controller N] --ESP-NOW--/   one ESP,       JSON lines     game-show server
                              no Wi-Fi                      (unchanged)
```

ESP-NOW channel: chosen per venue with a survey (default 6; the
bench runs on 1).

BuzzAirHost (firmware env **`airbuzz_host`**) plugs into the venue Pi's
USB in place of Brian's Buzz Pico and speaks the Pico's serial
protocol exactly, so **nothing changes on Brian's side**. The Pi does
the network side (tablet, TV, Wi-Fi). BuzzAirHost has no Wi-Fi at
all, so its radio never stalls on Wi-Fi scans or reconnects.

Protocol, real capture and bench results: **[docs/buzzair-host.md](docs/buzzair-host.md)**.
In short:

- **BuzzAirHost → Pi:** `{"controllerId":"N"}` per press, earliest
  first; `{"event":"CLOCK_EXPIRED"}` when a clock it was told to run
  ends.
- **Pi → BuzzAirHost:** Brian's judge messages (`WINDOW_STATE`,
  `BUZZ_ACCEPTED`, `RESET`, …) and LED commands (`CLOCK_START`,
  `CLOCK_STOP`, `LED_EFFECT`, …). BuzzAirHost mirrors them onto the
  controller LEDs and drops presses from `failedControllers`.
- **Diagnostics** are JSON lines with an `"airbuzz"` key; Brian's
  parser ignores them.
- **IDs:** each controller MAC gets a fixed label `"1"`–`"20"`, stored
  in BuzzAirHost's NVS (survives reset and reflash).
- **Delivery:** presses are acknowledged and resent until they arrive;
  BuzzAirHost drops repeats and counts lost presses. Health, a
  pre-show "ready" check, a channel survey and a test mode (synthetic
  presses, no button needed) — see
  [docs/radio-reliability.md](docs/radio-reliability.md).

Not done yet: the 320-LED perimeter strip the Buzz Pico drives, and a
test on a real Pi — see `docs/buzzair-host.md` open items.

### Fairness

Controllers timestamp the press in the button ISR. Controller clocks
are not synchronised, so each press carries `age_us` (time since the
ISR on the controller's own clock) and BuzzAirHost places it on **its
own** clock: `press_us = micros() at receive − age_us` (`PressPacket`
in `lib/common/packet.h`). The first press opens a 15 ms window;
every press in the window is sent to the Pi earliest first. Brian's
judge accepts the first line it reads, so it agrees with BuzzAirHost's
ranking. Each press is one button edge (debounced 20 ms), so holding
a button down never sends repeats. Measured (test mode, Dec 4):
presses ≥ 2 ms apart ranked correctly in all but 1 of ~400 rounds,
~1 ms apart ~99 %; on a channel shared with busy Wi-Fi the radio's
own retries add errors, so pick a quiet channel.

### Firmware targets

| Env | Board | Role | Status |
| --- | --- | --- | --- |
| `controller` | C3 SuperMini HW-466AB | controller | bench, fw 0.6.0 |
| `controller_s3` | S3 SuperMini | production controller | compiles; boards in transit |
| `airbuzz_host` | Seeed XIAO ESP32-C3 (ext. antenna) | BuzzAirHost | bench, fw 0.6.1 |

CI builds all three on every PR (`.github/workflows/build.yml`).

## Hardware

Bench prototype: 4× ESP32-C3 SuperMini HW-466AB as controllers
(boards 23–26) and a Seeed XIAO ESP32-C3 with external antenna as
BuzzAirHost (board 13, A-01 antenna) — MACs and roles in `docs/handover.md`. Production controller:
ESP32-S3 SuperMini (DWEII 10-pack ordered Dec 4, 2026). Datasheets,
pin facts and photos live in [`hardware/`](hardware/README.md).

| | C3 HW-466AB (bench) | S3 SuperMini (production controller) |
| --- | --- | --- |
| Board (PlatformIO) | `esp32-c3-devkitm-1` | `esp32-s3-devkitc-1`, flash 4 MB, PSRAM opi 2 MB |
| Chip | ESP32-C3FH4, 160 MHz | ESP32-S3FH4R2, dual-core 240 MHz |
| Onboard BOOT button | GPIO9 (press after boot) | GPIO0 (press after boot) |
| LED | blue, GPIO8, active-low | WS2812 RGB, GPIO48 |
| Customer button | GPIO4 + GND | GPIO4 + GND |
| Battery | none (USB-powered) | B+/B- pads + 4054-type charger |
| Antenna | ceramic | ceramic (not the PCB antenna originally asked for) |

BuzzAirHost is USB-powered from the Pi and can stay a C3.

**Controller LED states.** C3 (blue only): slow blink = idle,
solid = armed, fast blink = winner, off = locked out. S3 RGB
placeholder: idle slow-blink blue, armed solid white, winner
fast-blink green, locked out off, brightness 80/255.

**Battery — still a stub.** `read_battery_mv()` in
`src/controller/main.cpp` returns -1, reported as `battery_mv: null`.
No reliable S3 SuperMini schematic exists; measure on a real board
(the listing shows a `BAT` pad worth checking), check for a divider
to a GPIO, and if none, add one (e.g. 100k + 100k, BAT → ADC1 GPIO1).
Do not guess a pin. S3 draws ~88–91 mA receiving; expect ~4.7 h
always-armed on 500 mAh.

**S3 arrival checklist — before trusting the batch.** The red part
marked "C3" in listing photos is the ceramic antenna, not a chip
marking.

1. Chip top marking reads `ESP32-S3FH4R2`.
2. Back silkscreen reads `Super Mini / ESP32-S3` (the DWEII listing
   shows no `HW-747` line — record what is there).
3. B+/B- pads are present by the USB-C connector. Check what the
   `BAT` pad at the USB end connects to.
4. Flash `controller_s3`; the boot log should say `S3 SuperMini` and
   the RGB should slow-blink blue. The LED is GRB (`NEO_GRB` in
   `src/controller/main.cpp`, checked on the DWEII boards); if a
   winner shows red instead of green, the order differs.
5. If they are actually C3s (no pads, no RGB), flash `controller`
   — they work, but are not production boards.

## Radio and telemetry

- **Channel.** Default 6; **pick a quiet one at every venue**:
  `{"airbuzz":"survey"}` lists nearby Wi-Fi per channel and recommends
  1, 6 or 11; `{"airbuzz":"set_channel","channel":N}` stores it in
  BuzzAirHost's NVS. BuzzAirHost beacons every 500 ms; controllers
  scan 1, 6, 11, then the rest at boot, and re-scan after 3 s without
  a beacon, so they follow a channel change on their own. The beacon
  also sets `BEACON_FLAG_FORWARD_ALL`, so controllers send every press
  (needed for Brian's clock votes).
- **Presses** go unicast to BuzzAirHost and are resent (up to 6
  attempts) until the radio acknowledges them.
- **Game state to controllers** (IDLE / ARMED + eligible list /
  LOCKED + winner) rides in the beacon with a `state_seq`; on a change
  it is sent 3× 20 ms apart, then every 500 ms. A controller that
  missed it or rebooted catches up within 0.5 s. It only drives LEDs.
- **Heartbeat and health.** Controllers send a HELLO every 5 s (uptime,
  channel, fw, battery, send counters). BuzzAirHost marks each one
  alive / stale (12 s) / offline (30 s) and answers
  `{"airbuzz":"status"}` with per-controller stats and `"ready"`.
- **Wi-Fi modem sleep is off** on both roles.

## Getting started

### Toolchain

VS Code + **PlatformIO IDE** extension; open this folder. No secrets
file is needed.

### Build

```bash
pio run -e controller
pio run -e airbuzz_host
pio run -e controller_s3
```

### Flash — USB only

Use a **known-good USB-C data cable** (charge-only cables don't show
up as a port at all). The SuperMini has native USB only
(`ARDUINO_USB_CDC_ON_BOOT=1` in `platformio.ini`).

```bash
pio run -t upload -e controller   --upload-port COMx   # same binary for every controller
pio run -t upload -e airbuzz_host --upload-port COMy
```

- A board can stay silent in download mode after flashing — press RST.
- If upload fails ("No serial data received"): hold BOOT, tap RST,
  release BOOT, upload again.
- Force-killing a program that holds the COM port can stall the
  board's USB until RST. Close ports cleanly.

### Talk to BuzzAirHost without a Pi

Open BuzzAirHost's port at 115200 (any serial terminal). At boot:

```json
{"airbuzz":"ready","role":"AirBuzzHost","fw":"0.6.0","channel":6,"window_ms":15}
```

Each controller gets a label on its first HELLO or press
(`{"airbuzz":"label",…}`). Play the Pi by pasting Brian's judge
messages, one per line:

```json
{"type":"WINDOW_STATE","timestamp":0,"payload":{"windowId":"t1","windowState":"ARMED","isSteal":false,"earlyBuzzPenalty":false,"failedControllers":[]}}
```

Controllers go solid. Press two of them; BuzzAirHost prints
`{"controllerId":"N"}` lines earliest first, then an
`{"airbuzz":"window",…}` diagnostic. Then:

```json
{"type":"BUZZ_ACCEPTED","timestamp":0,"payload":{"windowId":"t1","controllerId":"2","elapsedMs":0},"teamColor":[0,255,100]}
{"event":"CLOCK_START","durationMs":3000}
{"type":"RESET","timestamp":0,"payload":{}}
```

Winner fast-blinks and the others go dark; `{"event":"CLOCK_EXPIRED"}`
arrives after 3 s; RESET returns everyone to slow blink. Full capture
and every message type: `docs/buzzair-host.md`.

Label setup:

```json
{"airbuzz":"labels"}
{"airbuzz":"set_label","mac":"AA:BB:CC:DD:EE:01","id":"3"}
{"airbuzz":"forget","id":"3"}
{"airbuzz":"clear_labels"}
```

Health, channel and tests — easiest with `tools/airbuzz_cli.py`
(needs `pip install pyserial`; opens the port without resetting the
board):

```bash
python tools/airbuzz_cli.py COM18 status        # health + "ready"
python tools/airbuzz_cli.py COM18 survey        # Wi-Fi per channel
python tools/airbuzz_cli.py COM18 channel 1
python tools/airbuzz_cli.py COM18 soak --count 2000 --interval-ms 10
python tools/airbuzz_cli.py COM18 tie --rounds 200 --spacing-us 1000
```

While a test runs, BuzzAirHost sends nothing to the Pi.

**Integrity suite** — proves BuzzAir against the wired Buzz Pico
(delivery, end-to-end lines, lockout, ordering, clock, channel move)
and writes a report: `python tools/integrity_suite.py COM18`. See
[docs/integrity-tests.md](docs/integrity-tests.md).

### On Brian's Pi

Plug BuzzAirHost into the Pi's USB and run Brian's server with
`HARDWARE_INPUT=1` and `PICO_PORT=/dev/ttyACM0` (or whatever it
enumerates as). Not yet tested on a real Pi.

## Install in the housing (production, not for the bench)

1. Flash and test on the bench first.
2. Button: 2 wires, existing button contacts → GPIO4 + GND.
3. Battery: red wire → slide switch → B+ pad, black → B-. Switch ON to
   charge via USB-C. (Roadmap R1 replaces the switch with a soft power
   latch — `docs/roadmap.md`.)
4. Light pipe over the RGB LED (S3, GPIO48).
5. Through-hole soldering only (wires to holes). No SMD components
   soldered to a PCB.

Controllers are updated over USB; no OTA on show day.

## Working in the repo

- `origin` is `dbetts-dev/airbuzz` (private). Branch → PR → CI green
  → merge.
- Bump `AIRBUZZ_FW_VERSION` in `lib/common/config.h` on behaviour
  changes. Packet-format changes mean reflashing every board together.
- The earlier Wi-Fi hub designs (Host-A + Host-B, `host_single`, REST
  + WebSocket API) were removed Dec 4, 2026; they are in git history
  before that date.
