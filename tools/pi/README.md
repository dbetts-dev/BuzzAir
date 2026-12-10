# BuzzAir bridge and console

These files are synced copies. The source is `dbetts-dev/BuzzAir`
(`tools/`, private). For a change or update, ask @dbettinger.

The bridge owns the buzzer host's USB port, gives the game a virtual
serial port at `/run/buzzair/game`, and serves a console at
`http://<pi>:8765`. The console has **no password**: anyone on the same
network can open it. Add `--lock` to `ExecStart` to make it watch-only.

Not yet run on a Pi: do a first try with the Pico, well before a show.

Assumes the game is at `/home/bcunningham2/game-show`, runs as
`game-show.service`, and the device is `/dev/ttyACM0`.

## Install

```bash
sudo apt install python3-serial
cd ~/game-show && git pull
sudo cp buzzair/pi/buzzair-bridge.service /etc/systemd/system/
sudo mkdir -p /etc/systemd/system/game-show.service.d
sudo cp buzzair/pi/game-show-buzzair.conf /etc/systemd/system/game-show.service.d/buzzair.conf
sudo systemctl daemon-reload
sudo systemctl enable --now buzzair-bridge
sudo systemctl restart game-show
journalctl -u buzzair-bridge -u game-show -n 50
```

## Update

```bash
cd ~/game-show && git pull
sudo systemctl restart buzzair-bridge
```

If a file in `pi/` changed, copy it again as above, then
`sudo systemctl daemon-reload` before restarting.

## Undo

```bash
sudo rm /etc/systemd/system/game-show.service.d/buzzair.conf
sudo systemctl daemon-reload
sudo systemctl restart game-show
sudo systemctl disable --now buzzair-bridge
```
