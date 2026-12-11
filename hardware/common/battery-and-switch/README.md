# Battery, switch and charging

## Wiring (boards #30 and #31)

```
cell red   --[connector pair]-- switch -- B+   ESP32-S3 SuperMini
cell black --[connector pair]------------ B-
```

- Switch in series with the red wire only. **It must be on to charge**
  through the board.
- Check polarity with a meter before connecting; do not rely on wire
  color alone.
- Connector pair type: not recorded.

## Cell

| | |
| --- | --- |
| Part | ELXJAR 3.7 V 700 mAh Li-ion, round, 14.5 x 50.8 mm, 21.3 g |
| Leads | red / black to a black 2-pin plug |
| Order | 10-pack, $24.99, Dec 6, 2026 (arrived Dec 9) |
| Datasheet, listing URL | none recorded |
| Protection circuit | **unverified** |

Measured Dec 10: 4.17–4.25 V after charging (cells 1 and 3–10); 5.25 h
on cell 1 in board #30
(`../../../docs/test-reports/2026-12-10-battery.md`). Most were charged
on a 5-in-1 charger (make and rating not recorded).

## Switch

| | |
| --- | --- |
| Part | mxuteuk white self-locking push switch (push on, push off) |
| Order | 50-pack, $9.36, Dec 6, 2026 |
| Datasheet, rating, listing URL | none recorded |

To be replaced by a soft power latch (`docs/roadmap.md`, R1).

## Charging and sense, per board

| Board | Charger, default current | Battery reading |
| --- | --- | --- |
| S3 SuperMini | TP4054, 100 mA (published schematic) | GPIO3, 5 V rail through a divider |
| Feather 5323 | MCP73831, about 200 mA (published schematic) | MAX17048 on I2C |
| XIAO ESP32-C3 | XC6802 (no cell used) | none |
