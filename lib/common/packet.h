#pragma once
// AirBuzz — shared ESP-NOW packet formats. One place, all targets.
// Presses go unicast to AirBuzzHost (acknowledged, retried); everything
// else is broadcast on the ESP-NOW channel. Host -> controller game
// state travels in the beacon (no separate command packets since 0.6.0).
// Keep packets small (< 250 bytes, ESP-NOW v1 limit).

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <esp_wifi_types.h>

inline constexpr uint8_t PKT_PRESS = 1;
inline constexpr uint8_t PKT_HELLO = 2;
// 3 was PKT_COMMAND (fw <= 0.5.0); state is in the beacon now.
inline constexpr uint8_t PKT_BEACON = 4;
inline constexpr uint8_t PKT_TEST = 5;
inline constexpr uint8_t PKT_PRESS_FIX = 6;  // fw 0.8.0, see PressFixPacket

// Game state carried in the beacon (BeaconPacket.cmd).
inline constexpr uint8_t CMD_ARM = 1;    // macs[] = eligible (0 = all)
inline constexpr uint8_t CMD_RESET = 2;  // IDLE
inline constexpr uint8_t CMD_LOCK = 3;   // macs[0] = winner (if any)
inline constexpr uint8_t STATE_MAX_MACS = 20;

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

// Controller -> Host, unicast, right after a press whose send took
// longer than usual (PRESS_FIX_MIN_US in config.h): the radio held it
// for extra_us after age_us was stamped, so the press really happened
// extra_us earlier than the host placed it. The host moves that press
// (boot_id + seq) earlier if its fairness window is still open.
// Older hosts ignore it; older controllers never send it.
struct PressFixPacket {
  uint8_t type;  // PKT_PRESS_FIX
  uint8_t mac[6];
  uint16_t boot_id;
  uint32_t seq;
  uint32_t extra_us;
} __attribute__((packed));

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
  // fw 0.9.0+. Older controllers send a shorter HELLO that ends before
  // these; BuzzAirHost accepts both (HELLO_V1_SIZE) and reports them
  // as null.
  int16_t temp_c10;      // chip temperature, 0.1 degC; TEMP_NOT_PRESENT = none
  uint8_t reset_reason;  // esp_reset_reason_t of this boot
} __attribute__((packed));
// Shortest HELLO BuzzAirHost accepts: controllers before fw 0.9.0.
inline constexpr size_t HELLO_V1_SIZE = offsetof(HelloPacket, temp_c10);
inline constexpr int16_t TEMP_NOT_PRESENT = INT16_MIN;
inline constexpr uint8_t RESET_REASON_NOT_PRESENT = 0xFF;

// Host -> Controllers, broadcast every BEACON_INTERVAL_MS on the host's
// ESP-NOW channel, and at once (3x, 20 ms apart) whenever the game
// state changes. It carries:
// - the channel, so controllers find the host at boot / after a move;
// - the host's MAC (frame source), for unicast presses;
// - flags (BEACON_FLAG_FORWARD_ALL);
// - the current game state. state_seq changes on every state change;
//   a controller applies the state whenever state_seq differs from
//   the last one it applied. So a controller that missed the change,
//   or rebooted mid-round, corrects itself from the next beacon
//   (<= 500 ms). The host starts state_seq at a random value, so a
//   host reboot is also seen as a change.
// Packet layout v3 (fw 0.6.0): state appended; controllers reject
// shorter beacons — reflash all nodes together.
// v4 (fw 0.7.0): press_rate appended. Older controllers accept the
// longer beacon and ignore it; 0.7.0 controllers accept a v3 beacon
// (no press_rate = 1 Mbps).
struct BeaconPacket {
  uint8_t type;  // PKT_BEACON
  uint8_t channel;  // the channel this beacon was sent on
  uint16_t round_id;
  uint8_t flags;  // BEACON_FLAG_*
  uint16_t state_seq;
  uint8_t cmd;        // CMD_ARM / CMD_RESET / CMD_LOCK
  uint8_t mac_count;  // ARM: eligible (0 = all); LOCK: winner in macs[0]
  uint8_t macs[STATE_MAX_MACS][6];
  uint8_t press_rate;  // Mbps for unicast presses (0 = 1); see espnow_rate
} __attribute__((packed));
inline constexpr int BEACON_V3_LEN = (int)offsetof(BeaconPacket, press_rate);

// ESP-NOW PHY rate for presses. The default (1 Mbps, 802.11b) has the
// longest range but ~1 ms of airtime per press; with 14 controllers
// the channel saturated at ~700 presses / s (Dec 7). OFDM rates cut
// the airtime several times at some cost in range. Beacons and HELLOs
// stay at 1 Mbps, so every controller keeps hearing the host.
// Returns false for an unsupported value.
inline bool espnow_rate(uint8_t mbps, wifi_phy_mode_t &mode, wifi_phy_rate_t &rate) {
  mode = WIFI_PHY_MODE_11G;
  switch (mbps) {
    case 0:
    case 1:  mode = WIFI_PHY_MODE_11B; rate = WIFI_PHY_RATE_1M_L; return true;
    case 2:  mode = WIFI_PHY_MODE_11B; rate = WIFI_PHY_RATE_2M_S; return true;
    case 11: mode = WIFI_PHY_MODE_11B; rate = WIFI_PHY_RATE_11M_S; return true;
    case 6:  rate = WIFI_PHY_RATE_6M; return true;
    case 9:  rate = WIFI_PHY_RATE_9M; return true;
    case 12: rate = WIFI_PHY_RATE_12M; return true;
    case 18: rate = WIFI_PHY_RATE_18M; return true;
    case 24: rate = WIFI_PHY_RATE_24M; return true;
    case 36: rate = WIFI_PHY_RATE_36M; return true;
    case 48: rate = WIFI_PHY_RATE_48M; return true;
    case 54: rate = WIFI_PHY_RATE_54M; return true;
  }
  return false;
}

// Host is a Buzz Pico replacement (AirBuzzHost): controllers send EVERY
// press, in any state. The Pi's judge decides early / locked / clock
// vote, exactly as with the wired Pico. The game state only drives
// the controller LEDs.
inline constexpr uint8_t BEACON_FLAG_FORWARD_ALL = 0x01;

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
