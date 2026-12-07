# BuzzAir — Handover for a fresh AI session

Read this file cold and you can continue the work. No conversation
history needed. The repo is the source of truth. Last refreshed
Dec 6, 2026 (fw 0.6.x on all boards: acked presses, health, test
mode, channel select, game state in the beacon; BuzzAirHost is
board 13, a Seeed XIAO ESP32-C3 with an A-01 external antenna; the
first S3 SuperMini runs as a controller).

Read next, in this order:

1. `docs/buzzair-host.md` — BuzzAirHost ↔ Pi protocol, real serial
   capture, bench results, open items.
2. `docs/radio-reliability.md` — how presses are delivered, health,
   channel survey, test mode, measured results.
   `docs/integrity-tests.md` — the suite that proves BuzzAir against
   the wired Buzz Pico, and its latest results.
3. `docs/recommendations.md` — Dec 3–4 bench findings and the
   prioritised work list.
4. `README.md` — architecture, targets, hardware, getting started.

## What BuzzAir is

A drop-in wireless/battery core module for hand-controller housings
and buttons the customer already owns (RJ45 cables today), plus
**BuzzAirHost**, which arbitrates presses fairly. Product name:
**BuzzAir** (chosen Dec 2, 2026).

- Customer: the game-system creator, Brian Cunningham — his system
  is client/server software on a tablet and a TV web app for players
  (`brianncunningham/game-show`, public). See
  `docs/brian-integration.md`.
- Customer owns the housings and buttons; Dave sells the wireless /
  battery core module for the hand controllers and BuzzAirHost.
- The gaming system owns game logic. BuzzAirHost never decides game
  logic — it timestamps, ranks and reports presses.
- Pitch: "Keep your buzzers. Cut the cable." / "Prove the winner."

## Current state (Dec 5, 2026)

- **BuzzAirHost** (env `airbuzz_host`, one ESP, no Wi-Fi) plugs into
  Brian's venue Pi over USB in place of his Buzz Pico and speaks the
  Pico's JSON-lines serial protocol exactly. **Nothing changes on
  Brian's side.** Verified on the bench with the laptop playing the
  Pi; **not yet tested on a real Pi.**
- fw 0.5.0 (Dec 4): presses are acknowledged and resent; BuzzAirHost
  tracks controller health, has a pre-show `ready` check, a channel
  survey + `set_channel`, and a test mode (soak / tie) driven by
  `tools/airbuzz_cli.py`. fw 0.6.0: the game state rides in the
  beacon, so a controller that missed a change or rebooted mid-round
  catches up within 0.5 s. Measured: 0 lost in 6000 presses; presses
  ≥ 2 ms apart ranked correctly in all but 1 of ~400 rounds. **A busy
  Wi-Fi channel is the main fairness risk** — survey and pick a quiet
  channel at each venue.
- Bench controllers are ESP32-C3 SuperMini boards, USB-powered, no
  battery. BuzzAirHost is a Seeed XIAO ESP32-C3 with an external
  (U.FL) antenna since Dec 5; same `airbuzz_host` build — the host
  uses no GPIOs, only USB and the radio.
- Production controller is the ESP32-S3 SuperMini. `controller_s3`
  compiles but has **never been flashed**. **1× DWEII 10-pack ordered
  Dec 4, 2026** ($35.99), in transit — details and listing photos in
  `hardware/esp32-s3-supermini-hw747/README.md`.
- Repo cleaned up Dec 4: only `controller`, `controller_s3` and
  `airbuzz_host` remain. The earlier Wi-Fi hub designs (Host-A +
  Host-B split, `host_single`, REST + WebSocket API, `secrets.h`)
  were removed; they are in git history before the cleanup PR.
  `host_pico` was renamed `airbuzz_host`.
- GitHub: **`dbetts-dev/airbuzz`**, private, branch `main`. CI builds
  all 3 envs on every push to `main` and every PR.

### Bench boards

| Board | MAC | Firmware | Role / label | Port (Dave's laptop) |
| --- | --- | --- | --- | --- |
| 13 (XIAO C3, A-01 antenna) | `AC:27:6E:FA:B8:CC` | `airbuzz_host` 0.7.1 | BuzzAirHost | COM18 |
| 25 | `48:F6:EE:16:9F:4C` | `controller` 0.7.1 | `"11"` | COM14 |
| 23 | `30:ED:A0:5B:6B:78` | `controller` 0.7.1 | `"12"` | COM12 |
| 26 | `48:F6:EE:16:98:9C` | `controller` 0.7.1 | `"13"` | COM15 |
| 24 | `48:F6:EE:16:A0:88` | `controller` 0.7.1 | `"14"` | COM13 |
| 30 (S3 SuperMini) | `90:DA:72:73:64:B8` | `controller_s3` 0.7.1 | `"1"` | COM17 |
| 31 | `D4:05:92:49:8F:34` | `controller_s3` 0.7.1 | `"2"` | COM19 |
| 32 | `90:DA:72:73:5C:E4` | `controller_s3` 0.7.1 | `"3"` | COM27 |
| 33 | `90:DA:72:73:5D:F4` | `controller_s3` 0.7.1 | `"4"` | COM26 |
| 34 | `90:DA:72:73:6B:A8` | `controller_s3` 0.7.1 | `"5"` | COM25 |
| 35 | `90:DA:72:73:4C:9C` | `controller_s3` 0.7.1 | `"6"` | COM24 |
| 36 | `90:DA:72:74:0D:30` | `controller_s3` 0.7.1 | `"7"` | COM21 |
| 37 | `D4:05:92:49:8D:68` | `controller_s3` 0.6.2 | `"8"` | COM20 |
| 38 | `90:DA:72:74:13:F0` | `controller_s3` 0.7.1 | `"9"` | COM23 |
| 39 | `90:DA:72:73:A1:20` | `controller_s3` 0.7.1 | `"10"` | COM22 |

Board numbers are the owner's physical labels (inventory:
`BOARD_INVENTORY.md` in `dbettinger/ha_config`, #1–26 so far; the DWEII S3
SuperMinis are #30–39, not in the inventory yet). Since Dec 6 the S3s
are controllers `"1"`–`"10"` in board order (#30 → `"1"` … #39 →
`"10"`), set with `set_label`; future S3s take `"11"`–`"20"`. The
C3s are parked on `"11"`–`"14"` until then. Physical 1–20 labels on
the controllers should match these numbers. BuzzAirHost history: board 24
until Dec 5, board 14 (XIAO C3, whip antenna) Dec 5 — its acks often
did not reach the controllers, see `docs/integrity-tests.md` — board
13 since Dec 6. Board 14 is unplugged. Moving the host to a new board
starts with empty NVS: it comes up on channel 6 and labels
controllers in the order it hears them. Re-apply with `clear_labels`,
`set_label` per MAC and `set_channel` (send `set_channel` on its own
line after the others settle). After `pio run -t upload`, esptool's
default RTS reset left board 14 and the S3 in the ROM bootloader;
`platformio.ini` now sets `board_upload.after_reset = watchdog-reset`,
which starts the app. By hand: `esptool --before no-reset --after
watchdog-reset chip-id`. Flashing with esptool directly (e.g. to
follow boards by MAC while their COM port moves) needs `--flash-mode
dio`, as PlatformIO writes it: a `qio` image header leaves the S3 in a
watchdog boot loop (`ets_loader.c 79`). New S3s ship with firmware
that boot-loops, so they drop off USB every 2–3 s until flashed.

Windows keeps each board's COM number (keyed by its MAC), whichever
USB port or hub it is on. Labels and the channel live in BuzzAirHost's
NVS (namespace `airbuzz`) and survive reset and reflash. **BuzzAirHost
is on channel 1** (set Dec 4 after a survey; the home router is on 6).
0.5.0 changed the press/HELLO format (a 0.4.x controller shows
`offline`); 0.6.0 changed the beacon. A 0.5.0 controller under a 0.6.0
host still delivers presses, but its LED no longer follows the game
(its `round` in `status` stays 0). Controllers 1–3 are on 0.6.0,
controller 4 and BuzzAirHost on 0.6.1 (test hooks only, no packet
change).

## Repo layout

```
airbuzz/
  README.md                   # architecture, targets, hardware, getting started
  .github/workflows/build.yml # CI: pio run for all 3 envs
  docs/
    handover.md               # this file
    buzzair-host.md           # BuzzAirHost <-> Pi protocol, capture, results
    recommendations.md        # bench results + prioritised next work
    radio-reliability.md      # delivery, health, channel, test mode, results
    integrity-tests.md        # the integrity suite vs the wired Pico
    test-reports/             # one generated report per suite run
    roadmap.md                # decided-direction items (R1: no power switch)
    brian-integration.md      # review of Brian's system (Dec 3)
    plan.md                   # product plan (Rev 2, updated)
    decisions.md              # design decisions and why
    concept-of-operations.md  # charge / set up / play, failure modes
    archive/technical-brief.md # Dec 2 sales brief (old two-host design)
  hardware/                   # specs, datasheets, schematics, mechanicals, photos
    esp32-c3-supermini-hw466ab/  # bench board
    esp32-s3-supermini-hw747/    # production controller board
    common/                   # battery, switch, light pipe, buttons, housings
  platformio.ini              # 3 envs (below)
  lib/common/config.h         # channel, pins, fw version, fairness window
  lib/common/packet.h         # ESP-NOW packet structs
  src/controller/main.cpp     # buzzer core
  src/airbuzz_host/main.cpp   # BuzzAirHost (USB serial to Brian's Pi)
  tools/airbuzz_cli.py        # laptop CLI: status, survey, channel, soak, tie
  tools/integrity_suite.py    # integrity suite (report + JSON)
  tests/results/              # raw JSON from suite runs
```

## Targets

| Env | Board | Role |
| --- | --- | --- |
| `controller` | `esp32-c3-devkitm-1` | C3 bench controller |
| `controller_s3` | `esp32-s3-devkitc-1`, 4 MB flash, PSRAM 2 MB | S3 production controller |
| `airbuzz_host` | `esp32-c3-devkitm-1` | BuzzAirHost |

Pin differences (selected by `-D AIRBUZZ_S3`): BOOT button GPIO0 on
S3 (GPIO9 on C3); WS2812 RGB GPIO48 on S3 (blue LED GPIO8 on C3).
Production customer button is GPIO4 + GND on both boards; onboard
BOOT is bench-test only.

## Toolchain, build, flash, monitor

- PlatformIO, espressif32 platform, Arduino core 4.0. Dave's machine:
  Windows 11, VS Code + PlatformIO IDE; `pio` is on `PATH` (Python
  install's `Scripts/`, not `~/.platformio/penv`).
- Build: `pio run -e <env>`. No secrets file is needed.
- Flash: `pio run -t upload -e <env> --upload-port COMn`. Same binary
  for every controller — identity is the MAC.
- Monitor: 115200 baud. Controller boot prints `MAC=…`; BuzzAirHost
  boot prints `{"airbuzz":"ready","role":"AirBuzzHost",…}`.
- **C3 USB gotchas (seen repeatedly on the bench):**
  - A board can stay in download mode after flashing (silent) —
    press RST.
  - If upload fails with "No serial data received": hold BOOT, tap
    RST, release BOOT, upload again.
  - Force-killing a program that holds the COM port can stall the
    board's USB until RST. Close ports cleanly.
  - A board that doesn't enumerate at all (no `VID_303A` device) is
    usually on a charge-only cable.
- `tools/airbuzz_cli.py` (pyserial) drives BuzzAirHost from the laptop
  without resetting it. Any serial terminal also works: paste Brian's
  judge JSON lines; see `README.md` and `docs/buzzair-host.md`.

## What is done and verified

| Date | Work | fw | Verified |
| --- | --- | --- | --- |
| Dec 2–3 | Scaffold: controller + Wi-Fi hubs, ESP-NOW ch 6, 15 ms fairness window, HELLO heartbeat | 0.2.0 | builds |
| Dec 3 | S3 targets added (WS2812 RGB, S3 pins) | — | compile only |
| Dec 3 | Radio fix: Wi-Fi-off made every build deaf on core 4.0; MAC read fix | 0.2.x | 2 boards |
| Dec 3 | Fairness clock fix: rank on host clock (`rx_us − age_us`), channel beacon, held-at-ARM fix | 0.3.0 | 3 boards, both orders |
| Dec 3 | UNLOCK fix: previous winner sits out, others can steal | 0.3.1 | 3 boards, both directions |
| Dec 4 | BuzzAirHost (as `host_pico`): drop-in Buzz Pico (presses, clock votes, lockout, CLOCK_EXPIRED, LED mirroring, NVS labels, 3× command repeat, `BEACON_FLAG_FORWARD_ALL`) | 0.4.0 | 3 boards, laptop as Pi |
| Dec 4 | CI; repo cleanup to 3 envs; `host_pico` → `airbuzz_host` | 0.4.1 | CI |
| Dec 4 | Acked/resent presses, dedup + loss count, health + `ready`, channel survey/select, re-scan, test mode (soak / tie), modem sleep off | 0.5.0 | 3 boards: 6000/6000 soak, tie 200/200 at 1 ms (2 ctrl) |
| Dec 4 | Game state in the beacon (`state_seq`, 3× burst on change), eligible list up to 20, `round` in `status` | 0.6.0 | board 26 reset mid-round recovered state; soak 6000/6000 |
| Dec 5 | Integrity suite (`tools/integrity_suite.py`); BuzzAirHost e2e test hooks + `lat_us` | 0.6.1 (host) | full run, `docs/test-reports/2026-12-05-integrity.md` |
| Dec 5 | BuzzAirHost moved to board 14 (XIAO C3, ext. antenna); board 24 → controller `"4"` | 0.6.1 | **8 / 11**: 158 lost, acks from host not reaching controllers 1/2 — open, see `docs/integrity-tests.md` |
| Dec 5 | S3 SuperMini boots (4 MB flash, quad PSRAM), MAC from eFuse, WS2812 is GRB, watchdog reset after flashing | 0.6.2 | S3 = controller `"5"`: LED colors and BOOT button checked |
| Dec 6 | BuzzAirHost moved to board 13 (XIAO C3, A-01 antenna) | 0.6.2 (host) | **10 / 11** with 5 controllers: soak 0 / 15 000, channel 0 / 1000; burst lost 1302 / 5000 — open |
| Dec 6 | S3 SuperMinis #31–39 flashed as controllers `"6"`–`"14"`; board 24 → 0.6.2 | 0.6.2 | 12 live controllers: soak 300 / 300 each, 0 resends; armed white and BOOT checked on all, winner green on #31 |
| Dec 7 | Host receive queue 32 → 256, `rx_drops` / `hello_drops` in `status`, loop wakes on each press; tie test takes `ids`; suite order test covers 2 / 5 ms with fewer controllers | 0.6.3 (host) | 14 controllers: e2e / lockout / order pass; soak and burst lose above ~700 presses / s total — channel capacity, not the host (`docs/integrity-tests.md`) |
| Dec 7 | Press PHY rate set by the host (`set_rate`, default 12 Mbps, in the beacon; 1 Mbps fallback from the 3rd attempt); controller press queue 8 → 32; HELLO unicast to the host once known; host USB TX buffer 8 KB, diagnostics yield to game lines, `serial_short` / `diag_skipped`; soak start re-sent until every controller has started | 0.7.1 | **11 / 11** with 14 controllers: soak 0 / 42 000, burst 0 / 14 000, e2e 14 000 / 14 000, channel 0 lost; HELLO loss 15–28 % → 0 |

The Dec 3 bench tests ran on the old `host_single` Wi-Fi hub; the
fairness and UNLOCK logic they verified lives on in BuzzAirHost.
Details and captures: `docs/recommendations.md`, `docs/buzzair-host.md`.

## Not done / not yet tested

- **Real Pi with Brian's server** (`HARDWARE_INPUT=1`,
  `PICO_PORT=/dev/ttyACM0`): boot, server restart, `kill -9` of the
  server, USB unplug/replug. Main risk: the force-kill USB stall.
- 320-LED perimeter strip (the Buzz Pico drives it on GP20) — not
  implemented on BuzzAirHost; plan with Brian.
- Range / through-housing / crowded-venue radio tests at show distance.
- S3: first flash and the arrival checklist in `README.md`.
- Battery: `read_battery_mv()` is a stub (-1). Measure the S3 board's
  BAT node first — do not guess a pin. Show-length runtime untested.
- Dock/base for storing + charging — not designed.
- Game button on GPIO4: `CUSTOMER_BUTTON_PIN` is defined but the
  controller only reads BOOT, so a button wired to GPIO4 does nothing
  yet (roadmap R1, phase B0).

## Open questions

- **LED strip:** who drives the 320-LED strip if the Buzz Pico goes.
- **Labels:** first-come today. For a show, set them with
  `{"airbuzz":"set_label",…}` and print the number on each housing?
- **PCB vs ceramic antenna:** Dave originally wanted a PCB antenna;
  the SuperMini boards use a ceramic chip antenna. Unresolved.
- **S3 vs C3 current draw:** S3 RX ~88–91 mA, ~4.7 h always-armed on
  500 mAh. Cost was prioritised; runtime untested.
- **Second pack:** verify one DWEII board, then order a second pack
  for a 16–20 controller fleet. The listing shows no `HW-747`
  silkscreen and a `BAT` pad — check both on arrival.

## How to work in the repo

- Plain `git` + `gh` from Dave's machine; `origin` is
  `https://github.com/dbetts-dev/airbuzz.git`.
- Work on a branch and open a PR. Docs and code PRs: merge once CI is
  green. CI-workflow or other changes: ask Dave before merging.
  Commit or push only when Dave asks.
- Bump `AIRBUZZ_FW_VERSION` in `lib/common/config.h` on firmware
  behaviour changes. Packet-format changes need all boards reflashed
  together.

## Next steps, in priority order

1. Test BuzzAirHost on a real Pi with Brian's server (list above).
2. Agree the LED-strip plan and label setup with Brian.
3. Range / through-housing tests.
4. Try the venue setup steps (survey → set_channel → status
   `ready`, `concept-of-operations.md` phase 2) at a real venue.
5. S3 (10 boards in transit): run the arrival checklist, flash
   `controller_s3`, check the `BAT` pad, implement
   `read_battery_mv()`, runtime test.
6. Pilot: BuzzAirHost + 4 retrofitted controllers against Brian's
   real tablet/TV apps.
7. Then: order the second 10-pack, build the fleet, design the dock.

Roadmap (decided direction, not scheduled): `docs/roadmap.md`. R1 is
a soft power latch to remove the power switch; its phase B0 (GPIO4
as the game button, trace the S3 power path, measure sleep current)
is worth doing when the S3s arrive.

## Where the docs came from

The repo is the source of truth. `docs/plan.md`, `docs/decisions.md`,
`docs/concept-of-operations.md` and `docs/archive/technical-brief.md`
were carried over from the earlier presentation artifacts (plan web
artifact, 10-page brief PDF), which describe the old two-host Wi-Fi
design. Those artifacts are unchanged; fix the repo, not them.

## Standing constraints (from Dave)

- Through-hole soldering only: wires to holes OK, no SMD components
  soldered to a PCB.
- Firmware: plain Arduino/ESP-IDF in PlatformIO, NOT ESPHome.
  Dave has VS Code installed. Light theme preferred for apps/demos.
- Cost-optimised, offshore OK, long transit OK, small handheld.
- Current draw / lifetime secondary to cost.
- BuzzAirHost has no local buttons/LEDs other than power;
  arbitration stays on BuzzAirHost, not the gaming system.
- Stay on Brian's current API; nothing should require changes on his
  side for v1.
- Do not re-push closed threads: BeLite booking management, fridge
  GFCI alarm, home-protection plan, HA-MCP connection — all closed
  at Dave's request (not BuzzAir-related, just don't reopen them).
