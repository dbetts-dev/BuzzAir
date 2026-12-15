# BuzzAir 🐝 — BuzzBoard, the touch screen (board #21)

> **Status (Dec 15, 2026):** party mode written (fw 0.1.0, env
> `buzzboard_c5`), compiles, screens checked on the desktop preview.
> **Not on hardware yet.** Podium mode (a big live view at a real show)
> and remote mode (driving the Bridge's console) come next.

BuzzBoard is board #21, repurposed from Dave's Home Assistant fleet: a
DFRobot FireBeetle 2 ESP32-C5 (DFR1222: 4 MB flash, no PSRAM, LiPo
charger) with the DFR0669 3.5" 480×320 ILI9488 touch screen (GT911) on
its GDI connector. Its pins, orientation and touch calibration come from
`dbettinger/ha_config` (`esphome/firebeetle-esp32c5-21.yaml` and
`hardware-docs/firebeetle-2-esp32-c5/`), where it ran ESPHome and LVGL.

## Party mode

A buzz-in quiz with scores and no server: the screen is the judge. It is
wired to the Hive's UART in place of a Bridge and sends the Hive the same
judge lines Brian's server does (`WINDOW_STATE`, `BUZZ_ACCEPTED`,
`RESET`, `CLOCK_START`/`CLOCK_STOP`), so the controllers and BuzzLight
light up exactly as at a real show. **The Hive needs no change:** it
takes game lines on its UART as on USB, and the `{"controllerId"}`
lines it sends back are already in fair order.

![Party mode screens](images/buzzboard/party-screens.png)

1. **Players.** Every controller the Hive knows gets a tile with its
   signal (and battery, once controllers report it). Press a buzzer to
   join, tap a tile to add or drop one, or **All in** for every live
   controller. Settings, kept across restarts: the answer clock (off,
   5–30 s), steals on/off, and a wrong answer scoring 0 or −1.
2. **GO** opens the buzzers. A press before that only flashes the
   player's row.
3. **Buzzers open** until someone buzzes; **Cancel** keeps the question,
   **Skip** moves on.
4. **First in:** the winner's number in their color, then the next
   presses with their gap. Gaps inside the Hive's 15 ms fairness window
   come from the Hive's own `window` line (to 0.1 ms); later ones from
   when the line arrived. The answer clock drains round the hexagon and
   the controllers count down with it. **Correct** scores +1 and plays
   a short breathe on the winner's controller; **Wrong** locks that
   player out and, with steals on, reopens the buzzers for everyone
   else (`isSteal`, `failedControllers`).
5. **Scores:** tap a row for −1 / +1 or to blink that controller
   (the Hive's `count` show). **End game** shows the podium and plays a
   rainbow on every controller.

What it sends the Hive, line by line, for a scripted game:
`tools/buzzboard_preview/out/lines-sent.txt` after running the preview.

## Wiring

The FireBeetle's J2 header has the UART pins labelled TX and RX (GPIO11
and GPIO12). Cross them to the Hive, as a Bridge is wired:

| BuzzBoard (FireBeetle C5, J2) | XIAO C3 Hive (#13) | S3 SuperMini Hive (#48) |
| --- | --- | --- |
| TX (GPIO11) | D7 (GPIO20, its RX) | RX pad (GPIO44) |
| RX (GPIO12) | D6 (GPIO21, its TX) | TX pad (GPIO43) |
| GND | GND | GND |

921600 baud, 8N1 (`HIVE_UART_BAUD`). Power each board from its own USB
to start with. To run on the FireBeetle's cell alone, feed the Hive's
3V3 pin from the FireBeetle's 3V3, and then **never plug USB into the
Hive at the same time**.

A Hive has one UART, so in party mode the screen takes the Bridge's
place: unplug the Bridge's wire from the Hive (Bridge #15 from Hive #13
at home). The Hive's USB can stay on a laptop for logging.

GPIO11/12 are the C5's boot UART: at reset its ROM prints a few lines
the Hive drops as not JSON. Harmless.

## Building and flashing

```bash
pio run -e buzzboard_c5                                     # build
pio run -t upload -e buzzboard_c5 --upload-port COMx        # flash
pio device monitor -p COMx -b 115200                        # USB commands
```

The env pins `platform = espressif32@9.0.0` (Arduino core 4), the first
release that knows the C5; the other envs keep the platform they had.
Native USB: if the upload leaves it in the bootloader, press RESET. The
BOOT button is the screen's chip select (GPIO27), so don't hold it while
the screen runs.

## Bring-up on the hardware

Orientation and touch are educated guesses from the ESPHome setup and
can be changed over USB serial without reflashing (kept in NVS):

- `rot N` (0–7): screen rotation. Default 7, the LovyanGFX equivalent of
  ESPHome's `ILI9488_A` (mirror X) plus LVGL's `rotation: 270`. If the
  text is mirrored or upside down, try 5, then 1 and 3.
- `touch S X Y`: swap axes, mirror X, mirror Y (0/1 each). Default
  `touch 0 1 0`, from ha_config's two corner taps: raw (461,21) at the
  top-left and (33,295) at the bottom-right.
- `echo 1`: copy the Hive's lines (all but status) to USB, with `>` for
  what the screen sent.
- Any `{...}` line goes to the Hive as it is.

Checklist: splash and lobby the right way up; tapping **All in** lands
on that button; the top bar says `Hive ch N` (not "No Hive"); presses
flash tiles; a full round (GO, buzz, Correct) lights the controllers.

## Desktop preview

`tools/buzzboard_preview/build.sh` builds the real `ui.cpp` and
`game.cpp` for the desktop, with LovyanGFX drawing into a 480×320
sprite, plays a scripted game and saves each screen as a PNG. Use it to
change a screen without the board. It needs g++ and the libraries
(`pio pkg install -e buzzboard_c5`).

## Code

`src/buzzboard/`: `board.h` (pins, panel, touch), `hive_link` (the
UART), `game` (the party judge and scores), `ui` (screens and touch),
`main.cpp` (USB commands). No Wi-Fi in party mode. RAM 23 KB static of
320 KB; flash 525 KB of 1.9 MB (`min_spiffs.csv`, room for OTA later).

## Next

- **Podium mode:** the same screens as a live view at a real show,
  reading the Hive without judging. Over the wire this can listen
  alongside the Bridge (the Hive's TX can feed two RX pins); over Wi-Fi
  it would read the Bridge's console stream, which needs a second
  stream on the Bridge, since today a new viewer replaces the open one.
- **Remote mode:** join Wi-Fi and drive the Bridge's console (`/send`,
  `/events`): LED shows, identify, tests, Hive status.
