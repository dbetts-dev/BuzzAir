# AirBuzz — Handover for a fresh AI session

Read this file cold and you can continue the work. No conversation
history needed. The repo is the source of truth. Last refreshed
Dec 4, 2026 (fw 0.4.0, `main` after PR #1).

Read next, in this order:

1. `docs/host-pico.md` — the current integration (hub = drop-in Buzz
   Pico), real serial capture, bench results, open items.
2. `docs/recommendations.md` — Dec 3–4 bench findings and the
   prioritised work list.
3. `README.md` — firmware, REST/WS API, telemetry, S3 arrival checklist.

## What AirBuzz is

A drop-in wireless/battery core module for hand-controller housings
and buttons the customer already owns (RJ45 cables today), plus a
Host box that arbitrates presses fairly. Product name: **AirBuzz**
(chosen Dec 2, 2026).

- Customer: the game-system creator, Brian Cunningham — his system
  is client/server software on a tablet and a TV web app for players
  (`brianncunningham/game-show`, public). See
  `docs/brian-integration.md`.
- Customer owns the housings and buttons; Dave sells the wireless /
  battery core module for the hand controllers and the Host box.
- The gaming system configures everything and owns game logic. The
  Host never decides game logic — it arbitrates presses and reports
  them.
- Pitch: "Keep your buzzers. Cut the cable." / "Prove the winner."

## Current state (Dec 4, 2026)

- **Integration route chosen: "Pico-only replacement".** The AirBuzz
  hub (`host_pico` env) plugs into Brian's venue Pi over USB in place
  of his Buzz Pico and speaks the Pico's JSON-lines serial protocol
  exactly. **Nothing changes on Brian's side.** Verified on the bench
  with the laptop playing the Pi; **not yet tested on a real Pi.**
- Controllers and hub are ESP32-C3 SuperMini prototypes, USB-powered,
  no battery. Firmware 0.4.0 on all three bench boards.
- Production board is the ESP32-S3 SuperMini HW-747. All four S3
  targets compile (locally and in CI) but have **never been flashed**.
- **S3 boards ordered Dec 4, 2026:** 1× DWEII 10-pack (ESP32-S3FH4R2
  SuperMini, $35.99) — in transit. Details and listing photos:
  `hardware/esp32-s3-supermini-hw747/README.md`. No fleet built.
- GitHub: **`dbetts-dev/airbuzz`**, private, branch `main`. CI builds
  all 9 envs on every push to `main` and every PR
  (`.github/workflows/build.yml`).

### Bench boards

| Board | MAC | Firmware | Role / label | Port (Dave's laptop) |
| --- | --- | --- | --- | --- |
| 24 | `48:F6:EE:16:A0:88` | `host_pico` 0.4.0 | hub | COM13 |
| 25 | `48:F6:EE:16:9F:4C` | `controller` 0.4.0 | `"1"` | COM14 |
| 23 | `30:ED:A0:5B:6B:78` | `controller` 0.4.0 | `"2"` | not connected (Dec 4) |

Labels live in the hub's NVS and survive reset and reflash. Board 24
no longer serves the REST API; reflash it with `host_single` for that.
Controller fw 0.4.0 works with any hub type — no controller reflash is
needed when switching hubs.

## Repo layout

```
airbuzz/
  README.md                  # firmware / API / telemetry / S3
  .github/workflows/build.yml # CI: pio run for all 9 envs
  docs/
    handover.md              # this file
    host-pico.md             # current integration: hub as drop-in Buzz Pico
    recommendations.md       # bench results + prioritised next work
    brian-integration.md     # review of Brian's system (Dec 3)
    plan.md                  # Rev 2 controller plan
    decisions.md             # design decisions and why
    concept-of-operations.md # charge / set up / play, failure modes
    technical-brief.md       # 10-page brief in Markdown
  hardware/                  # specs, datasheets, schematics, mechanicals, photos
    esp32-c3-supermini-hw466ab/  # bench prototype board
    esp32-s3-supermini-hw747/    # production controller board
    common/                  # battery, switch, light pipe, buttons, housings
  platformio.ini             # 9 envs (below)
  lib/common/config.h        # channel, pins, fw version, fairness window
  lib/common/packet.h        # ESP-NOW packet structs
  lib/common/telemetry.h     # alive/stale/offline thresholds + helpers
  lib/common/secrets.h       # GITIGNORED: Wi-Fi + API token (never commit/print)
  src/controller/main.cpp    # buzzer core
  src/host_pico/main.cpp     # hub for Brian's Pi (USB serial, no Wi-Fi)
  src/host_single/main.cpp   # standalone hub: ESP-NOW + Wi-Fi REST/WS on one board
  src/host_a/main.cpp        # split hub: arbiter (ESP-NOW only)
  src/host_b/main.cpp        # split hub: gateway (Wi-Fi REST + WS)
```

## All 9 targets

| Env | Board | Role |
| --- | --- | --- |
| `controller` | `esp32-c3-devkitm-1` | C3 controller |
| `host_pico` | `esp32-c3-devkitm-1` | C3 hub for Brian's Pi (USB serial) |
| `host_single` | `esp32-c3-devkitm-1` | C3 standalone hub (REST + WS) |
| `host_a` | `esp32-c3-devkitm-1` | C3 split-hub arbiter |
| `host_b` | `esp32-c3-devkitm-1` | C3 split-hub gateway |
| `controller_s3` | `esp32-s3-devkitc-1`, 4 MB flash, PSRAM 2 MB | S3 controller |
| `host_a_s3` | `esp32-s3-devkitc-1` | S3 split-hub arbiter |
| `host_b_s3` | `esp32-s3-devkitc-1` | S3 split-hub gateway |
| `host_single_s3` | `esp32-s3-devkitc-1` | S3 standalone hub |

There is no `host_pico_s3` yet; the hub can stay a C3.

Pin differences (selected by `-D AIRBUZZ_S3`): BOOT button GPIO0
on S3 (GPIO9 on C3); WS2812 RGB GPIO48 on S3 (blue LED GPIO8 on
C3); Host-A <-> Host-B UART RX GPIO11 on S3 (GPIO20 on C3 —
GPIO19/20 are native USB on the S3). Production customer button is
GPIO4 + GND on both boards; onboard BOOT is bench-test only.

## Toolchain, build, flash, monitor

- PlatformIO, espressif32 platform, Arduino core 4.0. Dave's machine:
  Windows 11, VS Code + PlatformIO IDE; `pio` is under
  `~/.platformio/penv/Scripts/`.
- Build: `pio run -e <env>`. CI does the same for all 9 envs.
- `secrets.h` is gitignored; without it, `config.h` falls back to
  placeholders (CI builds that way). Bench Wi-Fi is the home `_iot`
  SSID. Never commit or print `secrets.h` contents.
- Flash: `pio run -t upload -e <env> --upload-port COMn`. Same binary
  for every controller — identity is the MAC.
- Monitor: 115200 baud. Controller boot prints `MAC=…`; `host_pico`
  boot prints `{"airbuzz":"ready",…}`.
- **C3 USB gotchas (seen repeatedly on the bench):**
  - A board can stay in download mode after flashing (silent) —
    press RST.
  - If upload fails with "No serial data received": hold BOOT, tap
    RST, release BOOT, upload again.
  - Force-killing a program that holds the COM port can stall the
    board's USB until RST. Close ports cleanly.
  - A board that doesn't enumerate at all (no `VID_303A` device) is
    usually on a charge-only cable.
- Bench scripts (fake Pi, serial listener) were session scratch files,
  not in the repo. `host_pico` can be driven by any serial terminal by
  pasting Brian's judge JSON lines; see `docs/host-pico.md`.

## What is done and verified

| Date | Work | fw | Verified |
| --- | --- | --- | --- |
| Dec 2–3 | Scaffold: controller + host_a/host_b/host_single, ESP-NOW ch 6, 15 ms COLLECTING window, heartbeat telemetry (HELLO v2, alive/stale/offline, `/health`) | 0.2.0 | builds |
| Dec 3 | S3 targets added (WS2812 RGB, S3 pins) | — | compile only (Dec 4) |
| Dec 3 | Radio fix: Wi-Fi-off made every build deaf on core 4.0; MAC read fix; secrets moved to `secrets.h` | 0.2.x | 2 boards |
| Dec 3 | Fairness clock fix: rank on hub clock (`rx_us − age_us`), channel beacon, held-at-ARM fix | 0.3.0 | 3 boards, both orders |
| Dec 3 | UNLOCK fix: previous winner sits out, others can steal | 0.3.1 | 3 boards, both directions |
| Dec 4 | `host_pico`: drop-in Buzz Pico (presses, clock votes, lockout, CLOCK_EXPIRED, LED mirroring, NVS labels, 3× command repeat, `BEACON_FLAG_FORWARD_ALL`) | 0.4.0 | 3 boards, laptop as Pi |
| Dec 4 | CI for all 9 envs; `host_single_s3` build filter fixed | — | CI green (PR #1) |

Details and captures: `docs/recommendations.md`, `docs/host-pico.md`.

## Not done / not yet tested

- **Real Pi with Brian's server** (`HARDWARE_INPUT=1`,
  `PICO_PORT=/dev/ttyACM0`): boot, server restart, `kill -9` of the
  server, USB unplug/replug. Main risk: the force-kill USB stall.
- 320-LED perimeter strip (the Buzz Pico drives it on GP20) — not
  implemented on the hub; plan with Brian.
- Command robustness on `host_single`/`host_a` (only `host_pico`
  repeats commands 3×) — recommendations rec 3.
- Fairness for presses < 15 ms apart — needs a jig; humans can't
  test it.
- S3: first flash, arrival checks (chip `ESP32-S3FH4R2`, silkscreen
  `HW-747 V0.0.2`, B+/B- pads; if the winner LED shows red not green,
  change `NEO_RGB` to `NEO_GRB`).
- Battery: `read_battery_mv()` is a stub (-1). Measure the HW-747 BAT
  node first — do not guess a pin. Show-length runtime untested.
- `CMD_ARM` lists at most 8 MACs; fine for LEDs, revisit for 20.
- Dock/base for storing + charging — not designed.

## Open questions

- **LED strip:** who drives the 320-LED strip if the Buzz Pico goes.
- **Labels:** first-come today. For a show, set them with
  `{"airbuzz":"set_label",…}` and print the number on each housing?
- **PCB vs ceramic antenna:** Dave originally wanted a PCB antenna;
  the SuperMini boards use a ceramic chip antenna. Unresolved.
- **S3 vs C3 current draw:** S3 RX ~88–91 mA, ~4.7 h always-armed on
  500 mAh. Cost was prioritised; runtime untested.
- **Second pack:** 1× DWEII 10-pack ordered Dec 4 (not the ACEIRMC
  pack in the plan). Verify one board, then order a second pack for a
  16–20 controller fleet. The listing shows no `HW-747` silkscreen and
  a `BAT` pad — check both on arrival.
- **Brief vs repo conflicts** (repo is current): see
  `docs/technical-brief.md` and `docs/plan.md`.

## How to work in the repo

- Plain `git` + `gh` from Dave's machine; `origin` is
  `https://github.com/dbetts-dev/airbuzz.git`.
- Work on a branch, open a PR, let CI go green, then merge (Dave's
  approval). Commit or push only when Dave asks.
- Bump `AIRBUZZ_FW_VERSION` in `lib/common/config.h` on firmware
  behaviour changes. Packet-format changes need all boards reflashed
  together.

## Next steps, in priority order

1. Test `host_pico` on a real Pi with Brian's server (list above).
2. Agree the LED-strip plan and label setup with Brian.
3. Command robustness on the other hubs (rec 3).
4. < 15 ms fairness jig test.
5. S3 (10 boards in transit): run the arrival checklist, flash
   `controller_s3`, check the `BAT` pad, measure the
   battery node, implement `read_battery_mv()`, runtime test.
6. Pilot: one hub + 4 retrofitted controllers against Brian's real
   tablet/TV apps.
7. Then: order the second 10-pack, build the fleet, design the dock.

## Where the docs came from

The repo is the source of truth. `docs/plan.md`, `docs/decisions.md`,
`docs/technical-brief.md` and `docs/concept-of-operations.md` were
carried over from the earlier presentation artifacts (plan web
artifact, 10-page brief PDF). Those artifacts are unchanged; fix the
repo, not them.

## Standing constraints (from Dave)

- Through-hole soldering only: wires to holes OK, no SMD components
  soldered to a PCB.
- Firmware: plain Arduino/ESP-IDF in PlatformIO, NOT ESPHome.
  Dave has VS Code installed. Light theme preferred for apps/demos.
- Cost-optimised, offshore OK, long transit OK, small handheld.
- Current draw / lifetime secondary to cost.
- The Host is API-only (no local buttons/LEDs other than power);
  arbitration stays on the Host, not the gaming system.
- Stay on Brian's current API; nothing should require changes on his
  side for v1.
- Do not re-push closed threads: BeLite booking management, fridge
  GFCI alarm, home-protection plan, HA-MCP connection — all closed
  at Dave's request (not AirBuzz-related, just don't reopen them).
