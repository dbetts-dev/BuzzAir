#pragma once
// AirBuzz — shared ESP-NOW packet formats. One place, all targets.
// Presses go unicast to AirBuzzHost (acknowledged, retried); everything
// else is broadcast on the ESP-NOW channel.
// Keep packets small (< 250 bytes, ESP-NOW v1 limit).

#include <stdint.h>
#include <string.h>

inline constexpr uint8_t PKT_PRESS = 1;
inline constexpr uint8_t PKT_HELLO = 2;
inline constexpr uint8_t PKT_COMMAND = 3;
inline constexpr uint8_t PKT_BEACON = 4;
inline constexpr uint8_t PKT_TEST = 5;

inline constexpr uint8_t CMD_ARM = 1;
inline constexpr uint8_t CMD_RESET = 2;  // back to IDLE
inline constexpr uint8_t CMD_LOCK = 3;   // force lock (no winner)
inline constexpr uint8_t CMD_UNLOCK = 4; // LOCKED -> ARMED, same round;
                                         // macs[] = controllers sitting out

// Controller -> Host. Unicast to the host's MAC (learned from its
// beacon), so the radio acknowledges it and the controller retries
// until it is acknowledged (see controller pump_tx). Broadcast only
// until the first beacon is heard.
// ts_us is micros() captured in the button ISR, on the CONTROLLER's
// clock (time since that controller booted). Controller clocks are
// not synchronised, so the host must NOT compare ts_us across
// controllers. Instead the controller sends age_us = micros() at send
// - ts_us (how long ago the press happened, on its own clock), and
// the host computes press time = host micros() at receive - age_us,
// putting every press on the host's single clock. Airtime is
// sub-millisecond and near-constant, so it cancels out in ranking.
// age_us is re-stamped on every retry, so a retried press keeps its
// place; only the radio's own retries inside one attempt are unseen.
// seq is per boot (boot_id): the host drops repeats (seq already seen)
// and counts gaps (presses that never arrived).
// Packet layout v4 (fw 0.5.0): boot_id, attempt, flags, test_round
// appended. Hosts reject shorter press packets — reflash all nodes
// together.
struct PressPacket {
  uint8_t type;       // PKT_PRESS
  uint8_t mac[6];
  uint32_t seq;       // increments per press on this controller
  uint32_t ts_us;     // micros() at the interrupt (controller clock)
  uint16_t round_id;
  uint32_t age_us;    // micros() at send - ts_us (controller clock)
  uint16_t boot_id;   // random per controller boot
  uint8_t attempt;    // 0 = first send, 1.. = retries
  uint8_t flags;      // PRESS_FLAG_*
  uint16_t test_round;  // test presses: test id (soak) or round (tie)
} __attribute__((packed));
inline constexpr uint8_t PRESS_FLAG_TEST = 0x01;  // synthetic, test mode

// Controller -> Host, on boot and every HELLO_INTERVAL_MS (5 s).
// battery_mv: millivolts, or BATTERY_MV_NOT_PRESENT (-1) when the
// board has no battery telemetry (C3 USB prototype — never faked).
// Packet layout v3 (fw 0.5.0): boot_id and transmit counters appended.
struct HelloPacket {
  uint8_t type;  // PKT_HELLO
  uint8_t mac[6];
  uint16_t round_id;  // last round this controller saw (0 = none)
  uint32_t hello_seq;  // increments per HELLO (gaps = missed hellos)
  uint32_t uptime_ms;  // millis() on the controller
  uint32_t press_count;  // presses queued for sending (= last press seq)
  uint8_t channel;  // ESP-NOW channel the controller is actually on
  int16_t battery_mv;  // -1 = no battery telemetry on this board
  char fw_version[8];  // e.g. "0.5.0", NUL-terminated
  uint16_t boot_id;  // same as in PressPacket
  uint32_t press_retries;  // press sends that needed a retry
  uint32_t press_drops;    // presses given up after PRESS_MAX_ATTEMPTS
  uint32_t press_slow;     // acks slower than PRESS_SLOW_US (busy channel)
} __attribute__((packed));

// Host -> Controllers, broadcast every ~500 ms on the host's ESP-NOW
// channel. Lets controllers find the host's channel at boot without
// a manual config change (see controller channel scan), and gives
// them the host's MAC for unicast presses. AirBuzzHost has no Wi-Fi.
struct BeaconPacket {
  uint8_t type;  // PKT_BEACON
  uint8_t channel;  // the channel this beacon was sent on
  uint16_t round_id;
  uint8_t flags;  // BEACON_FLAG_*; added fw 0.4.0 (older hosts send
                  // 4 bytes — read flags only when len > 4)
} __attribute__((packed));
inline constexpr int BEACON_PACKET_V1_LEN = 4;

// Host is a Buzz Pico replacement (AirBuzzHost): controllers send EVERY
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

// Host -> Controllers. Broadcast. Test mode: synthetic presses so the
// radio and the ranking can be measured without anyone pressing.
// SOAK: every listed controller (mac_count 0 = all) sends `count` test
//   presses, interval_ms apart on average (randomised so controllers
//   collide like real players). test_id tags them.
// TIE: controller k in macs[] fires a test press k * spacing_us after
//   it hears this packet (the same broadcast frame reaches every
//   controller at once). The host checks it ranks them in list order.
// STOP: cancel any test.
inline constexpr uint8_t TEST_STOP = 0;
inline constexpr uint8_t TEST_SOAK = 1;
inline constexpr uint8_t TEST_TIE = 2;
inline constexpr uint8_t TEST_MAX_MACS = 20;
struct TestPacket {
  uint8_t type;  // PKT_TEST
  uint8_t mode;  // TEST_*
  uint16_t test_round;  // SOAK: test id; TIE: round number
  uint16_t count;       // SOAK only
  uint16_t interval_ms; // SOAK only
  uint32_t spacing_us;  // TIE only
  uint8_t mac_count;
  uint8_t macs[TEST_MAX_MACS][6];
} __attribute__((packed));

inline void mac_to_str(const uint8_t mac[6], char *out, size_t out_len) {
  snprintf(out, out_len, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1],
           mac[2], mac[3], mac[4], mac[5]);
}

inline bool mac_equal(const uint8_t a[6], const uint8_t b[6]) {
  return memcmp(a, b, 6) == 0;
}
