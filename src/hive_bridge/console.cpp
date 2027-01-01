// Kept apart from main.cpp: ESPAsyncWebServer and the setup portal's
// WebServer can't share a file (both define HTTP_GET).
#include "console.h"
#include "identify_led.h"
#include "hive_port.h"
#include "judge.h"
#include "ota.h"
#include "uplink.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include <Preferences.h>
#include <WiFi.h>
#include <Wire.h>
#include <mbedtls/base64.h>
#include <sys/time.h>

// Embedded from tools/ (platformio.ini), so there is one copy of each.
extern const char PAGE[] asm("_binary_tools_buzzair_console_html_start");
extern const char TAGS[] asm("_binary_tools_console_tags_json_start");

namespace {

// Memory: the buffers here are reserved once at startup (in PSRAM where
// the board has it), sized for 20 controllers. Only the newest status
// reply is kept; the backlog holds short lines.
constexpr size_t BACKLOG = 128;     // most short lines kept
constexpr size_t ARENA = 16384;     // the bytes they share
constexpr size_t SHORT_ENTRY = 1024;
constexpr size_t STATUS_ENTRY = 14336;
constexpr size_t MAX_LINE = 12000;  // a 20-controller status is about 8 KB
constexpr uint32_t REPLAY = 5;      // short lines a new page is given
constexpr size_t BATCH = 5600;      // lines packed into one message
constexpr size_t IN_FLIGHT = 4;     // under the library's 8-message queue
constexpr uint32_t REMIND_MS = 20000;
constexpr uint32_t ORPHAN_MS = 30000;   // no server this long: close the window
constexpr int HIVE_LABELS = 20;
constexpr uint32_t GAUGE_EVERY_MS = 5000;
constexpr uint32_t HEAP_FLOOR = 24000;      // below this, drop the viewers
constexpr uint32_t STATUS_SHARE_MS = 2000;  // viewers share one request
constexpr uint32_t UNPLUGGED_MS = 12000;    // three missed relay hellos

AsyncWebServer web(80);
AsyncEventSource events("/events");
Preferences tag_store;
Preferences settings;  // shared with Wi-Fi setup
String password;  // blank: no sign-in
String session;   // the cookie that proves one signed in
uint32_t last_wrong = 0;
bool testing = false;  // the console started a test on the Hive
SemaphoreHandle_t lock;
SemaphoreHandle_t hive_lock;  // one writer to the Hive at a time

struct Short {
  uint32_t id;  // 0: empty
  uint16_t at, len;  // where in the arena
};
char *arena;  // short events, end to end, oldest overwritten
size_t arena_head = 0;
Short *ring;
size_t ring_next = 0;
char *status_json;  // the newest status reply, as an event
uint32_t status_id = 0;
char *scratch;  // where an event is built
char *batch;    // several events in one message, as a JSON array
char *rx;       // the line arriving from the Hive
size_t rx_len = 0;
bool rx_overflow = false;

uint32_t seq = 0;
uint32_t sent_id = 0;  // newest event the live page has been given
uint32_t missed = 0;   // short lines overwritten before they went out
uint32_t oversize = 0, drops = 0, last_status_ask = 0;
const char *fw = "";
bool hive_open = false;
String hive_mac;
uint32_t last_hello = 0;
String owner;        // the session id of the page that is live
String retired[8];   // ids taken over: refused if they come back
size_t retired_next = 0;
AsyncEventSourceClient *live = nullptr;  // the only stream fed
float battery_v = 0, battery_pct = 0;

// The S3 Feather's MAX17048 fuel gauge.
#ifndef HIVE_BRIDGE_TFT
bool gauge_read(uint8_t reg, uint16_t &value) {
  Wire.beginTransmission(0x36);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(0x36, 2) != 2) return false;
  value = Wire.read() << 8;
  value |= Wire.read();
  return true;
}
#endif

void read_gauge() {
#ifndef HIVE_BRIDGE_TFT
  uint16_t v, soc;
  if (gauge_read(0x02, v) && gauge_read(0x04, soc)) {
    battery_v = v * 78.125e-6f;
    battery_pct = soc / 256.0f;
  } else {
    battery_v = battery_pct = 0;
  }
#endif
}

void *reserve(size_t n) {
  void *p = psramFound() ? ps_calloc(1, n) : calloc(1, n);
  if (!p) {
    Serial.println("[hive_bridge] out of memory at startup");
    abort();
  }
  return p;
}

double now_s() {
  timeval tv;
  gettimeofday(&tv, nullptr);
  return tv.tv_sec + tv.tv_usec / 1e6;
}

// Builds one event in `out`; 0 if it doesn't fit.
size_t entry(char *out, size_t size, uint32_t id, const char *dir,
             const char *line) {
  JsonDocument d;
  d["seq"] = id;
  d["t"] = now_s();
  d["dir"] = dir;
  d["line"] = line;
  if (measureJson(d) >= size) return 0;
  return serializeJson(d, out, size);
}

String state_line() {
  JsonDocument d;
  d["console"] = hive_open ? "open" : "closed";
  d["port"] = "USB";
  d["hive_mac"] = hive_mac.length() ? hive_mac.c_str() : nullptr;
  d["bridge"] = nullptr;
  d["game_active"] = false;
  d["locked"] = false;
  String out;
  serializeJson(d, out);
  return out;
}

// The oldest event after `after`: a short line, or the newest status.
const char *next_event(uint32_t after, uint32_t &id) {
  const char *json = nullptr;
  id = 0;
  for (size_t i = 0; i < BACKLOG; i++)
    if (ring[i].id > after && (!id || ring[i].id < id)) {
      id = ring[i].id;
      json = arena + ring[i].at;
    }
  if (status_id > after && (!id || status_id < id)) {
    id = status_id;
    json = status_json;
  }
  return json;
}

// Hands the live page what it hasn't had, oldest first, only as fast as
// it takes it. Whatever has piled up goes in one message (a JSON array),
// so a burst of presses costs a few messages, not hundreds. Call with the
// lock held.
void pump() {
  while (live && live->packetsWaiting() < IN_FLIGHT && ESP.getFreeHeap() > HEAP_FLOOR) {
    uint32_t id, last = 0;
    size_t len = 1;
    const char *json = next_event(sent_id, id);
    if (!json) break;
    const char *only = json;
    size_t count = 0;
    batch[0] = '[';
    while (json) {
      size_t n = strlen(json);
      if (len + n + 2 >= BATCH) break;
      if (count++) batch[len++] = ',';
      memcpy(batch + len, json, n);
      len += n;
      last = id;
      json = next_event(last, id);
    }
    batch[len++] = ']';
    batch[len] = 0;
    // A single event, or one too big to pack, goes as it is.
    const char *out = count > 1 ? batch : only;
    if (count < 2) next_event(sent_id, last);
    if (!live->send(out, nullptr, last)) break;
    sent_id = last;
  }
}

// Old pages close themselves on this; writing to a dead one lets TCP
// notice and free its connection.
void announce() {
  if (owner.isEmpty()) return;
  JsonDocument who;
  who["owner"] = owner;
  String line;
  serializeJson(who, line);
  if (entry(scratch, STATUS_ENTRY, 0, "sys", line.c_str()))
    events.send(scratch);
}

void add(const char *dir, const char *line) {
  bool status = !strcmp(dir, "in") && strstr(line, "\"uptime_s\"") &&
                strstr(line, "\"controllers\"");
  xSemaphoreTakeRecursive(lock, portMAX_DELAY);
  uint32_t id = ++seq;
  size_t n = entry(scratch, STATUS_ENTRY, id, dir, line);
  if (!n) {
    oversize++;
  } else if (status) {
    memcpy(status_json, scratch, n + 1);
    status_id = id;
  } else if (n < SHORT_ENTRY) {
    if (arena_head + n + 1 > ARENA) arena_head = 0;
    // Whatever this overwrites is gone: the slot and the bytes.
    for (size_t i = 0; i < BACKLOG; i++) {
      Short &e = ring[i];
      if (!e.id) continue;
      if (i == ring_next || (e.at < arena_head + n + 1 && arena_head < e.at + e.len)) {
        if (live && e.id > sent_id) missed++;
        e.id = 0;
      }
    }
    ring[ring_next] = {id, static_cast<uint16_t>(arena_head), static_cast<uint16_t>(n + 1)};
    memcpy(arena + arena_head, scratch, n + 1);
    arena_head += n + 1;
    ring_next = (ring_next + 1) % BACKLOG;
  }
  pump();
  // Too long for the queue and not a status: send it now.
  if (n >= SHORT_ENTRY && !status && live) {
    live->send(scratch, nullptr, id);
    sent_id = id;
  }
  xSemaphoreGiveRecursive(lock);
}

void hive_write(const char *line) {
  xSemaphoreTake(hive_lock, portMAX_DELAY);
  hive_port().print(line);
  hive_port().print('\n');
  xSemaphoreGive(hive_lock);
}

void to_hive(const char *line) {
  if (!hive_open) return;
  hive_write(line);
  add("out", line);
}

// A judge event goes to the game server as it is, and to the Hive in the
// shape Brian's hardwareInput.ts gives the Pico: no list of who may buzz,
// only who to show as locked out.
void on_judge(JsonDocument &event) {
  JsonDocument up;
  up["judge"] = event;
  String out;
  serializeJson(up, out);
  uplink_send(out.c_str());

  // The Hive acts on these three; the rest would only crowd the link and
  // the console, a few lines for every press.
  if (event["type"] != "WINDOW_STATE" && event["type"] != "BUZZ_ACCEPTED" &&
      event["type"] != "RESET")
    return;
  JsonObject p = event["payload"];
  bool listed = p["eligibleControllers"].is<JsonArray>();
  bool locked = p["lockedOutControllers"].is<JsonArray>();
  if (event["type"] == "WINDOW_STATE" && (listed || locked)) {
    // A listed window: everyone not on the list is out ([] = all out).
    // A window for everyone: only those who buzzed early are out.
    JsonDocument eligible, locked_out;
    eligible.set(p["eligibleControllers"]);
    locked_out.set(p["lockedOutControllers"]);
    p.remove("eligibleControllers");
    p.remove("lockedOutControllers");
    JsonArray failed = p["failedControllers"].to<JsonArray>();
    if (p["earlyBuzzPenalty"].as<bool>()) {
      if (listed) {
        for (int i = 1; i <= HIVE_LABELS; i++) {
          String id(i);
          bool may = false;
          for (JsonVariant v : eligible.as<JsonArray>()) may |= v.as<String>() == id;
          if (!may) failed.add(id);
        }
      } else {
        for (JsonVariant v : locked_out.as<JsonArray>()) failed.add(v.as<String>());
      }
    }
  }
  out = "";
  serializeJson(event, out);
  to_hive(out.c_str());
}

// The server learns the window state afresh each time the link comes up.
void on_link_up() {
  JsonDocument d;
  d["judge"]["type"] = "WINDOW_STATE";
  judge_state(d["judge"]["payload"].to<JsonObject>());
  String out;
  serializeJson(d, out);
  uplink_send(out.c_str());
}

// A new password signs every browser out. A blank one means none.
void use_password(const String &next, bool changed) {
  password = next;
  if (changed || session.isEmpty()) {
    session = String(esp_random(), HEX) + String(esp_random(), HEX) +
              String(esp_random(), HEX) + String(esp_random(), HEX);
    settings.putString("session", session);
  }
}

bool signed_in(AsyncWebServerRequest *req) {
  if (password.isEmpty()) return true;
  if (!req->hasHeader("Cookie")) return false;
  String cookies = "; " + req->header("Cookie") + ";";
  return cookies.indexOf("; hb=" + session + ";") >= 0;
}

// The console's own sign-in page: the browser's built-in box left a blank
// screen on an iPhone and said nothing about a wrong password.
void login_page(AsyncWebServerRequest *req, int code, const char *message) {
  String page =
      "<!DOCTYPE html><html><head><meta charset=utf-8>"
      "<meta name=viewport content=\"width=device-width,initial-scale=1\">"
      "<title>BuzzAir Console</title><style>"
      "body{font:16px/1.4 -apple-system,sans-serif;margin:0 auto;max-width:340px;"
      "padding:24px;background:#15110c;color:#fff}"
      "input,button{box-sizing:border-box;width:100%;font-size:16px;padding:12px;"
      "margin:6px 0;border-radius:8px;border:0}"
      "button{background:#f2b632;font-weight:700}p{color:#ff8080}"
      "</style></head><body><h2>BuzzAir Console</h2>";
  if (*message) page += String("<p>") + message + "</p>";
  page +=
      "<form method=POST action=/login><label>Password"
      "<input type=password name=password autofocus autocomplete=current-password>"
      "</label><button>Sign in</button></form></body></html>";
  req->send(code, "text/html; charset=utf-8", page);
}

void handle_login(AsyncWebServerRequest *req) {
  // One try every two seconds slows guessing.
  if (last_wrong && millis() - last_wrong < 2000)
    return login_page(req, 429, "Wait a moment, then try again.");
  String given = req->hasParam("password", true) ? req->getParam("password", true)->value() : "";
  given.trim();
  if (!password.isEmpty() && given != password) {
    last_wrong = millis();
    return login_page(req, 401, "Wrong password.");
  }
  AsyncWebServerResponse *r = req->beginResponse(303);
  r->addHeader("Location", "/");
  r->addHeader("Set-Cookie", "hb=" + session +
                   "; Path=/; Max-Age=31536000; HttpOnly; SameSite=Strict");
  req->send(r);
}

// Every request goes through here, the live stream too.
void gate(AsyncWebServerRequest *req, ArMiddlewareNext next) {
  if (req->url() == "/login" || signed_in(req)) return next();
  if (req->url() == "/") return login_page(req, 200, "");
  req->send(401, "text/plain", "sign in first");
}

// While a round is open only reads and stopping a test get through: a
// test mutes real presses or makes false ones.
bool allowed_in_round(JsonDocument &d) {
  const char *what = d["buzzair"] | "";
  if (!strcmp(what, "status") || !strcmp(what, "labels")) return true;
  return !strcmp(what, "test") && !strcmp(d["mode"] | "", "stop");
}

// {"cmd":..., "id":n, "body":{...}} from the relay: what the Pi took over
// HTTP. Answered with the window state.
void server_command(JsonDocument &d) {
  const char *cmd = d["cmd"] | "";
  const char *led = !strcmp(cmd, "led-effect")  ? "LED_EFFECT"
                    : !strcmp(cmd, "led-test")  ? "LED_TEST"
                    : !strcmp(cmd, "led-pixel") ? "LED_PIXEL"
                                                : nullptr;
  if (led) {
    JsonDocument out;
    out["event"] = led;
    for (JsonPair kv : d["body"].as<JsonObject>()) out[kv.key()] = kv.value();
    String line;
    serializeJson(out, line);
    to_hive(line.c_str());
  } else {
    // A round starting ends any test the console left running.
    if (testing && !strcmp(cmd, "open-window")) {
      to_hive("{\"buzzair\":\"test\",\"mode\":\"stop\"}");
      testing = false;
    }
    if (!judge_command(cmd, d["body"])) return;
  }
  JsonDocument reply;
  reply["reply"] = d["id"];
  judge_state(reply["state"].to<JsonObject>());
  String line;
  serializeJson(reply, line);
  uplink_send(line.c_str());
}

// The server can send only the judge's commands, never a line for the
// Hive: the console's settings and tests stay local.
void from_server(const char *line) {
  JsonDocument d;
  if (!deserializeJson(d, line) && d["cmd"].is<const char *>()) server_command(d);
}

// A button press, for the judge. With no server and no window open the
// bridge stays out of the way and the Hive behaves as it does alone.
void judge_line(const char *line) {
  if (!strstr(line, "\"controllerId\"") || !(uplink_up() || judge_window_open())) return;
  JsonDocument d;
  if (deserializeJson(d, line) || d.size() != 1) return;
  const char *id = d["controllerId"] | "";
  if (*id) judge_buzz(id);
}

// Uplink settings, typed on the USB port (the console's VPS relay card,
// handle_uplink below, is the usual way in now):
//   uplink <url> [token] [noverify]     uplink off
void on_command(const char *line) {
  // password <text>     password off
  if (!strncmp(line, "password ", 9)) {
    String next = line + 9;
    next.trim();
    if (next == "off") next = "";
    settings.putString("conpw", next);
    use_password(next, true);
    Serial.printf("[hive_bridge] console password %s\n", next.length() ? "set" : "off");
    return;
  }
  if (strncmp(line, "uplink ", 7)) return;
  String rest = line + 7;
  rest.trim();
  bool verify = true;
  if (rest.endsWith(" noverify")) {
    verify = false;
    rest.remove(rest.length() - 9);
  }
  int space = rest.indexOf(' ');
  String url = space < 0 ? rest : rest.substring(0, space);
  String token = space < 0 ? "" : rest.substring(space + 1);
  token.trim();
  Serial.printf("[hive_bridge] uplink %s\n",
                uplink_set(url.c_str(), token.c_str(), verify) ? "saved" : "bad url");
}

// --- Updating the Hive over the wire -----------------------------------
// The page sends the Hive's image in 1 KB pieces; each is passed to the
// Hive as a JSON line and the request is answered with the Hive's reply.
// The Hive checks the image and installs it; the Bridge only carries it.
AsyncWebServerRequestPtr hota_req;  // the request waiting for the Hive (paused)
bool hota_waiting = false;
uint32_t hota_deadline = 0;
uint8_t hota_buf[1100];
size_t hota_len = 0;

bool hota_reply(const char *line) {
  if (!hota_waiting) return false;
  hota_waiting = false;
  auto r = hota_req.lock();
  if (!r) return true;  // the page gave up
  JsonDocument d;
  bool ok = !deserializeJson(d, line) && d["ok"] == true;
  if (ok)
    r->send(200, "application/json", line);
  else
    r->send(400, "text/plain", String(d["error"] | "the Hive said no"));
  return true;
}

void hota_body(AsyncWebServerRequest *, uint8_t *data, size_t len, size_t index,
               size_t total) {
  if (index == 0) hota_len = 0;
  if (total <= 1024 && index + len <= sizeof(hota_buf)) {
    memcpy(hota_buf + index, data, len);
    hota_len = index + len;
  }
}

void handle_hota(AsyncWebServerRequest *req) {
  const String step = req->url().substring(req->url().lastIndexOf('/') + 1);
  if (!hive_open) return req->send(503, "text/plain", "no BuzzAirHive on the wire");
  if (judge_window_open()) return req->send(409, "text/plain", "a round is open: wait until it ends");
  if (hota_waiting) return req->send(409, "text/plain", "the Hive is still answering the last piece");
  String line;
  if (step == "begin") {
    if (!req->hasParam("size") || !req->hasParam("sha256"))
      return req->send(400, "text/plain", "begin needs size and sha256");
    line = "{\"buzzair\":\"ota_begin\",\"size\":" + req->getParam("size")->value() +
           ",\"sha256\":\"" + req->getParam("sha256")->value() + "\"" +
           // An image for the controllers (S3, XIAO C3, XIAO C5), BuzzLight or BuzzTouch,
           // kept by the Hive for its radio carousel; without "for" it is the Hive's own.
           (req->hasParam("for") && (req->getParam("for")->value() == "controller" ||
                                     req->getParam("for")->value() == "controller_c3" ||
                                     req->getParam("for")->value() == "controller_c5" ||
                                     req->getParam("for")->value() == "buzzlight" ||
                                     req->getParam("for")->value() == "buzztouch")
                ? ",\"for\":\"" + req->getParam("for")->value() + "\""
                : "") +
           "}";
  } else if (step == "data") {
    if (!req->hasParam("off") || !hota_len) return req->send(400, "text/plain", "no data in the request");
    unsigned char out[1500];
    size_t n = 0;
    mbedtls_base64_encode(out, sizeof(out) - 1, &n, hota_buf, hota_len);
    out[n] = 0;
    line = "{\"buzzair\":\"ota_data\",\"off\":" + req->getParam("off")->value() +
           ",\"b64\":\"" + reinterpret_cast<char *>(out) + "\"}";
    hota_len = 0;
  } else if (step == "end") {
    line = "{\"buzzair\":\"ota_end\"}";
  } else {
    line = "{\"buzzair\":\"ota_abort\"}";
  }
  hota_req = req->pause();
  hota_waiting = true;
  hota_deadline = millis() + (step == "end" ? 20000 : 4000);
  // A leading newline ends any half line left on the wire (the Bridge's
  // own start-up can leave one), so the Hive reads this one whole.
  hive_write(("\n" + line).c_str());
}

void on_hive_line(const char *line) {
  // The relay's hello stands in for USB enumeration: it says a Hive is
  // there and gives its MAC.
  if (!strncmp(line, "{\"relay\"", 8)) {
    JsonDocument d;
    if (deserializeJson(d, line)) return;
    String mac = d["relay"]["hive_mac"] | "";
    last_hello = millis();
    if (!hive_open || mac != hive_mac) {
      hive_open = true;
      hive_mac = mac;
      add("sys", state_line().c_str());
    }
    return;
  }
  // The Hive's answer to a firmware chunk goes back to the page waiting
  // for it, not into the log.
  if (strstr(line, "\"buzzair\":\"ota\"") && hota_reply(line)) return;
  // The server hears what it heard from the Pi: the judge's events, and
  // that the countdown ran out. Everything else stays here.
  if (strstr(line, "\"CLOCK_EXPIRED\"")) uplink_send("{\"event\":\"CLOCK_EXPIRED\"}");
  add("in", line);
  judge_line(line);
}

bool is_retired(const String &id) {
  for (const String &r : retired)
    if (r == id) return true;
  return false;
}

// Runs before a connection joins. One session is live, the newest; an
// older page is told so and closes, and is refused if it comes back.
// Nothing here closes a stream: the library can't do that safely.
bool admit(AsyncWebServerRequest *req) {
  String id = req->hasParam("id") ? req->getParam("id")->value().substring(0, 16) : "";
  xSemaphoreTakeRecursive(lock, portMAX_DELAY);
  bool ok = id.isEmpty() ? owner.isEmpty() : !is_retired(id);
  if (!ok) {
    drops++;
  } else if (id != owner) {
    if (!owner.isEmpty()) {
      retired[retired_next] = owner;
      retired_next = (retired_next + 1) % 8;
    }
    owner = id;
    announce();  // reaches only the pages already there
  }
  xSemaphoreGiveRecursive(lock);
  return ok;
}

// The accepted stream: the state, a few recent short lines and the newest
// status, in order. Only this stream is sent anything from now on.
void greet(AsyncEventSourceClient *c) {
  xSemaphoreTakeRecursive(lock, portMAX_DELAY);
  live = c;
  uint32_t after = c->lastId();
  if (entry(scratch, STATUS_ENTRY, 0, "sys", state_line().c_str()))
    c->send(scratch);
  // Replay from just before the REPLAY newest short lines.
  sent_id = after;
  for (size_t i = 0; i < BACKLOG; i++) {
    uint32_t newer = 0;
    for (size_t j = 0; j < BACKLOG; j++) newer += ring[j].id > ring[i].id;
    if (ring[i].id && newer == REPLAY) sent_id = max(sent_id, ring[i].id);
  }
  pump();
  xSemaphoreGiveRecursive(lock);
}

void gone(AsyncEventSourceClient *c) {
  xSemaphoreTakeRecursive(lock, portMAX_DELAY);
  if (c == live) live = nullptr;
  xSemaphoreGiveRecursive(lock);
}

String body;

void collect(AsyncWebServerRequest *, uint8_t *data, size_t len, size_t index,
             size_t total) {
  if (index == 0) body = "";
  if (total <= 4000) body.concat(reinterpret_cast<const char *>(data), len);
}

void handle_send(AsyncWebServerRequest *req) {
  String line = body;
  body = "";
  line.trim();
  JsonDocument d;
  if (line.indexOf('\n') >= 0 || deserializeJson(d, line) || !d.is<JsonObject>())
    return req->send(400, "text/plain", "not one JSON object");
  if (!hive_open) return req->send(503, "text/plain", "no BuzzAirHive on USB");
  if (judge_window_open() && !allowed_in_round(d))
    return req->send(409, "text/plain", "a round is open: tests and settings wait until it ends");
  if (d["buzzair"] == "test") testing = d["mode"] != "stop";
  // Every open page asks for status; one request serves them all, since
  // the reply goes to everyone.
  if (d["buzzair"] == "status") {
    if (millis() - last_status_ask < STATUS_SHARE_MS) return req->send(204);
    last_status_ask = millis();
  }
  hive_write(line.c_str());
  add("out", line.c_str());
  req->send(204);
}

void handle_tags_post(AsyncWebServerRequest *req) {
  String tags = body;
  body = "";
  JsonDocument d;
  if (deserializeJson(d, tags) || !d.is<JsonObject>() || tags.length() > 3900)
    return req->send(400, "text/plain", "tags must be a small JSON object");
  tag_store.putString("tags", tags);
  req->send(204);
}

// The page's Hive Bridge card.
void handle_bridge(AsyncWebServerRequest *req) {
  JsonDocument d;
#ifdef HIVE_BRIDGE_TFT
  d["board"] = "ESP32-S2 TFT Feather";
#else
#if defined(HIVE_BRIDGE_S3SM)
  d["board"] = "ESP32-S3 SuperMini";
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
  d["board"] = "XIAO ESP32-C3";
#else
  d["board"] = "ESP32-S3 Feather";
#endif
#endif
  d["fw"] = fw;
  bool ap = WiFi.getMode() == WIFI_AP;
  d["ssid"] = ap ? WiFi.softAPSSID() : WiFi.SSID();
  d["ip"] = ap ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
  d["rssi"] = ap ? 0 : WiFi.RSSI();
  d["uptime_s"] = millis() / 1000;
  d["free_heap"] = ESP.getFreeHeap();
  d["min_free_heap"] = ESP.getMinFreeHeap();
  d["viewers"] = live ? 1 : 0;
  d["streams"] = events.count();
  d["viewer_drops"] = drops;
  d["oversize_lines"] = oversize;
  d["missed_lines"] = missed;
  if (battery_v > 0) {
    d["battery_v"] = roundf(battery_v * 100) / 100;
    d["battery_pct"] = static_cast<int>(battery_pct + 0.5f);
  }
  uplink_report(d);
#ifdef HIVE_BRIDGE_UART
  d["link"] = hive_link_usb() ? "usb" : "uart";
#endif
  d["ap"] = ap;
  d["password"] = !password.isEmpty();
  d["round_open"] = judge_window_open();
  ota_report(d["ota"].to<JsonObject>());
  String out;
  serializeJson(d, out);
  req->send(200, "application/json", out);
}


// Blink this board's LED, or the Hive's.
void handle_identify(AsyncWebServerRequest *req) {
  identify_led_start();
  req->send(204);
}

// Restart a moment after the reply has gone out.
uint32_t restart_at = 0;

#if defined(HIVE_BRIDGE_UART)
constexpr bool link_is_usb_build() { return false; }
#else
constexpr bool link_is_usb_build() { return true; }
#endif

// Point the Bridge at a relay, or turn it off: {"url":..., "token":...,
// "verify":bool}. The same setting as `uplink <url> [token] [noverify]`
// typed on the serial line (on_command, above) -- this is the console's
// own way in, for a phone or laptop with no serial cable. No restart:
// uplink_set() hands the change to the uplink task directly.
void handle_uplink(AsyncWebServerRequest *req) {
  String line = body;
  body = "";
  JsonDocument d;
  if (deserializeJson(d, line) || !d["url"].is<const char *>())
    return req->send(400, "text/plain", "url is required");
  if (judge_window_open())
    return req->send(409, "text/plain", "a round is open: wait until it ends");
  bool ok = uplink_set(d["url"].as<const char *>(), d["token"] | "", d["verify"] | true);
  if (!ok)
    return req->send(400, "text/plain",
                      "bad address: use ws://host[:port]/path, wss://..., or \"off\"");
  req->send(204);
}

// Switch where the Hive is: {"link":"uart"} or {"link":"usb"}.
void handle_hivelink(AsyncWebServerRequest *req) {
  String line = body;
  body = "";
  JsonDocument d;
#ifndef HIVE_BRIDGE_UART
  return req->send(404, "text/plain", "this build has one Hive link");
#endif
  if (deserializeJson(d, line) || (d["link"] != "uart" && d["link"] != "usb"))
    return req->send(400, "text/plain", "link must be uart or usb");
  if (judge_window_open())
    return req->send(409, "text/plain", "a round is open: wait until it ends");
  settings.putString("hivelink", d["link"].as<const char *>());
  restart_at = millis() + 800;
  req->send(204);
}

// A new firmware.bin for this board, sent as the raw request body. It is
// written to the spare slot as it arrives; a round opening stops it, and
// so does anything that isn't a Bridge image for this board.
AsyncWebServerRequest *ota_req = nullptr;  // the upload being written
String ota_error;
bool ota_done = false;

void ota_body(AsyncWebServerRequest *req, uint8_t *data, size_t len, size_t index,
              size_t total) {
  if (index == 0) {
    // The body arrives before the sign-in gate runs, so check here too.
    if (!signed_in(req)) return;
    ota_req = req;  // a newer upload replaces an older one
    ota_done = false;
    ota_error = "";
    if (judge_window_open()) {
      ota_abort();
      ota_error = "a round is open: wait until it ends";
      return;
    }
    String sum = req->hasParam("sha256") ? req->getParam("sha256")->value() : "";
    const char *e = ota_start(total, sum.c_str());
    if (*e) ota_error = e;
  }
  if (req != ota_req || ota_error.length()) return;
  if (judge_window_open()) {
    ota_abort();
    ota_error = "a round opened: the update stopped, nothing changed";
    return;
  }
  const char *e = ota_write(data, len);
  if (!*e && index + len == total) e = ota_finish();
  if (*e) ota_error = e;
  else if (index + len == total) ota_done = true;
}

void handle_ota(AsyncWebServerRequest *req) {
  if (!ota_req) return req->send(400, "text/plain", "no firmware in the request");
  if (req != ota_req) return req->send(409, "text/plain", "another upload took over");
  ota_req = nullptr;
  if (ota_error.length()) return req->send(400, "text/plain", ota_error);
  if (!ota_done) {
    ota_abort();
    return req->send(400, "text/plain", "the upload was cut short: nothing changed");
  }
  restart_at = millis() + 1500;
  req->send(200, "text/plain", "installed: restarting");
}

// Back to Wi-Fi setup: the Bridge restarts as its own network with the
// setup page.
void handle_wifisetup(AsyncWebServerRequest *req) {
  if (judge_window_open())
    return req->send(409, "text/plain", "a round is open: wait until it ends");
  settings.putString("mode", "setup");
  restart_at = millis() + 800;
  req->send(204);
}

}  // namespace

void console_begin(const char *fw_version) {
  fw = fw_version;
  lock = xSemaphoreCreateRecursiveMutex();
  hive_lock = xSemaphoreCreateMutex();
  ring = static_cast<Short *>(reserve(BACKLOG * sizeof(Short)));
  arena = static_cast<char *>(reserve(ARENA));
  status_json = static_cast<char *>(reserve(STATUS_ENTRY));
  scratch = static_cast<char *>(reserve(STATUS_ENTRY));
  rx = static_cast<char *>(reserve(MAX_LINE + 1));
  batch = static_cast<char *>(reserve(BATCH));
  tag_store.begin("console", false);
  configTime(0, 0, "pool.ntp.org");  // line times shown on the page

#if !defined(HIVE_BRIDGE_TFT) && defined(PIN_I2C_POWER)  // only the Feather has a gauge
  pinMode(PIN_I2C_POWER, OUTPUT);  // the I2C pull-ups
  digitalWrite(PIN_I2C_POWER, HIGH);
  Wire.begin();
  read_gauge();
#endif
  settings.begin("hivebridge", false);
  session = settings.getString("session", "");
  use_password(settings.getString("conpw", ""), false);
  web.addMiddleware(gate);
  web.on("/login", HTTP_POST, handle_login);
  events.authorizeConnect(admit);
  events.onConnect(greet);
  events.onDisconnect(gone);
  web.addHandler(&events);
  web.on("/", HTTP_GET, [](AsyncWebServerRequest *req) {
    req->send(200, "text/html; charset=utf-8",
              reinterpret_cast<const uint8_t *>(PAGE), strlen(PAGE));
  });
  web.on("/tags", HTTP_GET, [](AsyncWebServerRequest *req) {
    req->send(200, "application/json", tag_store.getString("tags", TAGS));
  });
  web.on("/tags", HTTP_POST, handle_tags_post, nullptr, collect);
  web.on("/send", HTTP_POST, handle_send, nullptr, collect);
  web.on("/bridge", HTTP_GET, handle_bridge);
  web.on("/hivelink", HTTP_POST, handle_hivelink, nullptr, collect);
  web.on("/uplink", HTTP_POST, handle_uplink, nullptr, collect);
  web.on("/wifisetup", HTTP_POST, handle_wifisetup);
  web.on("/identify", HTTP_POST, handle_identify);
  web.on("/ota", HTTP_POST, handle_ota, nullptr, ota_body);
  for (const char *step : {"/hive-ota/begin", "/hive-ota/data", "/hive-ota/end", "/hive-ota/abort"})
    web.on(step, HTTP_POST, handle_hota, nullptr, hota_body);
  web.begin();
  hive_port_begin();
  judge_begin(on_judge);
  uplink_begin(from_server, on_link_up);
}

void console_loop() {
  identify_led_tick();
  if (restart_at && millis() > restart_at) ESP.restart();
  static uint32_t last_remind = 0;
  xSemaphoreTakeRecursive(lock, portMAX_DELAY);
  pump();
  if (millis() - last_remind > REMIND_MS) {
    last_remind = millis();
    announce();
  }
  xSemaphoreGiveRecursive(lock);
  // A window nobody can reach any more is closed, so the Hive's lights
  // don't stay armed.
  static uint32_t last_up = 0;
  if (uplink_up() || !judge_window_open())
    last_up = millis();
  else if (millis() - last_up > ORPHAN_MS)
    judge_command("reset", JsonVariantConst());
  if (hota_waiting && (int32_t)(millis() - hota_deadline) >= 0) {
    hota_waiting = false;
    if (auto r = hota_req.lock()) r->send(504, "text/plain", "the Hive didn't answer");
  }
  Stream &hive = hive_port();
  while (hive.available()) {
    char c = hive.read();
    if (c != '\n') {
      if (rx_len < MAX_LINE)
        rx[rx_len++] = c;
      else
        rx_overflow = true;  // drop it whole: half a line is not JSON
      continue;
    }
    while (rx_len && rx[rx_len - 1] == '\r') rx_len--;
    rx[rx_len] = 0;
    if (rx_overflow)
      oversize++;
    else if (rx[0] == '{')
      on_hive_line(rx);
#if !defined(HIVE_BRIDGE_USB_HOST)  // else these are the Hive's
    else if (rx_len && (hive_link_usb() || link_is_usb_build()))
      on_command(rx);
#endif
    rx_len = 0;
    rx_overflow = false;
  }
#ifdef HIVE_BRIDGE_UART
  // The Hive has the UART, so settings are typed on this board's USB.
  static String typed;
  while (!hive_link_usb() && Serial.available()) {
    char c = Serial.read();
    if (c == '\n') {
      typed.trim();
      if (typed.length()) on_command(typed.c_str());
      typed = "";
    } else if (typed.length() < 256) {
      typed += c;
    }
  }
#endif
  static uint32_t last_gauge = 0;
  if (millis() - last_gauge > GAUGE_EVERY_MS) {
    last_gauge = millis();
    read_gauge();
  }
  if (hive_open && millis() - last_hello > UNPLUGGED_MS) {
    hive_open = false;
    add("sys", state_line().c_str());
  }
}
