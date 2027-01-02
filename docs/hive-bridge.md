# Hive Bridge

The replacement for Brian's Pi: a second ESP32 that does the Pi's job, so
a Pi is no longer part of the show. Not installed at a venue yet. Current
firmware 0.7.2: Wi-Fi setup, the BuzzAir Console, the buzzer judge and the
link to the server, bench-tested on board #10 with a laptop standing in for
the USB cable to the Hive. Hosting the Hive over USB is written but has
never run. #10 runs `hive_bridge_headless` (no screen).

Firmware: `src/hive_bridge/main.cpp`, PlatformIO env `hive_bridge`.

## Why a second board, and why it isn't BuzzAirHive

`decisions.md` ("One Hive, serial to Brian's Pi — no Host-B") is still
correct about BuzzAirHive itself: no Wi-Fi on it, ever — a shared radio
stalls 20-50 ms on Wi-Fi activity, which breaks the 15 ms fairness
window. That decision was about *adding* a Wi-Fi gateway alongside a
Pi that already did the job. Here the goal is different: remove the Pi
entirely, which means something still has to carry the link onward —
hence a second, separate board (no shared silicon with BuzzAirHive, so
none of its fairness-critical timing is at risk), not new Wi-Fi on the
Hive.

The plan is for Hive Bridge's one USB port to take over the Pi's role: host
BuzzAirHive, or Brian's original wired Pico (both are USB serial devices
speaking the same protocol). Only the Hive has been tried, through the
laptop.

## Phases

| Phase | What it does | Status |
| --- | --- | --- |
| 1 | Join Wi-Fi; fall back to its own AP + a captive-portal page to collect credentials if it can't | Built |
| 2 | Host BuzzAirHive or the Pico over USB (needs real USB-host hardware — why this board is an S3, not a C3; a plain C3's USB is device-only) | Written (`hive_bridge_usbhost`), compiles, **never run on hardware** |
| 3 | Judge presses and carry the results to the VPS over Wi-Fi, in place of the Pi | Judge and relay written and bench-tested; needs Brian to run the relay (below) |

The judge does phase 3's work before phase 2: until the bridge can host
the Hive, `tools/hive_relay.py` carries the lines through a laptop.

## Hardware notes

- **Board:** Adafruit ESP32-S3 Feather w/ STEMMA QT assumed to be
  **PID 5323** (8 MB flash, no PSRAM) — that's the STEMMA QT SKU, which
  matches the OLED being attached. `platformio.ini` uses
  `adafruit_feather_esp32s3_nopsram`. If this board is actually the
  4 MB + 2 MB PSRAM version (PID 5477), change the `board =` line to
  `adafruit_feather_esp32s3` — nothing else needs to change. Getting
  this wrong is a build-time PSRAM mismatch, not damage to the board.
- **OLED:** Adafruit 1.3" 128x64 STEMMA QT (product 938), SSD1306
  driver, I2C address 0x3D. The first build assumed an SH1107 and the
  screen stayed dark.
- **Power:** onboard LiPo charging over USB-C, standard on every
  Feather board — no separate charge module needed, unlike the bare
  XIAO/SuperMini boards used elsewhere in this project.
- **Link to BuzzAirHive (phase 2):** a single male-male USB-C coupler
  (full-pinout, e.g. a 40 Gbps/240 W-rated one), joining this board's
  native USB-C port directly to BuzzAirHive's. **The Feather cannot power the
  Hive from its battery:** it has no 5 V boost, and hosting in software does not
  switch VBUS on. VBUS on that port is the Feather's `USB` pin, so 5 V fed into
  `USB` and `GND` powers both boards and charges the Feather's cell. For battery
  use, give the Hive its own cell on the XIAO's BAT pads. Not yet tried on
  hardware.
- **Link to the Pico (phase 2):** the Pico is micro-USB, not USB-C, and
  it's a female port on the Pico board — so this needs an actual cable
  (USB-C host side to micro-USB male), not the same coupler used for
  BuzzAirHive. Confirm Brian's exact Pico board before ordering one.

## Which board (Dec 11)

The Bridge is the XIAO ESP32-C3 on board #15, wired to the Hive on #13
(`hive_bridge_c3`, see "Two XIAO C3s" below). Its page is
`http://buzzair.local`. The S3 Feather (#10) builds are kept as a spare
and may not be tested again; two Bridges on one network would both
answer to that name.

## Using it (phase 1)

1. Flash: `pio run -t upload -e hive_bridge --upload-port COMx`.
2. First boot, no saved credentials: it puts up its own access point,
   `HiveBridge-xxxxxx` (last 3 bytes of its MAC). Join it from a phone
   or laptop.
3. Most phones/laptops pop up the setup page on their own (it answers
   every DNS lookup with itself, standard captive-portal behavior).
   If nothing pops up, browse to `http://192.168.4.1`.
4. Tap the venue network in the list (strongest first, 2.4 GHz only;
   or type a hidden one's name), enter the password, submit. It saves them to
   flash (NVS) and reboots to join.
5. Wrong password, or the network isn't reachable: it fails the join
   after 15 s and puts the same AP back up — resubmit with the right
   details. No dead end.
6. The OLED always shows current state: booting, which AP is up and
   its address, or which network it joined and its IP.

## The console on the bridge (0.2.0)

Once joined, `http://buzzair.local` serves the BuzzAir Console:
the same page as `tools/buzzair_console.py` (embedded at build time,
with the housing tags), with the same `/events`, `/send` and `/tags`.
The bridge's USB serial port is treated as the Hive's link.
The Monitor tab has a card for the Hive and one for the bridge (from
`http://<address>/bridge`, JSON; the laptop console has no such card).

Until the bridge can host the Hive over USB (phase 2), a laptop stands
in for the cable:

    py tools/hive_relay.py COM18 COM28    # Hive, bridge

Differences from the laptop console: 20 lines
of backlog, edited tags are kept on the bridge. It has no password
unless one is set (below).

**To re-provision** (new venue, wrong network saved): power on, and
press BOOT while the screen says "press BOOT now to forget" (3 seconds).
That forgets the saved credentials and forces the AP. Don't hold BOOT
*while* powering on: that starts the chip's ROM download mode and the
firmware never runs.

## Memory (0.4.0)

The console must stay up, and watchable, for a whole game night:

- Buffers are reserved once at startup, in PSRAM where there is some,
  sized for 20 controllers (a status reply is about 7.5 KB).
- Only the newest status reply is kept. Short lines share a 16 KB buffer
  (about 100 presses) and go out as fast as the page takes them.
- **One live page, the newest.** Only it is sent data. An older page is
  told, closes itself and offers "Use here"; it is refused if it
  reconnects by itself. A reminder every 20 s frees dead connections.
  Commands are not restricted: anyone on the network can still POST.
- Under 24 KB free, updates are skipped.
- Status requests are shared: at most one every 2 s reaches the Hive.
- The Bridge card shows free memory, the lowest since boot, the battery,
  and drops, missed and over-long lines.

The battery figures are from the S3 Feather's MAX17048 gauge. With no
cell attached they are not meaningful.

Tests and settings are refused during a round (see Console protections).

Findings and results for both boards:
`test-reports/2026-12-10-hive-bridge.md`.

### Bench results (Dec 10, board 10, 0.5.0, no screen)

Waiting lines are packed into one message (a JSON array), so a burst
costs a few messages. Before that, the page showed 192 of 1 000 presses
in the end-to-end run below.

- Stress suite, a script acting as a 20-controller Hive: 20 of 20
  (takeover, request sharing, bad input, bursts to 500 a second, a
  stalled page, 150 rapid takeovers, Hive unplug). Lowest free 45 KB.
- End to end, real Hive and 10 controllers, test presses through the
  game path, Hive linked by `tools/hive_relay.py`: 1 000 of 1 000 lines
  on the page; a locked-out controller's 30 presses dropped, the other
  270 shown; 50 of 50 near-tie rounds in order at 5, 2 and 1 ms
  (3, 8 and 10 controllers). Nothing missed.
- Not covered: physical button presses, #23-#26 (offline), USB hosting,
  a multi-hour run.

## Judge on the bridge, relay on the VPS (0.7.0)

The bridge takes the Pi's whole job: it judges, and Brian's server needs
**no code change**. The Pi was reached by the VPS; the bridge can't be
(no Tailscale on an ESP32), so it dials out to a small relay that stands
where the Pi stood.

    host, screen -> game server --HTTP/WS--> relay <--WebSocket-- bridge <-USB-> Hive
                    (JUDGE_URL = relay)      (VPS)                (judge)

- `src/hive_bridge/judge.cpp` ports `judgeController.ts`. A change to
  Brian's judge has to be made here too; `parity_board.py` shows whether
  they still agree.
- The Hive gets what Brian's `hardwareInput.ts` sent the Pico, limited to
  what it acts on: `WINDOW_STATE` (with `failedControllers`),
  `BUZZ_ACCEPTED`, `RESET`, and the light effects. `teamColor` is not
  sent (the Pi could not fill it in either).
- The server can send only the judge's commands. It cannot send the Hive
  settings or test commands.

### Setting it up (needs Brian)

1. On the VPS, in `tools/judge_relay`: `npm install`, then
   `HIVE_TOKEN=<secret> node relay.mjs` (a service, for real use).
2. Point the game server at it: `JUDGE_URL=http://127.0.0.1:3002`.
   Leave `BIND_ADDR` unset, or set `PI_HOST` to the same address.
   Switching back to the Pi is that one setting.
3. **Decided (Dec 14, 2026, Dave):** expose the hub face (port 3003)
   directly on the VPS's public IP — no Tailscale Funnel, no VPN, no
   travel router, for now. Firewall the VPS so that port is the only one
   open to the internet (3002, the Pi face, and the console/game ports
   stay bound to `127.0.0.1`).
   `relay.mjs` now speaks TLS on the hub face itself (Dec 14, 2026) when
   given a certificate: set `HUB_TLS_CERT`/`HUB_TLS_KEY` to a cert/key PEM
   pair (a certbot `fullchain.pem`/`privkey.pem` is the usual shape) and it
   serves `wss://`; have certbot's renewal hook restart the relay so a
   renewed cert gets picked up. **Leave both unset to stage and test as-is
   first** — the relay then falls back to plain `ws://` on the same public
   port (logs a warning saying so) so the public-port plumbing (firewall
   rule, DNS, the bridge actually dialing in) can be proven out before a
   certificate is in place. Flip TLS on by setting the two variables and
   restarting the relay, no code or bridge-firmware change needed —
   just a new `uplink` scheme below. Not yet tried against a real
   certificate or a real VPS.
4. Point the Bridge at it from the console's **Bridge** tab, **VPS relay**
   card (Bridge 1.1.0): address, token, and a "verify certificate" box
   (leave checked once TLS is on; uncheck only for a bench test against a
   self-signed cert). No restart needed. Or, with no network to the
   console yet, on the bridge's USB serial (relay stopped):
   `uplink ws://<vps address>:<port>/ws/hive <token>` to test as-is, or
   `uplink wss://<vps address>:<port>/ws/hive <token>` once TLS is on.
   `uplink off` clears it (both ways reach the same setting).

### When things fail

| Failure | What happens |
| --- | --- |
| VPS or relay unreachable | Console and Hive work as usual; the bridge retries every 2 s |
| Lost during a round | The open window still picks a winner and lights it; after 30 s it closes and the Hive's lights reset. Results from the gap are not replayed |
| Bridge unreachable | The game gets 503 and its buzzer link drops, as with the Pi off |
| Router not up when the bridge boots | Setup network appears; after 2 minutes with nobody on it, the bridge restarts and tries again |

The console does **not** work without the venue Wi-Fi.

### Messages

JSON over one WebSocket, `Authorization: Bearer <token>`. Down:
`{"cmd":"open-window","id":7,"body":{...}}`. Up: `{"judge":{type,payload}}`,
`{"reply":7,"state":{windowId,windowState}}`, `{"event":"CLOCK_EXPIRED"}`;
a burst comes as one array. Nothing old is sent after a reconnect.
Certificates are checked against the core's built-in bundle (Links2004
WebSockets accepts anything if not given one).

### Bench results (Dec 11, board 10, 0.7.0, real Hive, 10 controllers)

- Same judge: 600 and 400 random commands against Brian's own code, 989
  and 661 events, all identical. Command round trip 14 ms median on the
  home network.
- Stress, 1 000 presses at 166 a second with a server connected: all
  judged and on the page in 3 of 4 runs, 999 on the page in the fourth.
- Relay, with a real game server and a pretend bridge
  (`relay_test.mjs`): all 12 checks.
- Server refused, killed during a round, or not reading: console answered
  and showed presses.
- Two runs lost page lines (576 and 896 of 1 000), one with an
  unresolvable server name and one with no server set. Twelve repeats of
  those cases lost one line in total. Cause not found.
- Whole chain (`chain_test.mjs`: game server, relay, board 10): 600 and
  400 random commands, 1 046 and 681 events, identical to Brian's code
  alone; command round trip 17 ms median, 323 ms worst. Real Hive presses
  (1 000) reached the game's buzzer socket; a light effect reached the
  Hive. With the relay stopped the console went on; it reconnected when
  the relay came back.
- **Not tried:** TLS with a genuine certificate, a Wi-Fi drop, the
  router-late restart, a long run.

### Real VPS (Dec 14, Hive #48 / Bridge #49, fw 1.0.0): passed

At Brian's house, real presses reached his game on his VPS through the
Bridge and `buzzair/relay` (merged into `brianncunningham/game-show` as
PR 7), with no Pi. The setup used plain `ws://` on public port 3003,
the relay in tmux, and the game under pm2 with
`JUDGE_URL=http://127.0.0.1:3002`. The Bridge was on the venue's guest
Wi-Fi, which is fine for the uplink because it only needs outbound
internet. The commands that worked, what was seen, and what is still
temporary (no TLS, no service, `pm2 save` not run):
[test-reports/2026-12-14-vps-relay.md](test-reports/2026-12-14-vps-relay.md).

### End-to-end suite on the VPS (Dec 15, Hive #13 / Bridge #15): 5 of 5 passed

The test ran from Dave's house against Brian's game on the VPS, through
the relay, over plain `ws://`:

- **Judge parity:** 1 000 random commands against his current `master` as
  the reference gave identical events (1 011 and 667) and replies.
- **Command round trip:** median 51–59 ms.
- **Link drop:** the game showed "no bridge" within 0.7 s and came back
  within 0.4 s, three times out of three.

Real presses passed too: every press arrived exactly once, the first
press won, and later ones were rejected `LOCKED` (T5). A hard reboot of the
Bridge and a long soak were not run: [test-reports/2026-12-15-vps-e2e-suite.md](test-reports/2026-12-15-vps-e2e-suite.md).
Only one Bridge can be linked to the relay at a time, so keep #49 off
while #15 is linked.

The Bridge copies Brian's judge exactly, quirks included: no
`BUZZ_EARLY` for an everyone-eligible window, and everyone-early making
the window "everyone" again. His proxy also hangs on an empty `{}` body.
Everything found in his code, with fixes and suggested PRs, is in
[game-show-findings.md](game-show-findings.md). Firmware 1.2.5 fixes the
two early-buzz quirks along with his game-show #10. Flash it once his game
and the buzzer hub have the change too. `tools/judge_relay/parity_test.mjs`
compares the two judges without a board.

## Console protections (0.7.1)

- **During a round** (from `open-window` until close or reset) the console
  accepts only status, labels and stopping a test; anything else gets a 409.
  A test still running when a round opens is stopped.
- **Password, optional, off by default** (0.7.2). Set it on the Wi-Fi setup
  page, or on USB serial: `password <text>`, `password off`. The console has
  its own sign-in page and remembers the browser for a year; a new password
  signs everyone out. It covers every page and call. **The password crosses
  the venue Wi-Fi in the clear** when signing in (plain HTTP), so reuse none.
  Setup mode (the bridge's own open network) has no password.
- 0.7.1 used the browser's digest box; on an iPhone it ended in a blank
  page (cause not found: a mistyped password is possible). The bench scripts
  do not log in. Sign-in, wrong password included, was checked by hand on
  an iPhone (Dec 11).

## Two XIAO C3s: Hive #13 and Bridge #15 (0.8.0, Dec 11)

`pio run -e hive_bridge_c3` for the Bridge; the Hive needs 0.14.0 or
later, which also sends and takes its lines on the UART. The C3 cannot
host USB, so the two boards are wired together and the Bridge keeps its
own USB port for logs and settings (`password`, `uplink`). The Hive's
USB stays free for the Pi, and the console works either way.

![Wiring between Hive #13 and Bridge #15](images/hive-bridge-wiring.png)

- **Signals:** D6 (GPIO21, TX) to the other board's D7 (GPIO20, RX), both
  ways, plus ground. 921600 baud. The Hive sends a hello with its MAC
  every 4 s, as the laptop relay did.
- **Power:** the 5V pins joined through two Schottky diodes facing
  opposite ways, so a board on USB powers the other. A battery on one
  does not, since the 5V pin has no boost. The drawing's "LED strip"
  label is out of date: this build drives no strip.
- **No batteries on either board (Dec 11 decision):** with the Pi, the
  Hive's USB powers both. Without one, any USB charger or battery bank
  on either board does. Banks that switch off when the draw is small
  may cut out; each board draws roughly 90 to 130 mA.
- **With both on USB at once**, a few tenths of a volt between the two
  supplies can push a little current into the lower one, even a Pi's
  port. Prefer one cable at a time.
- **With a Pi,** the Pi judges and the Bridge's server link stays off.
  Without one, the Bridge judges as before.
- **Bench results (Dec 11, wired, one USB cable):** 1000 of 1000 presses
  reached the Hive and the page; lockout 270 of 270; the 14-check
  WebSocket judge test passed. Of 50 close ties (1000 us) 47 showed in
  full. **Heap is thin:** free memory fell to 18 KB during the
  stalled-server test. Not yet tried: the Pi on the Hive's USB at the
  same time, the integrity suite with the UART added, a long run.
- `hive_bridge_c3_relay` is the same board fed through the laptop relay
  instead of the wires, for a bench check.

## Hive+ on two S3 SuperMinis (boards 48 and 49, Dec 11)

`buzzair_hive_s3sm` (Hive) and `hive_bridge_s3sm` (Bridge, UART wired on
the TX and RX pads: GPIO43 sends, GPIO44 receives) or
`hive_bridge_s3sm_relay` (Bridge fed through `tools/hive_relay.py`).
4 MB flash, 2 MB PSRAM. Which sticker is which: the Hive is MAC
`...48:B6:48`, the Bridge `...4B:5D:E8` (confirm against the stickers).

- **Memory:** the Bridge idles at about 116 KB free (C3: 47 KB), 89 KB
  after the soak (C3: 17 KB). The console buffers go to PSRAM. The Hive
  idles at 221 KB free (C3: 171 KB).
- **Bench, through the relay, 10 controllers:** 1000 of 1000 presses on
  the page, lockout 270 of 270, 50 of 50 close ties in order. The first
  run lost presses while controllers moved over from the other Hive
  (channel 1 to 11); the second was clean.
- **Not wired yet:** the UART link on this pair, range of the onboard
  antenna, the Pi.
- Controller numbers were copied from board 13 with `set_label`.

## Setup page, AP console and Hive link (0.9.0, Dec 12)

- **Setup page.** With no saved Wi-Fi (or after the console's **Wi-Fi setup** button, or BOOT held at power-on) the Bridge puts up `HiveBridge-xxxxxx` with a BuzzAir-branded page: pick a network, type the password, optional console password.
- **Console without a router.** The same page has *Open the console on this network*. The Bridge then keeps its own network up and serves the console at `http://192.168.4.1` (any name typed on that network lands there). No internet, so no server uplink. **Wi-Fi setup** in the console goes back to the setup page; BOOT at power-on forgets everything.
- **Hive link.** On the UART builds (C3, S3 SuperMini) the console's Bridge card has a **Hive link** button that switches between the wire (UART) and the board's own USB serial (laptop `tools/hive_relay.py` as the cable). It is stored and the Bridge restarts. Both buttons wait while a round is open.
- Bench, wired S3 pair (#48 Hive, #49 Bridge, 17 controllers): 1700/1700 presses on the page, lockout 480/480, missed 0. Running a firmware build on the laptop at the same time made the page lose lines, so keep the laptop quiet during a run.

## Firmware updates from the console (0.10.0, Dec 12)

Stage 1 of over-the-air updates: the Bridge updates itself. The Hive and
the controllers still flash over USB (stages 2 and 3, not built).

- **How.** Build on the laptop (`pio run -e hive_bridge_s3sm`, or the env
  for that board), open the console's **Bridge** tab, pick
  `.pio/build/<env>/firmware.bin` and tap **Install** twice. The page shows
  progress; the Bridge restarts about 1.5 s after the upload checks out.
  With no console password set, a shell can send it too:
  `curl --data-binary @firmware.bin -H "Content-Type: application/octet-stream" http://buzzair.local/ota`.
- **Where it goes.** The spare app slot (every Bridge env already has two:
  1.9 MB each on `min_spiffs.csv`). The running firmware is not touched
  until the whole image is in and verified, so a broken upload or a lost
  connection changes nothing.
- **Checks.** The image must be an ESP32 image for this chip, and must
  carry the Bridge's marker for this board (`BuzzAirImage:hive_bridge/<board>;`,
  boards `s3-supermini`, `xiao-c3`, `s3-feather`, `s2-tft-feather`). A
  controller or Hive image, or a Bridge build for another board, is
  refused. Builds for the same board (UART or relay, screen or none) can
  replace each other.
- **Rounds.** Refused while a judge window is open, and stopped (nothing
  changed) if one opens during the upload.
- **Rollback.** A new image is on trial for its first minute. If it
  crashes (panic or watchdog reset) three times before then, the Bridge
  boots the previous image again and the card says so. A firmware that
  runs but can't serve the console has to be fixed over USB.
- **Sign-in.** `/ota` is behind the console password like every other
  page. The upload is checked for the sign-in before any byte is written.
- The first update-capable firmware (0.10.0) still goes on over USB once.

### Bench results (Dec 12, board 49, S3 SuperMini)

| Test | Result |
|---|---|
| Install a rebuilt 0.10.1 from a 1.44 MB image | 14 to 17 s upload, restart into the other slot, "updated, new firmware kept" after 60 s |
| controller_s3 image | refused (400), nothing changed, uptime kept counting |
| hive_bridge_c3 image | refused (400, wrong chip), nothing changed |
| Upload with a console password set and no cookie | 401, nothing written (no "[ota] receiving" in the serial log) |
| Image that calls `abort()` 5 s after boot | after 3 crashes the Bridge boots the previous slot, card says "rolled back: the new firmware crashed 3 times" |
| Free heap during an upload | 95.6 KB before, 74.8 KB lowest seen |
| Round open | not run on hardware yet (needs the server uplink); guarded in the code at the start and in every body chunk, and the page disables Install |

### Checking for updates (0.11.0, Dec 12)

The Bridge tab has an **Updates** card. **Check for updates** makes the page (your phone or laptop) fetch `manifest.json` from the stable releases site (default `https://dbetts-dev.github.io/BuzzAir/manifest.json`, editable) and compare it with what is running: the Bridge, and the Hive for information. **Install** (two taps) makes the page download the Bridge image and post it to `/ota?sha256=...`; the Bridge hashes the image as it arrives and refuses it, with nothing installed, if it doesn't match the manifest. So the Bridge itself needs no internet or TLS, only the device holding the page does. A phone on the Bridge's own hotspot may have no internet: use the venue Wi-Fi, or pick a downloaded file in the Firmware card below.

Stable only: `tools/make_manifest.py` and `.github/workflows/release.yml` publish a manifest when a `v*` tag is pushed (GitHub Release for every version, GitHub Pages for the latest). The Hive can be updated from the same card (0.12.0, below); controllers show their versions but still flash over USB.

Tested on board 49 against a stand-in release served from the laptop: 0.11.0 to 0.11.1 through the card, a wrong checksum refused, a malformed checksum refused. Pages itself is untested until the repo is public.

## Updating the Hive over the wire (Bridge 0.12.0, Hive 0.17.0, Dec 13)

The Updates card's **Install Hive** button updates the Hive through the Bridge. The page downloads the Hive image from the stable release, checks its size, and sends it to the Bridge in 1 KB pieces (`POST /hive-ota/begin`, `/data?off=N`, `/end`, `/abort`). The Bridge passes each piece to the Hive as a JSON line (`ota_begin`, `ota_data` with base64, `ota_end`, `ota_abort`; protocol in `src/buzzair_hive/hive_ota.h`) and answers the page with the Hive's reply. The Bridge only carries the bytes: the Hive checks the image header, chip, board marker (`BuzzAirImage:hive/<board>;`) and the SHA-256 from the manifest before it installs, and refuses with its old firmware untouched otherwise.

- Refused while a round is open (Bridge: judge window; Hive: its own armed/locked state, fairness window or a running test).
- Spare slot, then restart; the new image is on trial for a minute and the Hive goes back to the old one after three crashes in that minute (NVS namespace `hota`), like the Bridge.
- Works over the UART wire or the USB relay; a laptop can send the same lines straight to the Hive's USB port.
- About 17 s for the 1 MB image over USB; the Hive keeps running its game until the install.
- A Hive older than 0.17.0 can't do this: flash it over USB once. (The Hive's USB receive buffer was 256 bytes, too small for a 1.4 KB chunk line; it is 4096 from 0.17.0.)
- Controllers still flash over USB.
- **Phone in the background:** a phone freezes a page that is not on screen, so leaving the browser pauses the install. The Hive just waits (an upload has no time limit) and the page carries on from the same piece when you come back; a repeated piece is acknowledged, not written twice. The page asks the phone to keep the screen on while it installs (Bridge 0.12.1). If the page is closed or reloaded mid-install, nothing changes: the Hive keeps its old firmware and the next install starts from the beginning.

### Hive update test set (`tools/bridge_bench/hive_ota.py`, Dec 13, Hive #48 + Bridge #49)

Run from the laptop with the Hive on its USB port and the Bridge on the wire. Needs four images: a different-version Hive build, the same built with `-DBUZZAIR_TEST_CRASH` (aborts at every start), a `controller_s3` image, and a `buzzair_hive` (XIAO C3) image. Results, all passing: a new version installs (0.17.0 to 0.17.1, slot flips, trial then kept); a 50 s pause mid-install is fine; an abandoned upload leaves the Hive running and a new begin starts clean; a repeated piece is acknowledged and a skipped one stops the upload; a C3 image (wrong chip), a controller image (wrong marker) and a wrong checksum are all refused with nothing installed; an armed round refuses begin and stops an upload in progress; a crash-at-start image is rolled back after three crashes; a plain restart during the trial minute does not roll back. After a crash-loop restart Windows can keep a stale USB port until the board is reset again; the Hive is fine on the wire.

### BuzzTouch row (Bridge 1.2.0, Dec 15)

The Updates card has a **BuzzTouch** row next to BuzzLight: it shows the screen's version from the Hive's `status.host`, and **Update** sends the `buzztouch/firebeetle-c5` image through the Hive to BuzzTouch by radio (`for=buzztouch`, `target:"buzztouch"`; see `controller-ota.md`). BuzzTouch 0.1.x needs USB once.

## USB host build (untested)

`pio run -e hive_bridge_usbhost`. The USB port then belongs to the Hive:
logs move to the UART pins, and reflashing needs BOOT + RESET. Set the
uplink with the no-screen build first. The Hive will likely need 5 V fed
in: the Feather's USB port is not wired to supply it.

## Display options (not bought)

For a color, paper-like, low-power panel: a JDI color memory-in-pixel
LCD (8 colors, SPI, readable in sunlight, holds its picture on very
little power), e.g. LPM027M128C (2.7") or LPM013M126 (1.28"). They are
bare panels on a 10-pin FPC, so they need an adapter, and there is no
ready Arduino library confirmed. Color e-paper redraws too slowly for
live status.

## No-screen version

`env:hive_bridge_headless` is the S3 build without the OLED. It saves
about 33 KB of program space and 2 KB of RAM, so the choice of screen is
about usefulness, not memory.

## Color-screen version (board #5)

`env:hive_bridge_tft` is the same firmware for the Adafruit ESP32-S2
TFT Feather (4 MB flash, 2 MB PSRAM), with the BuzzAir mark in color.
On 0.5.0 it passed the same stress and end-to-end tests as the S3.
Tighter than the S3: about 56 KB of RAM free (the S3 has 96 KB), about
300 KB of program space left, one core. Flash it from the ROM
loader (hold BOOT, tap RESET). Hosting the Hive over USB is untried.

## Not yet

- USB hosting has never run on hardware; the Pico has not been tried.
- The real VPS works over plain `ws://` (Dec 14). It does not yet run
  over `wss://` with a real certificate, or as a service that survives a
  reboot.
- No password on the setup AP itself. Fine on the bench; revisit before
  this is something left running at a venue unattended.
- Exact Feather S3 PID (5323 vs. 5477) not physically confirmed against
  the board in hand — see "Hardware notes" above for what to check.

## Finding the console page

Open `http://buzzair.local` (mDNS, firmware 0.6.1). The router's client list
also shows `buzzair`, and the address prints on USB serial every 5 s. In
setup mode (no Wi-Fi saved) the page is at `http://192.168.4.1`. Some phones and
guest networks do not resolve `.local` names. Two bridges on one network would
claim the same name. Only the person viewing the console needs the address: the
bridge dials out to the VPS.

The "Saved" page of Wi-Fi setup links to the console (0.6.2).

## Game tab: gametime diagnostics on a phone (Bridge 0.14.x)

The console's first tab, **Game**, is built for an iPhone in one hand (it opens by default on a phone, or at `http://buzzair.local/#game`). From top to bottom:

1. **Verdict**: ALL CLEAR / N TO CHECK / N NEED ATTENTION (or "No status for N s", "Hive not connected", "Bridge not answering"), with controllers alive, round and channel.
2. **Tiles**: one per controller number, colored green / amber / red, with the reason in a word (OFFLINE, STALE, LOW BATT, WEAK, REBOOTED, HOT, DROPS, LOST) and the key number. Controllers on older firmware stay green and show `fw x.y.z`.
3. **Problems**: the same boxes as one tappable line each, worst first.
4. **Last round**: who pressed first, then the others with their delay.
5. **Links**: Hive, radio, USB/UART losses, Hive heap, LED strip, Bridge Wi-Fi and heap.

Tap a tile or problem for the detail sheet (signal, battery, temperature, uptime and reset reason, press / duplicate / lost counts, send retries, hellos lost) and **Blink its number**. **Keep screen on** holds the phone awake (Safari 16.4+); **Copy report** puts a text summary on the clipboard to paste into a message.

Thresholds (top of `gameDiag` in `tools/buzzair_console.html`): battery below 3.7 V is red, below 3.85 V amber; signal at the Hive below -85 dBm red, below -78 amber; a reboot in the last 5 minutes is amber; die temperature 95 °C amber, 105 °C red (an S3 reads 70-95 °C on USB power); any dropped send or lost press since boot is amber. The Hive-side checks are: no status for 12 s (red), more than 5 short USB lines or any rx / hello / UART drops (amber), LED strip silent for 6 s (amber).

## VPS relay card in the console (Bridge 1.1.0, Dec 14)

The **Bridge** tab has a **VPS relay** card, next to Updates and Firmware:
address, token, and a "verify certificate" box, with **Save** and **Turn
off**. It's a web form in front of the same setting as `uplink <url>
[token] [noverify]` typed on serial (above) — either one changes the
same stored value, and neither needs a restart.

- Shows whether the uplink is set, connected or not, and the running
  counts (`sent` / `received` / `dropped` / `connects`) from
  `uplink_report()`.
- The token is never sent back to the page once saved (same rule as the
  console password), so re-enter it any time you change the address.
- Refused with a 409 while a round is open, like Wi-Fi setup and the Hive
  link switch — the button greys out on the page instead of letting a tap
  end in a "waiting" message.
- `/uplink` (POST, JSON `{"url":..., "token":..., "verify":bool}`) is the
  endpoint behind it; `handle_uplink` in `src/hive_bridge/console.cpp`.
