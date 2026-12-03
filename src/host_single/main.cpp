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
  bool seen = false;
};
static Player players[16];
static uint8_t player_count = 0;

struct RankedPress {
  uint8_t mac[6];
  uint32_t ts_us;
  int32_t delta_ms;
};
static RankedPress ranked[16];
static uint8_t ranked_count = 0;
static uint8_t winner_mac_bytes[6] = {0};
static bool winner_set = false;
static bool lock_sent = false;
static uint32_t window_ends_ms = 0;
static uint8_t armed_macs[16][6];
static uint8_t armed_count = 0;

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
    p["timestamp_ms"] = (int32_t)(ranked[i].ts_us / 1000);
    p["rank"] = i + 1;
  }
  serializeJson(doc, last_lock_json);
  ws.textAll(last_lock_json);
  winner_mac = m;
  Serial.printf("[host] lock sent winner=%s presses=%u\n", m, ranked_count);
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
  broadcast_command(CMD_ARM, round_id, armed_macs, armed_count);
  Serial.printf("[host] ARM round=%u armed_count=%u\n", round_id, armed_count);
}

static void on_espnow_recv(const esp_now_recv_info_t *info,
                           const uint8_t *data, int len) {
  (void)info;
  if (len < 1) return;
  if (data[0] == PKT_HELLO && len >= (int)sizeof(HelloPacket)) {
    const auto *h = reinterpret_cast<const HelloPacket *>(data);
    char m[18];
    mac_to_str(h->mac, m, sizeof(m));
    Player *p = find_or_add_player(m);
    if (p) p->seen = true;
    JsonDocument doc;
    doc["type"] = "hello";
    doc["player_id"] = m;
    String s;
    serializeJson(doc, s);
    ws.textAll(s);
    return;
  }
  if (data[0] != PKT_PRESS || len < (int)sizeof(PressPacket)) return;
  const auto *pkt = reinterpret_cast<const PressPacket *>(data);
  if (game_state != GameState::ARMED || !is_armed_mac(pkt->mac) ||
      pkt->round_id != current_round) {
    return;
  }
  if (!winner_set) {
    winner_set = true;
    memcpy(winner_mac_bytes, pkt->mac, 6);
    ranked[0].ts_us = pkt->ts_us;
    memcpy(ranked[0].mac, pkt->mac, 6);
    ranked[0].delta_ms = 0;
    ranked_count = 1;
    game_state = GameState::LOCKED;
    window_ends_ms = millis() + FAIRNESS_WINDOW_MS;
    broadcast_command(CMD_LOCK, current_round, &winner_mac_bytes, 1);
    char m[18];
    mac_to_str(pkt->mac, m, sizeof(m));
    Serial.printf("[host] LOCK winner=%s ts_us=%lu\n", m,
                  (unsigned long)pkt->ts_us);
  } else if (ranked_count < 16) {
    int32_t delta_ms = (int32_t)(pkt->ts_us - ranked[0].ts_us) / 1000;
    if (delta_ms < 0) delta_ms = 0;
    ranked[ranked_count].ts_us = pkt->ts_us;
    memcpy(ranked[ranked_count].mac, pkt->mac, 6);
    ranked[ranked_count].delta_ms = delta_ms;
    ranked_count++;
    for (int i = ranked_count - 1; i > 1; i--) {
      if (ranked[i].delta_ms < ranked[i - 1].delta_ms) {
        RankedPress tmp = ranked[i];
        ranked[i] = ranked[i - 1];
        ranked[i - 1] = tmp;
      }
    }
    ranked[0].delta_ms = 0;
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
                                                    : "locked";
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
      p["player_id"] = players[i].mac;
      p["name"] = players[i].name;
      p["color"] = players[i].color;
      p["enabled"] = players[i].enabled;
      p["seen"] = players[i].seen;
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
        broadcast_command(CMD_RESET, current_round, nullptr, 0);
      } else if (cmd == CMD_LOCK) {
        game_state = GameState::LOCKED;
        broadcast_command(CMD_LOCK, current_round,
                          winner_set ? &winner_mac_bytes : nullptr,
                          winner_set ? 1 : 0);
      } else if (cmd == CMD_UNLOCK) {
        game_state = GameState::ARMED;
        broadcast_command(CMD_UNLOCK, current_round, nullptr, 0);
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

  // Wi-Fi first (STA, AP fallback), then ESP-NOW on the same channel.
  // NOTE: in production these are two boards for exactly this reason.
  WiFi.mode(WIFI_AP_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 10000) {
    delay(250);
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("[airbuzz] STA connected, IP=%s\n",
                  WiFi.localIP().toString().c_str());
  } else {
    String mac_nocolon = WiFi.macAddress();
    mac_nocolon.replace(":", "");
    String ap = String(AP_SSID_PREFIX) + mac_nocolon.substring(8);
    WiFi.softAP(ap.c_str(), AP_PASSWORD);
    Serial.printf("[airbuzz] STA failed — AP fallback %s, 192.168.4.1\n",
                  ap.c_str());
  }
  MDNS.begin(MDNS_NAME);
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

  ws.onEvent([](AsyncWebSocket *s, AsyncWebSocketClient *c,
                AwsEventType type, void *arg, uint8_t *data, size_t len) {
    (void)s; (void)arg; (void)data; (void)len;
    if (type == WS_EVT_CONNECT) {
      Serial.printf("[ws] client connected id=%u\n", c->id());
    }
  });
  server.addHandler(&ws);
  setup_routes();
  server.begin();
  Serial.println("[airbuzz] host_single ready — REST :80, WS /ws, ESP-NOW ch 6");
}

void loop() {
  ws.cleanupClients();
  if (winner_set && !lock_sent &&
      (int32_t)(millis() - window_ends_ms) >= 0) {
    lock_sent = true;
    send_lock_event();
  }
  delay(1);
}
