# AirBuzz — Concept of Operations

Charge, set up, play — three separate jobs. Nothing about playing a
round involves cables, pairing, or AirBuzzHost's physical location
beyond radio range. The fiddly work happens once, at load-in.

Protocol and firmware details live in `../README.md` and
`airbuzz-host.md`. Updated Dec 4, 2026 for AirBuzzHost on USB serial
to Brian's Pi (the original flow assumed a Wi-Fi host with a REST API;
that design was dropped). Steps marked *(open item)* are not built yet.

## Phase 1 — Charge (before the show)

- Slide switch ON (required to charge), plug in USB-C. The LED shows
  the charging state, then full.
- Power is visible two ways: the light pipe, and a pinhole over the
  onboard power LED. A dead controller is obvious on a glance down
  the row, not discovered mid-round.
- Charge 500 mAh at 100 mA in ~5 h, at 300 mA in ~1.7 h + CV taper.
- Between shows: switch controllers off for storage; charge before
  the next show.

## Phase 2 — Set up (at load-in, once)

1. Plug AirBuzzHost into the venue Pi's USB (where the Buzz Pico
   went) and start Brian's server as usual (`HARDWARE_INPUT=1`,
   `PICO_PORT` = AirBuzzHost's port). AirBuzzHost prints
   `{"airbuzz":"ready",…}` at boot; Brian's server ignores it.
2. Pick a quiet channel: `survey` lists the venue's Wi-Fi per channel
   and recommends 1, 6 or 11; `set_channel` stores it on AirBuzzHost.
   A busy channel delays presses inside the radio, which hurts
   fairness (`radio-reliability.md`).
3. Power the controllers: they find AirBuzzHost's channel from its
   beacon (every 500 ms), at boot and again whenever beacons stop.
   No channel config on controllers.
4. Controller numbers: each controller's MAC has a fixed label
   `"1"`–`"20"` stored on AirBuzzHost. New controllers get the lowest
   free number on their first HELLO. For a show, set them once with
   `{"airbuzz":"set_label",…}` and print the number on each housing
   *(setup tooling is an open item)*.
5. Walk-test: arm via Brian's tablet, press each controller once,
   confirm the tablet shows the right controller number. Wrong number
   = wrong label, not a firmware bug.
6. Pre-show health check: `status` shows every controller alive and
   `"ready": true`. Optionally a short soak (`tools/airbuzz_cli.py`)
   to confirm 0 lost and few `tx_slow` on the chosen channel.

### Retrofit, per controller (one time)

1. Bench-test first: flashed, labelled, press verified.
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

## Phase 3 — Play

Nothing changes for the operator: Brian's tablet runs the game as it
does with the wired Pico. Behind it:

1. Brian's judge arms a window; AirBuzzHost lights the eligible
   controllers solid (failed teams slow-blink).
2. Presses go to the Pi as `{"controllerId":"N"}`, earliest first
   after AirBuzzHost's 15 ms fairness window. The judge accepts the
   first; AirBuzzHost fast-blinks the winner and darkens the rest.
3. Presses during a locked window (clock votes) are forwarded too;
   Brian's server routes them. `RESET` returns everyone to idle.

## Failure modes

| If this happens | System behaviour | Operator action |
| --- | --- | --- |
| A controller is low on battery | Nothing reported yet *(battery sense is an open item)* | Swap in a spare; charge it later |
| A controller dies mid-round | Round continues for the rest | Swap in a spare module in the same housing; give it the same label |
| A press is not acknowledged (radio) | Controller resends up to 6×; AirBuzzHost drops repeats and counts any truly lost press (`status` → `lost`) | None; if `lost` or `tx_slow` climbs, survey and move channel |
| A controller goes quiet | AirBuzzHost prints a `health` line (stale / offline); `ready` goes false | Check power / range; swap in a spare |
| A state change to controllers is lost (radio) | The state is in every beacon: sent 3× on a change, then every 500 ms; the controller catches up | None |
| A controller reboots mid-round | It rescans, then takes the current state from the next beacon | None |
| Pi / Brian's server dies mid-round | AirBuzzHost keeps running; presses during the outage are lost (no buffering) | Restart Brian's server; AirBuzzHost needs no action unless its USB stalled (then RST) |
| AirBuzzHost USB stalls (seen on Windows after force-killing the port's owner) | No presses reach the Pi | Tap RST on AirBuzzHost *(real-Pi test pending)* |
| Disputed finish | AirBuzzHost prints an `{"airbuzz":"window",…}` line per window with every press and its delta | Brian's server ignores these lines today, so nothing keeps them *(open item: log them on the Pi)* |

## Test-a-round (bench)

See `../README.md`, "Talk to AirBuzzHost without a Pi": paste Brian's
judge messages into a serial terminal, press controllers, and watch
the `{"controllerId":"N"}` lines and the controller LEDs.

## Pilot

Next step: pilot AirBuzzHost + 4 retrofitted controllers on Brian's
real Pi, tablet and TV apps, and run close-press tests against the
`window` diagnostic lines.
