# Hive Bridge: console findings and tests (Dec 10)

Firmware 0.5.0 on two boards, serving the BuzzAir Console. The laptop's
`tools/hive_relay.py` stood in for the USB cable to the Hive (13).

## Verdict

Solid on the bench for monitoring. Not yet proven for a game night: see
"Not covered".

## Findings

| Finding | Effect | Fix |
| --- | --- | --- |
| The console kept 20 whole lines, status replies (about 6 KB at 14 controllers) among them, and copied them to each browser | Free memory on the S3 fell from 146 KB to 79 KB | Fixed buffers, newest status only |
| The color screen's 65 KB drawing buffer (board 5) | 12 KB free: the web server could not start | Draw straight to the panel |
| One line per message | 192 of 1 000 presses reached the page | Pack waiting lines into one message |
| The web library can't safely close one stream from its callbacks, and calls "connect" before adding the client | The first takeover design failed | Feed only the newest page; older pages close themselves; refused if they return |
| Lines over 8 000 characters were cut | A 20-controller status (about 7.5 KB) was close | Limit 12 000; longer lines dropped whole |
| Forget-Wi-Fi by holding BOOT at power-on | Starts the S3's ROM loader instead | Press BOOT during a 3 s offer |
| The 1.3" OLED is an SSD1306, not an SH1107 | Dark screen | Driver changed |

## Boards

| | 10 (ESP32-S3, no-screen build) | 5 (ESP32-S2, color TFT) |
| --- | --- | --- |
| Free memory with the server up | about 96 KB | about 56 KB |
| Lowest during tests | 45 KB | 43 KB |
| Program space left (about) | 950 KB | 300 KB |

The OLED costs about 2 KB of RAM and 33 KB of program space (measured on
0.3.0); 0.5.0 has not been run with it. The S3 is the better Bridge: two
cores and more room for USB hosting and the server link.

## Results

| Test | 10 | 5 |
| --- | --- | --- |
| Stress suite, script as a 20-controller Hive | 20/20 | 20/20 |
| 100 test presses from each of 10 controllers | 1 000/1 000 shown | 1 000/1 000 shown |
| Controller 1 locked out | 30 dropped, 270/270 others shown | same |
| Near-ties, 50 rounds at 5, 2, 1 ms (3, 8, 10 controllers) | all in order | all in order |

The stress suite covers takeover, request sharing, bad input, bursts up
to 500 presses a second, a stalled page, 150 rapid takeovers, pages that
never close, and Hive unplug.

## Not covered

- A multi-hour run on 0.5.0 (a 3-hour soak on 0.4.0 was stopped early).
- USB hosting of the Hive (phase 2). A plain C-to-C cable probably won't
  power the Hive from a Feather.
- Physical button presses; controllers 23-26 (offline).
- Commands are unauthenticated: anyone on the network can send them.
- The takeover screen was not checked in a real browser by the tests.
- The test scripts are bench-only and not in the repo.
