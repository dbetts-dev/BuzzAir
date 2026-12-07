#pragma once
// AirBuzz — shared configuration. One place, all targets.
// Edit here, rebuild all envs, reflash.

#include <stdint.h>

// --- Radio ---------------------------------------------------------------
// Default ESP-NOW channel. AirBuzzHost has no Wi-Fi; its channel can be
// changed at runtime ({"airbuzz":"set_channel"}, stored in NVS).
// Controllers do NOT need a manual channel change: they scan for the
// host's beacon at boot and whenever beacons stop (see controller).
inline constexpr uint8_t ESPNOW_CHANNEL = 6;
// Bench override: build with -DAIRBUZZ_FAIRNESS_WINDOW_MS=1000 to test
// ranking with presses made by hand in a known order.
#ifndef AIRBUZZ_FAIRNESS_WINDOW_MS
#define AIRBUZZ_FAIRNESS_WINDOW_MS 15
#endif
inline constexpr uint32_t FAIRNESS_WINDOW_MS = AIRBUZZ_FAIRNESS_WINDOW_MS;
inline constexpr uint32_t FAIRNESS_WINDOW_US = FAIRNESS_WINDOW_MS * 1000UL;
// Host broadcasts a beacon this often on its ESP-NOW channel so
// controllers can find it and follow the game state (packet.h
// BeaconPacket).
inline constexpr uint32_t BEACON_INTERVAL_MS = 500;
// Controller re-scans for the host after this long without a beacon
// (host moved channel, rebooted, or out of range).
inline constexpr uint32_t BEACON_LOST_MS = 3000;

// Firmware version, reported in every HELLO and in AirBuzzHost's boot
// line. Bump on any behaviour change so a stale binary is obvious.
inline constexpr const char *AIRBUZZ_FW_VERSION = "0.8.0";

// --- Heartbeat -----------------------------------------------------------
// Controllers send HELLO every HELLO_INTERVAL_MS. AirBuzzHost assigns
// labels from it and tracks health: a controller is alive if any
// packet arrived within STALE_AFTER_MS (two missed HELLOs + margin),
// stale until OFFLINE_AFTER_MS, then offline.
inline constexpr uint32_t HELLO_INTERVAL_MS = 5000;
inline constexpr uint32_t STALE_AFTER_MS = 12000;
inline constexpr uint32_t OFFLINE_AFTER_MS = 30000;

// --- Press delivery -------------------------------------------------------
// A press is sent unicast to the host and retried until the radio
// reports it acknowledged, at most PRESS_MAX_ATTEMPTS sends, with a
// short random backoff between them. Then it is dropped and counted
// (HelloPacket.press_drops); the host sees the gap in seq.
inline constexpr uint8_t PRESS_MAX_ATTEMPTS = 6;
// From this attempt on, a press is sent at 1 Mbps whatever the host's
// press_rate: a controller at the edge of range still gets through.
inline constexpr uint8_t PRESS_FALLBACK_ATTEMPT = 2;
// Presses waiting to be sent per controller. 8 overflowed on a busy
// channel (Dec 7, 14 controllers); 32 rides out ~300 ms of backlog.
inline constexpr uint8_t PRESS_QUEUE_LEN = 32;
// Default press PHY rate (Mbps) for a host with nothing in NVS. Dec 7,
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
// inside the radio after age_us is stamped, so the host places that
// press too late. Dec 7 bench: the host's error was the send's
// send->ack time minus the controller's usual ack time, +/- 0.3 ms,
// in 27 of 28 cases. So after a send slower than PRESS_FIX_MIN_US the
// controller sends a PressFixPacket with the extra time, and the host
// moves the press earlier if its window is still open.
inline constexpr uint32_t PRESS_FIX_MIN_US = 1500;
inline constexpr uint32_t PRESS_FIX_MAX_US = 15000;  // never move further
inline constexpr uint32_t ACK_BASE_INIT_US = 700;    // until measured
// BuzzAirHost waits this long after the last press of a tie round
// before scoring it, so a correction can still arrive.
inline constexpr uint32_t TIE_FIX_GRACE_MS = 5;
// --- Board selection -----------------------------------------------------
// AIRBUZZ_S3 is defined by the *_s3 PlatformIO envs (see platformio.ini).
// Without it the build is for the C3 prototype board. Pins below are
// per-board; everything else (packets, fairness, beacon, telemetry)
// is identical on both boards.
// Production customer button is GPIO4 on BOTH boards (see README) —
// the onboard BOOT button below is bench-test only, on both boards.
#ifdef AIRBUZZ_S3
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
#else
// ESP32-C3 SuperMini HW-466AB.
// BOOT button = GPIO9, active-low. Press AFTER boot only —
// GPIO9 is a boot strapping pin; holding it at power-on enters
// download mode. Timestamp the press in the ISR (see controller).
inline constexpr uint8_t BUTTON_PIN = 9;
// Blue LED = GPIO8, active-low (LOW = on). NO RGB on this board.
inline constexpr uint8_t LED_PIN = 8;
inline constexpr bool LED_IS_WS2812 = false;
inline constexpr bool LED_ACTIVE_LOW = true;
#endif
// Production customer button (both boards): GPIO4 + GND, 2 wires
// from the existing button contacts. See README.
inline constexpr uint8_t CUSTOMER_BUTTON_PIN = 4;

// Battery — STUB on both boards for now, returning
// BATTERY_MV_NOT_PRESENT (-1); the host reports battery_mv: null.
// C3: USB-powered, no battery pads — nothing to read, never faked.
// S3 HW-747: B+/B- pads + TP4054 charger exist, but no reliable
// HW-747 schematic / battery-sense ADC pin or divider ratio was
// found (web search Dec 3, 2026 — sellers publish no schematic,
// and the pinout guides say "verify before use"). TODO before
// relying on battery_mv on S3: on the actual board, measure the
// BAT node with a multimeter, check whether any GPIO is tied to a
// divider, and if there is none, add an external divider
// (e.g. 100k + 100k, BAT -> ADC1 GPIO1) and implement
// read_battery_mv() in src/controller/main.cpp with that pin/ratio.
// Do NOT guess a pin and ship it — a wrong ADC pin reads 0 V.
inline constexpr int16_t BATTERY_MV_NOT_PRESENT = -1;

// Debounce: ignore button edges closer than this after a press.
inline constexpr uint32_t DEBOUNCE_US = 20000;  // 20 ms

// --- Game state ----------------------------------------------------------
// Controller-side round state, driven by host commands.
enum class GameState : uint8_t { IDLE = 0, ARMED = 1, LOCKED = 2 };

// LED blink patterns. C3: blue LED only, same patterns, no colour.
// S3 (WS2812, placeholder mapping — per-state colours are
// game-configured in production, see controller/main.cpp):
//   slow blink = idle, blue; solid = armed, white;
//   fast blink = winner/locked, green; off = locked-out.
enum class LedPattern : uint8_t {
  OFF = 0,
  SOLID = 1,
  SLOW_BLINK = 2,  // ~1 Hz
  FAST_BLINK = 3   // ~5 Hz
};
