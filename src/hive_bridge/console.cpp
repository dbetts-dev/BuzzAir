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

constexpr size_t BACKLOG = 20;        // below the SSE queue limit
constexpr uint32_t UNPLUGGED_MS = 12000;  // three missed relay hellos
constexpr size_t MAX_LINE = 8000;

AsyncWebServer web(80);
AsyncEventSource events("/events");
Preferences tag_store;
SemaphoreHandle_t lock;

String log_lines[BACKLOG];
uint32_t seq = 0;
bool hive_open = false;
String hive_mac;
uint32_t last_hello = 0;

double now_s() {
  timeval tv;
  gettimeofday(&tv, nullptr);
  return tv.tv_sec + tv.tv_usec / 1e6;
}

String entry(uint32_t id, const char *dir, const String &line) {
  JsonDocument d;
  d["seq"] = id;
  d["t"] = now_s();
  d["dir"] = dir;
  d["line"] = line;
  String out;
  serializeJson(d, out);
  return out;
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

void add(const char *dir, const String &line) {
  xSemaphoreTake(lock, portMAX_DELAY);
  uint32_t id = ++seq;
  String e = entry(id, dir, line);
  log_lines[id % BACKLOG] = e;
  xSemaphoreGive(lock);
  events.send(e.c_str(), nullptr, id);
}

void on_hive_line(const String &line) {
  // The relay's hello stands in for USB enumeration: it says a Hive is
  // there and gives its MAC.
  if (line.startsWith("{\"relay\"")) {
    JsonDocument d;
    if (deserializeJson(d, line)) return;
    String mac = d["relay"]["hive_mac"] | "";
    last_hello = millis();
    if (!hive_open || mac != hive_mac) {
      hive_open = true;
      hive_mac = mac;
      add("sys", state_line());
    }
    return;
  }
  add("in", line);
}

void collect(AsyncWebServerRequest *, uint8_t *data, size_t len, size_t index,
             size_t total);
String body;

void collect(AsyncWebServerRequest *, uint8_t *data, size_t len, size_t index,
             size_t total) {
  if (index == 0) body = "";
  if (total <= MAX_LINE) body.concat(reinterpret_cast<const char *>(data), len);
}

bool one_object(const String &s) {
  JsonDocument d;
  return s.indexOf('\n') < 0 && !deserializeJson(d, s) && d.is<JsonObject>();
}

void handle_send(AsyncWebServerRequest *req) {
  String line = body;
  body = "";
  line.trim();
  if (!one_object(line)) return req->send(400, "text/plain", "not one JSON object");
  if (!hive_open) return req->send(503, "text/plain", "no BuzzAirHive on USB");
  Serial.println(line);
  add("out", line);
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

}  // namespace

void console_begin() {
  lock = xSemaphoreCreateMutex();
  tag_store.begin("console", false);
  configTime(0, 0, "pool.ntp.org");  // line times shown on the page

  events.onConnect([](AsyncEventSourceClient *c) {
    xSemaphoreTake(lock, portMAX_DELAY);
    uint32_t after = c->lastId();
    c->send(entry(0, "sys", state_line()).c_str());
    uint32_t first = seq > BACKLOG ? seq - BACKLOG + 1 : 1;
    for (uint32_t id = max(first, after + 1); id <= seq; id++)
      c->send(log_lines[id % BACKLOG].c_str(), nullptr, id);
    xSemaphoreGive(lock);
  });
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
  web.on("/bridge", HTTP_GET, [](AsyncWebServerRequest *req) {
    req->send(200, "text/plain",
              "Hive Bridge\nnetwork " + WiFi.SSID() + "\naddress " +
                  WiFi.localIP().toString() + "\nsignal " + WiFi.RSSI() +
                  " dBm\nup " + millis() / 1000 + " s\nHive " +
                  (hive_open ? hive_mac : String("not connected")) +
                  "\nfree heap " + ESP.getFreeHeap() + "\n");
  });
  web.begin();
}

void console_loop() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') {
      line.trim();
      if (line.startsWith("{")) on_hive_line(line);
      line = "";
    } else if (line.length() < MAX_LINE) {
      line += c;
    }
  }
  if (hive_open && millis() - last_hello > UNPLUGGED_MS) {
    hive_open = false;
    add("sys", state_line());
  }
}
