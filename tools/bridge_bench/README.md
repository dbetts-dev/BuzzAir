# Hive Bridge bench scripts

Run from this folder with the bridge on the bench (console password off).
Where the bridge is: `BRIDGE` (default `hivebridge.local`), `BRIDGE_PORT`
(default `COM28`). Needs pyserial.

| Script | What it checks | Laptop relay |
| --- | --- | --- |
| `stress.py` | The console against a pretend 20-controller Hive | stopped |
| `e2e.py` | Real Hive and controllers, presses through to the page | running |
| `judge_board.py` | The judge on the board; server lost or stalled | running |
| `round_guard.py` | Tests and settings refused during a round | running |

`status.json` is a real Hive status reply that `stress.py` replays.
