#pragma once
// AirBuzz — shared configuration. One place, all targets.
// Edit here, rebuild all four envs, reflash.

#include <stdint.h>

// --- Radio ---------------------------------------------------------------
// Default ESP-NOW channel. All nodes + host must be on the SAME channel
// (ESP-NOW and Wi-Fi share one radio). Channel 6 is the default.
// host_single may end up on the venue AP's channel instead — see
// "Channel discovery" below. Controllers do NOT need a manual channel
// change: they scan for the host's beacon at boot (see controller).
inline constexpr uint8_t ESPNOW_CHANNEL = 6;  // default, all nodes + host
// Bench override: build with -DAIRBUZZ_FAIRNESS_WINDOW_MS=1000 to test
// ranking with presses made by hand in a known order.
#ifndef AIRBUZZ_FAIRNESS_WINDOW_MS
#define AIRBUZZ_FAIRNESS_WINDOW_MS 15
#endif
inline constexpr uint32_t FAIRNESS_WINDOW_MS = AIRBUZZ_FAIRNESS_WINDOW_MS;
inline constexpr uint32_t FAIRNESS_WINDOW_US = FAIRNESS_WINDOW_MS * 1000UL;
// Host broadcasts a beacon this often on its ESP-NOW channel so
// controllers can find it (see packet.h PKT_BEACON).
inline constexpr uint32_t BEACON_INTERVAL_MS = 500;

// Firmware version, reported in every HELLO and in GET /api/v1/health.
// Bump on any behaviour change so the game system can tell a stale
// controller binary from a current one.
inline constexpr const char *AIRBUZZ_FW_VERSION = "0.3.0";

// --- Heartbeat / still-alive telemetry -----------------------------------
// Controllers send HELLO every HELLO_INTERVAL_MS. The host marks a
// controller alive if seen within STALE_AFTER_MS, stale up to
// OFFLINE_AFTER_MS, offline after that. A controller seen once must
// NOT stay "alive" forever — see GET /api/v1/health.
inline constexpr uint32_t HELLO_INTERVAL_MS = 5000;
inline constexpr uint32_t STALE_AFTER_MS = 15000;
inline constexpr uint32_t OFFLINE_AFTER_MS = 30000;
// --- Board selection -----------------------------------------------------
// AIRBUZZ_S3 is defined by the *_s3 PlatformIO envs (see platformio.ini).
// Without it the build is for the C3 prototype board. Pins below are
// per-board; everything else (packets, fairness, beacon, telemetry,
// REST/WS API) is identical on both boards.
// Production customer button is GPIO4 on BOTH boards (see README §9) —
// the onboard BOOT button below is bench-test only, on both boards.
#ifdef AIRBUZZ_S3
// ESP32-S3 SuperMini HW-747 (ESP32-S3FH4R2).
// BOOT button = GPIO0, active-low. Press AFTER boot only — GPIO0 is
// a boot strapping pin; holding it at power-on enters download mode.
// Timestamp the press in the ISR (see controller).
inline constexpr uint8_t BUTTON_PIN = 0;
// WS2812 RGB LED = GPIO48. HW-747 V0.0.2 uses RGB pixel order, NOT
// the usual GRB (CircuitPython board page for the generic S3
// SuperMini) — see controller/main.cpp. If the winner LED shows red
// instead of green on your board, your variant is GRB: change
// NEO_RGB to NEO_GRB there and reflash.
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
// from the existing button contacts. See README §9.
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

// --- Host-A <-> Host-B UART link (production, and host_single note) ------
// TX/RX crossed between the two host boards, common GND.
// 921600 baud, JSON lines, <1 ms transfer.
// C3: Host-A TX (GPIO10) -> Host-B RX (GPIO20);
//     Host-A RX (GPIO20) -> Host-B TX (GPIO10).
// S3: GPIO19/20 are the native-USB D-/D+ pins, so GPIO20 cannot be
// the UART RX. S3 uses RX GPIO11 instead (TX stays GPIO10):
//     Host-A TX (GPIO10) -> Host-B RX (GPIO11);
//     Host-A RX (GPIO11) -> Host-B TX (GPIO10).
#ifdef AIRBUZZ_S3
inline constexpr uint8_t HOST_UART_TX_PIN = 10;
inline constexpr uint8_t HOST_UART_RX_PIN = 11;
#else
inline constexpr uint8_t HOST_UART_TX_PIN = 10;
inline constexpr uint8_t HOST_UART_RX_PIN = 20;
#endif
inline constexpr uint32_t HOST_UART_BAUD = 921600;

// --- Host-B Wi-Fi / API --------------------------------------------------
// Secrets live in lib/common/secrets.h, which is gitignored. Copy
// secrets.example.h to secrets.h and fill in real values; never commit
// them. Without secrets.h the placeholders below are used (STA fails ->
// AP fallback with the default AP password, token "changeme") — fine
// for a bench build, NOT for a real show.
#if __has_include("secrets.h")
#include "secrets.h"
#endif
#ifndef AIRBUZZ_WIFI_SSID
#define AIRBUZZ_WIFI_SSID "YOUR_VENUE_SSID"
#endif
#ifndef AIRBUZZ_WIFI_PASSWORD
#define AIRBUZZ_WIFI_PASSWORD "YOUR_VENUE_PASSWORD"
#endif
#ifndef AIRBUZZ_AP_PASSWORD
#define AIRBUZZ_AP_PASSWORD "airbuzz123"
#endif
#ifndef AIRBUZZ_API_TOKEN
#define AIRBUZZ_API_TOKEN "changeme"
#endif
inline constexpr const char *WIFI_SSID = AIRBUZZ_WIFI_SSID;
inline constexpr const char *WIFI_PASSWORD = AIRBUZZ_WIFI_PASSWORD;
inline constexpr const char *MDNS_NAME = "airbuzz-host";  // airbuzz-host.local
inline constexpr const char *AP_SSID_PREFIX = "AirBuzz-"; // + last 4 of MAC
// WPA2 needs 8-63 characters, or softAP() fails.
inline constexpr const char *AP_PASSWORD = AIRBUZZ_AP_PASSWORD;
// Clients send it as header: X-AirBuzz-Token: <token>
inline constexpr const char *API_TOKEN = AIRBUZZ_API_TOKEN;

// --- Game state ----------------------------------------------------------
// COLLECTING is the 15 ms fairness window: the first valid press has
// arrived, the host is collecting further presses, and no lock has
// been sent yet. Controllers stay ARMED (solid LED) until the window
// closes and the host broadcasts CMD_LOCK.
enum class GameState : uint8_t { IDLE = 0, ARMED = 1, LOCKED = 2, COLLECTING = 3 };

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
