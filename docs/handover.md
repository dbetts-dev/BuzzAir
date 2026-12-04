# AirBuzz — Handover for a fresh AI session

Read this file cold and you can continue the work. No conversation
history needed. The repo is now the source of truth — the project
artifacts below were the source material, but everything in them
that matters is now in this repo under `docs/`.

## What AirBuzz is

A drop-in wireless/battery core module for hand-controller housings
and buttons the customer already owns (RJ45 cables today), plus a
Host box with a Secure/Fair state machine and a REST + WebSocket API.
Product name: **AirBuzz** (chosen Dec 2, 2026).

- Customer: the game-system creator, Brian Cunningham — his system
  is sophisticated client/server software on a tablet and a TV web
  app for players (`brianncunningham/game-show`, public). See
  `docs/brian-integration.md`.
- Customer owns the housings and buttons; Dave sells the wireless /
  battery core module for the hand controllers and the Host box.
- The gaming system configures everything (player names/colours,
  which controllers are armed, round rules). The Host never decides
  game logic — it arbitrates presses and reports them.
- Pitch: "Keep your buzzers. Cut the cable." / "Prove the winner."

## Current product state (Dec 3, 2026)

- Prototype firmware works on 3x ESP32-C3 SuperMini boards on the
  bench (2 controllers + 1 `host_single`), USB-powered, no battery.
- Production board is the ESP32-S3 SuperMini HW-747. S3 targets
  exist in the repo and compile (Dec 4, 2026, and in CI) but have
  not been flashed to an S3 board yet.
- No order placed yet: no ACEIRMC 10-pack ordered, no fleet built.
- **First real bench test done Dec 3, 2026** on Dave's Windows laptop
  (2 boards: controller + `host_single` on the home `_iot` Wi-Fi).
  Found and fixed a Wi-Fi-off bug that made every earlier build deaf
  on Arduino core 4.0. Later the same day: fairness clock fix
  (fw 0.3.0, verified on 3 boards) and UNLOCK fix (fw 0.3.1, winner
  sits out, others steal). Results, open items and the Brian
  integration recommendation are in **`docs/recommendations.md` —
  read it next.**
- GitHub: `dbettinger/airbuzz`, **private**, branch `main`.
  Local HEAD: `5e66602` "Add ESP32-S3 SuperMini HW-747 targets".
  GitHub head at last push: `764c0959` "Add ESP32-S3 SuperMini
  HW-747 targets" (snapshot push, Dec 3, 2026). The docs in this
  commit are the next push, not yet on GitHub at the time this
  file was written — check `git log` / GitHub before assuming.

## Repo layout

```
airbuzz/
  README.md                  # firmware / API / telemetry / S3 — start here after this file
  docs/
    handover.md              # this file
    plan.md                  # Rev 2 controller plan
    decisions.md             # design decisions and why
    concept-of-operations.md # charge / set up / play, failure modes
    technical-brief.md       # 10-page brief in Markdown
    brian-integration.md     # Brian Cunningham's game system + integration
    recommendations.md       # Dec 3 bench-test results + prioritised next work
  platformio.ini             # 8 envs (below)
  lib/common/config.h        # channel, pins, Wi-Fi, token, fairness window
  lib/common/packet.h        # ESP-NOW packet structs (HELLO v2)
  lib/common/telemetry.h     # alive/stale/offline thresholds + helpers
  lib/common/library.json
  src/controller/main.cpp    # buzzer core
  src/host_a/main.cpp        # production arbiter (ESP-NOW only)
  src/host_b/main.cpp        # production gateway (Wi-Fi only, REST + WS)
  src/host_single/main.cpp   # PROTOTYPE ONLY: both hosts on one board
  .vscode/extensions.json
```

## All 8 targets

| Env | Board | Role |
| --- | --- | --- |
| `controller` | `esp32-c3-devkitm-1` | C3 prototype controller |
| `host_a` | `esp32-c3-devkitm-1` | C3 production arbiter |
| `host_b` | `esp32-c3-devkitm-1` | C3 production gateway |
| `host_single` | `esp32-c3-devkitm-1` | C3 prototype combined host |
| `controller_s3` | `esp32-s3-devkitc-1`, 4 MB flash, opi PSRAM 2 MB | S3 production controller |
| `host_a_s3` | `esp32-s3-devkitc-1` | S3 production arbiter |
| `host_b_s3` | `esp32-s3-devkitc-1` | S3 production gateway |
| `host_single_s3` | `esp32-s3-devkitc-1` | S3 prototype combined host |

Pin differences (selected by `-D AIRBUZZ_S3`): BOOT button GPIO0
on S3 (GPIO9 on C3); WS2812 RGB GPIO48 on S3 (blue LED GPIO8 on
C3); Host-A <-> Host-B UART RX GPIO11 on S3 (GPIO20 on C3 —
GPIO19/20 are native USB on the S3). Production customer button is
GPIO4 + GND on both boards; onboard BOOT is bench-test only.

## Toolchain and build / flash / monitor

- PlatformIO 6.2.0 (in this VM: `~/.pio-venv`), espressif32 9.0,
  Arduino core 4.0. VS Code + PlatformIO IDE on Dave's machine.
- Build C3: `pio run -e controller`, `-e host_a`, `-e host_b`,
  `-e host_single` — all four SUCCESS in this VM (Dec 3, 2026).
- Build S3: same with `_s3` suffix. **NOT yet compiled anywhere.**
  In this VM the S3 Arduino libs download is blocked (proxy 403
  for registry.platformio.org) — the first S3 build must run on a
  machine with PlatformIO egress (Dave's machine).
- Flash (USB only, known-good USB-C *data* cable, native USB,
  `ARDUINO_USB_CDC_ON_BOOT=1`): `pio run -t upload -e controller`
  (same binary to all controllers — identity is the MAC address),
  `pio run -t upload -e host_single` for the prototype host.
  If a board won't enter download mode: hold BOOT, tap RST,
  release BOOT, then upload.
- Monitor: `pio device monitor` at 115200. Expected controller
  boot: `[airbuzz] controller starting`, `MAC=… channel=6`,
  `controller ready — waiting for ARM`. Host: `host_single ready —
  REST :80, WS /ws, ESP-NOW ch <n>`.
- API: `GET /api/v1/state`, `/players`, `/health`; `POST
  /api/v1/config`, `/arm`, `/reset`, `/lock`, `/unlock`; `WS /ws`.
  Token header is `X-AirBuzz-Token: <token>` (default `changeme`;
  real value in gitignored `lib/common/secrets.h` — set before a real show). mDNS
  `airbuzz-host.local`, fallback AP `AirBuzz-XXXX` at 192.168.4.1.

## What is done and verified (Dec 3, 2026)

- **C3 prototype scaffold** (commit `17a316d`, pushed as
  `4487ccd2`): controller + host_a + host_b + host_single,
  ESP-NOW channel 6, 15 ms fairness window, GPIO9/GPIO8.
- **Compile fix for Arduino core 4.0** (`4e0bd88`): ESP-NOW
  send-callback signature changed in core 4.0; pinned
  ESPAsyncWebServer 3.12.1 / AsyncTCP 3.6.1 from the registry.
- **Fairness window bug fix** (`cdf8a19`, GitHub `8cecb88`):
  new `COLLECTING` state — first valid press starts the 15 ms
  window, presses are collected and ranked, lock is sent only when
  the window closes (`finalize_lock()`). Before this the lock event
  could only ever list the winner. (Ranked by raw controller `ts_us`
  until fw 0.3.0, which was wrong — see "Fairness clock fix" below.)
- **Fairness clock fix, fw 0.3.0** (Dec 3, 2026, after the first
  bench test): controllers' `micros()` are unsynchronised, so ranking
  on raw `ts_us` let the most recently booted controller win close
  calls. `PressPacket` v3 adds `age_us`; hosts rank on
  `press_us = rx micros() - age_us` (host clock). Reflash all nodes
  together — hosts reject v2 press packets with a log line.
- **Channel beacon** (same commit): hosts beacon their ESP-NOW
  channel every 500 ms (`PKT_BEACON`); controllers scan channels
  1, 6, 11, then the rest at boot and lock onto it. `host_single`
  follows the venue Wi-Fi channel (`WiFi.channel()`); AP fallback
  is forced to channel 6. Host-A stays on channel 6.
- **Held-at-ARM fix** (same commit): button release is polled
  every loop (the ISR is FALLING-only, so release generates no
  interrupt). A held-at-ARM press is ignored until release, then
  a fresh press in the same round counts. `RESET` also clears it.
- **Heartbeat telemetry, fw 0.2.0** (`31ad32f`, GitHub `167b589`):
  HELLO v2 every 5 s (`hello_seq`, `uptime_ms`, `press_count`,
  `channel`, `fw_version "0.2.0"`, `battery_mv`). Host tracks
  `last_seen`, RSSI, `missed_hellos`, status `alive` (≤15 s) /
  `stale` (15–30 s) / `offline` (>30 s), `GET /api/v1/health`
  with `ready` (true only when ≥1 controller is known and every
  known controller is alive), `/ws` `heartbeat` events on status
  change only.
- **S3 targets** (`5e66602`, GitHub `764c0959`): 4 `_s3` envs,
  S3 pins, WS2812 RGB (idle blue, armed white, winner green —
  placeholder mapping), README S3 section + arrival checklist.
  C3 targets still build clean after this change.
- All C3 builds above were run in this VM and reported SUCCESS.

## What is NOT done / not yet tested

- First build on Dave's machine (all builds so far were in this VM).
- Bench test with the 3 C3 boards (flash, monitor, provision by
  MAC, test-a-round, edge cases — see `README.md` §7).
- S3: first compile, first flash, arrival verification (chip
  `ESP32-S3FH4R2`, back silkscreen `Super Mini / ESP32-S3 /
  HW-747 V0.0.2`, B+/B- pads present, RGB slow-blinks blue idle;
  if the winner LED shows red instead of green, the variant is
  GRB not RGB — change `NEO_RGB` to `NEO_GRB`).
- Battery ADC pin/divider for HW-747: `read_battery_mv()` is
  still a stub returning -1 on both boards; `battery_mv` is
  reported as `null`. Do not guess a pin (see `docs/decisions.md`).
- Brian integration adapter (`airbuzzInput.ts` on Brian's side,
  press-delivery channel, per-show MAC→`"1"`–`"20"` map) — not
  started. See `docs/brian-integration.md`.
- Dock/base design for storing + charging controllers — not designed.
- Pilot: one Host + 4 retrofitted controllers against Brian's real
  tablet/TV apps.

## Open questions / unresolved decisions

- **PCB antenna vs ceramic antenna:** Dave originally required a
  PCB antenna. The S3/C3 SuperMini boards use a ceramic chip
  antenna. Unresolved — if a PCB antenna is ever required, the
  SuperMini is the wrong board. Correction Dec 3 (Dave): the red
  "C3" in the ACEIRMC listing photo is the ceramic antenna
  component, not a chip sticker.
- **Battery ADC pin/divider for HW-747:** unknown; sellers publish
  no schematic. Measure the BAT node on the actual board first.
- **S3 vs C3 current draw:** S3 is thirstier (RX ~88–91 mA);
  ~4.7 h always-armed on 500 mAh. Current draw was made secondary
  to cost, but show-length runtime has not been bench-tested.
- **Dock/base:** thumb-triggered handheld storing in a base with
  charging contacts was pictured early on; no detailed design for
  the S3/USB-C version.
- **ACEIRMC order:** not yet placed. Candidate is the 10-pack,
  $35.98/10 on Walmart ($3.60/board); 2 packs for a 20-board fleet.
  Verify one board before wiring the fleet.
- **Brian integration:** MAC→`"1"`–`"20"` map ownership and
  per-show rebuild; clock votes must be forwarded (all presses,
  not just the winner); who drives the 320-LED perimeter strip;
  `JUDGE_URL` must NOT be used for v1 (see
  `docs/brian-integration.md`); network path — AirBuzz Host
  reachable from Brian's VPS over Tailscale/LAN.
- **Brief vs repo conflicts** (repo is current): `COLLECTING`
  vs brief's lock-on-first-press; controller ISR timestamp vs
  brief's Host-A stamp; `X-AirBuzz-Token` vs brief's
  `Authorization: Bearer`; per-state colour map is the target
  model, repo `POST /config` takes `mac`/`name`/`color`/`enabled`
  only. Full list in `docs/technical-brief.md` and `docs/plan.md`.

## How to push (snapshot route — read this first)

- **Local CLI git has no GitHub credentials. Never use plain
  `git push`, `gh auth login`, PATs, or tokens in chat.**
- Read `/opt/hatch/connectors/github/references/snapshot-push.md`
  before every push. Use:
  `github push-files --owner dbettinger --repo airbuzz --branch main
  --message "<message>" --source-dir /home/hatch/workspace/airbuzz
  --paths-file <manifest>` where the manifest is built with
  `git ls-files --cached --others --exclude-standard -z` excluding
  `*.muse-github-snapshot-sync.json*`, written outside the repo.
- After a confirmed push, append the new SHA + submitted paths to
  the adjacent sync record
  `/home/hatch/workspace/airbuzz.muse-github-snapshot-sync.json`
  (atomically, via a `.tmp-*` file + rename). Never advance the
  record on a failed/uncertain write.
- Verify after push with the GitHub connector:
  `list_commits` for `dbettinger/airbuzz` shows the new head, and
  `get_file_contents` for the changed paths reflects the new content.
- Local git commits are separate from GitHub snapshot commits:
  the snapshot lands as one GitHub commit containing the local
  changes (e.g. local `5e66602` landed as GitHub `764c0959`).

## Where the docs live, and what the artifacts were

- The repo is now the source of truth. `docs/` carries the project
  documentation; `README.md` carries firmware / API / telemetry.
- `game-show-controller-plan` — web artifact, "Game Show
  Controller Plan", Rev 2 (S3 SuperMini, no display, WS2812 +
  light pipe, 500 mAh, 16 controllers). Its content is now in
  `docs/plan.md` (plus `docs/decisions.md`).
- `game-show-controller-slick-sheet` — file artifact, 10-page
  technical brief PDF at
  `workspace/your_files/game-show-controller-slick-sheet/game-show-controller-slick-sheet.pdf`
  (cover, architecture, fairness/state machine, latency ladder,
  configuration model, API reference, concept of operations,
  GitHub setup appendix). Its content is now in
  `docs/technical-brief.md` and `docs/concept-of-operations.md`.
- The plan artifact is a client-only web artifact (no server
  actions), so its content was carried over from the brief PDF
  and the README, which hold the same Rev 2 content.
- The artifacts themselves are unchanged and remain the
  presentation versions; do not edit them to fix repo content —
  fix the repo, and note the change here / in the relevant doc.

## Next steps, in priority order

Superseded in part by `docs/recommendations.md` (Dec 3 bench test):
C3 builds on Dave's machine and the 2-board bench test are done.
Fairness clock fix and UNLOCK fix are done. Next there: agree the
Buzz Pico serial protocol + LED-strip plan with Brian, make commands
robust, a < 15 ms fairness jig test. The list below is
the original plan.

1. Dave: first build on his machine — C3 targets, then S3 targets
   (S3 needs PlatformIO egress for the Arduino libs download).
2. Dave: bench test with the 3 C3 boards — flash, monitor,
   provision by MAC, test-a-round + edge cases (`README.md` §7),
   unplug-a-controller heartbeat test (alive → stale at ~15 s →
   offline at ~30 s, `ready` flips false).
3. Dave: verify one S3 board on arrival (checklist in `README.md`),
   flash `controller_s3`, confirm RGB + boot log.
4. Resolve the battery ADC question on the real HW-747 board
   (measure BAT node; do not guess a pin), then implement
   `read_battery_mv()`.
5. Confirm the open Brian questions with Brian (see
   `docs/brian-integration.md` checklist), then build the
   AirBuzz Host press-delivery channel + per-show MAC→`"1"`–`"20"`
   map. Do not start a `JUDGE_URL` judge swap for v1.
6. Pilot: one Host + 4 retrofitted controllers against Brian's
   real tablet/TV apps; run close-press tests against the press log.
7. Only then: place the ACEIRMC order (2x 10-packs), build the
   16-controller fleet, design the dock/base.

## Standing constraints (from Dave)

- Through-hole soldering only: wires to holes OK, no SMD components
  soldered to a PCB.
- Firmware: plain Arduino/ESP-IDF in PlatformIO, NOT ESPHome.
  Dave has VS Code installed. Light theme preferred for apps/demos.
- Cost-optimised, offshore OK, long transit OK, small handheld.
- Current draw / lifetime secondary to cost.
- The Host is API-only (no local buttons/LEDs other than power);
  arbitration stays on the Host, not the gaming system.
- Do not re-push closed threads: BeLite booking management, fridge
  GFCI alarm, home-protection plan, HA-MCP connection — all closed
  at Dave's request (not AirBuzz-related, just don't reopen them).
