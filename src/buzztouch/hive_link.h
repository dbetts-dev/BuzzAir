#pragma once

// The Hive over ESP-NOW (packet.h HostLinePacket, Hive fw 1.2.0+): no
// wire. The board finds the Hive by its beacon and follows its channel;
// both sides swap the JSON lines the Pi and the Hive swap over USB, and
// the Hive sends a roster of controllers in place of its status line.
#include <Arduino.h>
#include <ArduinoJson.h>

#include "packet.h"

using HiveLineFn = void (*)(JsonDocument &line, const char *raw);

void hive_begin(HiveLineFn on_line);
// idle: no round open, so a firmware update from the Hive may run.
void hive_loop(bool idle);
bool hive_updating();  // a firmware update is coming in
void hive_send(const char *line);  // one JSON object, no newline
bool hive_heard(uint32_t within_ms = 3000);  // the Hive's beacon, lately
void hive_set_echo(bool on);
// What the screen is doing (packet.h HOST_MODE_*), sent in every hello:
// the Hive (1.3.0+) takes game lines only in party mode and sends a
// podium the real game's judge lines.
void hive_set_mode(uint8_t mode);  // copy the lines both ways to USB serial
