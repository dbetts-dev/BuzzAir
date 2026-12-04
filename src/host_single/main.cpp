// AirBuzz host_single — PROTOTYPE ONLY.
// Combines Host-A (ESP-NOW arbiter) + Host-B (Wi-Fi API) on ONE C3 board,
// so the bench prototype needs only 3 boards total:
//   2x controller + 1x host_single. No battery, USB-powered.
//
// DO NOT SHIP THIS AS PRODUCTION. A single ESP32 radio is time-shared
// between ESP-NOW and Wi-Fi: Wi-Fi scan / DHCP / reconnect can stall
// the radio 20–50 ms and drop ESP-NOW packets, which breaks the
// 15 ms fairness window. Production splits this into Host-A and
// Host-B (src/host_a, src/host_b) linked by UART. This file exists
// so the prototype can be tested now, with the 3 boards on hand.
//
// Arbitration still happens HERE, on the host, before any Wi-Fi.
// Wi-Fi latency after the lock cannot change the winner.
// API is identical to Host-B (see src/host_b/main.cpp for the
// production version): REST + WebSocket, token auth, mDNS
// airbuzz-host.local, fallback AP AirBuzz-XXXX at 192.168.4.1.

#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <ESPAsyncWebServer.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <ArduinoJson.h>

#include "config.h"
#include "packet.h"
#include "telemetry.h"

static AsyncWebServer server(80);
static AsyncWebSocket ws("/ws");

static GameState game_state = GameState::IDLE;
static uint16_t current_round = 0;
static String winner_mac = "";
static String last_lock_json = "";

struct Player {
  String mac;
  String name;
  String color;
  bool enabled = true;
  bool seen = false;  // kept for API compat; use status, not this, for liveness
  // Heartbeat telemetry — updated on every HELLO and every press.
  uint32_t last_seen_ms = 0;
  int16_t rssi_dbm = -127;  // -127 = unknown / never heard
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
static Player players[16];
static uint8_t player_count = 0;
static uint32_t last_status_check_ms = 0;

static LinkStatus player_status(Player *p) {
  if (p->last_seen_ms == 0) return LinkStatus::OFFLINE;
  return link_status(p->last_seen_ms, millis());
}

static void player_to_json(JsonObject p, Player *pl) {
  LinkStatus st = player_status(pl);
  p["player_id"] = pl->mac;
  p["name"] = pl->name;
  p["color"] = pl->color;
  p["enabled"] = pl->enabled;
  p["seen"] = pl->seen;
  p["status"] = link_status_name(st);
  p["last_seen_age_s"] =
      pl->last_seen_ms == 0 ? -1 : (int32_t)((millis() - pl->last_seen_ms) / 1000);
  p["rssi_dbm"] = pl->rssi_dbm;
  p["uptime_s"] = (int32_t)(pl->uptime_ms / 1000);
  p["hello_seq"] = pl->last_hello_seq;
  p["missed_hellos"] = pl->missed_hellos;
  p["press_count"] = pl->press_count;
  p["channel"] = pl->channel;
  if (pl->battery_mv == BATTERY_MV_NOT_PRESENT) {
    p["battery_mv"] = nullptr;
  } else {
    p["battery_mv"] = pl->battery_mv;
  }
  p["fw_version"] = pl->fw_version;
}

// Emit a WS heartbeat event only when a player's status changes.
// Called from the 1 s status sweep and from HELLO/press handling.
static void send_heartbeat_event(Player *pl, LinkStatus old_status) {
  LinkStatus st = player_status(pl);
  if (st == old_status) return;
  pl->status = st;
  JsonDocument doc;
  doc["type"] = "heartbeat";
  doc["player_id"] = pl->mac;
  doc["status"] = link_status_name(st);
  doc["last_seen_age_s"] =
      pl->last_seen_ms == 0 ? -1 : (int32_t)((millis() - pl->last_seen_ms) / 1000);
  doc["rssi_dbm"] = pl->rssi_dbm;
  doc["uptime_s"] = (int32_t)(pl->uptime_ms / 1000);
  doc["hello_seq"] = pl->last_hello_seq;
  doc["missed_hellos"] = pl->missed_hellos;
  doc["press_count"] = pl->press_count;
  doc["channel"] = pl->channel;
  String s;
  serializeJson(doc, s);
  ws.textAll(s);
  Serial.printf("[host] heartbeat %s %s->%s age=%lds rssi=%d\n",
                pl->mac.c_str(), link_status_name(old_status),
                link_status_name(st),
                (long)((millis() - pl->last_seen_ms) / 1000),
                (int)pl->rssi_dbm);
}

// Sweep all players ~1/s: a controller that stops sending HELLOs must
// go alive -> stale (15 s) -> offline (30 s) with no new packet.
static void check_status_transitions() {
  uint32_t now = millis();
  if (now - last_status_check_ms < 1000) return;
  last_status_check_ms = now;
  for (uint8_t i = 0; i < player_count; i++) {
    send_heartbeat_event(&players[i], players[i].status);
  }
}

static void update_player_from_hello(Player *p, const HelloPacket *h,
                                     int16_t rssi) {
  LinkStatus old = player_status(p);
  if (p->has_hello_seq && h->hello_seq > p->last_hello_seq) {
    uint32_t gap = h->hello_seq - p->last_hello_seq;
    if (gap > 1) p->missed_hellos += gap - 1;
  }
  p->has_hello_seq = true;
  p->last_hello_seq = h->hello_seq;
  p->last_seen_ms = millis();
  if (rssi != -127) p->rssi_dbm = rssi;
  p->uptime_ms = h->uptime_ms;
  p->press_count = h->press_count;
  p->channel = h->channel;
  p->battery_mv = h->battery_mv;
  strncpy(p->fw_version, h->fw_version, sizeof(p->fw_version) - 1);
  p->fw_version[sizeof(p->fw_version) - 1] = '\0';
  p->seen = true;
  send_heartbeat_event(p, old);
}

struct RankedPress {
  uint8_t mac[6];
  uint32_t press_us;  // press time on the HOST clock (see PressPacket)
  int32_t delta_ms;
};
static RankedPress ranked[16];
static uint8_t ranked_count = 0;
static uint8_t winner_mac_bytes[6] = {0};
static bool winner_set = false;
static bool lock_sent = false;
static uint32_t window_ends_ms = 0;
static uint32_t last_beacon_ms = 0;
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

// ESP-NOW channel actually in use. Default 6; after a STA connect it
// follows the venue AP's channel (see setup). Controllers find it
// via the beacon, so they never need a manual channel change.
static uint8_t espnow_channel = ESPNOW_CHANNEL;

// Add one press to the ranked list, sorted by press_us (earliest
// first). press_us is on the host clock — never rank on the
// controllers' own ts_us, their clocks are not synchronised.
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

static Player *find_or_add_player(const String &mac) {
  for (uint8_t i = 0; i < player_count; i++) {
    if (players[i].mac == mac) return &players[i];
  }
  if (player_count >= 16) return nullptr;
  Player *p = &players[player_count++];
  p->mac = mac;
  p->name = "Player " + String(player_count);
  p->color = "#FFFFFF";
  return p;
}

static bool is_armed_mac(const uint8_t mac[6]) {
  if (armed_count == 0) return true;
  for (uint8_t i = 0; i < armed_count; i++) {
    if (mac_equal(armed_macs[i], mac)) return true;
  }
  return false;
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

static void send_lock_event() {
  JsonDocument doc;
  doc["type"] = "lock";
  doc["round_id"] = current_round;
  char m[18];
  mac_to_str(winner_mac_bytes, m, sizeof(m));
  doc["winner"] = m;
  doc["player_id"] = m;
  JsonArray presses = doc["presses"].to<JsonArray>();
  for (uint8_t i = 0; i < ranked_count; i++) {
    JsonObject p = presses.add<JsonObject>();
    char mm[18];
    mac_to_str(ranked[i].mac, mm, sizeof(mm));
    p["player_id"] = mm;
    p["mac"] = mm;
    p["delta_ms"] = ranked[i].delta_ms;
    p["timestamp_ms"] = (int32_t)(ranked[i].press_us / 1000);  // host uptime
    p["rank"] = i + 1;
  }
  serializeJson(doc, last_lock_json);
  ws.textAll(last_lock_json);
  winner_mac = m;
  Serial.printf("[host] lock sent winner=%s presses=%u\n", m, ranked_count);
}

// End the fairness window: winner is the earliest timestamp in the
// ranked list, lock the round, tell the controllers (winner fast-blinks,
// losers go dark), and report the full ranked list on /ws.
// Called once, either when the window expires or on a forced lock.
static void finalize_lock() {
  if (!winner_set || lock_sent) return;
  lock_sent = true;
  memcpy(winner_mac_bytes, ranked[0].mac, 6);
  game_state = GameState::LOCKED;
  broadcast_command(CMD_LOCK, current_round, &winner_mac_bytes, 1);
  send_lock_event();
}

// Cancel a window in progress (unlock): back to ARMED, no lock sent.
static void cancel_collecting() {
  winner_set = false;
  ranked_count = 0;
  lock_sent = false;
  winner_mac = "";
  game_state = GameState::ARMED;
  broadcast_command(CMD_UNLOCK, current_round, excluded_macs, excluded_count);
}

// UNLOCK after a lock: the winner sits out, everyone else may press
// again in the same round (new fairness window). The UNLOCK command
// carries the excluded MACs so those controllers stay dark.
static void unlock_after_lock() {
  if (winner_set && excluded_count < 16 &&
      !is_excluded_mac(winner_mac_bytes)) {
    memcpy(excluded_macs[excluded_count++], winner_mac_bytes, 6);
  }
  winner_set = false;
  lock_sent = false;
  ranked_count = 0;
  winner_mac = "";
  game_state = GameState::ARMED;
  broadcast_command(CMD_UNLOCK, current_round, excluded_macs, excluded_count);
  Serial.printf("[host] UNLOCK round=%u excluded=%u\n", current_round,
                excluded_count);
}

static void broadcast_beacon() {
  BeaconPacket pkt{};
  pkt.type = PKT_BEACON;
  pkt.channel = espnow_channel;
  pkt.round_id = current_round;
  static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  esp_now_send(bcast, reinterpret_cast<const uint8_t *>(&pkt), sizeof(pkt));
}

static void apply_arm(uint16_t round_id, JsonArray arm_set) {
  current_round = round_id;
  game_state = GameState::ARMED;
  winner_mac = "";
  armed_count = 0;
  for (JsonVariant v : arm_set) {
    if (armed_count >= 16) break;
    const char *s = v.as<const char *>();
    if (!s) continue;
    unsigned int b[6];
    if (sscanf(s, "%02x:%02x:%02x:%02x:%02x:%02x", &b[0], &b[1], &b[2],
               &b[3], &b[4], &b[5]) == 6) {
      for (int i = 0; i < 6; i++) {
        armed_macs[armed_count][i] = (uint8_t)b[i];
      }
      armed_count++;
    }
  }
  ranked_count = 0;
  winner_set = false;
  lock_sent = false;
  excluded_count = 0;
  broadcast_command(CMD_ARM, round_id, armed_macs, armed_count);
  Serial.printf("[host] ARM round=%u armed_count=%u\n", round_id, armed_count);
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
    char m[18];
    mac_to_str(h->mac, m, sizeof(m));
    bool is_new = false;
    Player *p = nullptr;
    for (uint8_t i = 0; i < player_count; i++) {
      if (players[i].mac == m) p = &players[i];
    }
    if (!p) {
      is_new = true;
      p = find_or_add_player(m);
    }
    if (!p) return;
    LinkStatus old = player_status(p);
    update_player_from_hello(p, h, rssi);
    // WS hello only on first sighting or on offline -> alive.
    // NOT every 5 s — that would spam /ws. Status changes go out
    // as "heartbeat" events (see send_heartbeat_event).
    if (is_new || old == LinkStatus::OFFLINE) {
      JsonDocument doc;
      doc["type"] = "hello";
      doc["player_id"] = m;
      doc["status"] = link_status_name(player_status(p));
      doc["last_seen_age_s"] = 0;
      doc["rssi_dbm"] = p->rssi_dbm;
      doc["uptime_s"] = (int32_t)(p->uptime_ms / 1000);
      doc["hello_seq"] = p->last_hello_seq;
      doc["missed_hellos"] = p->missed_hellos;
      doc["press_count"] = p->press_count;
      doc["channel"] = p->channel;
      String s;
      serializeJson(doc, s);
      ws.textAll(s);
    }
    return;
  }
  if (data[0] != PKT_PRESS) return;
  if (len < (int)sizeof(PressPacket)) {
    // Pre-0.3.0 controllers send no age_us and can't be ranked fairly.
    Serial.printf("[host] short press packet (%d bytes) ignored - "
                  "controller firmware older than %s, reflash it\n",
                  len, AIRBUZZ_FW_VERSION);
    return;
  }
  const auto *pkt = reinterpret_cast<const PressPacket *>(data);
  // The press happened age_us before it was sent; put it on our clock.
  const uint32_t press_us = rx_us - pkt->age_us;
  // A press also proves liveness: update last_seen / RSSI / count.
  {
    char m[18];
    mac_to_str(pkt->mac, m, sizeof(m));
    Player *p = find_or_add_player(m);
    if (p) {
      LinkStatus old = player_status(p);
      p->last_seen_ms = millis();
      if (rssi != -127) p->rssi_dbm = rssi;
      p->press_count = pkt->seq;
      p->seen = true;
      send_heartbeat_event(p, old);
    }
  }
  // Presses are only accepted while ARMED or COLLECTING. Once the
  // window closes the state is LOCKED and later presses are ignored.
  if ((game_state != GameState::ARMED &&
       game_state != GameState::COLLECTING) ||
      !is_armed_mac(pkt->mac) || is_excluded_mac(pkt->mac) ||
      pkt->round_id != current_round) {
    return;
  }
  if (!winner_set) {
    // First valid press: start the fairness window. Do NOT lock yet
    // and do NOT tell the controllers yet — presses arriving inside
    // the window still count, ranked by timestamp.
    winner_set = true;
    add_ranked_press(pkt->mac, press_us);
    game_state = GameState::COLLECTING;
    window_ends_ms = millis() + FAIRNESS_WINDOW_MS;
    char m[18];
    mac_to_str(pkt->mac, m, sizeof(m));
    Serial.printf("[host] COLLECTING first=%s press_us=%lu age_us=%lu "
                  "window=%lums\n", m, (unsigned long)press_us,
                  (unsigned long)pkt->age_us,
                  (unsigned long)FAIRNESS_WINDOW_MS);
  } else {
    // Inside the window: collect and rank by press time, not arrival.
    add_ranked_press(pkt->mac, press_us);
    char m[18];
    mac_to_str(pkt->mac, m, sizeof(m));
    Serial.printf("[host] collected mac=%s press_us=%lu age_us=%lu "
                  "presses=%u\n", m, (unsigned long)press_us,
                  (unsigned long)pkt->age_us, ranked_count);
  }
}

static bool check_token(AsyncWebServerRequest *req) {
  if (!req->hasHeader("X-AirBuzz-Token")) return false;
  return req->header("X-AirBuzz-Token") == String(API_TOKEN);
}

static void setup_routes() {
  server.on("/api/v1/state", HTTP_GET, [](AsyncWebServerRequest *req) {
    if (!check_token(req)) {
      req->send(401, "application/json", "{\"error\":\"unauthorized\"}");
      return;
    }
    JsonDocument doc;
    doc["round_id"] = current_round;
    doc["state"] = game_state == GameState::IDLE    ? "idle"
                   : game_state == GameState::ARMED ? "armed"
                   : game_state == GameState::COLLECTING ? "collecting"
                                                         : "locked";
    doc["espnow_channel"] = espnow_channel;
    doc["winner"] = winner_mac;
    doc["last_lock"] = last_lock_json;
    String out;
    serializeJson(doc, out);
    req->send(200, "application/json", out);
  });

  server.on("/api/v1/players", HTTP_GET, [](AsyncWebServerRequest *req) {
    if (!check_token(req)) {
      req->send(401, "application/json", "{\"error\":\"unauthorized\"}");
      return;
    }
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (uint8_t i = 0; i < player_count; i++) {
      JsonObject p = arr.add<JsonObject>();
      player_to_json(p, &players[i]);
    }
    String out;
    serializeJson(doc, out);
    req->send(200, "application/json", out);
  });

  // Pre-show health check: poll this before a show. ready == true
  // only when at least one controller is known and every known
  // controller is alive (no stale, no offline). expected == known
  // controllers; the game adds expected MACs via POST /config.
  server.on("/api/v1/health", HTTP_GET, [](AsyncWebServerRequest *req) {
    if (!check_token(req)) {
      req->send(401, "application/json", "{\"error\":\"unauthorized\"}");
      return;
    }
    uint8_t alive = 0, stale = 0, offline = 0;
    for (uint8_t i = 0; i < player_count; i++) {
      switch (player_status(&players[i])) {
        case LinkStatus::ALIVE: alive++; break;
        case LinkStatus::STALE: stale++; break;
        default: offline++; break;
      }
    }
    JsonDocument doc;
    doc["host"] = MDNS_NAME;
    doc["fw_version"] = AIRBUZZ_FW_VERSION;
    doc["state"] = game_state == GameState::IDLE    ? "idle"
                   : game_state == GameState::ARMED ? "armed"
                   : game_state == GameState::COLLECTING ? "collecting"
                                                         : "locked";
    doc["round_id"] = current_round;
    doc["espnow_channel"] = espnow_channel;
    doc["uptime_s"] = (int32_t)(millis() / 1000);
    doc["ready"] = player_count > 0 && stale == 0 && offline == 0;
    JsonObject counts = doc["counts"].to<JsonObject>();
    counts["expected"] = player_count;
    counts["alive"] = alive;
    counts["stale"] = stale;
    counts["offline"] = offline;
    JsonArray arr = doc["players"].to<JsonArray>();
    for (uint8_t i = 0; i < player_count; i++) {
      JsonObject p = arr.add<JsonObject>();
      player_to_json(p, &players[i]);
    }
    String out;
    serializeJson(doc, out);
    req->send(200, "application/json", out);
  });

  server.on("/api/v1/config", HTTP_POST, [](AsyncWebServerRequest *req) {},
            nullptr, [](AsyncWebServerRequest *req, uint8_t *data,
                        size_t len, size_t index, size_t total) {
              if (!check_token(req)) {
                req->send(401, "application/json",
                          "{\"error\":\"unauthorized\"}");
                return;
              }
              String body((const char *)data, len);
              JsonDocument doc;
              if (deserializeJson(doc, body)) {
                req->send(400, "application/json",
                          "{\"error\":\"bad json\"}");
                return;
              }
              String mac = doc["mac"] | "";
              Player *p = find_or_add_player(mac);
              if (!p) {
                req->send(400, "application/json",
                          "{\"error\":\"too many players\"}");
                return;
              }
              if (doc["name"]) p->name = doc["name"].as<String>();
              if (doc["color"]) p->color = doc["color"].as<String>();
              if (doc["enabled"]) p->enabled = doc["enabled"].as<bool>();
              req->send(200, "application/json", "{\"ok\":true}");
            });

  server.on("/api/v1/arm", HTTP_POST, [](AsyncWebServerRequest *req) {},
            nullptr, [](AsyncWebServerRequest *req, uint8_t *data,
                        size_t len, size_t index, size_t total) {
              if (!check_token(req)) {
                req->send(401, "application/json",
                          "{\"error\":\"unauthorized\"}");
                return;
              }
              String body((const char *)data, len);
              JsonDocument doc;
              deserializeJson(doc, body);
              uint16_t round_id = doc["round_id"] | (current_round + 1);
              JsonArray arm_set = doc["arm_set"].as<JsonArray>();
              apply_arm(round_id, arm_set);
              JsonDocument resp;
              resp["ok"] = true;
              resp["round_id"] = current_round;
              String r;
              serializeJson(resp, r);
              req->send(200, "application/json", r);
            });

  auto simple_post = [](const char *path, uint8_t cmd) {
    server.on(path, HTTP_POST, [cmd](AsyncWebServerRequest *req) {
      if (!check_token(req)) {
        req->send(401, "application/json", "{\"error\":\"unauthorized\"}");
        return;
      }
      if (cmd == CMD_RESET) {
        game_state = GameState::IDLE;
        winner_mac = "";
        winner_set = false;
        ranked_count = 0;
        lock_sent = false;
        excluded_count = 0;
        broadcast_command(CMD_RESET, current_round, nullptr, 0);
      } else if (cmd == CMD_LOCK) {
        // Forced lock: if a fairness window is collecting, end it now
        // and report the presses collected so far.
        if (game_state == GameState::COLLECTING) {
          finalize_lock();
        } else {
          game_state = GameState::LOCKED;
          broadcast_command(CMD_LOCK, current_round,
                            winner_set ? &winner_mac_bytes : nullptr,
                            winner_set ? 1 : 0);
        }
      } else if (cmd == CMD_UNLOCK) {
        if (game_state == GameState::COLLECTING) {
          cancel_collecting();
        } else if (game_state == GameState::LOCKED) {
          unlock_after_lock();
        }
      }
      req->send(200, "application/json", "{\"ok\":true}");
    });
  };
  simple_post("/api/v1/reset", CMD_RESET);
  simple_post("/api/v1/lock", CMD_LOCK);
  simple_post("/api/v1/unlock", CMD_UNLOCK);

  server.onNotFound([](AsyncWebServerRequest *req) {
    req->send(404, "application/json", "{\"error\":\"not found\"}");
  });
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n[airbuzz] host_single starting — PROTOTYPE ONLY");
  Serial.println("[airbuzz] ESP-NOW + Wi-Fi on one radio: expect Wi-Fi jitter");

  // Wi-Fi first (STA, AP fallback), then ESP-NOW on the SAME channel.
  // ESP-NOW and Wi-Fi share one radio: if STA joins on channel 11
  // and ESP-NOW is forced to 6, the host goes deaf to the controllers.
  // So ESP-NOW follows the actual Wi-Fi channel, and the host beacons
  // that channel so controllers can find it at boot (see controller).
  // NOTE: in production these are two boards for exactly this reason.
  WiFi.mode(WIFI_AP_STA);
  // Log each STA disconnect reason (NO_AP_FOUND = SSID not seen,
  // AUTH_FAIL / 4WAY_HANDSHAKE_TIMEOUT = usually a wrong password).
  WiFi.onEvent(
      [](arduino_event_id_t, arduino_event_info_t info) {
        uint8_t r = info.wifi_sta_disconnected.reason;
        Serial.printf("[airbuzz] STA disconnected, reason=%u (%s)\n", r,
                      WiFi.STA.disconnectReasonName((wifi_err_reason_t)r));
      },
      ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 10000) {
    delay(250);
  }
  if (WiFi.status() == WL_CONNECTED) {
    espnow_channel = WiFi.channel();
    Serial.printf("[airbuzz] STA connected, IP=%s channel=%u\n",
                  WiFi.localIP().toString().c_str(), espnow_channel);
    if (espnow_channel != ESPNOW_CHANNEL) {
      Serial.printf("[airbuzz] NOTE: ESP-NOW follows STA channel %u "
                    "(not default %u) — controllers find it via beacon\n",
                    espnow_channel, ESPNOW_CHANNEL);
    }
  } else {
    // Say why: NO_SSID_AVAIL = SSID not seen (hidden, 5 GHz-only, out
    // of range, typo); CONNECT_FAILED = usually a wrong password.
    wl_status_t st = WiFi.status();
    Serial.printf("[airbuzz] STA join failed, status=%d (%s)\n", (int)st,
                  st == WL_NO_SSID_AVAIL    ? "NO_SSID_AVAIL"
                  : st == WL_CONNECT_FAILED ? "CONNECT_FAILED"
                  : st == WL_DISCONNECTED   ? "DISCONNECTED"
                                            : "other");
    // AP fallback is forced to channel 6, so ESP-NOW stays on 6 too.
    espnow_channel = ESPNOW_CHANNEL;
    String mac_nocolon = WiFi.macAddress();
    mac_nocolon.replace(":", "");
    String ap = String(AP_SSID_PREFIX) + mac_nocolon.substring(8);
    WiFi.softAP(ap.c_str(), AP_PASSWORD, ESPNOW_CHANNEL);
    Serial.printf("[airbuzz] STA failed — AP fallback %s, 192.168.4.1, "
                  "ch %u\n",
                  ap.c_str(), espnow_channel);
  }
  MDNS.begin(MDNS_NAME);
  esp_wifi_set_channel(espnow_channel, WIFI_SECOND_CHAN_NONE);

  if (esp_now_init() != ESP_OK) {
    Serial.println("[airbuzz] FATAL: esp_now_init failed");
    return;
  }
  esp_now_register_recv_cb(on_espnow_recv);
  esp_now_peer_info_t peer{};
  memset(peer.peer_addr, 0xFF, 6);
  peer.channel = espnow_channel;
  peer.encrypt = false;
  esp_now_add_peer(&peer);

  ws.onEvent([](AsyncWebSocket *s, AsyncWebSocketClient *c,
                AwsEventType type, void *arg, uint8_t *data, size_t len) {
    (void)s; (void)arg; (void)data; (void)len;
    if (type == WS_EVT_CONNECT) {
      Serial.printf("[ws] client connected id=%lu\n", (unsigned long)c->id());
    }
  });
  server.addHandler(&ws);
  setup_routes();
  server.begin();
  Serial.printf("[airbuzz] host_single ready — REST :80, WS /ws, "
                "ESP-NOW ch %u\n",
                espnow_channel);
}

void loop() {
  ws.cleanupClients();
  check_status_transitions();
  // End of the 15 ms fairness window: lock once, with the full
  // ranked list. The lock (and the controllers' LED change) happens
  // here, not on the first press.
  if (winner_set && !lock_sent &&
      (int32_t)(millis() - window_ends_ms) >= 0) {
    finalize_lock();
  }
  // Beacon so controllers can find this host's channel at boot.
  if (millis() - last_beacon_ms >= BEACON_INTERVAL_MS) {
    last_beacon_ms = millis();
    broadcast_beacon();
  }
  delay(1);
}
