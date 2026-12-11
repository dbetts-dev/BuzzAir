// The WebSocket itself is Links2004's WebSockets library. It runs in its
// own task: a TLS handshake takes seconds and must not stall the Hive
// link or the console.
#include "uplink.h"

#include <Arduino.h>
#include <Preferences.h>
#include <WebSocketsClient.h>
#include <WiFi.h>
#include <freertos/message_buffer.h>

// The certificate authorities built into the Arduino core. Passed
// explicitly: given none, the library accepts any certificate.
extern const uint8_t ca_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t ca_end[] asm("_binary_x509_crt_bundle_end");

namespace {

constexpr size_t MAX_UP = 2048;     // longer lines (status) stay local
constexpr size_t QUEUE = 8192;      // about 100 presses
constexpr size_t PER_TURN = 20;     // lines sent before listening again
constexpr uint32_t RETRY_MS = 2000;

struct Config {
  String url, token;
  bool verify = true;
};

Preferences store;
WebSocketsClient ws;
Config config;
volatile bool changed = false;
volatile bool up = false;
SemaphoreHandle_t config_lock;
MessageBufferHandle_t queue;
void (*deliver)(const char *) = nullptr;
uint32_t sent = 0, received = 0, dropped = 0, connects = 0;
char *line;  // line taken from the queue

struct Target {
  bool tls;
  String host, path;
  uint16_t port;
};

bool parse(const String &url, Target &t) {
  int at;
  if (url.startsWith("ws://")) {
    t.tls = false;
    at = 5;
  } else if (url.startsWith("wss://")) {
    t.tls = true;
    at = 6;
  } else {
    return false;
  }
  int slash = url.indexOf('/', at);
  String hostport = slash < 0 ? url.substring(at) : url.substring(at, slash);
  t.path = slash < 0 ? "/" : url.substring(slash);
  int colon = hostport.indexOf(':');
  t.host = colon < 0 ? hostport : hostport.substring(0, colon);
  t.port = colon < 0 ? (t.tls ? 443 : 80) : hostport.substring(colon + 1).toInt();
  return t.host.length() && t.port;
}

void on_event(WStype_t type, uint8_t *data, size_t) {
  switch (type) {
    case WStype_CONNECTED:
      while (xMessageBufferReceive(queue, line, MAX_UP, 0)) {
      }  // nothing old goes out
      connects++;
      up = true;
      Serial.println("[hive_bridge] uplink connected");
      break;
    case WStype_DISCONNECTED:
      if (up) Serial.println("[hive_bridge] uplink lost");
      up = false;
      break;
    case WStype_TEXT:
      received++;
      deliver(reinterpret_cast<const char *>(data));  // null-terminated
      break;
    default:
      break;
  }
}

void start(const Config &c) {
  Target t;
  if (!parse(c.url, t)) return;
  String headers = "Origin: hive-bridge";
  if (c.token.length()) headers += "\r\nAuthorization: Bearer " + c.token;
  ws.setExtraHeaders(headers.c_str());
  if (!t.tls)
    ws.begin(t.host.c_str(), t.port, t.path.c_str(), "");
  else if (c.verify)
    ws.beginSslWithBundle(t.host.c_str(), t.port, t.path.c_str(), ca_start,
                          ca_end - ca_start, "");
  else
    ws.beginSSL(t.host.c_str(), t.port, t.path.c_str(), "", "");  // bench only
  ws.onEvent(on_event);
  ws.setReconnectInterval(RETRY_MS);
  ws.enableHeartbeat(5000, 3000, 2);
}

void task(void *) {
  Config c;
  bool running = false;
  for (;;) {
    if (changed) {
      xSemaphoreTake(config_lock, portMAX_DELAY);
      c = config;
      changed = false;
      xSemaphoreGive(config_lock);
      if (running) ws.disconnect();
      up = false;
      running = c.url.length();
      if (running) start(c);
    }
    if (!running || WiFi.status() != WL_CONNECTED) {
      vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }
    ws.loop();
    // Wait here for a line, briefly, so a press leaves at once.
    TickType_t wait = pdMS_TO_TICKS(5);
    for (size_t i = 0; up && i < PER_TURN; i++) {
      size_t len = xMessageBufferReceive(queue, line, MAX_UP, wait);
      if (!len) break;
      if (ws.sendTXT(line, len))
        sent++;
      else
        dropped++;
      wait = 0;
    }
    if (!up) vTaskDelay(pdMS_TO_TICKS(20));
  }
}

}  // namespace

void uplink_begin(void (*to_hive)(const char *line)) {
  deliver = to_hive;
  line = static_cast<char *>(malloc(MAX_UP));
  queue = xMessageBufferCreate(QUEUE);
  config_lock = xSemaphoreCreateMutex();
  store.begin("uplink", false);
  config.url = store.getString("url", "");
  config.token = store.getString("token", "");
  config.verify = store.getBool("verify", true);
  changed = true;
  xTaskCreate(task, "uplink", 8192, nullptr, 2, nullptr);
}

void uplink_send(const char *text) {
  if (!up) return;
  size_t n = strlen(text);
  if (n >= MAX_UP) return;
  if (xMessageBufferSend(queue, text, n, 0) != n) dropped++;
}

bool uplink_set(const char *url, const char *token, bool verify) {
  Target t;
  bool off = !strcmp(url, "off");
  if (!off && !parse(url, t)) return false;
  xSemaphoreTake(config_lock, portMAX_DELAY);
  config.url = off ? "" : url;
  config.token = off ? "" : token;
  config.verify = verify;
  store.putString("url", config.url);
  store.putString("token", config.token);
  store.putBool("verify", config.verify);
  changed = true;
  xSemaphoreGive(config_lock);
  return true;
}

// Never the token.
void uplink_report(JsonDocument &d) {
  JsonObject u = d["uplink"].to<JsonObject>();
  xSemaphoreTake(config_lock, portMAX_DELAY);
  u["url"] = config.url;
  u["verify"] = config.verify;
  xSemaphoreGive(config_lock);
  u["up"] = up;
  u["sent"] = sent;
  u["received"] = received;
  u["dropped"] = dropped;
  u["connects"] = connects;
}
