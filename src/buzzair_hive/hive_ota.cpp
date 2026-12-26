#include "hive_ota.h"

#include <Arduino.h>
#include <Preferences.h>
#include <SHA2Builder.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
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
// Staging: an image for the controllers, kept in the spare slot (not
// installed) for the carousel in ota_ctl.cpp to broadcast.
// Built when needed from pieces, so this text is not in the Hive's own
// image (a Hive image must not pass as a controller image).
char CTL_MARK[40];
// What a staged image is for: 0 S3 controllers, 1 BuzzLight (classic
// ESP32), 2 BuzzTouch (ESP32-C5), 3/4 XIAO C3/C5 controllers. The marks are built from pieces at
// begin(), like CTL_MARK.
struct StageKind {
  const char *name, *mark_dir, *mark_board, *label;
  uint16_t chip;
};
const StageKind KINDS[] = {
    {"controller", "controller/", "s3;", "controller", 9},
    {"buzzlight", "buzzlight/", "esp32;", "BuzzLight", 0},
    {"buzztouch", "buzztouch/", "esp32c5;", "BuzzTouch", 23},
    // XIAO controllers (fw 1.6.0): stage with "for":"controller_c3" /
    // "controller_c5", then start ota_ctl as for the S3 (no target).
    // Appended so stored stg_kind indexes keep their meaning.
    {"controller_c3", "controller/", "c3;", "C3 controller", 5},
    {"controller_c5", "controller/", "c5;", "C5 controller", 23},
};
uint8_t stage_kind = 0;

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
bool staging = false;
const esp_partition_t *stage_part = nullptr;
size_t erased_upto = 0;
const char *mark = MARK;
size_t mark_len = sizeof(MARK) - 1;
bool ctl_running_flag = false;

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
  const char *for_what = in["for"] | "";
  staging = false;
  for (uint8_t k = 0; k < sizeof(KINDS) / sizeof(KINDS[0]); k++)
    if (!strcmp(for_what, KINDS[k].name)) {
      staging = true;
      stage_kind = k;
    }
  // Built from pieces so these texts are not in the Hive's own image.
  snprintf(CTL_MARK, sizeof(CTL_MARK), "%s%s%s", "BuzzAirImage:", KINDS[stage_kind].mark_dir, KINDS[stage_kind].mark_board);
  mark = staging ? CTL_MARK : MARK;
  mark_len = staging ? strlen(CTL_MARK) : sizeof(MARK) - 1;
  // Either kind of upload uses the spare slot: whatever was staged there is gone.
  store.putUInt("stg_size", 0);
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
  if (staging) {
    if (ctl_running_flag) return fail(out, "a controller update is running: abort it first");
    stage_part = esp_ota_get_next_update_partition(nullptr);
    if (!stage_part || total > stage_part->size) return fail(out, "the image does not fit the spare slot");
    erased_upto = 0;
  } else if (!Update.begin(total, U_FLASH))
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
    if (c == mark[mark_at]) {
      if (++mark_at == mark_len) mark_found = true;
    } else {
      mark_at = c == mark[0] ? 1 : 0;
    }
  }
  size_t before = seen;
  seen += n;
  if (seen > total) return fail(out, "more data than the size said");
  if (before < sizeof(header) && seen >= sizeof(header)) {
    if (header[0] != 0xE9) return fail(out, "not an ESP32 firmware image (use firmware.bin)");
    uint16_t chip = header[12] | (header[13] << 8);
    if (chip != (staging ? KINDS[stage_kind].chip : CHIP_ID))
      return fail(out, staging ? String("this image is for a different chip than the ") + KINDS[stage_kind].label + "'s"
                               : String("this image is for a different chip than this Hive's"));
  }
  sha.add(buf, n);
  if (staging) {
    while (erased_upto < before + n) {
      if (esp_partition_erase_range(stage_part, erased_upto, 4096) != ESP_OK)
        return fail(out, "flash erase failed");
      erased_upto += 4096;
    }
    if (esp_partition_write(stage_part, before, buf, n) != ESP_OK)
      return fail(out, "flash write failed");
  } else if (Update.write(buf, n) != n) {
    return fail(out, String("write failed: ") + Update.errorString());
  }
  out["ok"] = true;
  out["off"] = seen;
}

void finish(JsonDocument &out) {
  if (!running) return fail(out, "no upload running");
  if (seen != total) return fail(out, "image incomplete: " + String(seen) + " of " + String(total));
  if (!mark_found)
    return fail(out, staging ? String("not a ") + KINDS[stage_kind].label + " image"
                             : String("not a Hive image for this board (" HIVE_BOARD ")"));
  uint8_t got[32];
  sha.calculate();
  sha.getBytes(got);
  if (memcmp(got, want, 32)) return fail(out, "the image doesn't match its checksum: nothing installed");
  if (staging) {
    running = false;
    store.putBytes("stg_sha", want, 32);
    store.putString("stg_part", stage_part->label);
    store.putUInt("stg_size", (uint32_t)total);
    store.putUChar("stg_kind", stage_kind);
    out["ok"] = true;
    out["staged"] = true;
    return;
  }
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
  size_t sz = store.getUInt("stg_size", 0);
  if (sz) o["staged"] = sz;
}

bool hive_ota_staged(size_t *size, uint8_t sha[32], const esp_partition_t **p) {
  size_t sz = store.getUInt("stg_size", 0);
  const esp_partition_t *next = esp_ota_get_next_update_partition(nullptr);
  if (!sz || !next || store.getString("stg_part", "") != next->label) return false;
  *size = sz;
  store.getBytes("stg_sha", sha, 32);
  *p = next;
  return true;
}

void hive_ota_set_ctl_running(bool on) { ctl_running_flag = on; }

const char *hive_ota_staged_kind() {
  uint8_t k = store.getUChar("stg_kind", 0);
  return KINDS[k < sizeof(KINDS) / sizeof(KINDS[0]) ? k : 0].name;
}
