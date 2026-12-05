# AirBuzzHost — drop-in Buzz Pico for Brian's Pi (fw 0.4–0.6, Dec 2026)

AirBuzzHost replaces Brian's Buzz Pico on the venue Pi's USB. It
speaks the Pico's USB-serial JSON-lines protocol exactly
(`pico/buzz_pico/main.py` and `server/src/shared/buzzer/inputs/hardwareInput.ts`
in `brianncunningham/game-show` @ `0dc27d3`), so **nothing changes on
Brian's side**. Source: `src/airbuzz_host/main.cpp`; PlatformIO env
`airbuzz_host`. (Named `host_pico` until the Dec 4 cleanup; the
capture below was taken with that build, fw 0.4.0.)

## What it does

- **Up (to the Pi):** `{"controllerId":"N"}` per press, and
  `{"event":"CLOCK_EXPIRED"}` when a clock started by `CLOCK_START` (or
  `LED_EFFECT` `clock`) runs out — the Pico's job today.
- **Fairness:** each press is put on the hub's clock (receive time −
  `age_us`) and held 15 ms after the first; then every press in the
  window is sent earliest first. Brian's judge accepts the first line
  it reads, so it agrees with AirBuzz's ranking.
- **Every press is forwarded**, in any judge state (early buzzes,
  presses while LOCKED = clock votes). The hub sets
  `BEACON_FLAG_FORWARD_ALL` in its 500 ms beacon; controllers
  (fw 0.4.0 and later) then send every press. A controller that reboots picks this up from
  the next beacon.
- **Lockout:** presses from `failedControllers` (latest `WINDOW_STATE`)
  are dropped, like the Pico. `RESET` clears the list.
- **IDs:** MAC → `"1"`–`"20"` is a fixed label in NVS. New MACs get the
  lowest free label on their first HELLO or press. Labels survive
  reset and reflash of the hub (NVS is not erased by upload).
- **Controller LEDs mirror the judge** (the Pico has no per-controller
  LEDs, so this is new): `WINDOW_STATE` ARMED → solid (failed
  controllers slow-blink), `BUZZ_ACCEPTED` → winner fast-blinks,
  others dark; `RESET` / IDLE / WAITING → slow blink. Since fw 0.6.0
  the state rides in the beacon (3× on a change, then every 500 ms),
  so a controller that missed it catches up (`radio-reliability.md`).
- **Diagnostics** are JSON lines with an `"airbuzz"` key. Brian's
  parser ignores JSON that has neither `controllerId` nor `event`, so
  they are harmless on the Pi. Setup commands from the Pi side:
  `{"airbuzz":"labels"}`, `{"airbuzz":"set_label","mac":"AA:..","id":"3"}`,
  `{"airbuzz":"forget","id":"3"}`, `{"airbuzz":"clear_labels"}`.
- **fw 0.5.0:** acknowledged presses, health (`status`, `health`
  lines), channel `survey` / `set_channel`, and test mode — see
  `radio-reliability.md`. During a test no `controllerId` lines are
  sent — unless the test has `"e2e": true` (fw 0.6.1, bench only),
  when the synthetic presses go through the real path for
  `tools/integrity_suite.py`. The `window` diagnostic carries
  `lat_us` (press → line written) per press.

**Not done:** the 320-LED strip (GP20 on the Pico). Decide with Brian
— see `docs/recommendations.md` rec. 1.

## Real serial capture (bench, Dec 4, 2026)

Hub = board 24 on COM13; board 25 = `"1"`, board 23 = `"2"`
(auto-assigned). The laptop played the Pi, sending Brian's judge
messages verbatim in his format. `<` = hub → Pi, `>` = Pi → hub.

```
> {"type":"WINDOW_STATE","timestamp":1764806460000,"payload":{"windowId":"ntt-1","windowState":"ARMED","isSteal":false,"earlyBuzzPenalty":false,"failedControllers":[]}}
< {"controllerId":"2"}                       board 23 pressed first
< {"airbuzz":"window","presses":[{"id":"2","delta_us":0,"age_us":703}]}
< {"controllerId":"1"}                       board 25, 250 ms later
< {"airbuzz":"window","presses":[{"id":"1","delta_us":0,"age_us":451}]}
> {"type":"BUZZ_ACCEPTED","timestamp":1764806520000,"payload":{"windowId":"ntt-1","controllerId":"2","elapsedMs":15100},"teamColor":[0,255,100]}
> {"type":"WINDOW_STATE","timestamp":1764806520001,"payload":{"windowId":"ntt-1","windowState":"LOCKED","isSteal":false,"earlyBuzzPenalty":false,"failedControllers":[]}}
                                             board 23 fast-blinks, board 25 dark
> {"event":"CLOCK_START","durationMs":3000,"segment":"top","mode":"smooth"}
< {"event":"CLOCK_EXPIRED"}                  3.006 s later
< {"controllerId":"1"}                       board 25 pressed while LOCKED (clock vote) — forwarded
> {"type":"WINDOW_STATE",...,"payload":{"windowId":"ntt-2","windowState":"ARMED","isSteal":true,"earlyBuzzPenalty":true,"failedControllers":["1","3",...,"15"]}}
                                             board 23 solid, board 25 slow-blink
< {"airbuzz":"dropped","id":"1","reason":"failed"}   board 25 locked out
< {"controllerId":"2"}                       board 23
```

## Bench results

| Check | Result |
| --- | --- |
| Press → `{"controllerId":"N"}`, ordered | PASS |
| Judge ARMED / BUZZ_ACCEPTED / LOCKED / RESET / IDLE → controller LEDs | PASS (one ARM lost before 3× repeat was added; PASS after) |
| Press while LOCKED forwarded (clock vote) | PASS |
| `failedControllers` lockout | PASS |
| `CLOCK_START` → `CLOCK_EXPIRED` | PASS, 3.006 s for 3000 ms |
| Port open with DTR/RTS asserted (node serialport default) | PASS, no reset |
| 6× clean open/close (DTR/RTS dropped on close) | PASS, no reset, replies every time |
| Labels persist across hub RST | PASS |
| Force-killing the program holding the port (Windows) | **Hub USB stopped accepting writes** until RST; same seen on a controller earlier. Unknown if Windows-driver or firmware side |

## Open items

1. **Test on a real Pi** with Brian's server (`HARDWARE_INPUT=1`,
   `PICO_PORT=/dev/ttyACM0`): boot, server restart, `kill -9` of the
   server, USB unplug/replug. The force-kill stall above is the main
   risk; if it reproduces on Linux, add a firmware-side USB recovery.
2. The 320-LED strip plan, with Brian.
3. Label setup UX: today labels are first-come. For a show, set them
   with `set_label` and print the number on each housing.
4. A reboot of the hub emits ROM boot text on USB; Brian's
   parser logs it as malformed and carries on (same as the Pico's
   plain-text banner).
5. ~~`CMD_ARM` lists at most 8 MACs~~ — fixed in fw 0.6.0 (20).
