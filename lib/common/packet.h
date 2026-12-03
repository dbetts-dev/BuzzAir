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
inline constexpr uint8_t CMD_UNLOCK = 4; // LOCKED -> ARMED, same round

// Controller -> Host. Sent by broadcast.
// ts_us is micros() captured in the button ISR — the fairness
// timestamp. Host compares ts_us values, not arrival times.
struct PressPacket {
  uint8_t type;       // PKT_PRESS
  uint8_t mac[6];
  uint32_t seq;       // increments per press on this controller
  uint32_t ts_us;     // micros() at the interrupt
  uint16_t round_id;
} __attribute__((packed));

// Controller -> Host, on boot and every 5 s. Lets the host learn MACs.
struct HelloPacket {
  uint8_t type;  // PKT_HELLO
  uint8_t mac[6];
  uint16_t round_id;  // last round this controller saw (0 = none)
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
} __attribute__((packed));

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
