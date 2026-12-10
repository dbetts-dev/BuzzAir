# First time setting up the bridge on Brian's Pi

A step-by-step walkthrough for doing this the first time. Once you've
done it once, [pi-bridge.md](pi-bridge.md) is the short version to
come back to; this doc exists because the first pass has more moving
parts than it does.

It covers two passes:

- **Part B** — a dry run against the wired Pico, today or any day
  before the show. Fully reversible, and it tests the install against
  hardware that already works.
- **Part C** — Monday: swapping BuzzAirHive in once the dry run has
  gone well.

Part A (the one-time install) is shared by both.

## Before you start

- **Brian runs these commands on his own Pi** (he has `sudo`). Dave
  doesn't need to log in to it.
- The `buzzair/` folder must already be merged into `game-show`
  ([pi-bridge.md](pi-bridge.md) lists what is in it).
- This doc assumes the game is checked out at
  `/home/bcunningham2/game-show` and runs as `game-show.service`, as in
  Brian's notes. `ls ~` and `systemctl list-units | grep -i game`
  confirm both.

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

**1. Open a terminal on the Pi**, directly or over SSH.

**2. Install pyserial**, the bridge's only dependency:

```bash
sudo apt install python3-serial
```

**3. Pull the `buzzair/` folder** with the rest of the game:

```bash
cd ~/game-show && git pull
ls buzzair buzzair/pi
```

**4. Install the bridge's systemd service file:**

```bash
sudo cp ~/game-show/buzzair/pi/buzzair-bridge.service /etc/systemd/system/
sudo systemctl daemon-reload
cat /etc/systemd/system/buzzair-bridge.service
```

Two lines are worth checking: `WorkingDirectory` (the `game-show`
checkout) and the port in `ExecStart` (`/dev/ttyACM0`, confirmed in
step 5). If either is wrong: `sudo systemctl edit --full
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
with BuzzAirHive in the room.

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

**3. Point the game at the bridge** with the drop-in file, which
leaves `game-show.service` itself untouched:

```bash
sudo mkdir -p /etc/systemd/system/game-show.service.d
sudo cp ~/game-show/buzzair/pi/game-show-buzzair.conf /etc/systemd/system/game-show.service.d/buzzair.conf
```

**4. Apply it:**

```bash
sudo systemctl daemon-reload
sudo systemctl restart game-show
journalctl -u game-show -n 20
```

Confirm the server came back up with no errors.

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
sudo rm /etc/systemd/system/game-show.service.d/buzzair.conf
sudo systemctl daemon-reload
sudo systemctl restart game-show
sudo systemctl disable --now buzzair-bridge
journalctl -u game-show -n 20                  # confirm it's back to reading the Pico directly
```

Play one more round to be sure. If anything in steps 1–7 looked wrong,
you've found it now, with days to fix it — see Troubleshooting.

## Part C — Monday: swapping in BuzzAirHive

By Monday, Part A is already done, so this is short.

1. If the bridge is still enabled from the dry run, stop it first (skip
   if you already disabled it in Part B step 8):

   ```bash
   sudo systemctl stop buzzair-bridge
   ```

2. Unplug the Pico, plug in BuzzAirHive on the same USB port.

3. Check it enumerated the same way:

   ```bash
   ls -l /dev/serial/by-id/
   ```

   If BuzzAirHive doesn't show up as `ttyACM0` (ESP32 boards sometimes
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

5. Point the game at the bridge again (Part B steps 3 and 4) if you
   reverted it in step 8, then check it is up:

   ```bash
   systemctl status game-show
   ```

6. From here, run the "Real Pi & server integration" checklist on the
   Monday Session page.

## Troubleshooting

- **Service won't start, or the console shows "HIVE PORT NOT OPEN":**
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
- **Need to undo everything, no questions asked:** the commands in
  Part B step 8.

See also: [pi-bridge.md](pi-bridge.md) (the short reference once
you've done this once) and [console.md](console.md) (what each screen
of the web console does).
