# Hardware reference

Specs, datasheets, schematics, mechanical drawings and photos for the
boards and parts AirBuzz uses. Firmware-facing pin facts live in the
top-level `README.md`; this folder holds the source documents.

| Folder | What |
| --- | --- |
| `esp32-c3-supermini-hw466ab/` | ESP32-C3 SuperMini HW-466AB — bench prototype (boards 23, 24, 25) |
| `esp32-s3-supermini-hw747/` | ESP32-S3 SuperMini HW-747 — production controller board |
| `common/` | Parts not tied to one board: LiPo, slide switch, light pipe, buttons, RJ45, housings |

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
