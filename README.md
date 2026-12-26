<p align="center">
  <img src="design/buzzair-mark.svg" alt="BuzzAir" width="160">
</p>

# BuzzAir

Wireless, battery-powered buzzers for a live game show. BuzzAir is a
drop-in core module that goes inside hand-controller housings and
buttons the customer already owns (RJ45 cables today), plus
**BuzzAirHive**, which ranks presses fairly and hands them to the game
system.

The game system owns the game logic. BuzzAirHive never decides game
logic: it timestamps presses on one clock, ranks them, and reports
them.

> **Name:** BuzzAir was called AirBuzz until Dec 6, 2026; the code and
> the repo were renamed on Dec 8 (fw 0.10.0). Older test reports and
> results keep the old names. Two things keep `airbuzz` on purpose:
> BuzzAirHive's NVS namespace (renaming it would lose the stored
> labels, channel and rate) and the old `"airbuzz"` command key, which
> BuzzAirHive still accepts.

## How it fits together

```
[Controller 1] --ESP-NOW--\
[Controller 2] --ESP-NOW---> [BuzzAirHive] --USB serial--> [Brian's Pi] <--> tablet / TV app
[Controller N] --ESP-NOW--/   one ESP,       JSON lines     game-show server
                              no Wi-Fi                      (unchanged)
```

- **BuzzAirHive** plugs into the venue Pi's USB in place of Brian's
  wired Buzz Pico and speaks the Pico's serial protocol exactly, so
  **nothing changes on Brian's side**. It has no Wi-Fi, so its radio
  never stalls on scans or reconnects.
- **Controllers** send each press over ESP-NOW. Every press is
  acknowledged and resent until it arrives. Production controllers
  are S3 SuperMinis, with an RGB LED that follows the game (armed,
  winner, locked out).
- **LED shows** (bench and demo): while the game is idle, BuzzAirHive
  can run light shows on every controller in step — it broadcasts
  the show time, and each controller draws its own part. The
  controllers never talk to each other.
- **Fairness:** each press is timestamped in the button interrupt and
  placed on BuzzAirHive's clock. Presses within 15 ms of the first are
  sent to the Pi earliest first, and Brian's judge accepts the first
  line it reads.
- **Controller numbers** `"1"`–`"20"` are fixed per controller (by
  MAC), stored on BuzzAirHive, and match the numbers printed on the
  housings.

## Status (Dec 9, 2026)

- Firmware **0.12.0** on BuzzAirHive and all 14 bench controllers
  (10 S3 SuperMinis, 4 C3 SuperMinis).
- Integrity suite **11 / 11** with 14 controllers: 0 presses lost in
  42 000, every press reaches the Pi exactly once, and the first press
  is reported first in **every** round at gaps of 1–5 ms (200 / 200
  each), 198 / 200 at 0.5 ms, and in 10 000 / 10 000 rounds at 10 ms
  ([integrity tests](docs/integrity-tests.md)).
- **LED shows** (0.11.0, bench and demo only): 12 effects plus a
  demo run in step on all controllers; measured flashes 1–1.5 ms
  apart (median). See [operations](docs/operations.md) and
  [BuzzAirHive commands](docs/buzzair-hive.md).
- **Channel picked at every boot** (0.12.0): BuzzAirHive scans and
  moves only for a clear gain; or fix one by hand. **Blinks in step**
  on every controller, from the Hive's clock.
- **GPIO4 game button** (controllers 1.2.0): an external button on
  GPIO4 + GND, OR-ed with BOOT ([wiring](docs/images/controller-gpio4-button.png)).
- **S3s only for production controllers** (Dec 9); 10 more on order.
  The 4 C3s stay as bench boards.
- **Not yet done:** a test on a real Pi with Brian's server, range at
  show distance, the battery, and the
  320-LED perimeter strip. See the [roadmap](docs/roadmap.md).

## Documents

| Read | For |
| --- | --- |
| [docs/quick-start.md](docs/quick-start.md) | **Start here:** one page from charged parts to a game ([PDF](docs/pdf/BuzzAir-Quick-Start.pdf)) |
| [docs/manual.md](docs/manual.md) | **Operating manual:** setup, running a game, the console, numbers, shows, sleep, updates, troubleshooting ([PDF](docs/pdf/BuzzAir-Operating-Manual.pdf); rebuild with `python tools/docs_pdf/build.py`) |
| [docs/operations.md](docs/operations.md) | Running it: the bench fleet and numbers, setting up a show, playing, flashing and maintenance, failure modes |
| [docs/console.md](docs/console.md) | BuzzAir Console: the live laptop web page for BuzzAirHive, and how to use each screen |
| [docs/pi-bridge.md](docs/pi-bridge.md) | Running the console on the Pi beside Brian's game (built, not yet installed) |
| [docs/buzzair-hive.md](docs/buzzair-hive.md) | BuzzAirHive ↔ Pi protocol and every `"buzzair"` command and response |
| [docs/radio-reliability.md](docs/radio-reliability.md) | How presses are delivered, health, channel and press rate, test mode |
| [docs/integrity-tests.md](docs/integrity-tests.md) | The suite that proves BuzzAir against the wired Buzz Pico, and its results |
| [docs/battery-test.md](docs/battery-test.md) | Measuring a controller's runtime on its cell |
| [docs/hive-bridge.md](docs/hive-bridge.md) | Hive Bridge: the Pi replacement — console, judge and server link built and bench-tested; USB hosting of the Hive untried |
| [docs/buzztouch.md](docs/buzztouch.md) | BuzzTouch: the 3.5" touch screen (board #21). Party mode runs a quiz with scores over ESP-NOW, no server or wire; updates by radio through the Hive (on #21, touch not yet checked) |
| [docs/roadmap.md](docs/roadmap.md) | Next steps, open questions, planned work (R1: no power switch) |
| [docs/history.md](docs/history.md) | What was built and verified, by date; board moves |
| [docs/decisions.md](docs/decisions.md) | Standing constraints, design decisions and why |
| [docs/plan.md](docs/plan.md) | Product plan: the module, fleet and cost |
| [docs/brian-integration.md](docs/brian-integration.md) | Review of Brian's game system (Dec 3) |
| [hardware/](hardware/README.md) | Boards, pins, LEDs, datasheets, new-board checklist |
| [docs/archive/](docs/archive/) | Superseded records: Dec 2 technical brief, Dec 3 bench recommendations |

## Building the firmware

To run a show, see the [quick start](docs/quick-start.md). To build and
flash: VS Code with the **PlatformIO IDE** extension; open this folder. No
secrets file is needed.

| Env | Board | Role |
| --- | --- | --- |
| `controller_s3` | ESP32-S3 SuperMini | production controller |
| `controller` | ESP32-C3 SuperMini HW-466AB | bench controller |
| `buzzair_hive` | Seeed XIAO ESP32-C3 (external antenna) | BuzzAirHive |
| `hive_bridge` | Adafruit ESP32-S3 Feather w/ STEMMA QT | Hive Bridge ([docs/hive-bridge.md](docs/hive-bridge.md)) |
| `buzztouch_c5` | DFRobot FireBeetle 2 ESP32-C5 + 3.5" touch (#21) | BuzzTouch party mode ([docs/buzztouch.md](docs/buzztouch.md)) |

```bash
pio run -e controller_s3                                    # build
pio run -t upload -e controller_s3 --upload-port COMx       # flash (USB data cable)
python tools/buzzair_cli.py COM18 status                   # BuzzAirHive health
py tools/buzzair_console.py COM18                           # live web console, http://localhost:8765
python tools/integrity_suite.py COM18                       # full integrity run, ~6 min
```

Every controller runs the same binary; its identity is its MAC.
Flashing tips and USB quirks: [operations](docs/operations.md#flashing-and-maintenance).

To try BuzzAirHive without a Pi, open its port at 115200 and paste
Brian's judge messages, one per line:

```json
{"type":"WINDOW_STATE","timestamp":0,"payload":{"windowId":"t1","windowState":"ARMED","isSteal":false,"earlyBuzzPenalty":false,"failedControllers":[]}}
```

Controllers go solid; press two and BuzzAirHive prints
`{"controllerId":"N"}` lines, earliest first. The rest of the
messages: [docs/buzzair-hive.md](docs/buzzair-hive.md).

## Repo layout

```
README.md                   # this file
platformio.ini              # 3 envs
lib/common/config.h         # channel, pins, fw version, fairness window, rates
lib/common/packet.h         # ESP-NOW packet formats
src/controller/main.cpp     # controller (C3 and S3)
src/buzzair_hive/main.cpp   # BuzzAirHive
src/hive_bridge/main.cpp    # Hive Bridge: Wi-Fi setup, console, judge, server link
tools/buzzair_cli.py        # laptop CLI: status, labels, survey, channel, soak, tie
tools/buzzair_console.py    # laptop web console (+ .html page, console_tags.json)
tools/integrity_suite.py    # integrity suite (Markdown report + JSON)
docs/                       # see the table above
docs/test-reports/          # one report per suite run
tests/results/              # raw JSON from suite runs
hardware/                   # boards, parts, datasheets, photos
.github/workflows/build.yml # CI: builds every env on PRs and main (skips docs-only changes)
```

## Working in the repo

- `origin` is `dbetts-dev/BuzzAir` (public). Branch → PR → CI green
  → merge. Docs and code PRs merge once CI is green; CI workflow and
  other changes need Dave's OK first. A PR that only touches docs,
  design, hardware, tests or markdown has no build to wait for.
- Bump `BUZZAIR_FW_VERSION` in `lib/common/config.h` on behavior
  changes. A packet format change means reflashing every board
  together (see the compatibility notes in
  [history](docs/history.md)).
- The earlier Wi-Fi hub designs (Host-A + Host-B, `host_single`, REST
  + WebSocket API) were removed Dec 4, 2026; they are in git history
  before that date.

## License

The firmware, tools, docs and case designs are MIT-licensed (see `LICENSE`).
The two Espressif datasheets under `hardware/*/datasheets/` are Espressif's
documents, included for reference, and are not covered by that license.
Library dependencies keep their own licenses.
