# End-to-end suite: Hive #13 / Bridge #15 to Brian's VPS game (Dec 15, 2026)

**Result: automated tests 4 of 4 passed. The real-press test (T5) was not
run, because it needs someone at the controllers.**

    Hive #13 -UART-> Bridge #15 (XIAO C3, fw 1.0.0, Dave's house) --ws://--> relay (VPS :3003) --> game server (VPS :3001)

Run from Dave's laptop, 04:05–04:12 UTC, with Brian's OK to drive his
game's buzzer API.

Firmware during the run: **Hive #13 on 1.1.0** (updated through the Bridge's
`/hive-ota` at about 04:05 UTC, just before the suite; 1.1.0 only adds the
ESP-NOW host link for BuzzTouch, press ranking and the UART protocol are
unchanged), **Bridge #15 on 1.0.0**. BuzzTouch (#21) was linked to the Hive
but idle in its lobby, so it sent no game lines.

## Setup

- **Bridge #15:** the XIAO C3, MAC `…B8:D4`, on USB COM29. It joins the
  home `Verizon_MBHX74-IoT` network and takes its Hive over the UART (Hive
  #13, with diodes on the shared power). Its uplink was set over USB serial:
  `uplink ws://<VPS_IP>:3003/ws/hive <token>`. It replied `uplink connected`
  at once.
- **Bridge #49 (at Brian's):** off. The relay takes one Bridge at a time,
  so #49 must stay off while #15 is linked, or the two keep replacing each
  other.
- **Brian's game server:** port 3001 is public, so the tests used it
  directly from outside. `GET /api/buzzer/state`, `POST /api/buzzer/*` and
  the `/ws/buzzer` stream all go through its `JUDGE_URL` to the relay.
- **Reference judge:** Brian's current `master` (`a7c91f3`) built and run
  locally on port 3101, with no `JUDGE_URL`. That is his own
  `judgeController.ts`.
- **Watcher:** a read-only WebSocket client on
  `ws://<VPS_IP>:3001/ws/buzzer` logged every event the game emitted.

## Results

| Test | Result | Detail |
| --- | --- | --- |
| T1 Health | PASS | The game's state answered 200 `IDLE` through #15, and its `/ws/buzzer` stream connected. The relay refused a wrong token with 401. Port 3002 timed out from outside |
| T2 Latency | PASS | `GET state` ×50: median 24 ms, p90 37 ms, worst 335 ms. `POST reset` ×20 (game → relay → Bridge → reply): median 59 ms, worst 129 ms |
| T3 Judge parity | PASS | `chain_test.mjs`, aimed at the VPS game and the local reference. 600 commands (seed 1): 1 011 events each, identical, 0 replies differ, round trip median 51 ms, worst 187 ms. 400 commands (seed 2): 667 events each, identical, 0 replies differ, median 51 ms, worst 100 ms |
| T4 Uplink drop and reconnect, 3 runs | PASS | After `uplink off` on #15, the game answered 503 `no bridge` within 0.21–0.71 s and closed its `/ws/buzzer` sockets, as it does when the Pi goes away. After the uplink was set again: `uplink connected` and 200 within 0.20–0.36 s. The game's stream reconnected by itself |
| T5 Real presses | not run | Needs someone at the controllers (below) |

The watcher saw 1 739 events in total: 533 `WINDOW_STATE`, 371
`BUZZ_RECEIVED`, 306 `BUZZ_REJECTED`, 200 `WINDOW_CLOSED`, 128 `RESET`,
127 `READY`, 57 `BUZZ_ACCEPTED`, 8 `BUZZ_EARLY`. Afterwards, #15's
`/bridge` reported `connects` 4 and `dropped` 0. The suite ended with a
reset, leaving the game `IDLE`.

The T3 commands are random sequences of `open-window` (eligible lists,
steals, early-buzz penalty), `arm-window`, `arm`, `close-window`, `reset`
and `simulate/<id>`. A simulated buzz is judged on the Bridge but never
goes over the radio, so T3 tests the judge and the whole network path, not
the controllers.

## Not covered

- **A hard reboot or power cut of #15.** A USB RTS/DTR reset did not
  restart the C3 (its uptime carried on), so a Bridge that disappears
  without closing its socket was not tried. The relay's 5 s ping should
  catch that case.
- **A Wi-Fi drop, a relay restart, a long soak.**
- **T5, real presses.** Open and arm a window on the VPS game with everyone
  eligible, then check:
  - one press wins;
  - several presses at once give one winner, with the rest in order;
  - a press before arm, with the early-buzz penalty on, gives
    `BUZZ_EARLY`.

## How to repeat

```bash
# reference: Brian's master, no JUDGE_URL
git -C game-show worktree add ../gs-ref origin/master && cd ../gs-ref/server && npm ci && npm run build
PORT=3101 node dist/index.js

# parity
cd tools/judge_relay && REF=127.0.0.1:3101 NEW=<VPS_IP>:3001 node chain_test.mjs 600 1
```

`chain_test.mjs` reads `REF`/`NEW` from the environment since this run.
They default to the old localhost pair.
