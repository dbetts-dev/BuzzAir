# BuzzAir 🐝 — BuzzLight, the wireless LED strip (Apollo MLED-1)

> **BuzzLight** is the name of this firmware (`src/strip`, env
> `buzzlight`) and of the strip it drives. Status (Dec 14, 2026): on
> the bench, plays the Hive's shows and the game lines. Earlier note, Dec 13: The Hive (0.14.0 → 0.16.0) and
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
- **The strip** (`src/strip/main.cpp`, env `buzzlight`) needs no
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

## Shows and the console (fw 0.19.0, Bridge 0.15.0)

- **Shows.** When the Hive runs an LED show for all controllers, it also sends the strip a `BUZZ_SHOW` line (effect, settings, seconds left) and the strip draws the same effect along its length, each of the 160 LEDs being one position of the row (`draw_show`, a port of the controller's `show_color`; keep them in step). A show for chosen controllers (`ids`) leaves it dark unless `"strip":true`; `"strip":false` keeps it dark for an all-controller show; `count` (identify) is never played on it. A late or restarted strip catches up on the hello, like game lines. A show ends on the strip after its seconds even if the stop line is lost.
- **Game time.** Unchanged from the Pico: the Pi's (or the server's) `LED_EFFECT`, `WINDOW_STATE`, `BUZZ_ACCEPTED`, ... lines reach it through the Hive. The Hive's own shows are refused during a round, and so are the strip commands below.
- **`{"buzzair":"strip","mode":"off|solid|flash|rainbow|armed|clock|reject|test|test_stop","color":"#RRGGBB","secs":10}`** tries the strip from the console (same refusals as a show: game not idle, or no strip on the air). Reply `strip_sent`.
- **Status.** `status.strip` = `last_seen_ms`, `leds`, `fw`, lines `sent`, `too_big`. The console's **LED shows** tab has a BuzzLight card (status, Rainbow, Armed pulse, 10 s clock, Rejected flash, Flash, Test pattern, Solid color, Off) and an "Also on BuzzLight" box in the show options; the **Game** tab shows it under Links and warns when it goes silent for 6 s.
- **Updates (fw 0.20.0+).** BuzzLight takes firmware over the radio, like the controllers: the Hive stages the `buzzlight/esp32` image (`ota_begin` with `"for":"buzzlight"`, via the Bridge's `/hive-ota/` endpoints) and sends it with `{"buzzair":"ota_ctl","action":"start","target":"buzzlight"}` (the Hive addresses the strip's own MAC, so the controllers ignore it), then `activate`. It uses the controllers' receiver (`src/controller/ota.cpp`) with its own marker (`BuzzAirImage:buzzlight/esp32;`) and chip (classic ESP32): a controller image is refused as a BuzzLight image and the other way round, and the Hive refuses to start the wrong kind. A new image is on trial for a minute and is rolled back after three crashes. The console's Updates card has a **BuzzLight** row. The first flash with 0.20.0 (or later) is over USB (CH340 adapter, `pio run -e buzzlight -t upload --upload-port COMx`); the update image is about 1 MB, 4,484 chunks, roughly 100 s over the radio.

## Christmas light shows (fw 1.8.0)

Six holiday looks, for BuzzLight and the controllers alike, drawn by one shared file (`lib/common/show_xmas.h`, so the strip and the controllers can't drift apart):

| Effect | Look on the 160-LED strip | On a row of controllers |
| --- | --- | --- |
| `candycane` | red and white stripes, 4 LEDs wide, rolling along | red / white alternating, rolling |
| `bulbs` | old-style C9 string: one lit LED in three, red, green, blue, orange, gold, each glowing a little; colors step one bulb every 6 s | one bulb color each |
| `twinkle` | warm-white fairy lights, each twinkling at its own pace | the same |
| `redgreen` | red, dark, green, dark, marching (2 steps a second) | neighbours swap red and green |
| `snow` | soft white flakes drifting down the strip over icy blue | the same, fewer flakes |
| `tree` | evergreen with red, blue, orange and gold ornaments glowing, and white tinsel glints | every other one an ornament |

- `{"buzzair":"show","effect":"christmas"}` plays all six in turn, 30 s each (`step_secs`), for an hour (`secs`, up to 12 h). Any single one works the same way: `{"buzzair":"show","effect":"tree","secs":14400}`.
- `color` replaces the red of `candycane`, the warm white of `twinkle` and the green of `tree`; `period_ms` sets the speed.
- **BuzzLight on its own:** a show now starts even with no controller on the air, as long as BuzzLight is (so the strip can be the Christmas lights while the controllers sit in a drawer). The Hive still has to be powered: BuzzLight follows its beacon.
- **No Hive at all:** when BuzzLight hasn't heard the Hive for 60 s (after power-up, or after the Hive goes off), it plays the six Christmas shows by itself, 30 s each, until the Hive is back; then it goes dark and follows the Hive again (any Hive line ends it at once). So plugging in just the strip gives Christmas lights. Turn it off with `-DSTRIP_ALONE_XMAS=0`; `STRIP_ALONE_MS` and `STRIP_ALONE_STEP_MS` set the wait and the step.
- The console's LED shows tab lists them after `sync`; BuzzTouch's remote has a **Christmas** button.
- A controller or BuzzLight older than 1.8.0 takes these effects as a stop and stays dark for them. The Hive needs 1.8.0 to know the names.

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
