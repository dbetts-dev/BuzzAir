#pragma once
// BuzzAir — shared configuration. One place, all targets.
// Edit here, rebuild all envs, reflash.

#include <stdint.h>

// --- Radio ---------------------------------------------------------------
// Default ESP-NOW channel. BuzzAirHive has no Wi-Fi; its channel can be
// changed at runtime ({"buzzair":"set_channel"}, stored in NVS).
// Controllers do NOT need a manual channel change: they scan for the
// Hive's beacon at boot and whenever beacons stop (see controller).
inline constexpr uint8_t ESPNOW_CHANNEL = 6;
// Bench override: build with -DBUZZAIR_FAIRNESS_WINDOW_MS=1000 to test
// ranking with presses made by hand in a known order.
#ifndef BUZZAIR_FAIRNESS_WINDOW_MS
#define BUZZAIR_FAIRNESS_WINDOW_MS 15
#endif
inline constexpr uint32_t FAIRNESS_WINDOW_MS = BUZZAIR_FAIRNESS_WINDOW_MS;
inline constexpr uint32_t FAIRNESS_WINDOW_US = FAIRNESS_WINDOW_MS * 1000UL;
// Hive broadcasts a beacon this often on its ESP-NOW channel so
// controllers can find it and follow the game state (packet.h
// BeaconPacket).
inline constexpr uint32_t BEACON_INTERVAL_MS = 500;
// Controller re-scans for the Hive after this long without a beacon
// (Hive moved channel, rebooted, or out of range).
inline constexpr uint32_t BEACON_LOST_MS = 3000;

// Firmware version, reported in every HELLO and in BuzzAirHive's boot
// line. Bump on any behavior change so a stale binary is obvious.
// 7 characters at most (HelloPacket.fw_version).
#ifdef BUZZAIR_LED_STRIP
inline constexpr const char *BUZZAIR_FW_VERSION = "1.9.21L";  // L = LED strip build
#else
inline constexpr const char *BUZZAIR_FW_VERSION = "1.9.21";
#endif

// UART between BuzzAirHive and a Hive Bridge, crossed between the
// boards. XIAO ESP32-C3: D7 (GPIO20) receives, D6 (GPIO21) sends.
// ESP32-S3 SuperMini: the RX (GPIO44) and TX (GPIO43) pads.
#ifdef CONFIG_IDF_TARGET_ESP32S3
inline constexpr uint8_t HIVE_UART_RX_PIN = 44;
inline constexpr uint8_t HIVE_UART_TX_PIN = 43;
#else
inline constexpr uint8_t HIVE_UART_RX_PIN = 20;
inline constexpr uint8_t HIVE_UART_TX_PIN = 21;
#endif
inline constexpr uint32_t HIVE_UART_BAUD = 921600;

// --- Heartbeat -----------------------------------------------------------
// Controllers send HELLO every HELLO_INTERVAL_MS. BuzzAirHive assigns
// labels from it and tracks health: a controller is alive if any
// packet arrived within STALE_AFTER_MS (two missed HELLOs + margin),
// stale until OFFLINE_AFTER_MS, then offline.
inline constexpr uint32_t HELLO_INTERVAL_MS = 5000;

// Controller power (fw 1.4.0). CPU clock in MHz (80 = lowest that
// ESP-NOW runs at; Arduino default 240). On battery with no Hive beacon
// for this long, an S3 controller deep-sleeps until a button press.
inline constexpr uint32_t CONTROLLER_CPU_MHZ = 80;
inline constexpr uint32_t NO_HIVE_SLEEP_MS = 10UL * 60UL * 1000UL;
// Asleep for no Hive (fw 1.6.0): wake this often, listen this long on
// the Hive's last channel and then on one rotating channel (fw 1.7.0),
// and give up timer wakes after this many (2 min x 120 = 4 h; then a
// button press only). Measured Dec 18 on an S3: 0.55 mA asleep, 1.3 s
// at ~98 mA per recheck, ~1.6 mA average.
inline constexpr uint32_t NO_HIVE_RECHECK_MS = 2UL * 60UL * 1000UL;
// Per channel: just over one beacon interval (BEACON_INTERVAL_MS).
inline constexpr uint32_t NO_HIVE_RECHECK_LISTEN_MS = 600;
inline constexpr uint16_t NO_HIVE_RECHECK_MAX = 120;
// Nap (Hive beacon flag, fw 1.7.0): after a button wake the controller
// ignores the nap flag this long and tells the Hive in its HELLOs, so
// the Hive can end the nap for everyone.
inline constexpr uint32_t NAP_WAKE_GRACE_MS = 60000;
// Radio rest (fw 1.9.0): with the Hive's BEACON_FLAG_REST, an idle
// controller turns its radio off and light-sleeps between beacons,
// waking REST_GUARD_US (+ its measured radio start time) before each
// grid beacon and listening up to REST_LISTEN_US after it. Arming is
// heard at the next beacon (<= BEACON_INTERVAL_MS); a press wakes it at
// once (GPIO) and is sent with its true age, like any press.
// REST_QUIET_MS: stay fully awake this long after a press, a game state
// change or boot. REST_MISS_MAX beacons missed in a row: listen
// continuously until the next grid beacon (resync).
// Dec 17 lab (light sleep, Wi-Fi off, 10 % listen): S3 13.5 mA,
// XIAO C3 9.0, C5 9.5, against ~95 / 80 / 83 mA listening all the time.
inline constexpr uint32_t REST_GUARD_US = 4000;
inline constexpr uint32_t REST_LISTEN_US = 25000;
inline constexpr uint32_t REST_MIN_SLEEP_US = 15000;
inline constexpr uint32_t REST_QUIET_MS = 5000;
inline constexpr uint8_t REST_MISS_MAX = 3;
// A computer's USB must be gone this long before radio rest starts.
inline constexpr uint32_t USB_GONE_MS = 2000;
// And this long after a start, for the computer to find the board (#51 and
// #52 rested within 15 s of a restart and never came back on USB).
inline constexpr uint32_t USB_BOOT_MS = 30000;
// Grid tracking (fw 1.9.3): a beacon later than the grid moves it by at
// most GRID_CREEP_US; more than GRID_JUMP_US off = a new grid.
inline constexpr uint32_t GRID_CREEP_US = 300;
inline constexpr uint32_t GRID_JUMP_US = 30000;
// fw 1.9.8: the beacon period on the controller's clock is tracked. From
// 1.9.10 only a beacon one period on and within GRID_LEARN_MAX_US of the
// prediction teaches it, by error / GRID_PERIOD_GAIN (at most
// GRID_PERIOD_STEP_US), within GRID_PERIOD_MAX_ADJ_US of 500 ms (kept
// under the wake lead, so an early beacon is still heard), and a resync
// starts it over at 500 ms.
inline constexpr int32_t GRID_PERIOD_GAIN = 4;
inline constexpr uint32_t GRID_PERIOD_STEP_US = 2000;
inline constexpr uint32_t GRID_LEARN_MAX_US = 20000;
inline constexpr uint32_t GRID_PERIOD_MAX_ADJ_US = 6000;
// fw 1.9.11: each step uses the EARLIEST of the last GRID_LEARN_N such
// errors, not the newest. A late beacon (Hive busy, channel busy) taught 1.9.10 a
// longer period, so the next on-time beacon came before the radio was
// up, on every unit at once: the fleet-wide miss bursts of Dec 25-26.
// Late beacons can't pull the minimum, and real clock drift shows in
// every beacon, so it still does. Each miss in a row also widens the
// next wake's early guard by REST_GUARD_US. Simulated (Dec 26, 3% of
// beacons start 2 late ones of 6-25 ms): misses 2.2% -> 0.5%, still
// stable to 6 ms/period of clock error.
inline constexpr uint8_t GRID_LEARN_N = 4;
// No beacon heard this long while the Hive still acknowledges our
// HELLOs (it is there, on our channel): the radio has stopped receiving.
// Restart instead of waiting NO_HIVE_SLEEP_MS (fw 1.9.1; #31 went deaf
// once on Dec 20 with radio rest and recovered only via no-Hive sleep).
inline constexpr uint32_t DEAF_RESTART_MS = 30000;
// Low battery (S3 and XIAO C5, fw 1.6.0): deep sleep once the cell stays
// under this for LOW_BATTERY_HOLD_MS while idle: before the S3 browns
// out (~3.1 V) and long before the cell's own cut-off (~2.5 V).
inline constexpr int LOW_BATTERY_MV = 3350;
inline constexpr uint32_t LOW_BATTERY_HOLD_MS = 60UL * 1000UL;
// Wake on charger (fw 1.9.5): a unit asleep for low battery (or a
// brownout on battery) wakes every LOW_BATTERY_RECHECK_MS, reads its
// cell with the radio off (~0.3 s), and only boots once it is on a
// charger: S3, 5V rail on USB; XIAO C3/C5, the cell at or above
// LOW_BATTERY_RESUME_MV (charging pulls it up; a resting flat cell
// only recovers to ~3.45 V). A button press still wakes it at once.
inline constexpr uint32_t LOW_BATTERY_RECHECK_MS = 15UL * 60UL * 1000UL;
inline constexpr int LOW_BATTERY_RESUME_MV = 3700;
// The Hive-lost LED turns to a red warning blink this long before sleep.
inline constexpr uint32_t SLEEP_WARN_MS = 60UL * 1000UL;
inline constexpr uint32_t STALE_AFTER_MS = 12000;
inline constexpr uint32_t OFFLINE_AFTER_MS = 30000;

// --- Press delivery -------------------------------------------------------
// A press is sent unicast to the Hive and retried until the radio
// reports it acknowledged, at most PRESS_MAX_ATTEMPTS sends, with a
// short random backoff between them. Then it is dropped and counted
// (HelloPacket.press_drops); the Hive sees the gap in seq.
inline constexpr uint8_t PRESS_MAX_ATTEMPTS = 6;
// From this attempt on, a press is sent at 1 Mbps whatever the Hive's
// press_rate: a controller at the edge of range still gets through.
inline constexpr uint8_t PRESS_FALLBACK_ATTEMPT = 2;
// Presses waiting to be sent per controller. 8 overflowed on a busy
// channel (Dec 7, 14 controllers); 32 rides out ~300 ms of backlog.
inline constexpr uint8_t PRESS_QUEUE_LEN = 32;
// Default press PHY rate (Mbps) for a Hive with nothing in NVS. Dec 7,
// 14 controllers: 1 Mbps lost 37 % at 1400 presses / s; 12, 18 and 24
// lost 0 up to 2800 / s, 6 lost 25 % there. 12 is the slowest clean
// one, so the most range margin. Range at show distance not tested yet.
inline constexpr uint8_t PRESS_RATE_DEFAULT_MBPS = 12;
inline constexpr uint32_t PRESS_SEND_TIMEOUT_MS = 50;  // no send callback
// An acknowledgement slower than this is counted as a slow send
// (HelloPacket.press_slow). The radio's own retries on a busy channel
// cause it; that time is not in age_us, so it is a fairness error.
// Measured Dec 4, 2026: ~8 % of sends on a channel shared with a
// strong home router, 0.4 % on a quieter one. Pick a quiet channel.
inline constexpr uint32_t PRESS_SLOW_US = 5000;
// Controllers log a "[slow]" line on USB for each press whose
// acknowledgement took longer than this, or failed: to find the rare
// 4-11 ms delays that flip close finishes (Dec 7, 10 ms ties: 2 wrong
// of 10 000). Only slow sends print, so normal presses cost nothing.
inline constexpr uint32_t PRESS_LOG_SLOW_US = 2000;
// Late-press correction (fw 0.8.0). About 1 % of sends wait 2-10 ms
// inside the radio after age_us is stamped, so the Hive places that
// press too late. Dec 7 bench: the Hive's error was the send's
// send->ack time minus the controller's usual ack time, +/- 0.3 ms,
// in 27 of 28 cases. So after a send slower than PRESS_FIX_MIN_US the
// controller sends a PressFixPacket with the extra time, and the Hive
// moves the press earlier if its window is still open.
inline constexpr uint32_t PRESS_FIX_MIN_US = 1500;
inline constexpr uint32_t PRESS_FIX_MAX_US = 15000;  // never move further
inline constexpr uint32_t ACK_BASE_INIT_US = 700;    // until measured
// BuzzAirHive waits this long after the last press of a tie round
// before scoring it, so a correction can still arrive.
inline constexpr uint32_t TIE_FIX_GRACE_MS = 5;
// --- Board selection -----------------------------------------------------
// BUZZAIR_S3 is defined by the *_s3 PlatformIO envs (see platformio.ini).
// Without it the build is for the C3 prototype board. Pins below are
// per-board; everything else (packets, fairness, beacon, telemetry)
// is identical on both boards.
// Production customer button is GPIO4 on BOTH boards (see README).
// The controller reads it OR-ed with the onboard BOOT button below,
// so BOOT still works for bench tests (fw 1.2.0).
#ifdef BUZZAIR_S3
// ESP32-S3 SuperMini HW-747 (ESP32-S3FH4R2).
// BOOT button = GPIO0, active-low. Press AFTER boot only — GPIO0 is
// a boot strapping pin; holding it at power-on enters download mode.
// Timestamp the press in the ISR (see controller).
inline constexpr uint8_t BUTTON_PIN = 0;
// WS2812 RGB LED = GPIO48, GRB pixel order (checked on the DWEII
// boards, Dec 5, 2026) — see controller/main.cpp.
inline constexpr uint8_t LED_PIN = 48;
inline constexpr bool LED_IS_WS2812 = true;
inline constexpr bool LED_ACTIVE_LOW = false;  // N/A for WS2812
inline constexpr uint8_t RAIL_SENSE_PIN = 3;   // half the 5V rail
// B+ to 5V rail drop on battery at ~100 mA. Dec 18, #32 on the AirMeter
// with the SS14 Schottky fitted (now on all home S3s): cell 3626 mV,
// reported 3464 with 250 -> true drop ~410 mV (fw 1.6.2).
inline constexpr int BATTERY_DIODE_DROP_MV = 410;
// A rail above this is USB; a "cell" below the minimum means no
// divider or nothing sensible to report.
inline constexpr int RAIL_USB_MIN_MV = 4500;
inline constexpr int BATTERY_MIN_MV = 2800;
#elif defined(BUZZAIR_C5)
// Seeed XIAO ESP32-C5 (test board, Dec 15, 2026; env controller_c5).
// BOOT button = GPIO28, active-low, a strapping pin like the C3's GPIO9:
// press AFTER boot only. User LED = GPIO27, taken as active-low like the
// C3's (to confirm on the board). No battery sense: reports not present.
inline constexpr uint8_t BUTTON_PIN = 28;
inline constexpr uint8_t LED_PIN = 27;
inline constexpr bool LED_IS_WS2812 = false;
inline constexpr bool LED_ACTIVE_LOW = true;
// Battery sense (Seeed wiki, fw 1.6.0): BAT through a 100k/100k
// divider and a load switch to GPIO6 (ADC_BAT); GPIO26 (ADC_CRL) high
// turns the switch on. The cell feeds the regulator directly, so this
// is the true cell voltage. USB can't be told apart: with USB in it
// reads the charger's ~4.2 V.
inline constexpr uint8_t BAT_SENSE_PIN = 6;
inline constexpr uint8_t BAT_SENSE_EN_PIN = 26;
inline constexpr int BATTERY_MIN_MV = 2800;
#else
// ESP32-C3 SuperMini HW-466AB.
// (The Seeed XIAO ESP32-C3 runs this build too: BOOT is GPIO9; it has
// no user LED, so GPIO8 lights nothing.)
// BOOT button = GPIO9, active-low. Press AFTER boot only —
// GPIO9 is a boot strapping pin; holding it at power-on enters
// download mode. Timestamp the press in the ISR (see controller).
inline constexpr uint8_t BUTTON_PIN = 9;
// Blue LED = GPIO8, active-low (LOW = on). NO RGB on this board.
inline constexpr uint8_t LED_PIN = 8;
inline constexpr bool LED_IS_WS2812 = false;
inline constexpr bool LED_ACTIVE_LOW = true;
// Battery sense, XIAO C3 only (fw 1.9.2): an added 2 x 220k (or
// 2 x 200k) divider from the BAT+ pad to D1 = GPIO3 (A1) to BAT-,
// optional 100 nF D1 to BAT-. The cell feeds the regulator directly,
// so this is the true cell (on USB, the charger's ~4.2 V). Without
// the divider the pin floats; the firmware detects that with the
// internal pull-down and reports no battery (C3 SuperMini too).
inline constexpr uint8_t BAT_SENSE_PIN = 3;
inline constexpr int BATTERY_MIN_MV = 2800;
// GPIO3 reading with the pull-down on, above which a divider is fitted.
inline constexpr uint32_t BAT_SENSE_FITTED_MIN_MV = 300;
#endif
// Production customer button (both boards): GPIO4 + GND, 2 wires
// from the existing button contacts. See README.
inline constexpr uint8_t CUSTOMER_BUTTON_PIN = 4;

#ifdef BUZZAIR_LED_STRIP
// The controller's own WS2812B strip (prototype, envs controller_*_leds;
// docs/controller-leds.md). Data on GPIO5 on both boards (XIAO C3: D3).
// Power switch, high = on: GPIO6 on the S3, GPIO10 (D10) on the XIAO C3,
// whose GPIO6 has a pull-up at reset that could turn the strip on.
#ifndef LED_STRIP_COUNT
#define LED_STRIP_COUNT 13  // what the wand cap case holds
#endif
inline constexpr uint8_t LED_STRIP_PIN = 5;
#ifdef BUZZAIR_S3
inline constexpr uint8_t LED_STRIP_POWER_PIN = 6;
#else
inline constexpr uint8_t LED_STRIP_POWER_PIN = 10;
#endif
// The strip runs from the cell, next to a board that itself peaks at a
// few hundred mA on radio sends: frames are dimmed to fit a calculated
// current (StripBudget in strip_look.h). Full: all pixels white at 255.
inline constexpr uint32_t LED_STRIP_MAX_MA = LED_STRIP_COUNT * 20;
inline constexpr uint32_t LED_STRIP_MID_MA = 160;  // under LED_STRIP_MID_MV
inline constexpr uint32_t LED_STRIP_LOW_MA = 80;   // under LED_STRIP_LOW_MV
inline constexpr uint32_t LED_STRIP_WARM_MA = 150;  // long-run average, for the cap's sake
inline constexpr int LED_STRIP_MID_MV = 3700;
inline constexpr int LED_STRIP_LOW_MV = 3500;
// Idle and Hive-lost blinks run for hours: at the onboard LED's own
// 40/255 rather than full.
inline constexpr uint8_t LED_STRIP_IDLE_LEVEL = 40;
inline constexpr uint32_t LED_STRIP_POWER_UP_MS = 2;
inline constexpr uint32_t LED_STRIP_FRAME_MS = 20;
inline constexpr uint32_t LED_STRIP_DEMO_HOLD_MS = 3000;
inline constexpr uint32_t LED_STRIP_DEMO_IDLE_MS = 10UL * 60UL * 1000UL;
#endif

// Battery. C3 SuperMini: none. XIAO C3: only with the added divider.
// S3 SuperMini (published schematic, to be confirmed on our boards):
// GPIO3 sits on a 100k + 100k divider from the 5V rail. The cell
// feeds that rail through a Schottky diode, so on battery the rail is
// the cell less the diode drop; on USB it is about 5 V and the cell
// cannot be read (reported as not present).
inline constexpr int16_t BATTERY_MV_NOT_PRESENT = -1;

// Debounce: ignore button edges closer than this after a press.
inline constexpr uint32_t DEBOUNCE_US = 20000;  // 20 ms
// And no second press this soon after one that counted: #52's extra counts
// came up to 176 ms later, its quickest real repeat 258 ms (Dec 28-29).
inline constexpr uint32_t PRESS_REPEAT_US = 200000;
// The contact opening this briefly after being closed this long is still
// the same hold. A real quick repeat had it open for 124 ms or more.
inline constexpr uint32_t PRESS_GAP_US = 100000;
inline constexpr uint32_t PRESS_HOLD_US = 150000;

// --- Game state ----------------------------------------------------------
// Controller-side round state, driven by Hive commands.
enum class GameState : uint8_t { IDLE = 0, ARMED = 1, LOCKED = 2 };

// LED blink patterns. C3: blue LED only, same patterns, no color.
// S3 (WS2812, placeholder mapping — per-state colors are
// game-configured in production, see controller/main.cpp):
//   slow blink = idle, blue; solid = armed, white;
//   fast blink = winner/locked, green; off = locked-out.
enum class LedPattern : uint8_t {
  OFF = 0,
  SOLID = 1,
  SLOW_BLINK = 2,  // ~1 Hz
  FAST_BLINK = 3   // ~5 Hz
};
