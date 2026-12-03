// AirBuzz Host-B — dedicated Wi-Fi gateway (PRODUCTION host).
// No ESP-NOW. One job: serve the REST + WebSocket API to the gaming
// system, and relay arm/reset/lock/unlock to Host-A over UART.
// The game system is the configurator: player names/colours, which
// controllers are armed, round rules. Host-B stores that config and
// passes arm_set[] to Host-A; it never decides a winner.
//
// UART to Host-A: TX GPIO10 -> Host-A RX GPIO20, RX GPIO20 <- Host-A
// TX GPIO10, common GND, 921600 baud, JSON lines.
//   Host-B -> Host-A: {"type":"arm","round_id":12,"arm_set":[...]}
//   Host-A -> Host-B: {"type":"lock",...} / {"type":"hello",...}
//
// API (token in header X-AirBuzz-Token, see config.h):
//   GET  /api/v1/state     — round, state, winner, press log
//   GET  /api/v1/players   — known controllers (MAC -> name/colour/enabled)
//   POST /api/v1/config    — {"mac":"..","name":"..","color":"#FF0000",
//                            "enabled":true}  (colour is the game's choice;
//                            C3 prototype shows it as blink, S3 shows it)
//   POST /api/v1/arm       — {"round_id":12,"arm_set":["AA:.."],
//                            "fairness_window_ms":15,
//                            "early_press_rule":"ignore",
//                            "held_button_rule":"ignore_until_release"}
//   POST /api/v1/reset     POST /api/v1/lock   POST /api/v1/unlock
//   WS   /ws               — events: press / lock / state / hello,
//                            each with player_id, timestamp_ms, delta_ms, rank
// mDNS: airbuzz-host.local. Fallback AP: AirBuzz-XXXX, 192.168.4.1.

#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <ESPAsyncWebServer.h>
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
  String color;  // game-chosen, e.g. "#FF0000"
  bool enabled = true;
  bool seen = false;
};
static Player players[16];
static uint8_t player_count = 0;

static Player *find_player(const String &mac) {
  for (uint8_t i = 0; i < player_count; i++) {
    if (players[i].mac == mac) return &players[i];
  }
  return nullptr;
}

static Player *find_or_add_player(const String &mac) {
  Player *p = find_player(mac);
  if (p) return p;
  if (player_count >= 16) return nullptr;
  p = &players[player_count++];
  p->mac = mac;
  p->name = "Player " + String(player_count);
  p->color = "#FFFFFF";
  p->enabled = true;
  return p;
}

static void ws_broadcast(const String &json) { ws.textAll(json); }

static bool check_token(AsyncWebServerRequest *req) {
  // Placeholder auth: change API_TOKEN in config.h before a real show.
  if (!req->hasHeader("X-AirBuzz-Token")) return false;
  return req->header("X-AirBuzz-Token") == String(API_TOKEN);
}

static void uart_send(const String &json) {
  Serial1.println(json);
  Serial.printf("[host-b] uart -> host-a: %s\n", json.c_str());
}

// --- UART in from Host-A --------------------------------------------------
static void handle_uart_line(const String &line) {
  JsonDocument doc;
  if (deserializeJson(doc, line)) return;
  const char *type = doc["type"];
  if (!type) return;

  if (strcmp(type, "lock") == 0) {
    game_state = GameState::LOCKED;
    current_round = doc["round_id"] | current_round;
    winner_mac = doc["winner"] | "";
    last_lock_json = line;
    ws_broadcast(line);
    Serial.printf("[host-b] lock: %s\n", line.c_str());
  } else if (strcmp(type, "hello") == 0) {
    String mac = doc["mac"] | "";
    Player *p = find_or_add_player(mac);
    if (p) p->seen = true;
    JsonDocument out;
    out["type"] = "hello";
    out["player_id"] = mac;
    String s;
    serializeJson(out, s);
    ws_broadcast(s);
  } else if (strcmp(type, "press_ignored") == 0) {
    ws_broadcast(line);
  }
}

// --- REST -----------------------------------------------------------------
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
    // Note: Host-B has no ESP-NOW, so it has no channel conflict.
    // It only learns the lock after Host-A's fairness window closes.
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

  // POST /api/v1/config — body is JSON, read via onBody.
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
              current_round = doc["round_id"] | (current_round + 1);
              game_state = GameState::ARMED;
              winner_mac = "";
              // Forward to Host-A, preserving arm_set[] exactly.
              JsonDocument out;
              out["type"] = "arm";
              out["round_id"] = current_round;
              if (doc["arm_set"]) out["arm_set"] = doc["arm_set"];
              String s;
              serializeJson(out, s);
              uart_send(s);
              JsonDocument resp;
              resp["ok"] = true;
              resp["round_id"] = current_round;
              String r;
              serializeJson(resp, r);
              req->send(200, "application/json", r);
              JsonDocument ev;
              ev["type"] = "state";
              ev["state"] = "armed";
              ev["round_id"] = current_round;
              String e;
              serializeJson(ev, e);
              ws_broadcast(e);
            });

  auto simple_post = [](const char *path, const char *uart_type) {
    server.on(path, HTTP_POST, [uart_type](AsyncWebServerRequest *req) {
      if (!check_token(req)) {
        req->send(401, "application/json", "{\"error\":\"unauthorized\"}");
        return;
      }
      JsonDocument doc;
      doc["type"] = uart_type;
      String s;
      serializeJson(doc, s);
      uart_send(s);
      if (strcmp(uart_type, "reset") == 0) {
        game_state = GameState::IDLE;
        winner_mac = "";
      }
      req->send(200, "application/json", "{\"ok\":true}");
    });
  };
  simple_post("/api/v1/reset", "reset");
  simple_post("/api/v1/lock", "lock");
  simple_post("/api/v1/unlock", "unlock");

  server.onNotFound([](AsyncWebServerRequest *req) {
    req->send(404, "application/json", "{\"error\":\"not found\"}");
  });
}

void setup() {
  Serial.begin(115200);  // USB debug
  Serial1.begin(HOST_UART_BAUD, SERIAL_8N1, HOST_UART_RX_PIN,
                HOST_UART_TX_PIN);
  delay(500);
  Serial.println("\n[airbuzz] host-b starting (Wi-Fi gateway, no ESP-NOW)");

  // Wi-Fi: STA first, AP fallback if it cannot join in ~10 s.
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
  if (MDNS.begin(MDNS_NAME)) {
    Serial.println("[airbuzz] mDNS: airbuzz-host.local");
  }

  ws.onEvent([](AsyncWebSocket *s, AsyncWebSocketClient *c,
                AwsEventType type, void *arg, uint8_t *data, size_t len) {
    (void)s;
    (void)arg;
    (void)data;
    (void)len;
    if (type == WS_EVT_CONNECT) {
      Serial.printf("[ws] client connected id=%u\n", c->id());
    }
  });
  server.addHandler(&ws);
  setup_routes();
  server.begin();
  Serial.println("[airbuzz] host-b ready — REST on :80, WS on /ws");
}

void loop() {
  ws.cleanupClients();
  static String line;
  while (Serial1.available()) {
    char c = (char)Serial1.read();
    if (c == '\n') {
      if (line.length() > 0) handle_uart_line(line);
      line = "";
    } else if (c != '\r') {
      line += c;
      if (line.length() > 1024) line = "";
    }
  }
  delay(1);
}
