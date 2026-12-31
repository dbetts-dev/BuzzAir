# BuzzAir 🐝 — Roadmap

What comes next, the open questions, and planned work that is decided
in direction but not scheduled. What is already done: `history.md`.

## Hive Bridge — replacing the Pi (new thread, Dec 10, 2026)

A second board (board #10, Adafruit ESP32-S3 Feather) that takes over the
Pi's role. Built and bench-tested (firmware 0.7.2): Wi-Fi setup, the
console, the judge and the link to the server. Design, results and why it
is a separate board: `docs/hive-bridge.md`. Open:

- **Decided (Dec 14, 2026, Dave):** the bridge reaches the VPS over a
  single public port on the relay itself — no VPN, no Tailscale Funnel,
  no travel router, for now. `relay.mjs` has TLS built in
  (`HUB_TLS_CERT`/`HUB_TLS_KEY`, toggled by an env var and a restart, no
  firmware change).
- ~~Brian runs the relay~~ **Done Dec 14:** the relay is in
  `brianncunningham/game-show` (`buzzair/relay`), and real presses reached
  his game on the VPS over a public port with plain `ws://`
  (`test-reports/2026-12-14-vps-relay.md`). Left to do:
  - Move to `wss://` with a certbot certificate, copy the TLS relay into
    game-show, and replace the token used tonight.
  - Run the relay as a service, and `pm2 save` the new `JUDGE_URL`. Both
    are temporary now, so a reboot reverts to the Pi.
  - Phase 1 (log the wired Pico and Pi system as a baseline with
    `tools/pi/pi_monitor.mjs`) was skipped. Run it at Brian's if a
    comparison with the Pico is still wanted.
- Host the Hive over USB on real hardware (written, never run), and power
  it (the Feather cannot from its battery).
- A real certificate on the public port, a Wi-Fi drop, a long run. (The
  real VPS itself works: Dec 14.)
- Over-the-air updates (Dec 12): stage 1, the Bridge updating itself from
  the console, is built (0.10.0) and needs a bench run. Stage 2, the Hive
  through the Bridge over the UART, and stage 3, controllers joining the
  Bridge's Wi-Fi briefly to fetch an image, are designed but not built.

It runs alongside the priority list below, which is still the path to a
pilot on the current Pi-based design.

## BuzzTouch — the touch screen (Dec 15, 2026)

Board #21 (FireBeetle 2 ESP32-C5 + 3.5" touch) as a BuzzAir screen,
`buzztouch.md`. Dave wants three modes, no hardware changes to the
board, and ESP-NOW for every link. On #21: party mode (a quiz with
scores, no server or wire; Hive fw 1.2.0 adds the host link), touch
calibrated from four corner presses, rotate/mirror with portrait
layouts, a home screen (0.4.0), and updates by radio through the Hive
(first one passed Dec 15). Remote mode (0.5.0: controllers, LED shows,
Hive replies) and podium mode (0.7.0, live view of a real game; needs
Hive fw 1.3.0 host modes) are built; podium is not yet tried at a show.

## Next steps, in priority order

1. **Real Pi with Brian's server** (`HARDWARE_INPUT=1`,
   `PICO_PORT=/dev/ttyACM0`): boot, server restart, `kill -9` of the
   server, USB unplug and replug. Main risk: the USB stall seen on
   Windows after force-killing the port's owner.
2. **Agree with Brian** the controller numbering. (The LED strip is
   on hold (Dec 8, 2026): see Open questions.)
3. **Range at show distance**, in the housings and in a crowded room,
   at the default 6 Mbps press rate (faster rates trade range for airtime).
   Run `soak` and `order` from `integrity-tests.md`.
4. **Venue setup at a real venue** (boot scan or survey → `status`
   `ready`, `operations.md` phase 2).
5. **Battery and button (R1 phase B0):** make GPIO4 the game button,
   trace the S3 power path and the `BAT` pad, implement
   `read_battery_mv()`, measure runtime over a show.
6. **Pilot:** BuzzAirHive + 4 retrofitted controllers against Brian's
   real tablet and TV apps.
7. Then: order the second S3 10-pack, build the 16–20 controller
   fleet, design the dock.

Smaller items:

- **BuzzAirHive status light (tabled, Dec 10, 2026):** the XIAO has no
  LED the firmware can use. Wire 1-3 pixels cut from the input end of
  the WS2812B strip on hand (BTF, 160/m, 5 V only), keeping its factory
  wires: red to the `5V` pin (not 3V3), white to GND, green to D10. If
  the 3.3 V data proves unreliable, put a diode in the red wire. Limit
  brightness, and leave a hole for it in the case. Proposed colors:
  blue blink starting up; green slow pulse ready, all heard; amber a
  controller gone quiet; yellow blink none heard; white armed; green
  winner; brief flash on a press; purple test or show; red fast blink
  radio failed. Keep it out of the press path and rerun the integrity
  suite.
- **Spare BuzzAirHive (on hold, Dec 10, 2026):** a backup Hive, with
  board 15 as the candidate (ESP32-C3, 4 MB, runs ESPHome today). Do
  not power a second Hive yet: a controller follows whichever Hive it
  heard a beacon from last, so two Hives would split a game. Before
  flashing the spare:
  - Hive: listen before beaconing, and stay in standby (reported over
    USB) if another Hive is on air; a fixed rule settles two powered
    up together;
  - controller: stay with the current Hive until it has been silent
    for a few seconds (reflash all boards);
  - copy the controller numbers, channel and press rate to the spare,
    and check its range (board 13 has an external antenna).
- Replace board #36 (controller `"7"`): weak receiver — loses the
  Hive's beacon and broadcasts, worst on channel 11
  (`integrity-tests.md`). Other `90:DA:72…` S3s lost broadcast HELLOs
  before 0.7.1 too; worth checking each new board's beacon loss on
  channels 1, 6 and 11 before it joins the fleet. (C3 board #26 cannot
  hear channel 11 at all, Dec 9 — moot, the C3s are being retired.)
- The late-press correction leans on the controller's usual ack time;
  one case in 28 would have been over-corrected by ~4 ms. Watch
  `fixes` and the order test at the venue.
- **Battery fit:** the 700 mAh cells (arrived Dec 9; one is on board
  #30 through its switch) are round,
  14.5 × 50.8 mm and 21.3 g, not the flat 6 × 25 × 35 mm pouch first
  planned. Check one fits a housing beside the S3, and choose how to
  connect it: cut the 2-pin plug and solder the leads to B+/B-, or a
  matching socket.
- **More readings from each controller,** reported in `status`:
  - Done in fw 0.9.0: chip temperature (`temp_c`) and reset reason
    (`reset_reason`). Not yet checked: that a real watchdog reset or
    brownout shows as such (every board read `power_on` after
    flashing).
  - Battery voltage: done in fw 0.13.0 from the divider already on the
    board (GPIO3). Checked against a meter
    on #30 (Dec 10): reads about 0.7 V low
    (`test-reports/2026-12-10-battery.md`). Still to do: check a second
    board, correct the offset, then percent and a low-battery warning.
  - Plugged into a computer: the S3 can tell when USB data is
    connected (not a plain wall charger). Firmware only.
  - Charging / full: the charger's status pin only drives its LED; a
    wire to a spare GPIO would let the firmware read it. Check the
    board first.
  - New fields go at the end of the HELLO, so mixed versions still
    work (see `history.md`); rerun the integrity suite after.
- **S3s run hot on USB:** the radio never sleeps (`WiFi.setSleep(false)`
  so beacons and presses are never missed), the CPU runs at 240 MHz,
  and the regulator drops 5 V to 3.3 V — about 0.5 W on a tiny board.
  Cooler on battery (less to drop). A board too hot to hold, or hotter
  than the others, may be faulty.
  - Dec 16 baseline (fw 1.2.0, #31 on its cell, INA228 meter on #17,
    see `power-meter.md`): about 107 mA steady, peaks about 125 mA.
  - fw 1.4.0 (on #31 only so far): 80 MHz CPU, game LED brightness
    80 → 40, and deep sleep after 10 min on battery with no Hive (a
    button press wakes it). Measure against the baseline, then rerun
    the integrity suite before it goes to the fleet.
  - Still to try: radio power save between rounds (ESP-NOW wake
    window while idle; the Hive repeats commands), lower TX power.
- Setup tooling: save and restore the label map from a file, and an
  option to stop BuzzAirHive handing out numbers to new MACs on its
  own.
- Log the `window` diagnostic lines on the Pi for disputed finishes.

## Open questions

- **LED strip:** who drives the perimeter strip if the Buzz Pico goes.
  Dec 13, 2026 (Dave): a separate wireless strip fed one-way by
  BuzzAirHive over ESP-NOW, first on an Apollo MLED-1
  (`buzzlight.md`; built, not yet on hardware). The strip on
  BuzzAirHive itself (`led-strip-plan.md`) stays on hold.
- **Controller light ring:** see R2 below.
- **PCB vs ceramic antenna:** Dave first wanted a PCB antenna; the
  SuperMini boards use a ceramic chip antenna (`decisions.md`).
- **S3 current draw:** RX ~88–91 mA, ~6.6 h always-armed on 700 mAh.
  Cost was prioritized. Measured once: 5.25 h on #30 (Dec 10).
- **Dock / base** for storing and charging: not designed.

Roadmap items below come after the pilot unless a phase says
otherwise.

## R1 — Soft power latch: no power switch (option B)

Decided Dec 4, 2026 (Dave): move toward removing the power switch,
using a latching power circuit. Roadmap item, not v1.

### Problem

Today a power switch sits in series between the battery and the board's
B+ pad (`plan.md`, "Controller core module"). The on-board charger
also charges through B+, so the switch must be **ON to charge** —
and a controller left ON off the charger drains the battery in
storage. Operators have to manage two things (switch and charger)
and will get it wrong.

### Goal

- No user-facing switch. Plug in (USB-C or dock) → it charges,
  whatever state it was in.
- Press the game button → it turns on.
- It turns itself **fully off** (≈0 µA battery drain, months of
  shelf life) after idle, on low battery, or on command.

### Options considered

| | A: deep sleep only | B: soft power latch (chosen direction) |
| --- | --- | --- |
| Extra parts | none | ~4–6 through-hole parts, or a small module |
| Off current | whole board's sleep draw — WS2812 (~0.5–1 mA), LDO quiescent; unmeasured | ≈0 (MOSFET leakage only) |
| Storage life (700 mAh) | days to months, depends on the measurement | months; limited by the cell's self-discharge |
| C3 bench boards | BOOT (GPIO9) can't wake a C3 | works — the button switches power, not a wake pin |
| Firmware | sleep/wake, RTC channel cache | hold pin, auto-off, USB detect |

Option A is still the fallback if B proves too big or costly for the
housing. The deep-sleep current measurement in phase B0 decides
whether A is acceptable in the meantime.

### Circuit concept (to be verified on the bench — not a design)

Two variants. Both keep the through-hole-only rule (parts on
perfboard or a module, wires to the SuperMini's pads/holes).

**B-1: latch on the board's B+ (keep the on-board charger).**
A P-MOSFET replaces the switch between battery+ and B+. Its gate is
pulled up to battery+ (off). Three things pull the gate low (on),
OR-ed with diodes or small NPNs:

1. the game button (also read by GPIO4 through a diode, so the press
   is both "power on" and an input);
2. a firmware **HOLD** GPIO, driven at boot to keep power on after
   the button is released;
3. **USB/dock 5 V present**, so plugging in turns the latch on and the
   on-board charger can charge the battery at full voltage (through
   the MOSFET's body diode alone it would stop ~0.6 V short).

A small RC on the gate holds power ~1 s, so a quick tap survives the
boot time before HOLD is driven.

**B-2: charger off the board.** A separate through-hole Li-ion charger
module sits on the battery permanently (fed from the USB-C / dock
contacts), and an off-the-shelf pushbutton power-switch module
(pushbutton on, MCU pin off) sits between battery and the SuperMini.
The SuperMini's on-board charger goes unused. Fewer hand-built
parts, more modules, more cost and space. Which modules, and their
off current and price, are to be checked — none are chosen.

Unknown until the S3 boards are traced: how B+, the `BAT` pad, VBUS
and the LDO connect on the DWEII board (diode from VBUS? where the
charger output goes?). B-1 depends on this.

### Phases

**B0 — Prerequisites (the S3s are here; useful even without R1)**

- ~~Make GPIO4 the game button in firmware.~~ Done in controller fw
  1.2.0 (Dec 15): GPIO4 and BOOT are both read, OR-ed.
- Trace the S3 board's power path (B+, `BAT` pad, VBUS, LDO, power
  LED) and record it in `hardware/esp32-s3-supermini-hw747/`.
- Measure the board's deep-sleep current from the battery (small test
  firmware that sleeps at once).
  Decides whether option A is a good interim.
- Battery sense: implement `read_battery_mv()` — needed for
  low-battery auto-off.
- Exit: GPIO4 works on both chips; power path and sleep current
  documented.

**B1 — Choose the variant**

- Compare B-1 vs B-2 on: cost per controller, parts count and
  assembly time, size in Brian's housing, off current, charge
  behavior on USB and on the dock.
- Draw the chosen circuit (schematic in `hardware/common/`), with
  part numbers; check every part is through-hole or a module.
- Exit: schematic + parts list + cost agreed with Dave.

**B2 — Firmware**

- Drive HOLD as early as possible in boot.
- Power-off paths, each releasing HOLD:
  - idle timeout off the charger (length to decide — longer than any
    gap in a show);
  - low battery (from `read_battery_mv()`), before the cell
    protection cuts out;
  - **`POWER_OFF` broadcast from BuzzAirHive** at the end of a show
    (new packet type → reflash all boards together; needs a way for
    the operator to trigger it).
- USB/dock present: stay on (charging), LED shows charge state.
- Fast reconnect: cache the ESP-NOW channel so a powered-on controller
  rejoins in well under a second instead of scanning channels
  (~0.6 s per channel, up to ~8 s).
- The press that powers a controller on is not counted as a buzz.
- Behind a `config.h` flag per env, so C3 bench builds and switch-
  equipped units keep working.
- Exit: builds in CI; behavior verified on the bench rig (B3).

**B3 — Bench prototype**

- One S3 + latch on perfboard + 700 mAh cell, no switch.
- Measure: off current (target < 1 µA), turn-on time from tap to
  first beacon, shortest tap that latches, charge to 4.2 V with the
  latch, behavior when unplugged mid-charge, behavior on a flat
  battery.
- Exit: all measured and recorded; Dave signs off.

**B4 — Integration**

- Fit in Brian's housing (needs his housing dimensions), dock
  contacts, update the retrofit steps in `operations.md`
  and the parts list in `hardware/common/README.md`.
- Build a few, run them through a pilot show and a storage period.
- Exit: switch removed from the production build.

### Open questions

- Where do controllers live between shows — on the dock (always
  topped up) or on a shelf? On the dock, storage drain matters less
  and option A may be enough for v1.
- Idle-off timeout length, and how the operator triggers `POWER_OFF`.
- Does the charge-LED pinhole stay once the charge state is read by
  firmware and shown on the RGB?
- B-1 vs B-2 (phase B1).

## R2 — Light ring on each controller (multi-LED)

Status: idea, not scheduled. Slide "A ring of lights, run by the game"
in the BuzzAir deck.

### Today (S3 controllers)

One RGB LED (WS2812, GPIO48, brightness 80/255), driven by the game
state in the Hive's beacon (`operations.md`, "Controller LEDs"):
idle slow-blink blue, armed solid white, not eligible slow-blink blue,
winner fast-blink green, someone else won off. The colors are
placeholders; Brian's game uses blue armed, green winner, orange not
winner, red penalty and a color per team (`brian-integration.md`).
While idle, a laptop can also run LED shows (fw 0.11.0: 12 effects
plus a demo, in step on every controller; `operations.md`, "LED
shows").

### Idea

- 10–20 WS2812B LEDs around the head of each controller: a
  ready-made ring or strip with three solder pads (5V/VBAT, GND,
  data), about $1–2 each. Powered from the battery, not the 3.3 V
  regulator; data from a spare GPIO (GPIO3 is the battery sense,
  GPIO4 the button). Check the 3.3 V data level against a full
  4.2 V cell.
- **Brian's game decides what to show.** The Hive keeps a table of
  each controller's look — effect (off, solid, blink, pulse, spin,
  rainbow, fill), color, speed, brightness — and repeats it on the
  radio like today's game state, in its own packet (the beacon is
  already ~130 of ESP-NOW's 250 bytes, too little room for a
  per-controller table). Only what to show is sent, never
  animation frames, so a lost packet costs nothing visible.
- Each controller draws its own animation, on a clock shared from
  the Hive's broadcasts, so rings spin or count down in step. **Done
  for one LED in fw 0.11.0** (LED shows, `buzzair-hive.md`): flashes
  1 ms apart across 10 S3s; a ring needs only more pixels to draw.
- **Default stays as today:** if the game sends no LED commands, the
  lights follow the judge. The winner's light stays under BuzzAir's
  control, so a game bug cannot hide who buzzed in. Optional on
  Brian's side: nothing changes for him until he sends the new
  command.

### To check first

- **Battery:** a controller draws ~90 mA today (~6.6 h on 700 mAh).
  Each WS2812 draws ~1 mA dark and up to ~60 mA full white. A dim
  single-color ring of 16 adds roughly 100 mA (about half the
  runtime); full white is ~1 A, too much for the cell. Needs a
  firmware power cap, and a transistor to cut the ring's power when
  it is dark.
- **Fit** in the head of the housing, beside the light pipe.
- **Timing:** the ring is driven by the RMT peripheral (< 1 ms for 20
  LEDs); rerun the integrity suite with effects running.
- **With Brian:** the effect list (his `led-effect`s — marquee,
  rainbow, clock bar — suit a ring better than one LED) and the
  command format.
