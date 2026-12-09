# Hardware reference

Boards, pins and parts BuzzAir uses, with their source documents.
Which board is which controller: `docs/operations.md`.

| Folder | What |
| --- | --- |
| `esp32-s3-supermini-hw747/` | ESP32-S3 SuperMini — production controller (boards 30–39) |
| `esp32-c3-supermini-hw466ab/` | ESP32-C3 SuperMini HW-466AB — bench controllers only (boards 23–26); not for production (no RGB, no charger) |
| `common/` | Parts not tied to one board: battery (700 mAh Li-ion), power switch, light pipe, buttons, RJ45, housings |

BuzzAirHost is a Seeed XIAO ESP32-C3 with an external U.FL antenna
(board 13, A-01 antenna), USB-powered from the Pi. It uses no GPIOs,
only USB and the radio, so it builds as a plain C3.

## Controller boards

| | S3 SuperMini (production) | C3 HW-466AB (bench) |
| --- | --- | --- |
| PlatformIO env / board | `controller_s3` / `esp32-s3-devkitc-1`, 4 MB flash, quad PSRAM 2 MB | `controller` / `esp32-c3-devkitm-1` |
| Chip | ESP32-S3FH4R2, dual-core 240 MHz | ESP32-C3FH4, 160 MHz |
| Onboard BOOT button | GPIO0 (press after boot) | GPIO9 (press after boot) |
| LED | WS2812 RGB, GPIO48, GRB order | blue, GPIO8, active-low |
| Game button | GPIO4 + GND *(not read by firmware yet)* | GPIO4 + GND *(not read by firmware yet)* |
| Battery | B+/B- pads + 4054-type charger | none (USB-powered) |
| Antenna | ceramic chip | ceramic chip |

Pin differences are selected by `-D BUZZAIR_S3`. The onboard BOOT
button is for bench tests; the customer's button goes on GPIO4. LED
patterns per game state: `docs/operations.md`.

**Battery sense is still a stub.** `read_battery_mv()` in
`src/controller/main.cpp` returns -1, reported as `battery_mv: null`.
No reliable S3 SuperMini schematic exists: measure on a real board
(check the `BAT` pad), look for a divider to a GPIO, and if there is
none add one (100k + 100k, B+ → ADC1 GPIO1; wiring and pin picture in
[the S3 notes](esp32-s3-supermini-hw747/README.md)). Do not guess a pin.
The S3 draws ~88–91 mA receiving: ~6.6 h always-armed on 700 mAh.

## Bringing up a new board

1. Chip top marking reads `ESP32-S3FH4R2` (the red part marked "C3"
   in listing photos is the ceramic antenna, not a chip marking).
2. Record the back silkscreen and check for the B+/B- pads by the
   USB-C connector.
3. Plug in with a data cable. A fresh S3 boot-loops and drops off USB
   every 2–3 s until flashed — that is normal.
4. Flash `controller_s3` (`docs/operations.md`); the RGB should
   slow-blink blue and BuzzAirHost should print a `label` line.
5. Give it its number with `set_label`, print the number on it, and
   press BOOT to check it reaches the host as that number.
6. If it turns out to be a C3 (no pads, no RGB), flash `controller`
   — it works, but is not a production board.

Each board folder has the same layout:

| Subfolder | Put here |
| --- | --- |
| `datasheets/` | Chip and component datasheets (PDF) |
| `schematics/` | Board schematics, pinout diagrams |
| `mechanical/` | Dimension drawings, STEP/STL/3MF models, housing fit notes |
| `photos/` | Photos of our actual boards (front, back, silkscreen, close-ups) |

Conventions:

- Keep the vendor's file name; add the source URL and download date
  to the board's `README.md` table.
- Mark anything from a seller listing or a community pinout as
  **unverified** until it is checked against a real board — SuperMini
  sellers do not publish reliable schematics.
- Measurements we take ourselves go in the board's `README.md`, with
  the date and how they were measured.
- Files over ~20 MB (e.g. Technical Reference Manuals): link them in
  the README instead of committing.
