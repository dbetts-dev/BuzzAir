#pragma once

// The Hive on the wire: the same UART a Bridge uses (921600 8N1, one
// JSON object per line both ways). The Hive takes game lines on its UART
// exactly as on USB, so party mode needs no Hive change.
#include <Arduino.h>
#include <ArduinoJson.h>

using HiveLineFn = void (*)(JsonDocument &line, const char *raw);

void hive_begin(HiveLineFn on_line);
void hive_loop();
void hive_send(const char *line);  // one JSON object, no newline
bool hive_heard(uint32_t within_ms = 6000);  // any line from the Hive lately
void hive_set_echo(bool on);  // copy Hive lines to USB serial
