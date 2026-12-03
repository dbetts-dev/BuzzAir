// AirBuzz Host-A — dedicated ESP-NOW arbiter (PRODUCTION host).
// No Wi-Fi STA/AP, no HTTP, no WebSocket. One job: receive presses,
// run the Secure/Fair state machine, and report the lock over UART
// to Host-B as JSON lines. Keeping the radio free of Wi-Fi is what
// keeps ESP-NOW at 1–3 ms — a single shared radio can stall 20–50 ms
// on Wi-Fi scan / DHCP / reconnect, which breaks the 15 ms window.
//
// UART to Host-B: TX GPIO10 -> Host-B RX GPIO20, RX GPIO20 <- Host-B
// TX GPIO10, common GND, 921600 baud, JSON lines, <1 ms.
//   Host-B -> Host-A: {"type":"arm","round_id":12,"arm_set":["AA:..",...]}
//                     {"type":"reset"} {"type":"lock"} {"type":"unlock"}
//   Host-A -> Host-B: {"type":"lock","round_id":12,"winner":"AA:..",
//                      "presses":[{"mac":"..","delta_ms":0,"rank":1}, ...]}
//                     {"type":"hello","mac":".."}  (controller hello)
//                     {"type":"press_ignored","mac":"..","reason":"not_armed"}
//
// For the bench prototype, see src/host_single/main.cpp instead —
// it combines this file's arbitration with Host-B's API on one board.
// Host-A and Host-B are kept as separate targets so the split is a
// flash choice, not a rewrite.

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <ArduinoJson.h>

#include "config.h"
#include "packet.h"

static GameState game_state = GameState::IDLE;
static uint16_t current_round = 0;
static uint32_t arm_started_ms = 0;

// First valid press in a round. Subsequent presses in the window
// are ranked by (ts_us - winner_ts_us), using signed 32-bit diffs
// so micros() wrap is handled.
struct RankedPress {
  uint8_t mac[6];
  uint32_t ts_us;
  int32_t delta_ms;  // 0 for the winner
};
static RankedPress ranked[16];
static uint8_t ranked_count = 0;
static uint8_t winner_mac[6] = {0};
static bool winner_set = false;
static bool lock_sent = false;
static uint32_t window_ends_ms = 0;

// Armed MACs for this round. Empty list (count 0) = all armed.
static uint8_t armed_macs[16][6];
static uint8_t armed_count = 0;

static bool is_armed_mac(const uint8_t mac[6]) {
  if (armed_count == 0) return true;
  for (uint8_t i = 0; i < armed_count; i++) {
    if (mac_equal(armed_macs[i], mac)) return true;
  }
  return false;
}

static void uart_send_lock() {
  JsonDocument doc;
  doc["type"] = "lock";
  doc["round_id"] = current_round;
  char mac_str[18];
  mac_to_str(winner_mac, mac_str, sizeof(mac_str));
  doc["winner"] = mac_str;
  JsonArray presses = doc["presses"].to<JsonArray>();
  for (uint8_t i = 0; i < ranked_count; i++) {
    JsonObject p = presses.add<JsonObject>();
    char m[18];
    mac_to_str(ranked[i].mac, m, sizeof(m));
    p["mac"] = m;
    p["delta_ms"] = ranked[i].delta_ms;
    p["rank"] = i + 1;
  }
  serializeJson(doc, Serial1);
  Serial1.println();
  Serial.printf("[host-a] lock sent, winner=%s presses=%u\n", mac_str,
                ranked_count);
}

static void broadcast_command(uint8_t cmd, uint16_t round_id,
                              const uint8_t (*macs)[6], uint8_t mac_count) {
  CommandPacket pkt{};
  pkt.type = PKT_COMMAND;
  pkt.cmd = cmd;
  pkt.round_id = round_id;
  pkt.mac_count = mac_count > 8 ? 8 : mac_count;
  for (uint8_t i = 0; i < pkt.mac_count; i++) {
    memcpy(pkt.macs[i], macs[i], 6);
  }
  static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  esp_now_send(bcast, reinterpret_cast<const uint8_t *>(&pkt), sizeof(pkt));
}

static void apply_arm(uint16_t round_id, const uint8_t (*macs)[6],
                      uint8_t mac_count) {
  current_round = round_id;
  game_state = GameState::ARMED;
  armed_count = mac_count > 16 ? 16 : mac_count;
  for (uint8_t i = 0; i < armed_count; i++) {
    memcpy(armed_macs[i], macs[i], 6);
  }
  ranked_count = 0;
  winner_set = false;
  lock_sent = false;
  arm_started_ms = millis();
  broadcast_command(CMD_ARM, round_id, macs, mac_count);
  Serial.printf("[host-a] ARM round=%u armed_count=%u\n", round_id,
                armed_count);
}

static void apply_reset() {
  game_state = GameState::IDLE;
  ranked_count = 0;
  winner_set = false;
  lock_sent = false;
  broadcast_command(CMD_RESET, current_round, nullptr, 0);
  Serial.println("[host-a] RESET -> IDLE");
}

// Parse one JSON line from Host-B (Serial1).
static void handle_uart_line(const String &line) {
  JsonDocument doc;
  if (deserializeJson(doc, line)) return;
  const char *type = doc["type"];
  if (!type) return;

  if (strcmp(type, "arm") == 0) {
    uint16_t round_id = doc["round_id"] | 0;
    uint8_t macs[16][6];
    uint8_t n = 0;
    JsonArray set = doc["arm_set"].as<JsonArray>();
    for (JsonVariant v : set) {
      if (n >= 16) break;
      const char *s = v.as<const char *>();
      if (!s) continue;
      unsigned int b[6];
      if (sscanf(s, "%02x:%02x:%02x:%02x:%02x:%02x", &b[0], &b[1], &b[2],
                 &b[3], &b[4], &b[5]) == 6) {
        for (int i = 0; i < 6; i++) macs[n][i] = (uint8_t)b[i];
        n++;
      }
    }
    apply_arm(round_id, macs, n);
  } else if (strcmp(type, "reset") == 0) {
    apply_reset();
  } else if (strcmp(type, "lock") == 0) {
    game_state = GameState::LOCKED;
    broadcast_command(CMD_LOCK, current_round, winner_set ? &winner_mac : nullptr,
                      winner_set ? 1 : 0);
  } else if (strcmp(type, "unlock") == 0) {
    game_state = GameState::ARMED;
    broadcast_command(CMD_UNLOCK, current_round, nullptr, 0);
  }
}

static void on_espnow_recv(const esp_now_recv_info_t *info,
                           const uint8_t *data, int len) {
  (void)info;
  if (len < 1) return;

  if (data[0] == PKT_HELLO && len >= (int)sizeof(HelloPacket)) {
    const auto *h = reinterpret_cast<const HelloPacket *>(data);
    JsonDocument doc;
    doc["type"] = "hello";
    char m[18];
    mac_to_str(h->mac, m, sizeof(m));
    doc["mac"] = m;
    serializeJson(doc, Serial1);
    Serial1.println();
    return;
  }

  if (data[0] != PKT_PRESS || len < (int)sizeof(PressPacket)) return;
  const auto *p = reinterpret_cast<const PressPacket *>(data);
  char mac_str[18];
  mac_to_str(p->mac, mac_str, sizeof(mac_str));

  if (game_state != GameState::ARMED) {
    JsonDocument doc;
    doc["type"] = "press_ignored";
    doc["mac"] = mac_str;
    doc["reason"] = "not_armed";
    serializeJson(doc, Serial1);
    Serial1.println();
    return;
  }
  if (!is_armed_mac(p->mac)) {
    JsonDocument doc;
    doc["type"] = "press_ignored";
    doc["mac"] = mac_str;
    doc["reason"] = "not_in_arm_set";
    serializeJson(doc, Serial1);
    Serial1.println();
    return;
  }
  if (p->round_id != current_round) return;  // stale round

  if (!winner_set) {
    // First valid press: lock immediately, then collect the window.
    winner_set = true;
    memcpy(winner_mac, p->mac, 6);
    ranked_count = 0;
    ranked[0].ts_us = p->ts_us;
    memcpy(ranked[0].mac, p->mac, 6);
    ranked[0].delta_ms = 0;
    ranked_count = 1;
    game_state = GameState::LOCKED;
    window_ends_ms = millis() + FAIRNESS_WINDOW_MS;
    // Tell controllers now — winner blinks fast, others go dark.
    broadcast_command(CMD_LOCK, current_round, &winner_mac, 1);
    Serial.printf("[host-a] LOCK winner=%s ts_us=%lu\n", mac_str,
                  (unsigned long)p->ts_us);
  } else if (ranked_count < 16) {
    // Inside the window: rank by timestamp, not arrival order.
    int32_t delta_ms =
        (int32_t)(p->ts_us - ranked[0].ts_us) / 1000;
    if (delta_ms < 0) delta_ms = 0;  // micros() wrap / clock skew guard
    ranked[ranked_count].ts_us = p->ts_us;
    memcpy(ranked[ranked_count].mac, p->mac, 6);
    ranked[ranked_count].delta_ms = delta_ms;
    ranked_count++;
    // Keep ranked sorted by delta (insertion sort, n is tiny).
    for (int i = ranked_count - 1; i > 1; i--) {
      if (ranked[i].delta_ms < ranked[i - 1].delta_ms) {
        RankedPress tmp = ranked[i];
        ranked[i] = ranked[i - 1];
        ranked[i - 1] = tmp;
      }
    }
    // Winner stays rank 1 (delta 0); re-assert after sorting.
    ranked[0].delta_ms = 0;
    Serial.printf("[host-a] ranked press mac=%s delta_ms=%ld rank=%u\n",
                  mac_str, (long)delta_ms, ranked_count);
  }
}

void setup() {
  Serial.begin(115200);  // USB debug
  Serial1.begin(HOST_UART_BAUD, SERIAL_8N1, HOST_UART_RX_PIN,
                HOST_UART_TX_PIN);
  delay(500);
  Serial.println("\n[airbuzz] host-a starting (ESP-NOW arbiter, no Wi-Fi)");

  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true);
  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);

  if (esp_now_init() != ESP_OK) {
    Serial.println("[airbuzz] FATAL: esp_now_init failed");
    return;
  }
  esp_now_register_recv_cb(on_espnow_recv);
  esp_now_peer_info_t peer{};
  memset(peer.peer_addr, 0xFF, 6);
  peer.channel = ESPNOW_CHANNEL;
  peer.encrypt = false;
  esp_now_add_peer(&peer);
  Serial.println("[airbuzz] host-a ready — waiting for ARM via UART");
}

void loop() {
  // UART lines from Host-B.
  static String line;
  while (Serial1.available()) {
    char c = (char)Serial1.read();
    if (c == '\n') {
      if (line.length() > 0) handle_uart_line(line);
      line = "";
    } else if (c != '\r') {
      line += c;
      if (line.length() > 512) line = "";
    }
  }

  // End of the 15 ms fairness window: report the lock once.
  if (winner_set && !lock_sent && (int32_t)(millis() - window_ends_ms) >= 0) {
    lock_sent = true;
    uart_send_lock();
  }
  delay(1);
}
