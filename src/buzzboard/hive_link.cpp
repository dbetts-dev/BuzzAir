#include "hive_link.h"

#include "board.h"
#include "config.h"

namespace {
HiveLineFn handler = nullptr;
// A status line with 20 controllers runs to ~9 KB.
constexpr size_t LINE_CAP = 12288;
char *buf = nullptr;
size_t len = 0;
bool overflow = false;
uint32_t last_heard = 0;
bool echo = false;

// Only what the screen uses out of a status line, so a big one parses
// into a small document.
JsonDocument &status_filter() {
  static JsonDocument f;
  if (f.isNull()) {
    f["buzzair"] = true;
    f["fw"] = true;
    f["channel"] = true;
    f["ready"] = true;
    JsonObject c = f["controllers"].add<JsonObject>();
    c["id"] = true;
    c["health"] = true;
    c["rssi"] = true;
    c["battery_mv"] = true;
    c["last_seen_ms"] = true;
  }
  return f;
}

void dispatch() {
  buf[len] = 0;
  last_heard = millis();
  bool status = strstr(buf, "\"buzzair\":\"status\"") != nullptr;
  if (echo && !status) {
    Serial.print("< ");
    Serial.println(buf);
  }
  JsonDocument d;
  DeserializationError err =
      status ? deserializeJson(d, buf, len, DeserializationOption::Filter(status_filter()))
             : deserializeJson(d, buf, len);
  if (!err && d.is<JsonObject>() && handler) handler(d, buf);
}
}  // namespace

void hive_begin(HiveLineFn on_line) {
  handler = on_line;
  buf = static_cast<char *>(malloc(LINE_CAP + 1));
  Serial1.setRxBufferSize(8192);
  Serial1.begin(HIVE_UART_BAUD, SERIAL_8N1, pin::HIVE_RX, pin::HIVE_TX);
}

void hive_loop() {
  while (Serial1.available()) {
    int c = Serial1.read();
    if (c == '\n') {
      if (len && !overflow) dispatch();
      len = 0;
      overflow = false;
    } else if (c != '\r') {
      if (len < LINE_CAP) buf[len++] = static_cast<char>(c);
      else overflow = true;
    }
  }
}

void hive_send(const char *line) {
  Serial1.print(line);
  Serial1.print('\n');
  if (echo) {
    Serial.print("> ");
    Serial.println(line);
  }
}

bool hive_heard(uint32_t within_ms) {
  return last_heard && millis() - last_heard < within_ms;
}

void hive_set_echo(bool on) { echo = on; }
