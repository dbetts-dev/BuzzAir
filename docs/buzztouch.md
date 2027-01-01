# BuzzAir 🐝 — BuzzTouch, the touch screen (board #21)

> **Status (Dec 15, 2026):** party mode written (fw 0.1.0, env
> `buzztouch_c5`; needs Hive fw 1.2.0), compiles, screens checked on the
> desktop preview. First boot on #21 Dec 14: links to the Hive, colors right, picture was
> mirrored (fixed in 0.1.1: rotation 3). 0.2.0 takes firmware updates
> from the Hive by radio (needs Hive 1.2.0 and one USB flash of 0.2.0
> first); not tried on the board yet. 0.2.1 adds the screen and touch
> setup (turn and mirror each on its own, on the screen or over USB);
> 0.2.2 calibrates the touch from four presses, one per corner; 0.3.0
> turns the screen by 90 (portrait layouts for every screen) and mirrors
> it, from the setup page or USB. 0.4.0 opens on a home screen (the
> BuzzAir bee and name, and the modes). 0.5.0 adds remote mode
> (0.5.1: no flicker). 0.6.0 adds screen sleep. 0.7.0 adds podium
> mode (needs Hive fw 1.3.0).
> Named BuzzTouch by Dave.
> Dave's rules for it: **no hardware changes** to the board, and every
> link is **ESP-NOW**. All three modes (party, remote, podium) are
> built.

BuzzTouch is board #21, repurposed from Dave's Home Assistant fleet: a
DFRobot FireBeetle 2 ESP32-C5 (DFR1222: 4 MB flash, no PSRAM, LiPo
charger) with the DFR0669 3.5" 480×320 ILI9488 touch screen (GT911) on
its GDI connector. Its pins, orientation and touch calibration come from
`dbettinger/ha_config` (`esphome/firebeetle-esp32c5-21.yaml` and
`hardware-docs/firebeetle-2-esp32-c5/`), where it ran ESPHome and LVGL.

## Home screen (fw 0.4.0)

BuzzTouch starts on the home screen: the BuzzAir bee (rendered from
`design/buzzair-mark.svg` at the size it is shown, on a cream card),
"Buzz*Air*" with *Air* in italic, and the modes: **Party**, **Remote**, **Podium**, and
**Screen and touch**. The
bottom line shows the firmware, the Hive's channel (or "Looking for the
Hive") and the battery. From a party game, tap **< Home** at the left
end of the top bar (in the lobby, between questions or on the final
scores); the game and its scores stay, and **Party** goes back to it.

![Home screen, landscape and portrait](images/buzztouch/home-screen.png)

The logo is `src/buzztouch/logo_png.h`, a 3.6 KB PNG drawn with
LovyanGFX's `drawPng`; `tools/buzztouch_logo/make_logo.py` makes it
again from the SVG (`pip install cairosvg pillow`).

## Remote mode (fw 0.5.0)

The Bridge console's everyday controls on the screen, over the same
radio link (no Wi-Fi, no phone). Three tabs:

- **Controllers:** every number the Hive knows, with signal, battery
  (once controllers report it) and health. Tap one and it blinks its
  number (`count` show); **Blink all numbers** does every one; **Stop**.
- **Shows:** the LED effects (rainbow, wave, chase, bounce, breathe,
  sparkle, fire, police, fill, strobe, sync, demo) on every controller,
  and on BuzzLight while **Strip: on**; length 30 s to 5 min; **Stop**.
  The effect playing is lit.
- **Hive:** the Hive's firmware and channel, how many controllers are
  alive, BuzzTouch's version, and the Hive's last replies (show started
  or done and why, health changes, errors).

They are the `{"buzzair":"show",...}` lines in `buzzair-hive.md`. The
Hive refuses a show while a round is open, Brian's game included, and
says so in the Hive tab. **< Home** (top left) goes back.

![Remote mode, landscape and portrait](images/buzztouch/remote-screens.png)

## Screen sleep (fw 0.6.0)

To save the battery (2000 mAh LiPo on #21), the screen sleeps when no
one is using it: after the sleep time with no touch (default 2 min;
1, 2, 5, 10 min or never, on the Screen and touch page or `sleep N` in
seconds over USB) the backlight dims for 15 s, then goes off and the
panel sleeps. A touch wakes it, and that touch does nothing else, so
nothing gets pressed blind. A controller press, a new game phase or a
radio update wakes it too, and it never sleeps while a question is
armed, locked or showing its result. The radio stays on, so the Hive
link and remote control keep working while it sleeps.

The dim step uses PWM on GPIO15 (also the onboard LED). If the
backlight turns out to be on/off only, the dim step just looks like
"on" for 15 s. Saving more (radio power save, deep sleep) needs current
measurements first.

## Podium mode (fw 0.7.0, Hive fw 1.3.0)

A live view of someone else's game, such as Brian's at a real show:
BuzzTouch listens and never judges. The game server (through the Pi or
the Bridge) stays the judge; the Hive forwards its judge events to the
screen in short form.

- **Waiting:** between questions, "Waiting for the game".
- **Buzzers open:** a thick ring, "BUZZERS OPEN" (or "STEAL!" on a
  steal), who is locked out this question, and the presses as they come.
- **First in:** the winner's number big in a hexagon in their team
  color, the order of the rest with how far behind (ms), and the answer
  clock as a bar. "TIME!" when the clock runs out.

The top bar shows the question number and **< Home**. Hold 3 s for touch
calibration, as elsewhere. If the Hive is older than 1.3.0 the screen
says "Hive update needed".

![Podium screens, landscape and portrait](images/buzztouch/podium-screens.png)

**Host modes:** BuzzTouch's hello now carries its mode: party, podium,
remote or idle (home, setup, calibration). The Hive takes game lines
only from a party host, so a podium or remote screen can never drive a
real game; a podium host also gets the judge's `WINDOW_STATE`,
`BUZZ_ACCEPTED`, `RESET`, `CLOCK_START` and `CLOCK_STOP` (see
`buzzair-hive.md`). The mode is sent again at once when it changes.

## Party mode

A buzz-in quiz with scores and no server: the screen is the judge. It
finds the Hive over ESP-NOW (no wire) and sends it the same judge lines
Brian's server does (`WINDOW_STATE`, `BUZZ_ACCEPTED`, `RESET`,
`CLOCK_START`/`CLOCK_STOP`), so the controllers and BuzzLight light up
exactly as at a real show. The Hive still ranks every press; the
`{"controllerId"}` lines it sends back are already in fair order.

![Party mode screens](images/buzztouch/party-screens.png)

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
`tools/buzztouch_preview/out/lines-sent.txt` after running the preview.

## The radio link (Hive fw 1.2.0)

No wire: BuzzTouch is a host on the air, like BuzzLight is a strip
(`packet.h`, "A wireless game host"):

- It scans for the Hive's beacon, follows its channel (the C5 is kept
  on 2.4 GHz), and says hello to the Hive's MAC every second.
- While a host has said hello in the last 5 s, the Hive sends it the
  short lines it writes on USB (presses, `CLOCK_EXPIRED`, labels...),
  a compact window line `{"w":[[id,delta_us],...]}` after each
  fairness window, and every 2 s a roster of numbered controllers with
  health, signal and battery (in place of the big status line). Without
  a host, nothing extra goes on the air.
- BuzzTouch sends its game lines unicast (the radio acknowledges and
  retries), each twice 25 ms apart; the Hive applies each once. Lines
  are 236 bytes at most.
- The Hive's `status` gains `host` (MAC, fw, last seen, lines sent and
  taken); it logs `{"buzzair":"host",...}` when one appears.

The Bridge can stay wired and on: both talk to the same Hive. Don't run
a party game while the Bridge's server is running a real one.

**Hive update needed:** the host link is new in Hive fw 1.2.0
(controllers, BuzzLight and the Bridge are unchanged). Update the Hive
from the Bridge console's Updates card, or over USB.

Worth a rerun once it works: the integrity suite's `soak` and `tie`
with BuzzTouch in a game. It adds a hello a second and a line per press
to the air; the fairness numbers should not move.

## Building and flashing

```bash
pio run -e buzztouch_c5                                     # build
pio run -t upload -e buzztouch_c5 --upload-port COMx        # flash
pio device monitor -p COMx -b 115200                        # USB commands
```

The env pins `platform = espressif32@9.0.0` (Arduino core 4), the first
release that knows the C5; the other envs keep the platform they had.
Native USB: if the upload leaves it in the bootloader, press RESET. The
BOOT button is the screen's chip select (GPIO27), so don't hold it while
the screen runs.

## Bring-up on the hardware

Orientation and touch are educated guesses from the ESPHome setup and
can be changed without reflashing, on the screen or over USB serial
(kept in NVS). The screen and the touch are set **separately**.

**Touch calibration (0.2.2):** hold a finger anywhere for 3 s (in the
lobby, between questions or on the final scores), or send `touch cal`.
A target shows in each corner in turn: top left, top right, bottom
right, bottom left. Press each one. Any press counts, so it works with
the touch mapped wrong. From the four presses the board works out the
axis swap, the flips and the scale (`x = kx·raw + bx`, the same for y),
saves them and opens the check page. Holding 3 s during it cancels and
keeps the old setting. It fits the touch to the picture as it is, so
set the picture first.

**Setup page** (after a calibration, or `setup`): screen **Rotate 90**
(0, 90, 180, 270: portrait too) and **Mirror** (either goes straight
into the four targets, so the touch follows the new picture),
**Calibrate touch**, a pad where the dot should land under your finger,
**Defaults** and **Done** (or hold 3 s).

**Portrait (0.3.0):** every screen has a 320×480 layout, picked from the
picture's size (`W`, `H` in `board.h` follow the rotation): lobby tiles
in 3 or 4 columns with the settings two by two above a wide Start; GO,
the winner's hexagon and the armed ring on top, scores or press order
below; the podium, result, score editor, calibration and splash placed
from the size. Not yet looked at on the board.

**Over USB** (each prints the settings after):

- `orient`: show the screen and touch settings.
- `touch cal`: the four targets.
- `screen rotate` (90), `screen turn` (180), `screen mirror`: the
  picture only; the touch stays.
- `touch turn`, `touch mirror`, `touch swap`: flip the touch by hand.
- `orient defaults`: back to the built-in settings.
- `setup`: open the setup page.
- `rot N` (0–7): screen rotation. Default 3. (0.1.0 shipped 7, the
  guess from ESPHome's `ILI9488_A` mirror X plus LVGL's 270, and it came
  out mirrored left to right on the board.) If it is upside down, try 1.
- Colors are right with LovyanGFX's stock ILI9488 init (checked Dec 14).
- `touch S X Y`: swap axes, mirror X, mirror Y (0/1 each). Default
  `touch 0 1 0`, from ha_config's two corner taps: raw (461,21) at the
  top-left and (33,295) at the bottom-right.
- `echo 1`: copy the radio lines both ways to USB (`<` from the Hive,
  `>` to it).
- Any `{...}` line (236 bytes at most) goes to the Hive as it is.

Checklist: splash and lobby the right way up; tapping **All in** lands
on that button; the top bar says `Hive ch N` (not "No Hive") and the
controllers' tiles appear; presses flash tiles; a full round (GO, buzz,
Correct) lights the controllers.

## Desktop preview

`tools/buzztouch_preview/build.sh` builds the real `ui.cpp` and
`game.cpp` for the desktop, with LovyanGFX drawing into a 480×320
sprite, plays a scripted game and saves each screen as a PNG. Use it to
change a screen without the board. It needs g++ and the libraries
(`pio pkg install -e buzztouch_c5`).

## Updates by radio (fw 0.2.0)

BuzzTouch takes new firmware the way the controllers and BuzzLight do
(`docs/controller-ota.md`): the Hive keeps an image, sends it in numbered
chunks over ESP-NOW, and BuzzTouch writes it to its spare app slot,
checks it (SHA-256, chip ESP32-C5, marker `BuzzAirImage:buzztouch/esp32c5`)
and installs it only when told to. A new image is on trial for its first
minute; three crashes in that minute and it goes back to the old one.
Updates run only between rounds (not while a round is armed or locked),
and the top bar says "Updating firmware..." meanwhile.

From the Bridge console: **Updates → Check for updates → BuzzTouch →
Update** (two taps; Bridge 1.2.0). The page downloads the
`buzztouch/firebeetle-c5` image, stages it on the Hive (`for=buzztouch`),
starts the carousel at BuzzTouch only (`{"buzzair":"ota_ctl",
"action":"start","target":"buzztouch"}`), and installs when it is ready.
0.1.x has no receiver: flash 0.2.0 over USB once.

The Hive's update cap is 1.25 MB, so BuzzTouch starts the radio with
`esp_wifi` directly instead of Arduino's WiFi library (1.30 MB to 1.11 MB).

## Code

`src/buzztouch/`: `board.h` (pins, panel, touch), `hive_link` (the
ESP-NOW link), `game` (the party judge and scores), `podium` (the live view's
state), `ui` (screens and
touch), `logo_png.h` (the home screen's bee), `main.cpp` (USB
commands). The update receiver is the controllers' (`src/controller/ota.cpp`).
Image 1.15 MB (0.4.0; the Hive's radio update cap is 1.25 MB), in
`min_spiffs.csv`'s 1.9 MB app slots.

## Next

- **Podium mode at a show:** try it against Brian's live game (Bridge
  uplinked through the relay), and decide whether team names or scores
  are worth a longer line from the Hive.
- **Remote mode, more:** tests (soak, tie) and the full Hive status
  need the Hive to send BuzzTouch lines longer than 236 bytes (or a
  short form of them); channel and labels could follow.
