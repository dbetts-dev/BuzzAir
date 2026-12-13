# BuzzAir 🐝 — Wireless LED strip (Apollo MLED-1)

> **Status (Dec 13, 2026): on the bench.** The Hive (0.14.0 → 0.16.0) and
> the MLED-1 are flashed. The Hive sees the strip (160 LEDs), and the
> rainbow, armed and 10 s clock lines reached it in 3–6 ms. The
> integrity soak and tie tests with the strip running are not done yet.
> Dave chose this over stock WLED's ESP-NOW (Dec 13). It is the
> "separate output-only LED board fed one-way by BuzzAirHive" from
> `roadmap.md`, wireless instead of wired. `led-strip-plan.md` (strip
> on the Hive itself) stays on hold.

## What it replaces

Brian's Buzz Pico drives the perimeter strip (`pico/buzz_pico/main.py`
in `brianncunningham/game-show`, GP20, 212 visible LEDs). Almost
everything it shows comes from the Pi as `LED_EFFECT` lines (the
server's `piLed()` in each game mode): flashes in team, green and red
colors, marquees, sparkles, rainbows, the spin that settles on the
team colors, and the `clock_bar` countdown on the top edge. The Pico
itself adds only the blue pulse while a window is armed (not in
TToTO), the hold logic around `RESET`, and the red flash for a
rejected buzz. The second Pico (`pico/led_pico`, 20 wand LEDs over
UART) is dead code and is not copied.

## How it works

```
Pi --USB serial--> BuzzAirHive --ESP-NOW broadcast--> MLED-1 strip
                    (same lines the Pico got)          (src/strip)
```

- **BuzzAirHive** (fw 0.16.0) passes each strip line on as a
  `StripPacket` (`packet.h`): the Pi's JSON, flattened like the Pico's
  `handle_event()` does, judge-only fields dropped. It sends only while
  a strip has said hello in the last 10 s, so a show without a strip
  has no extra traffic. Each line goes out 3 times 20 ms apart; on
  every strip hello (2 s) the latest line goes out once more, with how
  long ago it arrived, so a strip that missed it or rebooted mid-show
  catches up on the right frame.
- **The strip** (`src/strip/main.cpp`, env `strip_mled1`) needs no
  Wi-Fi setup. It scans for the Hive's beacon like a controller and
  follows the Hive's channel, which the Hive picks at every venue. It
  sends only the hello: no presses, no controller label, nothing in the
  fairness path. The effects are a C++ port of the Pico's, drawn from
  the time since each started.
- **Geometry:** Brian's sides (right 36, top 71, left 36, bottom 69)
  scaled to 160 LEDs: right 0–26, top 27–80, left 81–107, bottom
  108–159. Set `STRIP_TOP_START` / `STRIP_LEFT_START` /
  `STRIP_BOTTOM_START` once the string is hung as a rectangle. The
  clock bar runs on "top". Marquee bulbs stay 4 LEDs.
- **Brightness** 0.4, like the Pico (`STRIP_BRIGHTNESS` 102).

Hardware, from the MLED-1's WLED config (Dec 13): data GPIO 13, GRB,
WS281x, 160 LEDs. WLED's `cfg.json` and `presets.json` are backed up
on Dave's laptop, next to the MLED-1 helper script.

## Checking it

- Boot: white flash for 0.3 s, then dark. LED 0 blinks dim blue until
  it hears the Hive. Serial (115200) logs the channel and each line.
- Hive: `{"buzzair":"status"}` shows `strip` (last seen, LEDs, fw,
  packets sent, lines too long); a `{"buzzair":"strip"}` line when one
  appears.
- Bench test without Brian's Pi: send the Hive the Pi's lines by hand,
  e.g. `{"event":"LED_EFFECT","effect":"rainbow","speed_ms":15,"brightness":0.9,"duration_ms":4000}`,
  `{"type":"WINDOW_STATE","payload":{"windowState":"ARMED"}}`,
  `{"event":"LED_EFFECT","effect":"clock_bar","duration_ms":10000,"segment":"top","mode":"smooth"}`.
- Fairness: rerun the integrity suite's `soak` and `tie` with the
  strip on and busy. The strip adds a hello every 2 s and three short
  broadcasts per light change; the numbers should not move.

## Going back to WLED

Flash Apollo's WLED-MM build again (Apollo's web installer or the
backup image) and restore `cfg.json` / `presets.json` from the backup.
