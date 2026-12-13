#pragma once

#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>

#include "packet.h"

// The Hive's side of controller firmware updates (packet.h, "Controller
// firmware updates"): broadcasts the staged image to the controllers as
// numbered chunks, resends what they say is missing, and tells them to
// install when all have it.
//
//   {"buzzair":"ota_ctl","action":"start"}            everyone
//   {"buzzair":"ota_ctl","action":"start","only":"AA:BB:CC:DD:EE:FF"}
//   {"buzzair":"ota_ctl","action":"activate"}         install (all READY)
//   {"buzzair":"ota_ctl","action":"abort"}
//   {"buzzair":"ota_ctl","action":"status"}
// Answers {"buzzair":"ota_ctl","ok":true,...} or "ok":false with "error".
// Sending stops while a round, window or test is on and carries on after.

typedef bool (*OtaSendFn)(const uint8_t *data, size_t len);  // broadcast
void ota_ctl_begin(OtaSendFn send);
void ota_ctl_command(JsonDocument &in, JsonDocument &out, bool busy);
void ota_ctl_on_status(const OtaStatusPacket &s);  // from the loop, not the radio callback
void ota_ctl_tick(bool busy);
bool ota_ctl_active();
void ota_ctl_report(JsonObject o);  // for status
