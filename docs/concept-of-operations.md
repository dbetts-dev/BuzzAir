# AirBuzz — Concept of Operations

> **Update Dec 4, 2026:** production is one Host on USB serial to
> Brian's Pi (no Host-B, no AirBuzz REST/WS API in production — see
> `../README.md`). The REST steps below (`/api/v1/...`) apply to the
> `host_single` bench hub only. The production equivalents — label
> setup via `{"airbuzz":"set_label",...}` and a pre-show health check
> over serial — are open items (`docs/host-pico.md`).

Charge, set up, play — three separate jobs. Nothing about playing a
round involves cables, pairing, or the Host's physical location
beyond radio range. The fiddly work happens once, at load-in.

Firmware / API / telemetry details live in `../README.md`. This doc
is the operational flow from the technical brief (p.7) and the plan
artifact, updated to the repo as of Dec 3, 2026 (fw 0.2.0).

## Phase 1 — Charge (before the show)

- Slide switch ON (required to charge), plug in USB-C. The LED shows
  the charging colour, then the full colour.
- Power is visible two ways: the light pipe, and a pinhole over the
  onboard power LED. A dead controller is obvious on a glance down
  the row, not discovered mid-round.
- Charge 500 mAh at 100 mA in ~5 h, at 300 mA in ~1.7 h + CV taper.
- Between shows: switch controllers off for storage; charge before
  the next show.

## Phase 2 — Set up (at load-in, once)

1. Power the Host (USB). It joins venue Wi-Fi or raises its own AP
   `AirBuzz-XXXX` at 192.168.4.1. The gaming system finds it at
   `airbuzz-host.local`, pushes config — names, colours, arm
   defaults — and reads it back to verify (`GET /api/v1/players`).
2. Power the controllers **after** the host (or tap RST to re-scan):
   controllers find the host's ESP-NOW channel via its beacon
   (every 500 ms). Host-A stays on channel 6; `host_single` follows
   the venue AP's channel. No manual channel config on controllers.
3. Provision players: each controller broadcasts HELLO on boot and
   every 5 s; the host learns its MAC and lists it as unassigned.
   Assign name, team, brightness and per-state colours per
   `POST /api/v1/config`. Read it back with `GET /api/v1/players`.
4. Walk-test: arm all 16, press each once, confirm the press log
   names the right player at the right seat. Wrong seat = wrong MAC
   mapping in config, not a firmware bug.
5. Pre-show health check: `GET /api/v1/health` — `ready` is true
   only when at least one controller is known and every known
   controller is `alive` (seen within 15 s). See
   `../README.md` for the response shape. Build a pre-show
   checklist view from it if you want one.

### Retrofit, per controller (one time)

1. Bench-test first: flashed, provisioned, press verified.
2. Open the housing, disconnect the RJ45 lead.
3. Wire the core module to the existing button — 2 wires,
   GPIO4 + GND, through-hole / connector joints only, no
   surface-mount soldering.
4. Battery: red wire -> slide switch -> B+ pad, black wire -> B-.
   Switch ON to charge via USB-C.
5. Seat the light pipe over the onboard WS2812 (GPIO48 on S3),
   align the power-LED pinhole, close the housing.
6. Switch ON, plug in USB-C, confirm charge LED state, then a
   final arm + press test in the closed housing.

## Phase 3 — Play (per round, 2 calls)

1. The gaming system POSTs `/arm` with the players in this round.
   Controllers light in their armed colours.
2. First valid press locks (after the 15 ms fairness window);
   the TV renders the lock event. POST `/reset` when the moment
   is done. That is the entire runtime loop.
3. Minimal integration: connect WS, POST config once, POST `/arm`
   per round, render lock events, POST `/reset`. No SDK or driver;
   pairing is a load-in task.

## Failure modes

| If this happens | System behaviour | Operator action |
| --- | --- | --- |
| Venue Wi-Fi is unusable | Host raises `AirBuzz-XXXX` AP; play continues on it | Join the Host AP from the control laptop |
| Wi-Fi drops mid-round | Host-A still arbitrates and stores the log; delivery resumes on reconnect | None during the round |
| A controller is low on battery | `battery` event + LED colour (your choice of colour) | Swap in a spare; charge it later |
| A controller dies mid-round | Round continues for the rest; absence noted at the next heartbeat; arm set unchanged | Swap in a spare module in the same housing, re-push config — no matched-set problem |
| A controller goes stale / offline | `alive -> stale` at ~15 s without a HELLO/press, `stale -> offline` at ~30 s; `GET /api/v1/health` flips `ready` to false; `/ws` sends a `heartbeat` event on status change only | Check its USB/battery; plug it back in and it comes back `offline -> alive` |
| Disputed finish | Press log already exists: winner, deltas, ranks, `round_id` | Read `GET /api/v1/state`; show the numbers |
| Pi / server dies mid-round (Host-B dropped Dec 4, 2026) | Host keeps running; presses during the outage are lost (no buffering yet) | Restart Brian's server; the Host needs no action unless its USB stalled (then RST) |

## Test-a-round (bench)

From `../README.md` §7, in short: watch `ws://airbuzz-host.local/ws`,
arm both controllers, press BOOT on controller 1 then quickly on
controller 2, and expect a `lock` event listing both presses ranked
by timestamp (winner rank 1, second at +7 ms in the example).
Try the edge cases: press before ARM (ignored), hold BOOT at ARM
(release it, then press again in the same round — the fresh press
counts), arm only one controller via `arm_set` (the other stays
slow-blinking, its press is ignored), two presses within 15 ms
(both appear in the lock event, ranked by timestamp).

## Pilot

Suggested next step from the brief: pilot one Host + 4 retrofitted
controllers, wired to the real tablet and TV apps, and run close-press
tests against the press log. The C3 bench prototype (2 controllers +
1 `host_single`) is the step before that pilot.
