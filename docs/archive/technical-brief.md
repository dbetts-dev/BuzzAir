# AirBuzz — Technical Brief (Markdown)

This is the 10-page technical brief (`game-show-controller-slick-sheet`,
Dec 2, 2026) in Markdown form. Lead: **"Keep your buzzers. Cut the
cable."** / **"Prove the winner."**

Firmware, API, telemetry and channel-discovery details as implemented
live in `../README.md`. Where this brief and the repo disagree, the
repo is current — see "Conflicts with the repo" at the end.

> **Archived Dec 4, 2026.** This brief describes the original Host-A +
> Host-B Wi-Fi design with a REST/WebSocket API, which was dropped.
> Production is AirBuzzHost (one ESP, no Wi-Fi) on USB serial to
> Brian's Pi, replacing his Buzz Pico. See `../../README.md` and
> `../decisions.md`. Kept for the pitch and the reasoning.

## 1. Architecture

The Host is a boundary, not a game engine. Everything to its left is
timing-critical and deliberately dumb. Everything to its right is the
gaming software, which configures, displays and scores — but never
arbitrates.

```
[Controllers x 16] --ESP-NOW 1-3 ms--> [HOST-A arbiter] --UART 921600, <1 ms--> [HOST-B gateway] --REST + WebSocket--> [Your system]
   your housing + button, unchanged        ESP-NOW only, decides the winner          Wi-Fi only, no arbitration            tablet controller / TV web app / server + scoring
   ESP32-S3 module, WS2812 RGB via light pipe, 500 mAh cell, USB-C charge, slide switch
```

- **Controller core (each):** ESP32-S3 module, ESP-NOW on a fixed
  channel, 2 wires to the existing button, WS2812 RGB via light pipe
  (colour is data, set by the gaming system), 500 mAh cell, USB-C
  charge, slide switch. Sleeps between rounds; wakes on arm broadcast.
- **Host-A (arbiter):** no Wi-Fi stack running at all. Owns the state
  machine and the round clock. Debounces, timestamps, locks, ranks.
  Keeps the authoritative press log. Ignores everything while not armed.
- **Host-B (gateway):** Wi-Fi STA, fallback AP, USB-serial fallback.
  REST + WebSocket, token-authenticated. Stores and distributes the
  gaming system's configuration. mDNS: `airbuzz-host.local`.
- Data flows right, configuration flows left. The press path never
  traverses Wi-Fi, TCP, or the gaming system's server. The LED path
  carries only display state back to the controllers.

### Why not one processor? Why not arbitrate in the server?

ESP-NOW and Wi-Fi share a single 2.4 GHz radio on ESP32-class parts.
Coexistence works — until it does not: channel scans, roaming, DHCP
and reconnects pre-empt the radio for 20–50 ms bursts. That is
invisible to a web API and fatal to a 15 ms fairness window.
Splitting the roles costs one extra low-cost board and removes the
entire failure class. Arbitrating in the server would decide the
winner by Wi-Fi latency, TCP retransmits and OS scheduling — different
for every controller, every round — instead of at one measurement
point, on the Host's own clock, at packet arrival.

**Failure isolation, stated plainly:** if Host-B or the network dies
mid-round, Host-A still locks the round correctly and holds the log.
When the link returns, the log is delivered intact. If a controller
dies, the Host marks it absent at the next heartbeat — it never
blocks arming the other 15.

Headline numbers: 16 controllers per host, individually armed;
1–3 ms button press to host; 15 ms fairness window, configurable
per round; 0 game logic in the Host — the gaming system configures
it all. Module build cost about $16 per controller at prototype
volumes; housing and button are the customer's and are not included.

## 2. Fairness algorithm and state machine

Four Host states. Every transition is caused by either an API call
or a timestamped press — never by a timer in the gaming system.

```
IDLE --POST /arm--> ARMED --1st press--> COLLECTING (15 ms window) --window closes--> LOCKED
  ^                    |                      |                              |
  +--POST /reset-------+                      +--POST /unlock (LOCKED -> ARMED, same round)
  POST /lock forces LOCKED with no winner (timeout / void round).
```

(Note: the brief's printed state machine shows ARMED -> LOCKED
directly on the first press, with a separate HELD / FOUL state.
The repo implements `COLLECTING` — see "Conflicts with the repo".)

The arbitration algorithm, in order:

1. **Gate.** On arrival, Host-A checks: is the round ARMED, is this
   controller in the arm set, and is this a fresh press (not a repeat,
   bounce or held contact)? Any failure: log it with a reason code,
   change nothing.
2. **Timestamp.** A passing press is stamped at interrupt time — the
   same clock for every controller. Controller-side clocks are never
   trusted for ordering (brief wording; repo ranks by the controller
   ISR timestamp — see "Conflicts").
3. **Lock.** The first passing timestamp locks the round. Later
   presses are logged and ranked, never substituted.
4. **Rank the window.** Presses within the fairness window (default
   15 ms, set per round) are reported as a ranked group with
   `delta_ms` values, so the gaming system can call a genuine dead
   heat when the data says so — and only then.

Edge cases, handled by rule:

| Case | Host behaviour | What the gaming system sees |
| --- | --- | --- |
| Early press (before arm) | Ignored for the round; counted per controller | `early_press` event + count in state |
| Button held down at arm | No fresh edge, so no valid press until release and re-press | `held_at_arm` in the arm response; optional foul rule is yours to enable |
| Contact bounce / double | Debounced at the controller; de-duplicated by the Host | One press in the log |
| Two presses, 3 ms apart | First locks; second ranked at +3 ms | Winner plus ranked list, `delta_ms: 3` |
| Press from a non-armed controller | Logged, never locks | `press` event with `reason: not_armed` |
| Controller drops out mid-round | Round continues for the rest; absence noted at heartbeat | `player_offline` event; arm set unchanged |

Security note: ESP-NOW packets carry the controller's provisioned
identity; the Host accepts presses only from paired MACs in its
provisioned table. The API is token-authenticated and the Host has
no local controls to override a lock.

## 3. Latency ladder

Read top to bottom as time. Two controllers press 7 ms apart. The
winner is fixed at the LOCK line — everything below that line is
reporting, and reporting speed affects only how fast the TV updates.

```
Controller A                Controller B                Host-A arbiter          Host-B gateway            Your system
  POST /arm  ---------->  UART arm  ---------->  Broadcast: ARMED
  PRESS t = 0
    ESP-NOW, 1-3 ms  ---->
                                LOCK — winner = A
                                                              PRESS t = +7 ms
                                                                  ESP-NOW, ranked only
                                                                                    UART result  ---->  WS lock event
                                                                                                          LED colours out
  Below LOCK = display only. Wi-Fi delay moves the TV, never the winner.
```

| Segment | Budget | Notes |
| --- | --- | --- |
| Button contact to packet on air | <1 ms | Interrupt-driven; debounce is applied without delaying the first edge timestamp |
| ESP-NOW, controller to Host-A | 1–3 ms | Fixed channel, no association, no DHCP, no retransmit queue in the decision path |
| Host-A gate + timestamp + lock | <1 ms | In the receive path, on Host-A's monotonic clock |
| **Press to decision (total)** | **About 2–5 ms** | The fairness-relevant number. Identical path for every controller. |
| Host-A to Host-B (UART 921600) | <1 ms | Short JSON line; no network stack involved |
| Host-B to your system (WebSocket) | 5–30 ms typical LAN | Display path only. Jitter here is visible, never decisive. |
| LED state back to controllers | 5–15 ms | Winner / locked-out colours from your config; players see it effectively instantly |

**What we do not claim:** end-to-end press-to-TV latency. That
includes the gaming system's rendering pipeline and the TV itself,
and no buzzer system controls it. What is guaranteed is the ordering
and the margin, measured at the Host — which is the part a dispute
is ever about.

## 4. Configuration model

The Host ships with safe defaults and no game in it. Every behaviour
a game designer might want to change is a field the gaming system
sets — per system, per round, per controller, and per state. Nothing
below requires a firmware change, a DIP switch, or physical access
to a controller.

Per controller (example):

```json
{
  "player_id": 3,
  "name": "Maya",
  "enabled": true,
  "brightness": 180,
  "team": "A",
  "colors": {
    "idle": "#202020", "armed": "#00c2ff", "winner": "#00ff66",
    "locked_out": "#ff2222", "early": "#ff9900",
    "low_battery": "#ff00aa", "offline": "#000000"
  }
}
```

There is no fixed "red means winner" in firmware. The config maps
each controller state to an RGB colour — and every player can have a
different palette in the same round. States the Host drives on the
controller LED: `idle`, `armed`, `winner`, `locked_out`, `early`,
`low_battery`, `offline`, `charging`. Send a partial map and only
those states change; omit a controller and it keeps its last config.

Per round (in the arm call):

```json
{
  "round_id": "q14",
  "arm_set": [3, 7],
  "fairness_window_ms": 15,
  "early_press_rule": "ignore",
  "held_button_rule": "require_repress",
  "lockout_scope": "exclude"
}
```

- `fairness_window_ms`: default 15; set 0 for strict first-only.
- `early_press_rule`: `ignore` / `foul_out`.
- `held_button_rule`: `require_repress`.
- `lockout_scope`: losers locked, or free to re-buzz.
- `round_id`: your ID, stamped on every event and log line.
- Arm 1, some, or all 16 — individually. Sudden-death between
  2 players? Arm 2. Sit a player out for a round? Leave them out
  of `arm_set` — their button is live hardware but inert for that
  round, and their LED shows their idle colour, not armed.

Config is versioned and readable: `GET /api/v1/players` returns the
config the Host is actually running. Push config at load-in, read it
back, diff it in the UI. No hidden state on the box to surprise you
mid-show.

## 5. API reference

Base URL: `http://airbuzz-host.local` (venue Wi-Fi). All requests
carry the token; all bodies are JSON. The Host is API-only — no
local controls to diverge from the API. Discovery, three ways:
(1) mDNS `airbuzz-host.local` on venue Wi-Fi, (2) fallback AP
`AirBuzz-XXXX` at 192.168.4.1 if no network joins in about 10 s,
(3) USB-serial JSON, same command set, for bench debug.

| Endpoint | Purpose |
| --- | --- |
| `GET /api/v1/state` | Poll state: host state, `round_id`, arm set, winner, press log, presence and battery per controller |
| `GET /api/v1/players` | Read config: the live per-controller config (names, colours, brightness, enabled) |
| `GET /api/v1/health` | Pre-show check: `ready`, counts, per-player status (repo addition, fw 0.2.0 — see `../README.md`) |
| `POST /api/v1/config` | Write config: full or partial per-controller config; applied immediately, persisted |
| `POST /api/v1/arm` | Start a round: accepts `round_id`, `arm_set[]`, round rules. Returns confirmed arm set + `held_at_arm` flags |
| `POST /api/v1/reset` | End a round: clears the lock, archives the log, returns to IDLE |
| `POST /api/v1/lock` | Void / time out: locks with no winner; reason string is yours and is logged |
| `POST /api/v1/unlock` | Resume: returns LOCKED to ARMED in the same round with a new fairness window; the previous winner sits out until the next arm/reset (repo behaviour since fw 0.3.1) |
| `WS /ws` | Live events (below). On connect you first get a full state snapshot |

WebSocket events:

```json
{"type": "lock", "round_id": "q14", "winner": 3, "timestamp_ms": 48213,
 "presses": [{"player_id": 3, "delta_ms": 0, "rank": 1},
             {"player_id": 7, "delta_ms": 7, "rank": 2}]}
```

| Event | When |
| --- | --- |
| `state` | Any state change + on WS connect |
| `press` | Every press, valid or not, with reason code |
| `lock` | Round locks — winner, presses, deltas, ranks |
| `player_online` / `player_offline` | Heartbeat presence changes |
| `battery` | Low-battery threshold crossed |
| `heartbeat` | Player status change only (repo addition, fw 0.2.0) |

Timestamps are Host monotonic milliseconds. `delta_ms` is relative
to the winner, so the UI never does clock arithmetic.

Errors: structured JSON, not HTML — `not_armed`, `unknown_player`,
`invalid_config`, `unauthorized`. A failed arm call names the
controllers that did not confirm.

Integration size — minimal viable: connect WS, POST config once,
POST `/arm` per round, render lock events, POST `/reset`.

## 6. GitHub setup (appendix, summarised)

The brief's pp.8–10 are a step-by-step GitHub / toolchain / build /
flash / provision appendix. The repo README now *is* that appendix,
kept current — see `../README.md` §§1–9 (create the repo, VS Code +
PlatformIO, build all targets, first USB flash, Serial Monitor,
provision Wi-Fi and players, test a round, OTA, install in housing).
Do not follow the brief's appendix where it disagrees with the
README: the brief shows 3 targets on `esp32-s3-devkitc-1` only; the
repo has 4 roles x 2 boards (C3 prototype + S3 production), and the
brief's appendix predates the `host_single` prototype, the beacon
channel discovery, the `COLLECTING` fairness window, and the
heartbeat telemetry.

## Conflicts with the repo (repo is current)

- **Fairness window:** the brief locks on the first press with "no
  batching window before the lock". The repo has a `COLLECTING`
  state — first press starts the 15 ms window, lock is sent when
  the window closes. Without this the lock event could only ever
  list the winner (bug fixed Dec 3, 2026).
- **Timestamp source:** the brief says presses are stamped with
  Host-A's monotonic clock and controller clocks are never trusted.
  Since fw 0.3.0 the repo matches: it ranks on the host clock
  (`press_us` = receive time − `age_us`); the controller clock only
  measures the short ISR-to-send delay `age_us`.
- **Auth header:** the brief says `Authorization: Bearer <token>`.
  The repo implements `X-AirBuzz-Token: <token>`.
- **Config API:** the brief's per-state colour map is the target
  model. The repo's `POST /api/v1/config` currently accepts `mac`,
  `name`, `color`, `enabled` only.
- **Targets:** the brief's appendix shows 3 targets; the repo has
  8 envs (4 roles x C3 + S3).
- **Battery:** the brief assumes a working battery reading. The
  repo's `read_battery_mv()` is still a stub returning -1 on both
  boards (see `docs/decisions.md`).
