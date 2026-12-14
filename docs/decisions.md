# BuzzAir 🐝 — Design Decisions

Why each decision was made, and what was rejected. Dates are Dec 2026
unless noted. Where a decision was later superseded, that is stated.

## Standing constraints (Dave)

- Through-hole soldering only: wires to holes are OK, no SMD
  components soldered to a PCB.
- Firmware is plain Arduino / ESP-IDF in PlatformIO, not ESPHome.
- Stay on Brian's current API: nothing may require changes on his
  side for v1.
- Arbitration stays on BuzzAirHive, not the game system. BuzzAirHive
  has no buttons or LEDs other than power.
- Cost first: offshore and long transit are OK; small and handheld.
  Current draw and battery life come second to cost.
- Light theme for apps and demos.

## S3 SuperMini HW-747 is the production board

- Chosen Dec 2, 2026, Rev 2. ESP32-S3FH4R2, 4 MB flash + 2 MB PSRAM.
- Why: it is the cheapest SuperMini with an integrated single-cell Li-ion charger
  (TP4054, B+/B- pads) and an onboard RGB LED (WS2812, GPIO48) — the
  two things the controller needs that no other cheap SuperMini has.
- ACEIRMC 10-pack, $35.98/10 on Walmart = $3.60/board; 20 boards
  (16 controllers + 2 Hive ESPs + 2 spares) from 2 packs. Update
  Dec 4: a DWEII 10-pack (same board, $35.99) was ordered instead;
  BuzzAirHive is one C3, so 20 S3s = 16 controllers + 4 spares.
- S3 is the thirstiest ESP32 (RX ~88–91 mA vs C3 ~84–87 mA, modem-sleep
  27.6 mA vs 16 mA, light-sleep 240 µA vs 130 µA). Current draw /
  lifetime was explicitly made secondary to cost (Dave, Dec 2).
  On a 700 mAh cell: ~6.6 h always-armed, ~27 h polling.
- Rejected: ESP32-C3 SuperMini — no charger, no battery pads, no RGB
  (blue LED GPIO8 only). Good for the prototype, not for production.
  Confirmed Dec 9, 2026 (Dave): S3s completely replace the C3s as
  controllers — the C3's single blue LED cannot take part in RGB
  effects or LED shows. 10 more S3s ordered (20 in all).
  ESP32-C6 SuperMini — in between on current draw, no integrated
  charger advantage over C3 for this use. Bare ESP32-C3-MINI-1 module
  + MCP73831 on a custom PCB — rejected by the soldering rule below.
  XIAO ESP32-C3 — U.FL antenna, no PCB antenna, no charger.
  LOLIN C3 Pico — JST + TP4054, but more expensive per board.

## No display

- Low-cost variant, Dec 2: no OLED/display. Only multicolor (RGB)
  and static LEDs. A display adds cost, power, size, and a failure
  mode, and the gaming system's tablet/TV already shows game state.
  The controller only needs to show its own state (idle / armed /
  winner / locked-out / low battery) — an RGB LED does that.

## No ESPHome — plain Arduino / ESP-IDF via PlatformIO

- Dec 2, 2026. ESPHome has an official `espnow:` component (since
  2025.8), so a buzzer sending a press in YAML is doable, but
  arbitration / timestamp / 15 ms window, a custom REST API
  (`/api/v1/...`) and WebSocket events are not ESPHome's web server
  (fixed entity page) or native API (Home Assistant). It would need
  C++ lambdas / custom components, and its loop adds jitter to the
  timing path. Plain Arduino/ESP-IDF in PlatformIO, VS Code, one repo
  with shared `lib/common/` headers. Dave has VS Code installed.
- A note to this effect was *not* added to the technical brief at
  Dave's request ("Not yet", Dec 2) — the repo README does state it.

## One Hive, serial to Brian's Pi — no Host-B (Dec 4, 2026)

- Production Hive is **BuzzAirHive**: one ESP, no Wi-Fi (firmware env
  `buzzair_hive`, first built as `host_pico`), plugged into Brian's venue Pi over USB in place of
  his Buzz Pico. It speaks the Pico's JSON-lines serial protocol, so
  nothing changes on Brian's side (`docs/buzzair-hive.md`).
- Host-B (the Wi-Fi gateway) is dropped: Brian's Pi already serves the
  tablet and TV, so a second network path adds a board and a failure
  point for nothing. With no Wi-Fi on BuzzAirHive, the shared-radio
  stall that motivated the split (below) cannot happen.
- Arbitration stays on BuzzAirHive: it timestamps every press on its own
  clock, ranks a 15 ms window, and sends presses earliest first.
  Brian's judge locks on the first line it reads, so it agrees.
- The Host-A / Host-B / `host_single` code and the REST + WebSocket
  API were removed from the repo the same day (in git history).

## Relay reachable on a public VPS port — no VPN yet (Dec 14, 2026)

- Dave: for the Hive Bridge → VPS link (`docs/hive-bridge.md`, "Judge on
  the bridge, relay on the VPS"), expose the relay's hub face (port 3003)
  directly on the VPS's public IP. No Tailscale Funnel, no VPN, no travel
  router — none of that exists in this path yet.
- Reason: get something reachable from a venue without first standing up
  a tunnel; the bridge only needs one outbound WebSocket connection, and
  the relay already authenticates it with a bearer token
  (`HIVE_TOKEN`, checked with a constant-time compare in `relay.mjs`).
- What this now depends on that Funnel used to supply for free: TLS on
  that port, and a firewall rule that opens *only* that port, since the
  Pi face (3002) and everything else must stay on `127.0.0.1`.
- **TLS added the same day:** `relay.mjs` serves `wss://` on the hub face
  when `HUB_TLS_CERT`/`HUB_TLS_KEY` (a cert/key PEM pair, e.g. certbot's
  `fullchain.pem`/`privkey.pem`) are set, and plain `ws://` when they
  aren't — a restart away from either, no firmware change (the switch is
  just the `uplink` URL's scheme on the bridge's USB serial). Dave's call
  (Dec 14, 2026): stage and test the public port first with it unset
  (plain `ws://`, to prove out the firewall rule and DNS), then turn TLS
  on once a certificate is in place — not held until TLS lands.
- Revisit if the public port draws scanning/abuse traffic, or once a
  travel router or Funnel is easy to stand up at a venue — this is a
  starting point, not a final stance on exposure.

## Two-ESP production Hive vs one-ESP prototype Hive (superseded Dec 4, 2026)

Superseded by the decision above; kept for the reasoning.


- Production: Host-A (ESP-NOW only, arbiter) + Host-B (Wi-Fi only,
  gateway), UART 921600 baud JSON lines, <1 ms. Reason: a single
  shared radio stalls 20–50 ms on Wi-Fi scan / DHCP / reconnect,
  which breaks the 15 ms fairness window. Splitting the roles costs
  one extra low-cost board and removes the whole failure class.
  Wi-Fi jitter can then delay the TV display; it cannot change the
  winner. If Host-B / the network dies mid-round, Host-A still locks
  correctly and holds the log; delivery resumes on reconnect.
- Prototype: `host_single` combines both on one C3 board so the
  bench test needs only 3 boards. Known Wi-Fi jitter caveat; do not
  ship as production. The code is structured so the split is a flash
  choice, not a rewrite.
- Arbitration stays on the Hive, never on the gaming system or the
  server: the winner must be decided at one measurement point, on
  one clock, before any Wi-Fi / TCP / OS scheduling.

## Presses acknowledged; channel chosen per venue (Dec 4, 2026)

- Presses go unicast to BuzzAirHive so the radio acknowledges them;
  the controller resends up to 6× and the Hive drops repeats by
  `boot_id` + `seq`. A lost press is now counted, not silent.
- Hive → controller state is broadcast, unacknowledged: it only drives
  LEDs; controllers send every press and the Hive filters, so a lost
  state cannot change the winner. Acks from 20 controllers per change
  were rejected as too much traffic for LED state. Instead (fw 0.6.0)
  the state rides in every beacon with a `state_seq`, so a missed
  change self-corrects within 500 ms.
- Bench measurement: on a channel shared with a strong home router,
  ~8 % of sends waited 6–77 ms inside the radio — time `age_us` cannot
  see, so a fairness error. On a quiet channel, 0.5 %. Hence the
  channel survey + `set_channel` at every venue, instead of a fixed
  channel 6.
- Resolution measured with test mode: ≥ 2 ms apart correct in all
  but 1 of ~400 rounds, ~1 ms ~99 %, < 0.5 ms close to random (one
  frame's airtime).
  Accepted for people; faster PHY rate is the lever if ever needed.
  Update Dec 7: done — 12 Mbps presses (0.7.1) and the late-press
  correction (0.8.0) give the first press right in 200 / 200 rounds at
  1–5 ms and 198 / 199 at 0.5 ms (`integrity-tests.md`).
- Dec 9 (Dave): BuzzAirHive scans and picks the channel at **every
  boot** (fw 0.12.0, auto mode, default), so no laptop step is needed
  at the venue. Guard: it moves only to a channel ≥ 6 dB quieter, so
  a mid-show reboot (USB glitch, Pi restart) almost always comes back
  on the same channel and costs ~1.5 s of scan, not a fleet-wide
  search. A fixed channel (`set_channel N`) turns the scan off.

## LED shows: idle only, show time from the Hive (Dec 9, 2026)

- Bench and demo light shows (fw 0.11.0). BuzzAirHive broadcasts the
  show time; each controller anchors to it on receive and draws its
  own part from the time and its position. Rejected: sending
  animation frames (radio traffic, and a lost frame is a visible
  glitch) and controller-to-controller messages (no need — one
  broadcast reaches all at the same instant, like the tie test).
- **The game always wins:** shows run only while the judge is idle;
  any other state in the beacon ends one on every controller, and the
  Hive refuses to start one. Presses are never blocked by a show.
- Started from the laptop only; Brian's Pi never sends `show`. A
  game-driven light API is roadmap R2.

## 15 ms fairness window

- Default 15 ms, configurable per round (`fairness_window_ms`, 0 =
  strict first-only). The first valid press starts the window
  (`COLLECTING` state); all valid presses inside it are collected
  and ranked by timestamp, not arrival order; the lock is sent when
  the window closes. This was a Dec 3 bug fix: the original code
  locked on the first press and then rejected every later press,
  so the lock event could only ever list the winner.
- Repo status (Dec 4, 2026): the per-round setting and the
  `COLLECTING` / lock logic belonged to the removed Wi-Fi hubs. On
  BuzzAirHive the window is a build-time 15 ms
  (`BUZZAIR_FAIRNESS_WINDOW_MS`); it orders the presses it sends to
  the Pi, and Brian's judge locks on the first.
- Press-to-decision budget is ~2–5 ms (button to packet <1 ms,
  ESP-NOW 1–3 ms, gate + timestamp + lock <1 ms). See
  `docs/archive/technical-brief.md` for the ladder and what is *not*
  claimed (press-to-TV latency, which includes the gaming system's
  rendering pipeline and the TV itself).

## Per-controller arming, per-state colors

- The gaming system configures, per round, which controllers are
  armed (`arm_set[]`), and per controller, which color each state
  shows. There is no fixed "red means winner" in firmware. The Hive
  is a boundary, not a game engine: it stores and distributes the
  gaming system's configuration.
- Repo status (Dec 4, 2026): arming and lockout come from Brian's
  judge messages via BuzzAirHive (eligible vs `failedControllers`).
  Per-state colors are not implemented; Brian's `BUZZ_ACCEPTED`
  carries `teamColor`, a natural first source for the S3 RGB LED.

## Through-hole soldering only

- Dave, Dec 2, 2026, governing constraint, clarified 18:35 EST:
  "Ok to solder wires to holes, but not surface mount components
  to PCB." Wires, header pins and battery leads into through-holes /
  pads are allowed; soldering SMD components to a PCB is not.
- This killed the custom bare-module SMD PCB proposal and drove the
  single-module / multiple-module solution: one SuperMini module,
  wires/connectors only, plus a light pipe and a power switch.

## Ceramic antenna — and the PCB-antenna requirement

- Original requirement (Dec 2): "Needs to be PCB antenna."
  **Unresolved conflict.** The chosen S3/C3 SuperMini boards use a
  ceramic chip antenna, not a PCB antenna; the XIAO C3 uses U.FL.
- Correction Dec 3, 2026 (Dave): the red "C3" in the ACEIRMC listing
  photo is the ceramic antenna component, not a C3 chip sticker —
  the board's antenna is ceramic, not PCB. (Earlier notes that called
  it a factory copy-paste "C3 sticker" were wrong.)
- The ceramic antenna works through a plastic housing, but it sits
  over the board ground plane (detuned, weaker range), so keep the
  antenna end toward a plastic side wall, clear of the battery and
  any metal. Range has not yet been bench-tested at show distance.
- If a PCB-antenna board is ever required, the S3 SuperMini is the
  wrong board and this decision must be revisited.

## Battery: 700 mAh, TP4054, rail sense on GPIO3

- Planned as a 500 mAh 602535 (6.0 x 25 x 35 mm, ~10 g); Dec 6, 2026
  a 10-pack of 3.7 V 700 mAh cells was ordered instead ($2.50 each):
  round, 14.5 × 50.8 mm, 21.3 g, with a 2-pin plug — about 1.6× the
  pouch's volume and twice its weight, so housing fit is still to check.
  Charge at 100 mA default, 300 mA with BOOST bridged
  (board-dependent).
- `battery_mv` (S3, fw 0.13.0) comes from the on-board 100k + 100k
  divider on GPIO3, which reads the 5V rail: the cell less a diode
  drop. No parts added. See `../hardware/esp32-s3-supermini-hw747/`.

## Cost-optimized, offshore OK, long transit OK

- Dave: absolute low cost, long bulk transit OK, offshore OK, small
  handheld, thumb-triggered, stores in a base with charging contacts
  (dock/base design is still open — see `roadmap.md`).
- Fleet: about $6.29 / controller (board, battery, switch) plus a
  light pipe, ~$101 for 16, housings/buttons excluded (`plan.md`).
