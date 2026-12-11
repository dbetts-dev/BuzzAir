// Kept apart from main.cpp: ESPAsyncWebServer and the setup portal's
// WebServer can't share a file (both define HTTP_GET).
#include "console.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include <Preferences.h>
#include <WiFi.h>
#include <sys/time.h>

// Embedded from tools/ (platformio.ini), so there is one copy of each.
extern const char PAGE[] asm("_binary_tools_buzzair_console_html_start");
extern const char TAGS[] asm("_binary_tools_console_tags_json_start");

namespace {

// Memory: the buffers here are reserved once at startup (in PSRAM where
// the board has it), sized for 20 controllers. Only the newest status
// reply is kept; the backlog holds short lines.
constexpr size_t BACKLOG = 8;
constexpr size_t SHORT_ENTRY = 1024;
constexpr size_t STATUS_ENTRY = 14336;
constexpr size_t MAX_LINE = 12000;  // a 20-controller status is about 8 KB
constexpr uint32_t REPLAY = 5;      // fits the send queue with the rest
constexpr size_t VIEWERS = 3;
constexpr uint32_t HEAP_FLOOR = 24000;      // below this, drop the viewers
constexpr uint32_t STATUS_SHARE_MS = 2000;  // viewers share one request
constexpr uint32_t UNPLUGGED_MS = 12000;    // three missed relay hellos

AsyncWebServer web(80);
AsyncEventSource events("/events");
Preferences tag_store;
SemaphoreHandle_t lock;

struct Short {
  uint32_t id;  // 0: empty
  char json[SHORT_ENTRY];
};
Short *ring;
size_t ring_next = 0;
char *status_json;  // the newest status reply, as an event
uint32_t status_id = 0;
char *scratch;  // where an event is built
char *rx;       // the line arriving from the Hive
size_t rx_len = 0;
bool rx_overflow = false;

uint32_t seq = 0;
uint32_t oversize = 0, drops = 0, last_status_ask = 0;
const char *fw = "";
bool hive_open = false;
String hive_mac;
uint32_t last_hello = 0;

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

void add(const char *dir, const char *line) {
  bool status = !strcmp(dir, "in") && strstr(line, "\"uptime_s\"") &&
                strstr(line, "\"controllers\"");
  xSemaphoreTake(lock, portMAX_DELAY);
  uint32_t id = ++seq;
  size_t n = entry(scratch, STATUS_ENTRY, id, dir, line);
  if (!n) {
    oversize++;
  } else if (status) {
    memcpy(status_json, scratch, n + 1);
    status_id = id;
  } else if (n < SHORT_ENTRY) {
    ring[ring_next].id = id;
    memcpy(ring[ring_next].json, scratch, n + 1);
    ring_next = (ring_next + 1) % BACKLOG;
  }
  if (n && events.count()) events.send(scratch, nullptr, id);
  xSemaphoreGive(lock);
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
  add("in", line);
}

// A new viewer: the state, a few recent short lines, the newest status,
// in the order they happened.
void greet(AsyncEventSourceClient *c) {
  if (events.count() > VIEWERS) {
    drops++;
    c->close();
    return;
  }
  xSemaphoreTake(lock, portMAX_DELAY);
  uint32_t after = c->lastId();
  if (entry(scratch, STATUS_ENTRY, 0, "sys", state_line().c_str()))
    c->send(scratch);
  bool status_due = status_id > after;
  uint32_t have = 0;
  for (size_t i = 0; i < BACKLOG; i++) have += ring[i].id > after;
  for (size_t i = 0; i < BACKLOG; i++) {  // oldest first
    const Short &s = ring[(ring_next + i) % BACKLOG];
    if (s.id <= after) continue;
    if (have-- > REPLAY) continue;
    if (status_due && status_id < s.id) {
      c->send(status_json, nullptr, status_id);
      status_due = false;
    }
    c->send(s.json, nullptr, s.id);
  }
  if (status_due) c->send(status_json, nullptr, status_id);
  xSemaphoreGive(lock);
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
  Serial.println(line);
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
  d["viewers"] = events.count();
  d["viewer_drops"] = drops;
  d["oversize_lines"] = oversize;
  String out;
  serializeJson(d, out);
  req->send(200, "application/json", out);
}

}  // namespace

void console_begin(const char *fw_version) {
  fw = fw_version;
  lock = xSemaphoreCreateMutex();
  ring = static_cast<Short *>(reserve(BACKLOG * sizeof(Short)));
  status_json = static_cast<char *>(reserve(STATUS_ENTRY));
  scratch = static_cast<char *>(reserve(STATUS_ENTRY));
  rx = static_cast<char *>(reserve(MAX_LINE + 1));
  tag_store.begin("console", false);
  configTime(0, 0, "pool.ntp.org");  // line times shown on the page

  events.onConnect(greet);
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
}

void console_loop() {
  while (Serial.available()) {
    char c = Serial.read();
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
    rx_len = 0;
    rx_overflow = false;
  }
  if (events.count() && ESP.getFreeHeap() < HEAP_FLOOR) {
    drops++;
    events.close();  // pages reconnect by themselves
  }
  if (hive_open && millis() - last_hello > UNPLUGGED_MS) {
    hive_open = false;
    add("sys", state_line().c_str());
  }
}
