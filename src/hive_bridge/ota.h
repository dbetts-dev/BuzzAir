#pragma once

#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>

// Firmware updates for the Bridge itself, uploaded from the console's
// Bridge tab. The new image goes to the spare app slot; the running one
// is untouched until the upload is complete and checked.
//
// A new image is on trial for its first minute. If it crashes (panic or
// watchdog) three times before that, the Bridge goes back to the image
// it had before.
void ota_boot_check();  // first thing in setup()
void ota_tick();        // from loop()

// The upload, in pieces as they arrive. Each returns "" when all is well,
// or why the update stopped. Nothing changes until ota_finish() succeeds.
// sha256: 64 hex characters the image must hash to, or nullptr for no check.
const char *ota_start(size_t total, const char *sha256 = nullptr);
const char *ota_write(const uint8_t *data, size_t len);
const char *ota_finish();
void ota_abort();

// For the console's Bridge card: running slot, room, last result.
void ota_report(JsonObject o);
