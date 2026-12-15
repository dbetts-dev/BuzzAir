# Integration test at Brian's, Dec 14, 2026

Three phases, all on the S3 pair (Hive #48, Bridge #49), firmware 1.0.0.
Plan and results table: the "Monday integration test" doc.

| Phase | What | Result |
| --- | --- | --- |
| 1 | Baseline: wired Pico, Pi as judge, Tailscale to the VPS | Run as the reference; no numbers recorded |
| 2 | Hive #48 on the Pi's USB (`HARDWARE_INPUT=1`), console on Bridge #49 | Reported passing on site; per-test results not recorded |
| 3 | Hive+ straight to the VPS through `buzzair/relay`, no Pi | **Passed**: presses landed in the game |

## Phase 3: what actually ran

The relay went to Brian as `brianncunningham/game-show` PR 7 (merged,
a7c91f3, `buzzair/relay/`). This first run used plain `ws://` on a public
port; TLS (PR 82) is the next step.

- **VPS:** Hostinger, Ubuntu 24.04. Game server under pm2 as
  `game-show-server`. `ufw` was off; Hostinger's own firewall already
  passed 3003.
- **Token:** written straight to `~/buzzair-relay.env` (umask 077), never
  printed.
- **Relay:** detached tmux session `buzzair-relay`, sourcing that file,
  `HUB_HOST=0.0.0.0`, log in `~/buzzair-relay.log`. `ss` showed
  `127.0.0.1:3002` (local only) and `0.0.0.0:3003` (public).
- **Game switch:** `JUDGE_URL=http://127.0.0.1:3002 pm2 restart
  game-show-server --update-env`. The old value was the Pi over Tailscale
  (`http://judge-controller.<tailnet>.ts.net:3001`), `BIND_ADDR` unset.
- **From outside:** 3003 answered (404), 3002 timed out.
- **Bridge:** on Brian's guest Wi-Fi (outbound only is enough), set over
  USB serial with `uplink ws://<VPS IP>:3003/ws/hive <token>`. It reported
  `uplink connected` at once and stayed up.
- **Pass checks:** relay `bridge connected`; game `[Judge] Proxying
  /api/buzzer -> http://127.0.0.1:3002` and `[PiSniffer] connected`;
  `/api/buzzer/state` returned `{"windowId":null,"windowState":"IDLE"}`
  instead of 503; a round from the host screen took presses.

## Snags

- **Token mismatch:** the first token emailed was not the one the relay
  was started with, so the handshake got 401 (the Bridge just retries
  every 2 s). Fixed by using the token from the env file. A 401 on a hand
  handshake is the quick way to tell a bad token from a closed port
  (timeout).
- **Port "closed" at first:** a timeout on 3003 before the relay was
  started looked like a firewall block. Check `ss -ltn` on the VPS first.
- **Console on the guest Wi-Fi:** the guest network isolates clients
  (different subnet, no routing), so the laptop could not reach the
  Bridge's console there. Use the main network or the Bridge's own
  network ("Open the console on this network").
- **Hive #48 dropped off the laptop's USB** once during setup; replugged.

## Not permanent yet

- The `JUDGE_URL` change was not `pm2 save`d, so a VPS reboot puts the
  game back on the Pi. The relay runs only in tmux, so a reboot also stops
  it. Both fail safe (back to the Pi).
- The token crossed plain `ws://`; replace it when TLS goes in.
- Next: merge PR 82 (TLS on the hub face), certbot cert for a DNS name,
  `HUB_TLS_CERT`/`HUB_TLS_KEY` in the env file, relay under pm2 or the
  systemd unit, `pm2 save`, Bridge `uplink wss://...`, new token.
- Bridge #49 and Hive #48 stay at Brian's with the uplink saved; they
  reconnect by themselves whenever powered and the relay is up.
