## What's new

- **LED strip on every S3 controller:** one S3 image for all of them, for 14 LEDs, 13, or no strip.
- **New board:** XIAO ESP32-C3 with the Adafruit IoT Button BFF.
- **Button:** steadier debounce. A press counts at once, and contact bounce no longer adds or loses one.
- **Weak links:** a check-in that isn't acknowledged is repeated at the longest-range rate, so a controller shows offline less often.
- **Strip brightness** for games and shows, on the console's Shows tab.
- **LEDs match across boards:** the onboard LED on an S3 is as bright as the one on a C3 with the button board, and a C3's LED takes its place in the row in light shows such as chase, as an S3's does.
- **Update controllers** on the console now sends the strip build to S3 controllers. It used to replace it with the plain one.

## Which file for which board

| File | Version | For |
| --- | --- | --- |
| `controller_s3_leds14-firmware.bin` | 1.9.22L | every S3 SuperMini controller |
| `controller_c3_bff-firmware.bin` | 1.9.22L | XIAO C3 + IoT Button BFF |
| `controller-firmware.bin` | 1.9.22 | plain XIAO C3 |
| `buzzair_hive-firmware.bin` | 1.9.22 | Hive on a XIAO C3 |
| `hive_bridge_c3-firmware.bin` | 1.2.4 | Bridge on a XIAO C3 |

"Update controllers" does not offer the two C3 images yet. Send those one controller at a time ([how](https://github.com/dbetts-dev/BuzzAir/blob/main/docs/controller-ota.md)).

## Tested

- 1.9.22 on 13 controllers at 12 Mbps: 0 of 41,600 presses lost in the soak tests, no restarts, and the first press of a near-tie was right in at least 99 of 100 rounds in every group (one group scored 98 and then 100 on a rerun).
- 1.9.22 through a live game server, set to take wired and BuzzAir buzzers together: 440 of 440 BuzzAir presses arrived, none twice.
- 1.9.21, the same code apart from the LED changes: 10 hours overnight with no restarts.
- The test boards ran the Hive as 1.9.20, which is the same code as 1.9.22 apart from the number.

## Known issues

- The Bridge runs low on memory for a moment when console pages open. Keep one page open, and restart the Bridge before a show.
- One controller (`#54`) drops presses in a test at 200 presses a second, far faster than real play.
