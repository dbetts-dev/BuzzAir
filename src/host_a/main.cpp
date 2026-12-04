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
#include "telemetry.h"

static GameState game_state = GameState::IDLE;
static uint16_t current_round = 0;
static uint32_t arm_started_ms = 0;

// First valid press in a round. Subsequent presses in the window
// are ranked by (press_us - winner_press_us), using signed 32-bit
// diffs so micros() wrap is handled. press_us is on the HOST clock
// (receive time - age_us, see PressPacket) — never rank on the
// controllers' own ts_us, their clocks are not synchronised.
struct RankedPress {
  uint8_t mac[6];
  uint32_t press_us;
  int32_t delta_ms;  // 0 for the winner
};
static RankedPress ranked[16];
static uint8_t ranked_count = 0;
static uint8_t winner_mac[6] = {0};
static bool winner_set = false;
static bool lock_sent = false;
static uint32_t window_ends_ms = 0;
static uint32_t last_beacon_ms = 0;
static uint32_t last_status_check_ms = 0;

// Heartbeat telemetry, relayed to Host-B over UART as JSON lines.
// Host-A has no Wi-Fi/API — Host-B surfaces this in /players and
// /health. A press also proves liveness, so it updates last_seen.
struct SeenController {
  uint8_t mac[6];
  uint32_t last_seen_ms = 0;
  int16_t rssi_dbm = -127;
  uint32_t last_hello_seq = 0;
  bool has_hello_seq = false;
  uint32_t missed_hellos = 0;
  uint32_t uptime_ms = 0;
  uint32_t press_count = 0;
  uint8_t channel = 0;
  int16_t battery_mv = BATTERY_MV_NOT_PRESENT;
  char fw_version[8] = "";
  LinkStatus status = LinkStatus::ALIVE;
};
static SeenController seen[16];
static uint8_t seen_count = 0;

static SeenController *find_or_add_seen(const uint8_t mac[6]) {
  for (uint8_t i = 0; i < seen_count; i++) {
    if (mac_equal(seen[i].mac, mac)) return &seen[i];
  }
  if (seen_count >= 16) return nullptr;
  SeenController *s = &seen[seen_count++];
  memcpy(s->mac, mac, 6);
  return s;
}

static LinkStatus seen_status(SeenController *s) {
  if (s->last_seen_ms == 0) return LinkStatus::OFFLINE;
  return link_status(s->last_seen_ms, millis());
}

static void uart_send_heartbeat(SeenController *s) {
  JsonDocument doc;
  doc["type"] = "heartbeat";
  char m[18];
  mac_to_str(s->mac, m, sizeof(m));
  doc["mac"] = m;
  doc["status"] = link_status_name(seen_status(s));
  doc["last_seen_age_s"] =
      s->last_seen_ms == 0 ? -1 : (int32_t)((millis() - s->last_seen_ms) / 1000);
  doc["rssi_dbm"] = s->rssi_dbm;
  doc["uptime_s"] = (int32_t)(s->uptime_ms / 1000);
  doc["hello_seq"] = s->last_hello_seq;
  doc["missed_hellos"] = s->missed_hellos;
  doc["press_count"] = s->press_count;
  doc["channel"] = s->channel;
  doc["battery_mv"] = s->battery_mv;
  doc["fw_version"] = s->fw_version;
  serializeJson(doc, Serial1);
  Serial1.println();
}

static void check_status_transitions() {
  uint32_t now = millis();
  if (now - last_status_check_ms < 1000) return;
  last_status_check_ms = now;
  for (uint8_t i = 0; i < seen_count; i++) {
    LinkStatus st = seen_status(&seen[i]);
    if (st != seen[i].status) {
      seen[i].status = st;
      uart_send_heartbeat(&seen[i]);
    }
  }
}

// Add one press to the ranked list, sorted by press_us (earliest first).
// One press per controller per round — a duplicate MAC keeps its
// earliest timestamp. Deltas are recomputed from the earliest press
// after every insert, so arrival order never decides the winner.
static void add_ranked_press(const uint8_t mac[6], uint32_t press_us) {
  for (uint8_t i = 0; i < ranked_count; i++) {
    if (mac_equal(ranked[i].mac, mac)) return;
  }
  if (ranked_count >= 16) return;
  ranked[ranked_count].press_us = press_us;
  memcpy(ranked[ranked_count].mac, mac, 6);
  ranked[ranked_count].delta_ms = 0;
  ranked_count++;
  // Insertion sort by press_us. Signed diff handles micros() wrap for
  // presses that are close together (the only case that matters here).
  for (int i = ranked_count - 1; i > 0; i--) {
    if ((int32_t)(ranked[i].press_us - ranked[i - 1].press_us) < 0) {
      RankedPress tmp = ranked[i];
      ranked[i] = ranked[i - 1];
      ranked[i - 1] = tmp;
    } else {
      break;
    }
  }
  for (uint8_t i = 0; i < ranked_count; i++) {
    ranked[i].delta_ms =
        (int32_t)(ranked[i].press_us - ranked[0].press_us) / 1000;
    if (ranked[i].delta_ms < 0) ranked[i].delta_ms = 0;
  }
}

// Armed MACs for this round. Empty list (count 0) = all armed.
static uint8_t armed_macs[16][6];
static uint8_t armed_count = 0;
// Controllers sitting out the rest of this round: each winner whose
// lock was UNLOCKed (wrong answer -> others may steal). Cleared on
// ARM and RESET.
static uint8_t excluded_macs[16][6];
static uint8_t excluded_count = 0;

static bool is_excluded_mac(const uint8_t mac[6]) {
  for (uint8_t i = 0; i < excluded_count; i++) {
    if (mac_equal(excluded_macs[i], mac)) return true;
  }
  return false;
}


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

// End the fairness window: winner is the earliest timestamp in the
// ranked list, lock the round, tell the controllers (winner fast-blinks,
// losers go dark), and report the full ranked list to Host-B.
// Called once, either when the window expires or on a forced lock.
static void finalize_lock() {
  if (!winner_set || lock_sent) return;
  lock_sent = true;
  memcpy(winner_mac, ranked[0].mac, 6);
  game_state = GameState::LOCKED;
  broadcast_command(CMD_LOCK, current_round, &winner_mac, 1);
  uart_send_lock();
  char mac_str[18];
  mac_to_str(winner_mac, mac_str, sizeof(mac_str));
  Serial.printf("[host-a] LOCK winner=%s presses=%u\n", mac_str,
                ranked_count);
}

// Cancel a window in progress (unlock): back to ARMED, no lock sent.
static void cancel_collecting() {
  winner_set = false;
  ranked_count = 0;
  lock_sent = false;
  game_state = GameState::ARMED;
  broadcast_command(CMD_UNLOCK, current_round, excluded_macs, excluded_count);
}

// UNLOCK after a lock: the winner sits out, everyone else may press
// again in the same round (new fairness window). The UNLOCK command
// carries the excluded MACs so those controllers stay dark.
static void unlock_after_lock() {
  if (winner_set && excluded_count < 16 && !is_excluded_mac(winner_mac)) {
    memcpy(excluded_macs[excluded_count++], winner_mac, 6);
  }
  winner_set = false;
  lock_sent = false;
  ranked_count = 0;
  game_state = GameState::ARMED;
  broadcast_command(CMD_UNLOCK, current_round, excluded_macs, excluded_count);
  Serial.printf("[host-a] UNLOCK round=%u excluded=%u\n", current_round,
                excluded_count);
}

static void broadcast_beacon() {
  BeaconPacket pkt{};
  pkt.type = PKT_BEACON;
  pkt.channel = ESPNOW_CHANNEL;
  pkt.round_id = current_round;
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
  excluded_count = 0;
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
  excluded_count = 0;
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
    // Forced lock: if a fairness window is collecting, end it now
    // and report the presses collected so far.
    if (game_state == GameState::COLLECTING) {
      finalize_lock();
    } else {
      game_state = GameState::LOCKED;
      broadcast_command(CMD_LOCK, current_round, winner_set ? &winner_mac : nullptr,
                        winner_set ? 1 : 0);
    }
  } else if (strcmp(type, "unlock") == 0) {
    if (game_state == GameState::COLLECTING) {
      cancel_collecting();
    } else if (game_state == GameState::LOCKED) {
      unlock_after_lock();
    }
  }
}

static void on_espnow_recv(const esp_now_recv_info_t *info,
                           const uint8_t *data, int len) {
  // Receive time on the host clock — first thing, before any work.
  const uint32_t rx_us = micros();
  int16_t rssi = -127;
  if (info && info->rx_ctrl) rssi = info->rx_ctrl->rssi;
  if (len < 1) return;

  if (data[0] == PKT_HELLO && len >= (int)sizeof(HelloPacket)) {
    const auto *h = reinterpret_cast<const HelloPacket *>(data);
    SeenController *s = find_or_add_seen(h->mac);
    if (s) {
      LinkStatus old = seen_status(s);
      if (s->has_hello_seq && h->hello_seq > s->last_hello_seq) {
        uint32_t gap = h->hello_seq - s->last_hello_seq;
        if (gap > 1) s->missed_hellos += gap - 1;
      }
      s->has_hello_seq = true;
      s->last_hello_seq = h->hello_seq;
      s->last_seen_ms = millis();
      if (rssi != -127) s->rssi_dbm = rssi;
      s->uptime_ms = h->uptime_ms;
      s->press_count = h->press_count;
      s->channel = h->channel;
      s->battery_mv = h->battery_mv;
      strncpy(s->fw_version, h->fw_version, sizeof(s->fw_version) - 1);
      s->fw_version[sizeof(s->fw_version) - 1] = '\0';
      LinkStatus st = seen_status(s);
      if (st != old) s->status = st;
      // Relay the full telemetry to Host-B; Host-B updates its own
      // last_seen on receipt and only forwards WS on status change.
      JsonDocument doc;
      doc["type"] = "hello";
      char m[18];
      mac_to_str(h->mac, m, sizeof(m));
      doc["mac"] = m;
      doc["status"] = link_status_name(st);
      doc["rssi_dbm"] = s->rssi_dbm;
      doc["uptime_s"] = (int32_t)(s->uptime_ms / 1000);
      doc["hello_seq"] = s->last_hello_seq;
      doc["missed_hellos"] = s->missed_hellos;
      doc["press_count"] = s->press_count;
      doc["channel"] = s->channel;
      doc["battery_mv"] = s->battery_mv;
      doc["fw_version"] = s->fw_version;
      serializeJson(doc, Serial1);
      Serial1.println();
    }
    return;
  }

  if (data[0] != PKT_PRESS) return;
  if (len < (int)sizeof(PressPacket)) {
    // Pre-0.3.0 controllers send no age_us and can't be ranked fairly.
    Serial.printf("[host-a] short press packet (%d bytes) ignored - "
                  "controller firmware older than %s, reflash it\n",
                  len, AIRBUZZ_FW_VERSION);
    return;
  }
  const auto *p = reinterpret_cast<const PressPacket *>(data);
  // The press happened age_us before it was sent; put it on our clock.
  const uint32_t press_us = rx_us - p->age_us;
  char mac_str[18];
  mac_to_str(p->mac, mac_str, sizeof(mac_str));

  // A press proves liveness too — record it before the gate checks.
  {
    SeenController *s = find_or_add_seen(p->mac);
    if (s) {
      LinkStatus old = seen_status(s);
      s->last_seen_ms = millis();
      if (rssi != -127) s->rssi_dbm = rssi;
      s->press_count = p->seq;
      LinkStatus st = seen_status(s);
      if (st != old) {
        s->status = st;
        uart_send_heartbeat(s);
      } else {
        // Keep Host-B's last_seen fresh even without a status change.
        uart_send_heartbeat(s);
      }
    }
  }

  // Presses are only accepted while ARMED or COLLECTING. Once the
  // window closes the state is LOCKED and later presses are ignored.
  if (game_state != GameState::ARMED &&
      game_state != GameState::COLLECTING) {
    JsonDocument doc;
    doc["type"] = "press_ignored";
    doc["mac"] = mac_str;
    doc["reason"] = "not_armed";
    serializeJson(doc, Serial1);
    Serial1.println();
    return;
  }
  if (!is_armed_mac(p->mac) || is_excluded_mac(p->mac)) {
    JsonDocument doc;
    doc["type"] = "press_ignored";
    doc["mac"] = mac_str;
    doc["reason"] = is_excluded_mac(p->mac) ? "excluded" : "not_in_arm_set";
    serializeJson(doc, Serial1);
    Serial1.println();
    return;
  }
  if (p->round_id != current_round) return;  // stale round

  if (!winner_set) {
    // First valid press: start the fairness window. Do NOT lock yet
    // and do NOT tell the controllers yet — presses arriving inside
    // the window still count, ranked by timestamp.
    winner_set = true;
    add_ranked_press(p->mac, press_us);
    game_state = GameState::COLLECTING;
    window_ends_ms = millis() + FAIRNESS_WINDOW_MS;
    Serial.printf("[host-a] COLLECTING first=%s press_us=%lu age_us=%lu "
                  "window=%lums\n", mac_str, (unsigned long)press_us,
                  (unsigned long)p->age_us,
                  (unsigned long)FAIRNESS_WINDOW_MS);
  } else {
    // Inside the window: collect and rank by press time, not arrival.
    add_ranked_press(p->mac, press_us);
    Serial.printf("[host-a] collected mac=%s press_us=%lu age_us=%lu "
                  "presses=%u\n", mac_str, (unsigned long)press_us,
                  (unsigned long)p->age_us, ranked_count);
  }
}

void setup() {
  Serial.begin(115200);  // USB debug
  Serial1.begin(HOST_UART_BAUD, SERIAL_8N1, HOST_UART_RX_PIN,
                HOST_UART_TX_PIN);
  delay(500);
  Serial.println("\n[airbuzz] host-a starting (ESP-NOW arbiter, no Wi-Fi)");

  WiFi.mode(WIFI_STA);
  // disconnect() only — NOT disconnect(true): on Arduino-ESP32 3.x/4.x
  // wifioff=true calls STA.end(), which shuts Wi-Fi down again and
  // leaves ESP-NOW unable to send or receive.
  WiFi.disconnect();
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

  // End of the 15 ms fairness window: lock once, with the full
  // ranked list. The lock (and the controllers' LED change) happens
  // here, not on the first press.
  if (winner_set && !lock_sent && (int32_t)(millis() - window_ends_ms) >= 0) {
    finalize_lock();
  }

  // Sweep for alive -> stale -> offline transitions with no new packet.
  check_status_transitions();

  // Beacon so controllers can find this host's channel at boot.
  if (millis() - last_beacon_ms >= BEACON_INTERVAL_MS) {
    last_beacon_ms = millis();
    broadcast_beacon();
  }
  delay(1);
}
