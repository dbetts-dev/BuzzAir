# BuzzAir 🐝 — 320-LED Perimeter Strip on BuzzAirHive (proposal)

> **Status: on hold (Dec 8, 2026, Dave). Proposal, not built.** Dec 13:
> the wireless strip in `led-strip-mled1.md` was built instead. Written Dec 8, 2026
> after reviewing `brianncunningham/game-show` and this repo. Needs
> Dave's sign-off before any code is written — it runs against the
> standing constraint below.

## The constraint this runs into

`decisions.md`, Standing constraints (Dave): *"Arbitration stays on
BuzzAirHive, not the game system. BuzzAirHive has no buttons or LEDs
other than power."* Taken literally, this proposal is a no. But
`roadmap.md`'s open questions ("who drives the 320-LED strip if the
Buzz Pico goes"), this file's own "Not done" item in
`buzzair-hive.md`, and `brian-integration.md`'s "top 3 to confirm
with Brian" all treat the strip as a live unresolved question, not a
closed one — so this is written up for a decision, not a silent
override. The reasoning behind the constraint (arbitration purity,
and not giving the Hive a second radio-sharing failure mode — the
same reasoning that dropped Host-B) doesn't obviously forbid a wired,
locally-rendered peripheral that never touches the radio or the
fairness path. Get Dave's explicit OK before building this.

## What the Buzz Pico does today (for reference)

`pico/buzz_pico/main.py`: one MicroPython process, 10 ms loop.
Buttons (GP0–GP19) are scanned first each iteration — fast, never
delayed by LEDs. The WS2812 strip (GP20) is driven by a custom PIO
program; `_show()` blocks for ~9.6 ms on a full 320-LED refresh,
called later in the same loop as an "effect tick." Effects: solid,
pulse, marquee, sparkle, rainbow, wipe, clock-bar countdown, spin,
flash — dispatched from judge events (`WINDOW_STATE`, `BUZZ_ACCEPTED`,
`CORRECT`/`WRONG`/`STEAL`, `CLOCK_START`/`STOP`, `LED_EFFECT`,
`LED_TEST`, `LED_PIXEL`). Brian's own review here
(`brian-integration.md` #8) notes `effect_flash` blocks on `sleep_ms`
and stalls button/serial polling during a flash — the existing Pico
is not actually immune to the thing this proposal has to guard
against.

## What's known about the strip itself

- WS2812B-class, single-wire, segments named `right (0–35)`,
  `top (36–106)`, `left (107–142)`, `bottom (143–211)`, `all (0–211)`.
- **`NUM_LEDS = 320` is stale** — `game-show`'s own
  `docs/led-dual-rope-plan.md` says the strip was physically clipped
  down after that constant was set (it used to be over-provisioned
  with ~108 spare LEDs "under the crate," no longer there); the
  segment comment describing 212–319 as "under the crate" doesn't
  match either. The segment ranges above only reach index 211 anyway
  — already inconsistent with `320`. **Re-measure the real count on
  the physical box before building anything.**
- A second, abandoned Pico (`pico/led_pico/main.py`) once drove LEDs
  over UART from the buzz Pico — `brian-integration.md` bug #7 flags
  it as a protocol mismatch with current code, likely dead. Not
  something to replicate.

## Proposed architecture if this gets a go-ahead

Goal: duplicate the Pico's LED-driving functionality on BuzzAirHive
without the 15 ms fairness window or the serial path to Brian's Pi
ever sharing CPU time with LED rendering.

BuzzAirHive's own `src/buzzair_hive/main.cpp` already isolates its
one time-critical path this way: `on_espnow_recv()` runs in the WiFi
task, pushes into a spinlock-guarded ring buffer (`press_q`), and
wakes `loop()` via `xTaskNotifyGive`; `loop()` sleeps on
`ulTaskNotifyTake(pdMS_TO_TICKS(1))` the rest of the time. The LED
work should get the same treatment, in the opposite direction:

- **BuzzAirHive's bench/prod board is a single-core ESP32-C3**
  (`platformio.ini`: `env:buzzair_hive` → `esp32-c3-devkitm-1`;
  `decisions.md`: "BuzzAirHive is one C3"). No second core to hide
  work on — LED rendering competes for the same CPU via FreeRTOS
  time-slicing, not physical parallelism. Two rules follow from that:
  1. LED rendering lives in its **own FreeRTOS task**, never inline
     in `loop()`, at priority ≤ `loopTask`'s (and below the WiFi
     driver task). The scheduler then always runs `loop()` and the
     ESP-NOW receive path first; the LED task only gets the idle
     slices `loop()`'s 1 ms notify-sleep already creates.
  2. The strip is driven via the **RMT peripheral**, never GPIO
     bit-banged with interrupts disabled. Bit-banged WS2812 typically
     needs `portDISABLE_INTERRUPTS()` for the whole transmission —
     that would starve ESP-NOW receive for ~9.6 ms per full-strip
     refresh, worse than the 6–77 ms radio jitter already measured as
     a fairness error source (`decisions.md`, "Presses acknowledged").
     RMT shifts bits out in hardware once started; a "blocking" wait
     for completion is a FreeRTOS semaphore wait, not a CPU freeze —
     other tasks still get scheduled during it.
- **Handoff:** `handle_pi_line()` already parses every event needed
  (it drives controller RGB and the clock from the same judge
  messages already). A non-clock `LED_EFFECT` currently just clears
  `clock_running` and does nothing else (`main.cpp` ~line 1311–1319)
  — extend that call site, plus the existing `leds_armed()` /
  `leds_winner()` / `leds_idle()` call sites, to also copy a small
  `{effect_id, params[], version}` struct into a new spinlock-guarded
  mailbox (same pattern as `press_q`, but single-slot / last-value-
  wins, since LED state — unlike presses — doesn't need every
  intermediate value kept). Microseconds of work, not milliseconds.
- **New files:** `lib/common/led_mailbox.h` (the struct + spinlock
  helpers) and `src/buzzair_hive/led_task.cpp` (owns the pixel
  buffer, the RMT channel, and C++ ports of the Pico's tick functions
  — `_tick_solid`/`_tick_pulse`/`_tick_marquee`/etc.). `platformio.ini`
  gains `lib_deps = adafruit/Adafruit NeoPixel@^1.12.0` on
  `env:buzzair_hive` (already used for `controller_s3`'s onboard
  WS2812 — no new dependency class) plus build flags for the data
  GPIO and the re-measured LED count.
- **Nothing in the fairness path changes.** `add_to_window`,
  `sort_window`, `close_window`, the `win_ends_ms` deadline check, and
  the non-blocking `serial_put` (`Serial.setTxTimeoutMs(0)`) are
  untouched. The LED task never touches `press_q`, `win[]`, or
  serial.

## Validation before calling it safe

This project's fairness numbers all came from bench measurement, not
reasoning from design alone (the 6–77 ms radio-jitter discovery is
the example). Same standard here: rerun `tools/integrity_suite.py`'s
`soak` and `tie` tests with the LED task running its heaviest effects
(rainbow/wipe) versus idle, and diff `age_us` / ranking accuracy. If
the isolation above is doing its job those numbers shouldn't move.
Half a day on the bench rig, turns "shouldn't impact integrity" into
a measured fact.

## Open question: does BuzzAirHive's board matter here (C3 vs S3)?

Raised Dec 8, 2026. With the architecture above, the answer is
**close to negligible for fairness**, because RMT removes the strip's
CPU cost almost entirely — what's left is small per-frame animation
math (well under a millisecond even at 160 MHz) plus the microsecond
mailbox handoff. A single-core C3 with correct task priorities is
sufficient; this isn't gated on a board change.

Where a dual-core board (S3, or any Xtensa part with two cores) would
still help, if ever worth the ~$3–4/board difference: true physical
isolation instead of priority-based time-slicing. Pin the LED task to
the second core and it cannot be delayed by radio traffic spikes at
all, versus on the C3 where, under heavy load (e.g. the Dec 7 bench
soak at ~900 presses/s with 14 controllers), the LED task — by design
the lowest-priority thing in the system — could visibly stutter its
animation cadence while correctly never touching the fairness window.
That's a **show-quality** argument (smoother effects under load), not
an integrity one, since the fairness path doesn't depend on the LED
task getting CPU time at all.

BuzzAirHive's C3 choice wasn't driven by the controller board
analysis in `decisions.md` (that was about battery + charger + RGB,
none of which BuzzAirHive needs — it's USB-powered, not battery) —
the bench board (Seeed XIAO ESP32-C3) was picked because the Hive
originally needed no GPIOs at all (`platformio.ini` comment). Adding
the strip is the first thing that actually needs a GPIO and a
continuously-running second task, so it's a fair point to revisit,
but not one the architecture above requires resolving either way.
