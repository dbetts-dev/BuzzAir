# AirBuzz — Roadmap

Planned work that is decided in direction but not scheduled. Each
item has phases with exit criteria, so it can be picked up cold.
The near-term priority list is in `handover.md` ("Next steps");
roadmap items come after the pilot unless a phase says otherwise.

## R1 — Soft power latch: no power switch (option B)

Decided Dec 4, 2026 (Dave): move towards removing the slide switch,
using a latching power circuit. Roadmap item, not v1.

### Problem

Today a slide switch sits in series between the LiPo and the board's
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
| Off current | whole board's sleep draw — power LED (~1–3 mA), WS2812 (~0.5–1 mA), LDO quiescent; unmeasured | ≈0 (MOSFET leakage only) |
| Storage life (500 mAh) | days to months, depends on the measurement | months; limited by LiPo self-discharge |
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

**B-2: charger off the board.** A separate through-hole LiPo charger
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

**B0 — Prerequisites (when the S3s arrive; useful even without R1)**

- Make GPIO4 the game button in firmware. Today `CUSTOMER_BUTTON_PIN`
  is defined in `lib/common/config.h` but `src/controller/main.cpp`
  only reads BOOT, so a button on GPIO4 does nothing.
- Trace the S3 board's power path (B+, `BAT` pad, VBUS, LDO, power
  LED) and record it in `hardware/esp32-s3-supermini-hw747/`.
- Measure the board's deep-sleep current from the battery (small test
  firmware that sleeps at once), with and without the power LED.
  Decides whether option A is a good interim.
- Battery sense: implement `read_battery_mv()` — needed for
  low-battery auto-off.
- Exit: GPIO4 works on both chips; power path and sleep current
  documented.

**B1 — Choose the variant**

- Compare B-1 vs B-2 on: cost per controller, parts count and
  assembly time, size in Brian's housing, off current, charge
  behaviour on USB and on the dock.
- Draw the chosen circuit (schematic in `hardware/common/`), with
  part numbers; check every part is through-hole or a module.
- Exit: schematic + parts list + cost agreed with Dave.

**B2 — Firmware**

- Drive HOLD as early as possible in boot.
- Power-off paths, each releasing HOLD:
  - idle timeout off the charger (length to decide — longer than any
    gap in a show);
  - low battery (from `read_battery_mv()`), before the LiPo
    protection cuts out;
  - **`POWER_OFF` broadcast from AirBuzzHost** at the end of a show
    (new packet type → reflash all boards together; needs a way for
    the operator to trigger it).
- USB/dock present: stay on (charging), LED shows charge state.
- Fast reconnect: cache the ESP-NOW channel so a powered-on controller
  rejoins in well under a second instead of scanning channels
  (~0.6 s per channel, up to ~8 s).
- The press that powers a controller on is not counted as a buzz.
- Behind a `config.h` flag per env, so C3 bench builds and switch-
  equipped units keep working.
- Exit: builds in CI; behaviour verified on the bench rig (B3).

**B3 — Bench prototype**

- One S3 + latch on perfboard + 500 mAh cell, no switch.
- Measure: off current (target < 1 µA), turn-on time from tap to
  first beacon, shortest tap that latches, charge to 4.2 V with the
  latch, behaviour when unplugged mid-charge, behaviour on a flat
  battery.
- Exit: all measured and recorded; Dave signs off.

**B4 — Integration**

- Fit in Brian's housing (needs his housing dimensions), dock
  contacts, update the retrofit steps in `concept-of-operations.md`
  and the parts list in `hardware/common/README.md`.
- Build a few, run them through a pilot show and a storage period.
- Exit: switch removed from the production build.

### Open questions

- Where do controllers live between shows — on the dock (always
  topped up) or on a shelf? On the dock, storage drain matters less
  and option A may be enough for v1.
- Idle-off timeout length, and how the operator triggers `POWER_OFF`.
- Does the power-LED pinhole stay? With a latch, "off" really is off,
  so the light pipe on the RGB can show power state instead.
- B-1 vs B-2 (phase B1).
