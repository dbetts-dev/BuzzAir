# First time setting up the bridge on Brian's Pi

A step-by-step walkthrough for doing this the first time. Once you've
done it once, [pi-bridge.md](pi-bridge.md) is the short version to
come back to; this doc exists because the first pass has more moving
parts than it does.

It covers two passes:

- **Part B** — a dry run against the wired Pico, today or any day
  before the show. Fully reversible, and it tests the install against
  hardware that already works.
- **Part C** — Monday: swapping BuzzAirHost in once the dry run has
  gone well.

Part A (the one-time install) is shared by both.

## Before you start

- A way to log into Brian's Pi: SSH (`ssh bcunningham2@<its hostname
  or IP>`) or a keyboard and monitor on it directly. Get this from
  Brian first if you don't have it.
- This doc assumes his game code is at `/home/bcunningham2/BuzzAir` and
  his service is called `game-show.service`, per his own notes (also
  assumed by [pi-bridge.md](pi-bridge.md)). Once logged in, `ls ~` and
  `systemctl list-units | grep -i game` confirm both; adjust the
  commands below if either is different.

## Vocabulary

- **The bridge** — `tools/buzzair_console.py` running with
  `--game-port`, as a background service.
- **The console** — the live web page it also serves
  (`http://<pi's IP>:8765`). Same program, different job.
- **`/run/buzzair/game`** — a virtual serial port the bridge creates.
  Once the bridge is running, Brian's game talks to this instead of
  the real USB device.
- **`PICO_PORT`** — Brian's own environment variable; his server
  already reads it to know which serial port to open. The only thing
  that changes on his side is what this points to.

## Part A — one-time install

Do this once. It sets up everything both Part B and Part C need.

**1. SSH into the Pi**

```bash
ssh bcunningham2@<pi's hostname or IP>
```

**2. Install pyserial** — the bridge's only dependency:

```bash
sudo apt install python3-serial
```

**3. Get the code onto the Pi.** Two ways to do this:

- **Clone the repo** (recommended — one command, and `git pull` keeps
  it current later):

  ```bash
  cd ~
  git clone https://github.com/dbetts-dev/buzzair.git BuzzAir
  ```

  This is a private repo, so whoever runs this command needs read
  access — add Brian as a collaborator on GitHub first if he'll be
  the one logged in, or do this step yourself.

- **Or copy just the 3 files it needs**, if you'd rather not put the
  whole repo on Brian's Pi: `tools/buzzair_console.py`,
  `tools/buzzair_console.html`, `tools/console_tags.json`, into
  `~/BuzzAir/tools/` on the Pi (same relative layout), e.g. with
  `scp` from your laptop.

**4. Install the bridge's systemd service file:**

```bash
sudo cp ~/BuzzAir/tools/pi/buzzair-bridge.service /etc/systemd/system/
sudo systemctl daemon-reload
```

This is what that file says, so the next steps aren't a black box:

```ini
[Unit]
Description=BuzzAir bridge and console
After=dev-ttyACM0.device
# Up before the game: game-show.service opens its port once at startup.
Before=game-show.service

[Service]
Type=simple
# Same user as game-show.service, so the game can open the virtual port.
User=bcunningham2
# Creates /run/buzzair, owned by that user.
RuntimeDirectory=buzzair
RuntimeDirectoryPreserve=yes
WorkingDirectory=/home/bcunningham2/BuzzAir
ExecStart=/usr/bin/python3 tools/buzzair_console.py /dev/ttyACM0 --game-port /run/buzzair/game --listen 0.0.0.0 --no-browser
# Counts as started only once the game's port exists.
ExecStartPost=/bin/sh -c 'for i in $(seq 50); do [ -e /run/buzzair/game ] && exit 0; sleep 0.1; done; exit 1'
Restart=always
RestartSec=1

[Install]
WantedBy=multi-user.target
```

The two lines worth double-checking before you rely on it:
`WorkingDirectory` (must match where you put the repo in step 3) and
the port in `ExecStart` (`/dev/ttyACM0` — step 5 confirms this). If
either is wrong for your setup: `sudo systemctl edit --full
buzzair-bridge`, fix it, `sudo systemctl daemon-reload`.

**5. Find the serial port name:**

```bash
ls -l /dev/serial/by-id/
```

Whatever is plugged in right now (the Pico, until Monday) should show
up here with a full path like `/dev/ttyACM0`. Most Pis only have one
USB-serial device, so `ttyACM0` is a safe default and is already what
the service file assumes.

Part A is done — the same install serves both the dry run below and
Monday's swap.

## Part B — dry run against the Pico

**Goal:** watch a few real rounds pass through the bridge while the
Pico is still the one actually running the show, so any install
surprises happen now, against hardware that already works — not live
with BuzzAirHost in the room.

**1. Start the bridge:**

```bash
sudo systemctl enable --now buzzair-bridge
journalctl -u buzzair-bridge -n 20
```

Look for a line confirming the game port is up. If nothing like that
shows up within a few seconds, stop here — see Troubleshooting below.

**2. Confirm the virtual port exists:**

```bash
ls -l /run/buzzair/game
```

You should see it as a symlink to something like `/dev/pts/3`.

**3. Point Brian's game at the bridge instead of the real USB port.**
Open his service file:

```bash
sudo systemctl edit --full game-show.service
```

(`--full` opens the real file rather than an override snippet — easier
to read the first time.) In the `[Service]` section, find his existing
`PICO_PORT` line (or add one if he doesn't set it there today) and set
it to:

```ini
Environment=PICO_PORT=/run/buzzair/game
```

Save and exit.

**4. Apply it:**

```bash
sudo systemctl daemon-reload
sudo systemctl restart game-show
journalctl -u game-show -n 20
```

Confirm his server came back up with no errors.

**5. Open the console** from your laptop, same network:
`http://<pi's IP>:8765`. The Monitor and Console screens should load.

**6. Play a few completely normal rounds** exactly as Brian runs the
show: arm, press, judge, reset. Watch the Console tab — you should see
the press lines (`←`) and Brian's judge lines (`⇒`) interleaved, with
nothing unusual.

**7. Capture the reference log**, either:

- In the web console's Console tab, click **Save log** (downloads
  everything kept, up to 5000 lines), or
- From your laptop:

  ```bash
  curl -N http://<pi's IP>:8765/events > pico-baseline-$(date +%F).log
  ```

  (Ctrl+C to stop once you've played enough rounds.)

**8. Revert back to exactly how it was:**

```bash
sudo systemctl edit --full game-show.service   # remove the PICO_PORT line, or restore its old value
sudo systemctl daemon-reload
sudo systemctl restart game-show
sudo systemctl disable --now buzzair-bridge
journalctl -u game-show -n 20                  # confirm it's back to reading the Pico directly
```

Play one more round to be sure. If anything in steps 1–7 looked wrong,
you've found it now, with days to fix it — see Troubleshooting.

## Part C — Monday: swapping in BuzzAirHost

By Monday, Part A is already done, so this is short.

1. If the bridge is still enabled from the dry run, stop it first (skip
   if you already disabled it in Part B step 8):

   ```bash
   sudo systemctl stop buzzair-bridge
   ```

2. Unplug the Pico, plug in BuzzAirHost on the same USB port.

3. Check it enumerated the same way:

   ```bash
   ls -l /dev/serial/by-id/
   ```

   If BuzzAirHost doesn't show up as `ttyACM0` (ESP32 boards sometimes
   enumerate differently), fix the bridge's `ExecStart` line to match:
   `sudo systemctl edit --full buzzair-bridge`, then
   `sudo systemctl daemon-reload`.

4. Start the bridge and confirm the game port comes up, same checks
   as Part B steps 1–2:

   ```bash
   sudo systemctl enable --now buzzair-bridge
   journalctl -u buzzair-bridge -n 20
   ls -l /run/buzzair/game
   ```

5. `game-show.service` does **not** need touching — it's already
   pointed at `/run/buzzair/game` from the dry run. Confirm it's up:

   ```bash
   systemctl status game-show
   ```

   If you reverted it in Part B step 8, redo Part B steps 3–4 now,
   pointing `PICO_PORT` at the bridge again.

6. From here, run the "Real Pi & server integration" checklist on the
   Monday Session page.

## Troubleshooting

- **Service won't start, or the console shows "HOST PORT NOT OPEN":**
  confirm the device actually shows up
  (`ls -l /dev/serial/by-id/`), and that nothing else has it open —
  only one program can hold the port at a time, so stop
  `buzzair_cli.py`, `integrity_suite.py`, or any serial monitor first.
- **`game-show.service` starts before the bridge is ready:** the
  service file's `Before=game-show.service` and `ExecStartPost` should
  prevent this on boot. If you ever start them by hand out of order,
  start `buzzair-bridge` first, every time.
- **Brian's server doesn't reconnect after a bridge restart:** his
  code retries its port every ~3s (per
  [pi-bridge.md](pi-bridge.md)) — give it a few seconds before
  restarting `game-show` by hand.
- **Need to undo everything, no questions asked:** remove the
  `PICO_PORT` line from `game-show.service`, `daemon-reload`, restart
  `game-show`, then `sudo systemctl disable --now buzzair-bridge`.
  Same as Part B step 8, and the same as pi-bridge.md's own "To undo".

See also: [pi-bridge.md](pi-bridge.md) (the short reference once
you've done this once) and [console.md](console.md) (what each screen
of the web console does).
