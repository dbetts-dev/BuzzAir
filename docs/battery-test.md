# Battery runtime test

**Status: run once (Dec 10, 2026): 5.25 h on #30.** Findings and cell
readings: [`test-reports/2026-12-10-battery.md`](test-reports/2026-12-10-battery.md).

How long does one controller last as an active controller on a 700 mAh
cell? The estimate is 6.6 hours. The test also gives the voltage curve
(for a percent readout and low-battery warning) and the voltage at
which it quits.

## Setup

1. Flash the controller with fw 0.13.0 or later (USB).
2. Charge it fully: switch **on**, USB in, overnight to be safe.
3. Put it a few meters from BuzzAirHost, so weak signal and retries
   don't skew the result.
4. Keep the laptop plugged in with the lid open.
5. In your own PowerShell window, start the console:
   `py tools\buzzair_console.py COM18`
6. In a second window:
   `py tools\battery_test.py` (add `--id N` for another number)
7. Unplug the controller's USB. The test starts when the first battery
   voltage arrives.

## Calibrate, at the start

Measure the cell at B+ / B− with a meter and compare with the logged
`battery_mv`. The difference corrects `BATTERY_DIODE_DROP_MV` (250) in
`lib/common/config.h`. Repeat near the end if you can: the diode drop
may move with voltage.

## What the script does

- Every 30 s a cycle: 20 s idle, 10 s armed, reset. **Every**
  controller that is on follows it.
- Every 30 s a row in `docs/test-reports/battery-<time>.csv`: time,
  hours, voltage, health, signal, temperature, uptime, presses, reset
  reason, restarts.
- Ends when the controller is silent for 5 minutes, after 3 brownout
  restarts, if USB is plugged back in, or on Ctrl+C. It prints the
  runtime.
- Keeps Windows from sleeping while it runs.

## During the run

- Press the button now and then to check it still works. Presses add
  very little drain; the radio listening all the time is the load.
- No bench tests or LED shows: they change the load.

## Reading the result

| Look at | Use |
| --- | --- |
| Runtime | Against the 6.6 h estimate and a show's length |
| Voltage about 1 h before the end | Low-battery warning level |
| Voltage against hours | Percent readout |
| Last voltage and `reset_reason` | Where the board really gives up |

Then repeat with a second cell: cells from one pack differ.
