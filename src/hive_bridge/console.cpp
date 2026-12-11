// Kept apart from main.cpp: ESPAsyncWebServer and the setup portal's
// WebServer can't share a file (both define HTTP_GET).
#include "console.h"
#include "hive_port.h"
#include "uplink.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include <Preferences.h>
#include <WiFi.h>
#include <Wire.h>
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
constexpr uint32_t GAUGE_EVERY_MS = 5000;
constexpr uint32_t HEAP_FLOOR = 24000;      // below this, drop the viewers
constexpr uint32_t STATUS_SHARE_MS = 2000;  // viewers share one request
constexpr uint32_t UNPLUGGED_MS = 12000;    // three missed relay hellos

AsyncWebServer web(80);
AsyncEventSource events("/events");
Preferences tag_store;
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

// A message from the game server, on its way to the Hive.
void from_server(const char *line) {
  if (line[0] != '{' || strchr(line, '\n') || !hive_open) return;
  hive_write(line);
  add("out", line);
}

// Uplink settings, typed on the USB port:
//   uplink <url> [token] [noverify]     uplink off
void on_command(const char *line) {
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
  uplink_send(line);
  add("in", line);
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
  d["board"] = "ESP32-S3 Feather";
#endif
  d["fw"] = fw;
  d["ssid"] = WiFi.SSID();
  d["ip"] = WiFi.localIP().toString();
  d["rssi"] = WiFi.RSSI();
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
  String out;
  serializeJson(d, out);
  req->send(200, "application/json", out);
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

#ifndef HIVE_BRIDGE_TFT
  pinMode(PIN_I2C_POWER, OUTPUT);  // the I2C pull-ups
  digitalWrite(PIN_I2C_POWER, HIGH);
  Wire.begin();
  read_gauge();
#endif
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
  web.begin();
  hive_port_begin();
  uplink_begin(from_server);
}

void console_loop() {
  static uint32_t last_remind = 0;
  xSemaphoreTakeRecursive(lock, portMAX_DELAY);
  pump();
  if (millis() - last_remind > REMIND_MS) {
    last_remind = millis();
    announce();
  }
  xSemaphoreGiveRecursive(lock);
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
#ifndef HIVE_BRIDGE_USB_HOST  // there, these lines would be the Hive's
    else if (rx_len)
      on_command(rx);
#endif
    rx_len = 0;
    rx_overflow = false;
  }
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
