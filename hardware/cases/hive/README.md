# BuzzAirHive enclosures (XIAO ESP32-C3)

3D-printed housings for the XIAO ESP32-C3 + Seeed A-01 FPC antenna
(board 13, BuzzAirHive, and board 15, Hive Bridge — both XIAO C3, so
both fit these designs). No PCB or wiring is captured here, STL/3MF
only. Each design line keeps its superseded versions alongside the
current one so the fix history stays visible; file names carry the
version tag.

## New: `duo-case/` (C3 v4 printed, fit not confirmed yet)

One design for two XIAO C3s or two S3 SuperMinis, end to end or side by side,
with BOOT and RESET holes, port names and a snap-on lid. See
[`duo-case/`](duo-case/). Until the fit is confirmed, the design below
stays the one to use for the C3 pair.

## Design line: `dual-case/` — back-to-back dual unit (current)

Two units joined back-to-back at their non-antenna ends, sharing one
printed shell — board + antenna only, no battery. Built from a plain
single-unit reference case (27 × 46.5 × 8.5 mm bottom shell / 5.5 mm
lid) that already had a center U-notch/routing channel and raised
boss at each short end.

| Version | Status | What changed |
| --- | --- | --- |
| v1 | superseded, never printed | Mirrored the reference case end-to-end; reused the existing end-wall notch as the shared opening between the two halves; added a new 10 × 4.5 mm USB-C cutout at each outer end. 27 × 93 mm. Watertight, but the seam read as a visible step — the two mirrored end walls just sat back to back. |
| v2 | superseded, printed | Found the Y-plane (42.5 mm from the antenna end) where the cross-section is constant — past the rounded end-cap, the notch, and the solid end-block — by scanning fill-fraction along the length. Trimmed each half to that plane, mirrored, unioned: the two cut faces are mirror images of the same profile, so wall/lid/floor are continuous across the seam with no step or leftover notch. 27 × 85 mm. Kept the v1 USB-C cutout. |
| v3 | superseded | Printed v2 showed a USB-C opening that looked oversized/hollow. Root cause: the *reference case's own* notch (not our cutout) occupies the top of the end wall from about z ≥ 5.3 mm at the tip, and the v1/v2 cutout (z 2.0–6.5 mm) reached up into it, merging the two into one gap. Fix attempt: capped the cutout at z = 5.0 mm, shrank to ~9.4 × 3.6 mm — still wrong, see v4. |
| **v4** | **current, confirmed good** | Dave: below the original notch, the wall should be **completely solid**, same as the rest of the case — no cutout at all, however small. Removed the USB-C cutout entirely; `Dual_Bottom.stl`/`Dual_Top_Lid.stl` are now just the v2 trim/mirror/join result with zero added geometry at the outer ends. Verified by clipping both the reference file and this one to the antenna-end region and diffing volumes: difference ~1e-13 (floating-point noise), i.e. byte-identical to the reference there. The lid (`Top_Lid.stl`) has never had a cutout in any version — v2/v3/v4's lids are byte-identical. 27 × 85 × 8.5 mm bottom, 5.5 mm lid. Watertight. |

**Open question:** v4 has no dedicated USB-C port opening anywhere —
the only access at each end is the reference case's original notch.
If a tailored port cutout is still wanted, it has to sit clear of the
notch's footprint (center-width, top ~3 mm of the wall); not yet
decided whether that's needed or whether the notch itself is the
intended cable path.

Files per version: `*_Bottom.stl`, `*_Top_Lid.stl`, plus renders
(`render_assembled`, `render_exploded`, and version-specific diagnostic
views used to track down the v3 issue).

## Design line: `stacked-battery-case/`

Single-unit case (one board, not the dual back-to-back unit) built to
also hold an LP503035 (500 mAh) LiPo in a 3-tier vertical stack:
antenna on the bottom (flat 2 mm slot — the A-01 is a flat FPC film,
not a whip, corrected mid-design against Seeed's datasheet), battery
in the middle, board on top. Grew to 37 × 46.5 × 18.5 mm to fit the
stack without lengthening the case. Note: the battery sits ~1.4 mm
from the antenna in this stack; Seeed's own guidance is to keep the
antenna's radiating element clear of batteries/metal/large ground
planes where possible — not yet bench-tested for range impact.

**v1 — current, not yet printed.**

## Not yet modeled here

- Board and antenna placements in the renders are illustrative
  placeholders (simple boxes), not derived from the real XIAO C3
  board outline or the reference case's actual pocket dimensions.
- No housing exists yet for the Hive Bridge pairing described in
  `../../common/README.md` and `docs/roadmap.md` (two XIAO boards,
  USB-C ports both kept exposed, 5V/UART soldered together) beyond
  this dual-case shell.
