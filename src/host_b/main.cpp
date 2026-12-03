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
//   GET  /api/v1/players   — known controllers + heartbeat telemetry
//   GET  /api/v1/health    — pre-show check: ready, counts, status
//   POST /api/v1/config    — {"mac":"..","name":"..","color":"#FF0000",
//                            "enabled":true}  (colour is the game's choice;
//                            C3 prototype shows it as blink, S3 shows it)
//   POST /api/v1/arm       — {"round_id":12,"arm_set":["AA:.."],
//                            "fairness_window_ms":15,
//                            "early_press_rule":"ignore",
//                            "held_button_rule":"ignore_until_release"}
//   POST /api/v1/reset     POST /api/v1/lock   POST /api/v1/unlock
//   WS   /ws               — events: press / lock / state / hello /
//                            heartbeat (status change only, not every 5 s)
// mDNS: airbuzz-host.local. Fallback AP: AirBuzz-XXXX, 192.168.4.1.

#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <ESPAsyncWebServer.h>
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

static void ws_broadcast(const String &json);

struct Player {
  String mac;
  String name;
  String color;  // game-chosen, e.g. "#FF0000"
  bool enabled = true;
  bool seen = false;  // kept for API compat; use status for liveness
  // Heartbeat telemetry, relayed from Host-A over UART. last_seen_ms
  // is Host-B's receipt time — a UART line arriving proves the
  // controller was alive at Host-A just before that.
  uint32_t last_seen_ms = 0;
  int16_t rssi_dbm = -127;
  uint32_t last_hello_seq = 0;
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
  ws_broadcast(s);
}

static void check_status_transitions() {
  uint32_t now = millis();
  if (now - last_status_check_ms < 1000) return;
  last_status_check_ms = now;
  for (uint8_t i = 0; i < player_count; i++) {
    send_heartbeat_event(&players[i], players[i].status);
  }
}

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
  // Placeholder auth: set AIRBUZZ_API_TOKEN in secrets.h before a real show.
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
  } else if (strcmp(type, "hello") == 0 || strcmp(type, "heartbeat") == 0) {
    String mac = doc["mac"] | "";
    if (mac.length() == 0) return;
    bool is_new = find_player(mac) == nullptr;
    Player *p = find_or_add_player(mac);
    if (!p) return;
    LinkStatus old = player_status(p);
    p->last_seen_ms = millis();
    p->seen = true;
    if (doc["rssi_dbm"]) p->rssi_dbm = doc["rssi_dbm"].as<int16_t>();
    if (doc["uptime_s"]) p->uptime_ms = doc["uptime_s"].as<uint32_t>() * 1000;
    if (doc["hello_seq"]) p->last_hello_seq = doc["hello_seq"].as<uint32_t>();
    if (doc["missed_hellos"]) p->missed_hellos = doc["missed_hellos"].as<uint32_t>();
    if (doc["press_count"]) p->press_count = doc["press_count"].as<uint32_t>();
    if (doc["channel"]) p->channel = doc["channel"].as<uint8_t>();
    if (doc["battery_mv"]) p->battery_mv = doc["battery_mv"].as<int16_t>();
    if (doc["fw_version"]) {
      String fw = doc["fw_version"].as<String>();
      strncpy(p->fw_version, fw.c_str(), sizeof(p->fw_version) - 1);
      p->fw_version[sizeof(p->fw_version) - 1] = '\0';
    }
    // WS: hello only on first sighting or offline -> alive; heartbeat
    // only on status change. Never every 5 s per controller.
    if (strcmp(type, "hello") == 0 && (is_new || old == LinkStatus::OFFLINE)) {
      JsonDocument out;
      out["type"] = "hello";
      out["player_id"] = mac;
      out["status"] = link_status_name(player_status(p));
      out["last_seen_age_s"] = 0;
      out["rssi_dbm"] = p->rssi_dbm;
      out["uptime_s"] = (int32_t)(p->uptime_ms / 1000);
      out["hello_seq"] = p->last_hello_seq;
      out["missed_hellos"] = p->missed_hellos;
      out["press_count"] = p->press_count;
      out["channel"] = p->channel;
      String s;
      serializeJson(out, s);
      ws_broadcast(s);
    }
    send_heartbeat_event(p, old);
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
      player_to_json(p, &players[i]);
    }
    String out;
    serializeJson(doc, out);
    req->send(200, "application/json", out);
  });

  // Pre-show health check. Host-B has no ESP-NOW radio, so
  // espnow_channel is null here — Host-A is fixed to channel 6
  // (ESPNOW_CHANNEL); host_single reports its actual channel.
  // ready == true only when at least one controller is known and
  // every known controller is alive.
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
    doc["espnow_channel"] = nullptr;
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
  check_status_transitions();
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
