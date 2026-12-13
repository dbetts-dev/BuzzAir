#include "hive_ota.h"

#include <Arduino.h>
#include <Preferences.h>
#include <SHA2Builder.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <mbedtls/base64.h>

namespace {

// The board each Hive build is for. Every Hive image carries this text,
// so an upload is checked for it: a controller's or the Bridge's image,
// or a Hive image for another board, is refused.
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#define HIVE_BOARD "s3-supermini"
constexpr uint16_t CHIP_ID = 9;
#else
#define HIVE_BOARD "xiao-c3"
constexpr uint16_t CHIP_ID = 5;
#endif
const char MARK[] = "BuzzAirImage:hive/" HIVE_BOARD ";";

constexpr uint8_t CRASHES_BEFORE_ROLLBACK = 3;
constexpr uint32_t TRIAL_MS = 60000;

Preferences store;  // "hota": trial, crashes, prev, note
bool trial = false;
String note;

bool running = false;
size_t total = 0, seen = 0;
uint8_t header[16];
size_t mark_at = 0;
bool mark_found = false;
SHA256Builder sha;
uint8_t want[32];
uint32_t restart_at = 0;

void fail(JsonDocument &out, const String &why) {
  if (Update.isRunning()) Update.abort();
  running = false;
  out["ok"] = false;
  out["error"] = why;
}

bool crash_reset() {
  switch (esp_reset_reason()) {
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
      return true;
    default:
      return false;
  }
}

void begin(JsonDocument &in, JsonDocument &out, const char *busy_why) {
  if (busy_why) return fail(out, busy_why);
  if (Update.isRunning()) Update.abort();  // an earlier upload that died
  running = false;
  seen = mark_at = 0;
  mark_found = false;
  total = in["size"] | 0u;
  const char *hex = in["sha256"] | "";
  if (strlen(hex) != 64) return fail(out, "ota_begin needs the image's sha256");
  for (int i = 0; i < 32; i++) {
    char h[3] = {hex[2 * i], hex[2 * i + 1], 0};
    char *end;
    want[i] = static_cast<uint8_t>(strtoul(h, &end, 16));
    if (*end) return fail(out, "bad checksum in the request");
  }
  if (!total) return fail(out, "empty upload");
  if (!Update.begin(total, U_FLASH))
    return fail(out, String("can't start: ") + Update.errorString() +
                         " (the image may not fit the spare slot)");
  sha.begin();
  running = true;
  out["ok"] = true;
  out["off"] = 0;
}

void data(JsonDocument &in, JsonDocument &out) {
  if (!running) return fail(out, "no upload running");
  size_t off = in["off"] | 0u;
  if (off < seen) {  // a repeat of a chunk already taken
    out["ok"] = true;
    out["off"] = seen;
    return;
  }
  if (off != seen) return fail(out, "chunk out of order: expected " + String(seen));
  const char *b64 = in["b64"] | "";
  uint8_t buf[1024 + 8];
  size_t n = 0;
  int rc = mbedtls_base64_decode(buf, sizeof(buf), &n,
                                 reinterpret_cast<const uint8_t *>(b64), strlen(b64));
  if (rc != 0 || !n)
    return fail(out, "bad chunk encoding (" + String(rc) + ", " + String(strlen(b64)) + " chars)");
  for (size_t i = 0; i < n; i++) {
    if (seen + i < sizeof(header)) header[seen + i] = buf[i];
    if (mark_found) continue;
    char c = static_cast<char>(buf[i]);
    if (c == MARK[mark_at]) {
      if (++mark_at == sizeof(MARK) - 1) mark_found = true;
    } else {
      mark_at = c == MARK[0] ? 1 : 0;
    }
  }
  size_t before = seen;
  seen += n;
  if (seen > total) return fail(out, "more data than the size said");
  if (before < sizeof(header) && seen >= sizeof(header)) {
    if (header[0] != 0xE9) return fail(out, "not an ESP32 firmware image (use firmware.bin)");
    uint16_t chip = header[12] | (header[13] << 8);
    if (chip != CHIP_ID) return fail(out, "this image is for a different chip than this Hive's");
  }
  sha.add(buf, n);
  if (Update.write(buf, n) != n) return fail(out, String("write failed: ") + Update.errorString());
  out["ok"] = true;
  out["off"] = seen;
}

void finish(JsonDocument &out) {
  if (!running) return fail(out, "no upload running");
  if (seen != total) return fail(out, "image incomplete: " + String(seen) + " of " + String(total));
  if (!mark_found) return fail(out, "not a Hive image for this board (" HIVE_BOARD ")");
  uint8_t got[32];
  sha.calculate();
  sha.getBytes(got);
  if (memcmp(got, want, 32)) return fail(out, "the image doesn't match its checksum: nothing installed");
  const esp_partition_t *now = esp_ota_get_running_partition();
  if (!Update.end(true)) return fail(out, String("check failed: ") + Update.errorString());
  running = false;
  store.putString("prev", now ? now->label : "");
  store.putUChar("crashes", 0);
  store.putBool("trial", true);
  note = "new firmware on trial for its first minute";
  store.putString("note", note);
  restart_at = millis() + 600;  // lets this reply out first
  out["ok"] = true;
  out["done"] = true;
}

}  // namespace

void hive_ota_boot_check() {
  store.begin("hota", false);
  note = store.getString("note", "");
  trial = store.getBool("trial", false);
  if (!trial) return;
  uint8_t crashes = store.getUChar("crashes", 0) + (crash_reset() ? 1 : 0);
  store.putUChar("crashes", crashes);
  if (crashes < CRASHES_BEFORE_ROLLBACK) return;
  String prev = store.getString("prev", "");
  const esp_partition_t *p = esp_partition_find_first(
      ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, prev.c_str());
  store.putBool("trial", false);
  if (p && esp_ota_set_boot_partition(p) == ESP_OK) {
    store.putString("note", "rolled back: the new firmware crashed 3 times");
    delay(100);
    ESP.restart();
  }
  store.putString("note", "new firmware keeps crashing and no older one was found");
}

void hive_ota_tick() {
  if (restart_at && (int32_t)(millis() - restart_at) >= 0) ESP.restart();
  if (!trial || millis() < TRIAL_MS) return;
  trial = false;
  store.putBool("trial", false);
  esp_ota_mark_app_valid_cancel_rollback();
  note = "updated, new firmware kept";
  store.putString("note", note);
}

void hive_ota_command(const char *cmd, JsonDocument &in, JsonDocument &out,
                      const char *busy_why) {
  out["buzzair"] = "ota";
  // A round starting mid-upload stops it: flash writes must not compete
  // with presses.
  if (busy_why && strcmp(cmd, "ota_abort")) {
    fail(out, busy_why);
  } else if (!strcmp(cmd, "ota_begin")) {
    begin(in, out, busy_why);
  } else if (!strcmp(cmd, "ota_data")) {
    data(in, out);
  } else if (!strcmp(cmd, "ota_end")) {
    finish(out);
  } else {  // ota_abort
    if (Update.isRunning()) Update.abort();
    running = false;
    out["ok"] = true;
    out["off"] = 0;
  }
}

bool hive_ota_busy() { return running; }

void hive_ota_report(JsonObject o) {
  const esp_partition_t *now = esp_ota_get_running_partition();
  const esp_partition_t *next = esp_ota_get_next_update_partition(nullptr);
  o["board"] = HIVE_BOARD;
  o["slot"] = now ? now->label : "?";
  o["room"] = next ? next->size : 0;
  o["trial"] = trial;
  o["busy"] = running;
  if (note.length()) o["note"] = note;
}
