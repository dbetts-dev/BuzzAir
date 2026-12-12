#include "ota.h"

#include <Arduino.h>
#include <Preferences.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <SHA2Builder.h>

namespace {

// The board each Bridge build is for. Two builds for the same board
// (with or without screen, UART or relay) can replace each other.
#if defined(HIVE_BRIDGE_TFT)
#define BRIDGE_BOARD "s2-tft-feather"
#elif defined(HIVE_BRIDGE_S3SM)
#define BRIDGE_BOARD "s3-supermini"
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
#define BRIDGE_BOARD "xiao-c3"
#else
#define BRIDGE_BOARD "s3-feather"
#endif

// Every Bridge image carries this text, so an upload is checked for it:
// a controller's or the Hive's image, or a Bridge image for another
// board, is refused. Its first letter appears nowhere else in it, which
// keeps the search below simple.
const char MARK[] = "BuzzAirImage:hive_bridge/" BRIDGE_BOARD ";";

// Chip id in the image header (byte 12): what esptool writes for each.
#if defined(CONFIG_IDF_TARGET_ESP32S3)
constexpr uint16_t CHIP_ID = 9;
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
constexpr uint16_t CHIP_ID = 5;
#elif defined(CONFIG_IDF_TARGET_ESP32S2)
constexpr uint16_t CHIP_ID = 2;
#else
constexpr uint16_t CHIP_ID = 0;
#endif

constexpr uint8_t CRASHES_BEFORE_ROLLBACK = 3;
constexpr uint32_t TRIAL_MS = 60000;

Preferences store;  // "ota": trial, crashes, prev, note
bool trial = false;
String note;  // the last update's result, shown on the Bridge card

// Upload state.
bool running = false;
size_t seen = 0;
uint8_t header[16];
size_t mark_at = 0;  // how much of MARK the bytes so far end with
bool mark_found = false;
String error;
SHA256Builder sha;
bool want_sha = false;
uint8_t want[32];

const char *fail(const String &why) {
  error = why;
  ota_abort();
  return error.c_str();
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

}  // namespace

void ota_boot_check() {
  store.begin("ota", false);
  note = store.getString("note", "");
  trial = store.getBool("trial", false);
  if (!trial) return;
  uint8_t crashes = store.getUChar("crashes", 0) + (crash_reset() ? 1 : 0);
  store.putUChar("crashes", crashes);
  if (crashes < CRASHES_BEFORE_ROLLBACK) return;
  // The new image keeps crashing: boot the one it replaced.
  String prev = store.getString("prev", "");
  const esp_partition_t *p = esp_partition_find_first(
      ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, prev.c_str());
  store.putBool("trial", false);
  if (p && esp_ota_set_boot_partition(p) == ESP_OK) {
    store.putString("note", "rolled back: the new firmware crashed 3 times");
    Serial.println("[ota] new firmware crashed 3 times, going back to " + prev);
    delay(100);
    ESP.restart();
  }
  store.putString("note", "new firmware keeps crashing and no older one was found");
}

void ota_tick() {
  if (!trial || millis() < TRIAL_MS) return;
  trial = false;
  store.putBool("trial", false);
  // Also tells the bootloader, where its own rollback is on.
  esp_ota_mark_app_valid_cancel_rollback();
  note = "updated, new firmware kept";
  store.putString("note", note);
  Serial.println("[ota] new firmware ran a minute: kept");
}

const char *ota_start(size_t total, const char *sha256) {
  if (Update.isRunning()) Update.abort();  // an earlier upload that died
  running = false;
  seen = 0;
  mark_at = 0;
  mark_found = false;
  error = "";
  want_sha = false;
  if (sha256 && *sha256) {
    if (strlen(sha256) != 64) return fail("bad checksum in the request");
    for (int i = 0; i < 32; i++) {
      char h[3] = {sha256[2 * i], sha256[2 * i + 1], 0};
      char *end;
      want[i] = static_cast<uint8_t>(strtoul(h, &end, 16));
      if (*end) return fail("bad checksum in the request");
    }
    sha.begin();
    want_sha = true;
  }
  if (!total) return fail("empty upload");
  if (!Update.begin(total, U_FLASH))
    return fail(String("can't start: ") + Update.errorString() +
                " (the image may not fit the spare slot)");
  running = true;
  Serial.printf("[ota] receiving %u bytes\n", (unsigned)total);
  return "";
}

const char *ota_write(const uint8_t *data, size_t len) {
  if (!running) return error.length() ? error.c_str() : "no upload running";
  for (size_t i = 0; i < len; i++) {
    if (seen + i < sizeof(header)) header[seen + i] = data[i];
    if (mark_found) continue;
    char c = static_cast<char>(data[i]);
    if (c == MARK[mark_at]) {
      if (++mark_at == sizeof(MARK) - 1) mark_found = true;
    } else {
      mark_at = c == MARK[0] ? 1 : 0;
    }
  }
  size_t before = seen;
  seen += len;
  if (before < sizeof(header) && seen >= sizeof(header)) {
    if (header[0] != 0xE9) return fail("not an ESP32 firmware image (use firmware.bin)");
    uint16_t chip = header[12] | (header[13] << 8);
    if (chip != CHIP_ID)
      return fail("this image is for a different chip than this Bridge's");
  }
  if (want_sha) sha.add(data, len);
  if (Update.write(const_cast<uint8_t *>(data), len) != len)
    return fail(String("write failed: ") + Update.errorString());
  return "";
}

const char *ota_finish() {
  if (!running) return error.length() ? error.c_str() : "no upload running";
  if (!mark_found)
    return fail("not a Hive Bridge image for this board (" BRIDGE_BOARD ")");
  if (want_sha) {
    uint8_t got[32];
    sha.calculate();
    sha.getBytes(got);
    want_sha = false;
    if (memcmp(got, want, 32)) return fail("the image doesn't match its checksum: nothing installed");
  }
  const esp_partition_t *now = esp_ota_get_running_partition();
  if (!Update.end(true)) return fail(String("check failed: ") + Update.errorString());
  running = false;
  store.putString("prev", now ? now->label : "");
  store.putUChar("crashes", 0);
  store.putBool("trial", true);
  note = "new firmware on trial for its first minute";
  store.putString("note", note);
  Serial.printf("[ota] %u bytes written, restarting into the new image\n", (unsigned)seen);
  return "";
}

void ota_abort() {
  want_sha = false;
  if (Update.isRunning()) Update.abort();
  running = false;
}

void ota_report(JsonObject o) {
  const esp_partition_t *now = esp_ota_get_running_partition();
  const esp_partition_t *next = esp_ota_get_next_update_partition(nullptr);
  o["board"] = BRIDGE_BOARD;
  o["slot"] = now ? now->label : "?";
  o["room"] = next ? next->size : 0;
  o["trial"] = trial;
  o["busy"] = running;
  if (note.length()) o["note"] = note;
}
