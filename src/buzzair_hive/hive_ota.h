#pragma once

#include <ArduinoJson.h>
#include <esp_partition.h>
#include <stddef.h>
#include <stdint.h>

// Firmware updates for BuzzAirHive itself, pushed over the wire by the
// Hive Bridge (or any laptop) as JSON lines. The image goes to the spare
// app slot; the running one is untouched until the whole image has
// arrived and matches its checksum.
//
//   {"buzzair":"ota_begin","size":1027600,"sha256":"<64 hex>"}
//   {"buzzair":"ota_data","off":0,"b64":"<up to 1 KB of image, base64>"}
//   {"buzzair":"ota_end"}                 (installs, restarts)
//   {"buzzair":"ota_abort"}
//
// Each answers {"buzzair":"ota","ok":true,"off":N} (N = bytes taken so
// far) or {"buzzair":"ota","ok":false,"error":"..."}. A repeated chunk
// is acknowledged again, not written twice.
//
// A new image is on trial for its first minute. If it crashes (panic or
// watchdog) three times before that, the Hive goes back to the image it
// had before.
void hive_ota_boot_check();  // first thing in setup()
void hive_ota_tick();        // from loop(): trial end, restart

// Handles one of the four commands; fills `out` with the reply.
// busy_why: non-null while a round is on, which refuses ota_begin.
void hive_ota_command(const char *cmd, JsonDocument &in, JsonDocument &out,
                      const char *busy_why);
bool hive_ota_busy();  // an upload is running

// For status: running slot, room, trial, last result.
void hive_ota_report(JsonObject o);

// An image for the controllers: send ota_begin with "for":"controller"
// and the same ota_data / ota_end. It is checked and kept in the spare
// slot (not installed); ota_end answers "staged":true. ota_ctl.cpp
// broadcasts it. Any Hive update, or another staging, replaces it.
bool hive_ota_staged(size_t *size, uint8_t sha256[32], const esp_partition_t **part);
// What the staged image is for: "controller", "buzzlight" (the strip) or
// "buzztouch" (the touch screen).
const char *hive_ota_staged_kind();
void hive_ota_set_ctl_running(bool on);  // a carousel is using the slot
