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
inline constexpr uint32_t FAIRNESS_WINDOW_MS = 15;
inline constexpr uint32_t FAIRNESS_WINDOW_US = FAIRNESS_WINDOW_MS * 1000UL;
// Host broadcasts a beacon this often on its ESP-NOW channel so
// controllers can find it (see packet.h PKT_BEACON).
inline constexpr uint32_t BEACON_INTERVAL_MS = 500;

// Firmware version, reported in every HELLO and in GET /api/v1/health.
// Bump on any behaviour change so the game system can tell a stale
// controller binary from a current one.
inline constexpr const char *AIRBUZZ_FW_VERSION = "0.2.0";

// --- Heartbeat / still-alive telemetry -----------------------------------
// Controllers send HELLO every HELLO_INTERVAL_MS. The host marks a
// controller alive if seen within STALE_AFTER_MS, stale up to
// OFFLINE_AFTER_MS, offline after that. A controller seen once must
// NOT stay "alive" forever — see GET /api/v1/health.
inline constexpr uint32_t HELLO_INTERVAL_MS = 5000;
inline constexpr uint32_t STALE_AFTER_MS = 15000;
inline constexpr uint32_t OFFLINE_AFTER_MS = 30000;
// BOOT button = GPIO9, active-low. Press AFTER boot only —
// GPIO9 is a boot strapping pin; holding it at power-on enters
// download mode. Timestamp the press in the ISR (see controller).
inline constexpr uint8_t BUTTON_PIN = 9;
// Blue LED = GPIO8, active-low (LOW = on). NO RGB on this board.
// S3 production board: WS2812 on GPIO48 — per-state colours are a
// game config concept for that board, not for this C3 prototype.
inline constexpr uint8_t LED_PIN = 8;
inline constexpr bool LED_ACTIVE_LOW = true;

// Battery — PRODUCTION S3 STUB ONLY. The C3 prototype is USB-powered
// and has no battery pads, so read_battery_mv() (controller) returns
// BATTERY_MV_NOT_PRESENT (-1) and the host reports battery_mv: null.
// Production S3 SuperMini: battery on B+/B-, read it via ADC (voltage
// divider on the board — check the HW-747 schematic for the pin and
// divider ratio) and return millivolts; do NOT fake a value on C3.
inline constexpr int16_t BATTERY_MV_NOT_PRESENT = -1;

// Debounce: ignore button edges closer than this after a press.
inline constexpr uint32_t DEBOUNCE_US = 20000;  // 20 ms

// --- Host-A <-> Host-B UART link (production, and host_single note) ------
// TX/RX crossed between the two host boards, common GND.
// Host-A TX (GPIO10) -> Host-B RX (GPIO20)
// Host-A RX (GPIO20) -> Host-B TX (GPIO10)
// 921600 baud, JSON lines, <1 ms transfer.
inline constexpr uint8_t HOST_UART_TX_PIN = 10;
inline constexpr uint8_t HOST_UART_RX_PIN = 20;
inline constexpr uint32_t HOST_UART_BAUD = 921600;

// --- Host-B Wi-Fi / API --------------------------------------------------
// CHANGE THESE before a real show. Fallback AP is used when STA fails.
inline constexpr const char *WIFI_SSID = "YOUR_VENUE_SSID";
inline constexpr const char *WIFI_PASSWORD = "YOUR_VENUE_PASSWORD";
inline constexpr const char *MDNS_NAME = "airbuzz-host";  // airbuzz-host.local
inline constexpr const char *AP_SSID_PREFIX = "AirBuzz-"; // + last 4 of MAC
inline constexpr const char *AP_PASSWORD = "airbuzz123";
// CHANGE THIS TOKEN before a real show. Clients send it as
// header: X-AirBuzz-Token: <token>
inline constexpr const char *API_TOKEN = "changeme";

// --- Game state ----------------------------------------------------------
// COLLECTING is the 15 ms fairness window: the first valid press has
// arrived, the host is collecting further presses, and no lock has
// been sent yet. Controllers stay ARMED (solid LED) until the window
// closes and the host broadcasts CMD_LOCK.
enum class GameState : uint8_t { IDLE = 0, ARMED = 1, LOCKED = 2, COLLECTING = 3 };

// LED blink patterns (C3 prototype, blue LED only).
// Solid = armed, fast blink = winner/locked, slow blink = idle,
// off = locked-out. Colours come later, on the S3.
enum class LedPattern : uint8_t {
  OFF = 0,
  SOLID = 1,
  SLOW_BLINK = 2,  // ~1 Hz
  FAST_BLINK = 3   // ~5 Hz
};
