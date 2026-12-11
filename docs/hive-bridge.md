# Hive Bridge

The planned replacement for Brian's Pi: a second ESP32 that takes over
the Pi's job (hold the USB-serial link, carry it onward) so a Pi is no
longer part of the show. Not installed anywhere yet — **phase 1 only**,
Wi-Fi provisioning. Board #10, an Adafruit ESP32-S3 Feather w/ STEMMA
QT, with the 1.3" 128x64 OLED attached over STEMMA QT.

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

Once later phases land, the plan is for Hive Bridge's one USB port to
take over the Pi's exact role: host either BuzzAirHive or Brian's
original wired Pico (both are plain USB-CDC devices, both speak the
same protocol), so either one can plug into the Pi **or** into Hive
Bridge interchangeably.

## Phases

| Phase | What it does | Status |
| --- | --- | --- |
| 1 | Join Wi-Fi; fall back to its own AP + a captive-portal page to collect credentials if it can't | **This is what's here now** |
| 2 | Host BuzzAirHive or the Pico over USB (needs real USB-host hardware — why this board is an S3, not a C3; a plain C3's USB is device-only) | Written (`hive_bridge_usbhost`), compiles, **never run on hardware** |
| 3 | Uplink the judge traffic to the VPS over Wi-Fi, in place of the Pi's Tailscale link | Board side done, bench-tested against `tools/mock_vps.py`; needs Brian's server (below) |

Phase 1 does not touch BuzzAirHive, the Pico, or the VPS at all — it
only gets this one board onto a network and keeps it there.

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

Once joined, `http://<address on the OLED>` serves the BuzzAir Console:
the same page as `tools/buzzair_console.py` (embedded at build time,
with the housing tags), with the same `/events`, `/send` and `/tags`.
The bridge's USB serial port is treated as the Hive's link.
The Monitor tab has a card for the Hive and one for the bridge (from
`http://<address>/bridge`, JSON; the laptop console has no such card).

Until the bridge can host the Hive over USB (phase 2), a laptop stands
in for the cable:

    py tools/hive_relay.py COM18 COM28    # Hive, bridge

Differences from the laptop console: no game bridge or lockout, 20 lines
of backlog, edited tags are kept on the bridge. It has no password:
anyone on its network can send commands.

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

Setup commands are not yet blocked during a round: the bridge doesn't
carry the game yet, so it can't tell. Monitoring must stay live when it
can.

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

## VPS uplink (0.6.0)

The bridge dials out, so the venue needs no open ports and no Tailscale.

- Set it on the bridge's USB serial (stop the relay first):
  `uplink wss://host[:port]/path <token>`, or `uplink off`. Kept across
  reboots. `noverify` at the end skips the certificate check (bench only).
- The token goes as `Authorization: Bearer <token>`.
- One WebSocket text message per line, both ways. Up: every Hive line
  under 2 KB (presses, events; not status replies). Down: one JSON
  object, written to the Hive as it is.
- Nothing is queued while the link is down: a late press is worse than a
  lost one. Lost lines are counted on the Bridge card.
- Reconnects every 2 s; pings every 5 s; gives up after 12 s of silence.

**What the server needs.** Today the Pi runs the judge and the VPS
connects in to it (`JUDGE_URL`). With the bridge, the judge runs on the
VPS: a `/ws/hive` endpoint that checks the token, feeds each message to
the same line handler as `hardwareInput.ts`, and sends judge events back.
Not written yet; to agree with Brian, early-buzz penalties included (the
VPS sees a press later than the Pi did).

The WebSocket client is Links2004's WebSockets library. Given no
certificate bundle it accepts any certificate, so `uplink.cpp` passes
the core's built-in one.

Bench (Dec 10, board 10, `wss`, real Hive and 10 controllers, console
page open): 4 000 of 4 000 test presses reached the server and the page;
server to Hive and back 19 ms median, 41 ms worst; free memory 85 KB
connected, 41 KB lowest. An untrusted certificate was refused; a genuine
one has not been tried.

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

- No USB host code — it doesn't talk to BuzzAirHive or the Pico yet.
- No VPS uplink.
- No password on the setup AP itself. Fine on the bench; revisit before
  this is something left running at a venue unattended.
- Exact Feather S3 PID (5323 vs. 5477) not physically confirmed against
  the board in hand — see "Hardware notes" above for what to check.

## Finding the console page

Open `http://hivebridge.local` (mDNS, firmware 0.6.1). The router's client list
also shows `hivebridge`, and the address prints on USB serial every 5 s. In
setup mode (no Wi-Fi saved) the page is at `http://192.168.4.1`. Some phones and
guest networks do not resolve `.local` names. Two bridges on one network would
claim the same name. Only the person viewing the console needs the address: the
bridge dials out to the VPS.

The "Saved" page of Wi-Fi setup links to the console (0.6.2).
