# Common parts

Parts that aren't tied to one board. Add a subfolder per part when
its documents arrive (e.g. `battery-elxjar-700/`, `light-pipe/`, `housing/`).

| Part | Spec (from `docs/plan.md`) | Docs here |
| --- | --- | --- |
| Battery | ELXJAR 3.7 V 700 mAh Li-ion cell: round, 14.5 × 50.8 mm (AA size), 21.3 g, red/black leads to a black 2-pin plug. 10-pack $24.99 ($2.50 each), ordered Dec 6, 2026, arriving Dec 10. To wire it to B+/B-: cut the plug and solder the leads, or fit a matching socket | — |
| Power switch | white self-locking push switch (push on, push off) in series with B+, mxuteuk 50-pack $9.36 ($0.19 each), ordered Dec 6, 2026 (to be replaced by a soft power latch — `docs/roadmap.md`, R1) | — |
| Light pipe | over the S3's WS2812 (GPIO48) | — |
| Customer button | existing button, 2 wires to GPIO4 + GND | — |
| Controller housing | Brian's existing housings (RJ45 cable today); no CAD in his repo as of Dec 4, 2026 — ask him | — |
