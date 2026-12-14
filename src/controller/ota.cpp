#include "ota.h"

#include <Arduino.h>
#include <Preferences.h>
#include <SHA2Builder.h>
#include <esp_now.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_system.h>

#include "packet.h"

namespace {

#ifdef BUZZAIR_OTA_MARK
// Another kind of board using this receiver (the BuzzLight strip): its
// own marker and chip id come from the build.
const char MARK[] = BUZZAIR_OTA_MARK ";";
constexpr uint16_t CHIP_ID = BUZZAIR_OTA_CHIP;
#elif defined(BUZZAIR_S3)
const char MARK[] = "BuzzAirImage:controller/s3;";
constexpr uint16_t CHIP_ID = 9;
#else
const char MARK[] = "BuzzAirImage:controller/c3;";
constexpr uint16_t CHIP_ID = 5;
#endif

constexpr uint8_t CRASHES_BEFORE_ROLLBACK = 3;
constexpr uint32_t TRIAL_MS = 60000;
constexpr uint32_t STATUS_MS = 1000;
constexpr size_t SECTOR = 4096;
constexpr size_t VERIFY_SLICE = 16384;  // bytes hashed per loop pass
constexpr int QUEUE_DEPTH = 24;

struct Msg {
  uint8_t n;
  uint8_t d[sizeof(OtaDataPacket)];
};

QueueHandle_t queue = nullptr;
Preferences store;  // "cota": trial, crashes, prev, note
bool trial = false;

uint8_t state = OTA_ST_IDLE;
uint8_t error_code = OTA_ERR_NONE;
uint16_t session = 0;
uint32_t total = 0;
uint16_t chunks = 0;
uint8_t want[32];
const esp_partition_t *part = nullptr;
uint8_t have[OTA_MAX_CHUNKS / 8 + 1];
uint8_t erased[64];  // one bit per 4 KB sector of the slot
uint16_t received = 0;

bool verifying = false;
size_t verify_pos = 0;
SHA256Builder sha;
uint8_t header[16];
size_t mark_at = 0;
bool mark_found = false;

uint32_t next_status_ms = 0;
uint32_t restart_at = 0;

inline bool bitget(const uint8_t *a, size_t i) { return a[i >> 3] & (1 << (i & 7)); }
inline void bitset(uint8_t *a, size_t i) { a[i >> 3] |= (1 << (i & 7)); }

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

void fail(uint8_t why) {
  state = OTA_ST_FAILED;
  error_code = why;
  verifying = false;
  Serial.printf("[ota] failed: %u\n", (unsigned)why);
}

void reset_session() {
  state = OTA_ST_IDLE;
  error_code = OTA_ERR_NONE;
  verifying = false;
  received = 0;
}

void begin_session(const OtaBeginPacket &b, bool idle, int16_t battery_mv) {
  session = b.session;
  total = b.size;
  chunks = b.chunks;
  memcpy(want, b.sha256, 32);
  received = 0;
  verifying = false;
  error_code = OTA_ERR_NONE;
  memset(have, 0, sizeof(have));
  memset(erased, 0, sizeof(erased));
  if (!idle) return fail(OTA_ERR_BUSY);
  if (battery_mv >= 0 && battery_mv < OTA_MIN_BATTERY_MV) return fail(OTA_ERR_BATTERY);
  part = esp_ota_get_next_update_partition(nullptr);
  if (!part || !total || !chunks || chunks > OTA_MAX_CHUNKS ||
      chunks != (total + OTA_CHUNK - 1) / OTA_CHUNK || total > part->size ||
      part->size / SECTOR > sizeof(erased) * 8)
    return fail(OTA_ERR_SIZE);
  state = OTA_ST_RECEIVING;
  Serial.printf("[ota] session %u: %u bytes, %u chunks\n", (unsigned)session,
                (unsigned)total, (unsigned)chunks);
}

bool erase_for(size_t off, size_t len) {
  for (size_t s = off / SECTOR; s <= (off + len - 1) / SECTOR; s++) {
    if (bitget(erased, s)) continue;
    if (esp_partition_erase_range(part, s * SECTOR, SECTOR) != ESP_OK) return false;
    bitset(erased, s);
  }
  return true;
}

void take_chunk(const OtaDataPacket &p, int n) {
  if (state != OTA_ST_RECEIVING || p.session != session || p.idx >= chunks) return;
  if (n < OTA_DATA_HEADER || p.len == 0 || n < OTA_DATA_HEADER + p.len) return;
  const size_t off = (size_t)p.idx * OTA_CHUNK;
  const size_t expect = p.idx == chunks - 1 ? total - off : OTA_CHUNK;
  if (p.len != expect || bitget(have, p.idx)) return;
  if (!erase_for(off, p.len) ||
      esp_partition_write(part, off, p.data, p.len) != ESP_OK)
    return fail(OTA_ERR_FLASH);
  bitset(have, p.idx);
  if (++received == chunks) {
    verifying = true;
    verify_pos = 0;
    mark_at = 0;
    mark_found = false;
    sha.begin();
  }
}

// One slice of the check on the whole image, so the loop keeps running.
void verify_slice() {
  uint8_t buf[1024];
  size_t end = verify_pos + VERIFY_SLICE < (size_t)total ? verify_pos + VERIFY_SLICE : (size_t)total;
  while (verify_pos < end) {
    size_t n = total - verify_pos < sizeof(buf) ? total - verify_pos : sizeof(buf);
    if (esp_partition_read(part, verify_pos, buf, n) != ESP_OK) return fail(OTA_ERR_FLASH);
    for (size_t i = 0; i < n; i++) {
      if (verify_pos + i < sizeof(header)) header[verify_pos + i] = buf[i];
      if (mark_found) continue;
      char c = static_cast<char>(buf[i]);
      if (c == MARK[mark_at]) {
        if (++mark_at == sizeof(MARK) - 1) mark_found = true;
      } else {
        mark_at = c == MARK[0] ? 1 : 0;
      }
    }
    sha.add(buf, n);
    verify_pos += n;
  }
  if (verify_pos < total) return;
  verifying = false;
  uint8_t got[32];
  sha.calculate();
  sha.getBytes(got);
  if (memcmp(got, want, 32)) return fail(OTA_ERR_CHECKSUM);
  const uint16_t chip = header[12] | (header[13] << 8);
  if (header[0] != 0xE9 || chip != CHIP_ID || !mark_found) return fail(OTA_ERR_IMAGE);
  state = OTA_ST_READY;
  Serial.printf("[ota] session %u: image complete and checked, waiting for activate\n",
                (unsigned)session);
}

void activate() {
  const esp_partition_t *now = esp_ota_get_running_partition();
  if (esp_ota_set_boot_partition(part) != ESP_OK) return fail(OTA_ERR_IMAGE);
  store.putString("prev", now ? now->label : "");
  store.putUChar("crashes", 0);
  store.putBool("trial", true);
  store.putString("note", "new firmware on trial for its first minute");
  state = OTA_ST_ACTIVATING;
  restart_at = millis() + 400;
  Serial.println("[ota] activated: restarting into the new image");
}

void handle(const Msg &m, bool idle, int16_t battery_mv, const uint8_t my_mac[6]) {
  switch (m.d[0]) {
    case PKT_OTA_BEGIN: {
      if (m.n < (int)sizeof(OtaBeginPacket)) return;
      OtaBeginPacket b;
      memcpy(&b, m.d, sizeof(b));
      static const uint8_t zero[6] = {0};
      if (memcmp(b.only_mac, zero, 6) && memcmp(b.only_mac, my_mac, 6)) return;
      if (state == OTA_ST_ACTIVATING) return;
      if (state != OTA_ST_IDLE && b.session == session) return;  // a repeat
      begin_session(b, idle, battery_mv);
      break;
    }
    case PKT_OTA_DATA:
      if (!idle) return;  // paused while a round or test is on; the Hive resends
      take_chunk(*reinterpret_cast<const OtaDataPacket *>(m.d), m.n);
      break;
    case PKT_OTA_ACTIVATE: {
      const auto *s = reinterpret_cast<const OtaSessionPacket *>(m.d);
      if (m.n >= (int)sizeof(OtaSessionPacket) && s->session == session &&
          state == OTA_ST_READY && idle)
        activate();
      break;
    }
    case PKT_OTA_ABORT: {
      const auto *s = reinterpret_cast<const OtaSessionPacket *>(m.d);
      if (m.n >= (int)sizeof(OtaSessionPacket) && s->session == session &&
          state != OTA_ST_ACTIVATING)
        reset_session();
      break;
    }
  }
}

void send_status(const uint8_t my_mac[6]) {
  OtaStatusPacket st{};
  st.type = PKT_OTA_STATUS;
  memcpy(st.mac, my_mac, 6);
  st.session = session;
  st.state = state;
  st.error = error_code;
  st.received = received;
  uint16_t from = 0;
  while (from < chunks && bitget(have, from)) from++;
  st.missing_from = from;
  for (uint8_t i = 0; i < OTA_MISSING_BITS && from + i < chunks; i++)
    if (!bitget(have, from + i)) st.missing[i >> 3] |= (1 << (i & 7));
  static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  esp_now_send(bcast, reinterpret_cast<const uint8_t *>(&st), sizeof(st));
}

}  // namespace

void ota_boot_check() {
  queue = xQueueCreate(QUEUE_DEPTH, sizeof(Msg));
  store.begin("cota", false);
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

void ota_on_recv(const uint8_t *data, int len) {
  if (!queue || len < 1 || len > (int)sizeof(OtaDataPacket)) return;
  Msg m;
  m.n = (uint8_t)len;
  memcpy(m.d, data, len);
  xQueueSend(queue, &m, 0);  // a full queue drops it; the Hive resends
}

void ota_tick(bool idle, int16_t battery_mv, const uint8_t my_mac[6]) {
  if (restart_at && (int32_t)(millis() - restart_at) >= 0) ESP.restart();
  if (trial && millis() >= TRIAL_MS) {
    trial = false;
    store.putBool("trial", false);
    esp_ota_mark_app_valid_cancel_rollback();
    store.putString("note", "updated, new firmware kept");
    Serial.println("[ota] new firmware ran a minute: kept");
  }
  if (!queue) return;
  Msg m;
  for (int i = 0; i < 12 && xQueueReceive(queue, &m, 0) == pdTRUE; i++)
    handle(m, idle, battery_mv, my_mac);
  if (verifying) verify_slice();
  if (state != OTA_ST_IDLE && (int32_t)(millis() - next_status_ms) >= 0) {
    next_status_ms = millis() + STATUS_MS + (my_mac[5] % 16) * 25;
    send_status(my_mac);
  }
}

bool ota_busy() { return state == OTA_ST_RECEIVING || state == OTA_ST_READY || verifying; }
