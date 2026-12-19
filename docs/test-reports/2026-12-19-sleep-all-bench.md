# Sleep all bench, Dec 19 (fw 1.7.0, PR 104)

**Result: every test passed.** Setup:
- The whole fleet was updated to 1.7.0 by radio first: Hive #13 through the Bridge, the 8 S3s in one session, and Bridge #15 to 1.2.2 (so it passes the XIAO images on), then #14 and #16. There were no rollbacks.
- #32 (S3) on AirMeter channel A and #31 (S3) on channel B, both on their cells with no USB.
- Hive #13 on channel 11.

| Test | Result | Meter |
|---|---|---|
| a. Hive says nap (Sleep all) | Both asleep 0.7–2 s after the command | Sleep 0.54–0.55 mA. A recheck every 120 s, awake 0.8–1.1 s at about 95 mA. Average about 1.25 mA. |
| b. Hive ends the nap (Wake all) | Both rejoined at their next recheck, 44 s later, and stayed awake (reset reason deep_sleep). The 1.6.x channel bug is fixed. | About 95–103 mA awake |
| c. No Hive | Hive off at 19:50Z. Both slept at 20:00:17Z (10 min). Hive on at 20:01:36Z; both rejoined at 20:02:14Z, 38 s later. | Awake with no Hive: #32 103 mA, #31 95 mA. Asleep: 0.55 mA. |
| d. Hive moved from channel 11 to 6 during the nap | The first recheck missed (last channel, then 1). The second found 6. Both rejoined 3.5 min after the nap ended. | Two-channel rechecks run 1.8–1.9 s awake. |
| e. Button while napping | #31 woke at once. The press cleared the Hive's nap flag (HELLO_WAKE_BUTTON), and #32 rejoined 15 s later. | |
| f. Cost | Napping costs about 1.25 mA, against 95–103 mA awake. A 700 mAh cell lasts about 23 days napping, versus about 7 h awake and idle. | |

## Notes
- Finding a Hive moved to a rare channel can take up to 13 rechecks (about 26 min). Channels 1, 6 and 11 are found within 3 rechecks.
- One button press wakes the whole fleet from a nap. That is by design.
- The Hive refuses OTA while a round is open. A BuzzTouch in party mode kept opening rounds until it was set to idle.
- The console's firmware card still offers only S3 controller images. The XIAO images were sent with a script (for=controller_c3 / controller_c5).
