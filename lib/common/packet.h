#pragma once
// AirBuzz — shared ESP-NOW packet formats. One place, all targets.
// All packets are broadcast on the fixed ESP-NOW channel.
// Keep packets small (< 250 bytes, ESP-NOW v1 limit).

#include <stdint.h>
#include <string.h>

inline constexpr uint8_t PKT_PRESS = 1;
inline constexpr uint8_t PKT_HELLO = 2;
inline constexpr uint8_t PKT_COMMAND = 3;
inline constexpr uint8_t PKT_BEACON = 4;

inline constexpr uint8_t CMD_ARM = 1;
inline constexpr uint8_t CMD_RESET = 2;  // back to IDLE
inline constexpr uint8_t CMD_LOCK = 3;   // force lock (no winner)
inline constexpr uint8_t CMD_UNLOCK = 4; // LOCKED -> ARMED, same round;
                                         // macs[] = controllers sitting out

// Controller -> Host. Sent by broadcast.
// ts_us is micros() captured in the button ISR, on the CONTROLLER's
// clock (time since that controller booted). Controller clocks are
// not synchronised, so the host must NOT compare ts_us across
// controllers. Instead the controller sends age_us = micros() at send
// - ts_us (how long ago the press happened, on its own clock), and
// the host computes press time = host micros() at receive - age_us,
// putting every press on the host's single clock. Airtime is
// sub-millisecond and near-constant, so it cancels out in ranking.
// Packet layout v3 (fw 0.3.0): age_us appended. Hosts reject shorter
// (v2) press packets — reflash all nodes together.
struct PressPacket {
  uint8_t type;       // PKT_PRESS
  uint8_t mac[6];
  uint32_t seq;       // increments per press on this controller
  uint32_t ts_us;     // micros() at the interrupt (controller clock)
  uint16_t round_id;
  uint32_t age_us;    // micros() at send - ts_us (controller clock)
} __attribute__((packed));

// Controller -> Host, on boot and every HELLO_INTERVAL_MS (5 s).
// Packet layout v2 (fw 0.2.0): the first 9 bytes (type, mac, round_id)
// are unchanged from v1, so an old host can still read the MAC; the
// new telemetry fields are appended. All controllers + host must be
// reflashed together — a v1 host will not see the new fields.
// battery_mv: millivolts, or BATTERY_MV_NOT_PRESENT (-1) when the
// board has no battery telemetry (C3 USB prototype — never faked).
struct HelloPacket {
  uint8_t type;  // PKT_HELLO
  uint8_t mac[6];
  uint16_t round_id;  // last round this controller saw (0 = none)
  uint32_t hello_seq;  // increments per HELLO (gaps = missed hellos)
  uint32_t uptime_ms;  // millis() on the controller
  uint32_t press_count;  // total presses sent by this controller
  uint8_t channel;  // ESP-NOW channel the controller is actually on
  int16_t battery_mv;  // -1 = no battery telemetry on this board
  char fw_version[8];  // e.g. "0.2.0", NUL-terminated
} __attribute__((packed));

// Host -> Controllers, broadcast every ~500 ms on the host's ESP-NOW
// channel. Lets controllers find the host's channel at boot without
// a manual config change (see controller channel scan). The host's
// channel is its Wi-Fi channel when it is a STA (host_single), or
// ESPNOW_CHANNEL when it has no Wi-Fi (Host-A) or is in AP mode.
struct BeaconPacket {
  uint8_t type;  // PKT_BEACON
  uint8_t channel;  // the channel this beacon was sent on
  uint16_t round_id;
  uint8_t flags;  // BEACON_FLAG_*; added fw 0.4.0 (older hosts send
                  // 4 bytes — read flags only when len > 4)
} __attribute__((packed));
inline constexpr int BEACON_PACKET_V1_LEN = 4;

// Host is a Buzz Pico replacement (host_pico): controllers send EVERY
// press, in any state. The Pi's judge decides early / locked / clock
// vote, exactly as with the wired Pico. Sent in every beacon, so a
// controller that boots or misses a command converges within 500 ms.
inline constexpr uint8_t BEACON_FLAG_FORWARD_ALL = 0x01;

// Host -> Controllers. Broadcast.
// mac_count == 0 means "all controllers". Otherwise only the listed
// MACs are armed for this round (individual arming, game-configured).
// Production can expand the list; 8 is enough for the 2-controller
// prototype and keeps the packet well under 250 bytes.
struct CommandPacket {
  uint8_t type;  // PKT_COMMAND
  uint8_t cmd;   // CMD_ARM / CMD_RESET / CMD_LOCK / CMD_UNLOCK
  uint16_t round_id;
  uint8_t mac_count;  // 0 = all
  uint8_t macs[8][6];
} __attribute__((packed));

inline void mac_to_str(const uint8_t mac[6], char *out, size_t out_len) {
  snprintf(out, out_len, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1],
           mac[2], mac[3], mac[4], mac[5]);
}

inline bool mac_equal(const uint8_t a[6], const uint8_t b[6]) {
  return memcmp(a, b, 6) == 0;
}
