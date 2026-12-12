# BuzzAir on the Pi: bridge and console

**Status: built and bench-tested on the laptop (Dec 9, 2026); not yet
installed on a Pi.** The virtual-port part runs on Linux only and has
not been tried yet; see "Before the first show" below.

Brian's server holds BuzzAirHive's port all show long, so the
[BuzzAir Console](console.md) can't open it alongside. The bridge
solves that without changing Brian's code: it owns the USB port and
hands the game a virtual serial port that behaves like the Pico's.

```
BuzzAirHive ─USB─ /dev/ttyACM0 ── buzzair bridge ──┬── /run/buzzair/game ── Brian's server (code unchanged)
                                                   └── http://<pi>:8765 ── BuzzAir Console (any browser on the LAN)
```

## What changes on Brian's side

The Pi gets only a `buzzair/` folder in his `game-show` repo, a copy
of five files from this repo's `tools/`:

| In `game-show/buzzair/` | Copied from |
| --- | --- |
| `buzzair_console.py` | `tools/buzzair_console.py` |
| `buzzair_console.html` | `tools/buzzair_console.html` |
| `pi/buzzair-bridge.service` | `tools/pi/buzzair-bridge.service` |
| `pi/game-show-buzzair.conf` | `tools/pi/game-show-buzzair.conf` |
| `README.md` | `tools/pi/README.md` |

This repo is the source. A change that matters to the Pi goes to his
repo as a pull request, which he merges and deploys himself. To prepare one,
copy the files into a checkout of his repo (a fork) and commit there:

```
py tools\pi\sync_to_game_show.py ..\game-show
```

His code and service file stay as they are. A small drop-in points his
own `PICO_PORT` setting at the bridge:

```ini
# /etc/systemd/system/game-show.service.d/buzzair.conf
[Service]
Environment=PICO_PORT=/run/buzzair/game
```

Optional: a "BuzzAir" link to `http://<pi>:8765` in his admin page.

**To undo:** `sudo rm
/etc/systemd/system/game-show.service.d/buzzair.conf`, `sudo systemctl
daemon-reload`, `sudo systemctl disable --now buzzair-bridge`, restart
`game-show`. Everything is as before.

## What the bridge does

- **Game lines pass straight through.** BuzzAirHive → game: every line
  that is not a `buzzair` diagnostic (`{"controllerId":…}`,
  `{"event":"CLOCK_EXPIRED"}`), written to the game before anything
  else. Game → BuzzAirHive: every line, unchanged. The `buzzair`
  diagnostics (status, window, health…) go to the console only, so
  Brian's parser sees less than today.
- **It can't change who won.** The order is fixed on BuzzAirHive
  (fairness window) before a line reaches the bridge, which only
  passes lines along in order.
- **Added delay** (bench, Dec 9, 390 presses): median **0.05 ms**,
  worst 0.28 ms, 0 out of order, 0 diagnostic lines leaked.
- **Game-aware lockout.** The bridge reads the judge messages: while a
  round is in play (WINDOW_STATE ARMED / LOCKED or a BUZZ_ACCEPTED,
  until RESET / IDLE / WAITING) the console refuses tests, survey,
  channel and rate changes, numbering and LED shows ("Waiting: a round
  is in play"). Status, labels and stopping a test or show always work,
  so monitoring stays live during the show.
- **Read-only mode:** `--lock` lets the console only watch (status,
  labels, stop). Use it on show day if the console is open on a shared
  tablet.
- **No password.** Anyone on the same network can open the page and,
  between rounds, change settings. The service file does not set
  `--lock`; add it to `ExecStart` on any network you don't control.
- **Late or restarted game.** Lines the game has not read for 2 s are
  dropped, so a server that starts late never gets old presses. If the
  game closes and reopens the port, the bridge keeps it ready.
- **Bridge restart.** systemd restarts it within 1 s. Brian's server
  retries its port every 3 s after a close, so the game reconnects by
  itself.

## Install on the Pi

Brian runs these on his Pi, once the `buzzair/` folder is merged.
Assumes the game is checked out at `/home/bcunningham2/game-show` and
runs as `game-show.service` under `bcunningham2`, as in his notes.

```bash
sudo apt install python3-serial            # pyserial
cd ~/game-show && git pull
sudo cp buzzair/pi/buzzair-bridge.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now buzzair-bridge
ls -l /run/buzzair/game                    # -> /dev/pts/N
```

Then point the game at the bridge:

```bash
sudo mkdir -p /etc/systemd/system/game-show.service.d
sudo cp buzzair/pi/game-show-buzzair.conf /etc/systemd/system/game-show.service.d/buzzair.conf
sudo systemctl daemon-reload && sudo systemctl restart game-show
journalctl -u buzzair-bridge -u game-show -n 50
```

Open `http://<pi>:8765` from a laptop or tablet on the same network.

**Order matters:** Brian's server opens its port once at startup and
does not retry, so the bridge must be up first. The service file
starts it before `game-show` and counts it started only once
`/run/buzzair/game` exists.

**Port name:** if BuzzAirHive is not `/dev/ttyACM0`, use its stable
name in `ExecStart`: `ls /dev/serial/by-id/` and pick the Espressif
entry.

## Before the first show

1. Install as above on a spare SD card or with Brian, and check
   `journalctl` shows `Game port: /run/buzzair/game`.
2. Run Brian's game end to end: arm, press, judge, reset. Check the
   console's Console tab shows his judge lines (⇒) and the presses.
3. Restart the bridge mid-game (`sudo systemctl restart
   buzzair-bridge`) and confirm the game reconnects within ~3 s.
4. Unplug and replug BuzzAirHive: the bridge reopens it; Brian's server
   keeps its virtual port the whole time.

The integrity suite still runs from the laptop, straight on
BuzzAirHive's port, not through the bridge.

## Testing it on the laptop

Windows has no virtual serial ports, so the bridge has a test mode: the
"game" connects over a local socket instead.

```
py tools\buzzair_console.py COM18 --game-tcp 7001
```

A stand-in for Brian's server connects to `127.0.0.1:7001`, sends judge
lines and receives the game lines. That is how the delay and lockout
figures above were measured.

## Watching the game without touching it

`tools/pi/pi_monitor.mjs` is a read-only monitor for the Pi, with or
without the bridge. It listens to the judge's own buzzer socket
(`ws://127.0.0.1:3001/ws/buzzer`), which the server pushes every event
to and never takes commands from, so it cannot change a round. It is not
copied into Brian's repo: copy it to the Pi by hand.

```bash
scp tools/pi/pi_monitor.mjs <user>@<pi>:~/
node ~/pi_monitor.mjs            # on the Pi; Ctrl+C to stop
```

It prints and logs (`~/buzzair-monitor-<date>.jsonl`, one JSON object
per line) every judge event with a millisecond time, one summary per
round (presses, winner, time from arm to win), and every 30 s or on any
change: CPU temperature, throttling, load and the USB serial devices
present. It needs no install: Node 22 has WebSocket built in, and older
Node uses the `ws` package already in `~/game-show/server`.
