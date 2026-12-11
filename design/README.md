# BuzzAir design system

Copied from the design system the project keeps on claude.ai
(<https://claude.ai/artifact/EHwj9FEAaABV7YMcEKmScg>, as of 2026-12-10).
Change it there, copy `tokens.json` here, then run `py tools/gen_theme.py`.

| File | What it is |
| --- | --- |
| `buzzair-mark.svg` | The mark: a bee with signal waves off its stinger |
| `tokens.json` | Colors (light and dark), type, spacing, radius |
| `tokens.css` | Generated: CSS variables and type classes |
| `../lib/common/theme.h` | Generated: the colors as RGB565 for screens |

## Rules

- The mark is for light grounds (`paper`, `comb`); there is no dark
  version yet. Keep a wing's width of clear space; 32 px wide minimum.
- `honey` is a fill or stripe, never text on `paper`.
- `signal` means wireless or live, nothing else. Never recolor the
  mark's waves.
- `alert` is for errors only.
- Headings and big numbers: Space Grotesk. Everything else: Inter.
