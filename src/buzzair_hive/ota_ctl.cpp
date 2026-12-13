#include "ota_ctl.h"

#include <Arduino.h>
#include <esp_random.h>

#include "hive_ota.h"

namespace {

constexpr uint32_t PACE_MS = 8;           // between chunks: room for presses
constexpr uint32_t BEGIN_EVERY_MS = 2000; // so a late controller joins
constexpr uint32_t QUIET_RETRY_MS = 6000; // no controller answered a pass
constexpr int MAX_CTRL = 24;

enum Mode : uint8_t { M_IDLE, M_FIRST, M_REPAIR, M_READY, M_ACTIVATED, M_FAILED };

struct Ctrl {
  uint8_t mac[6];
  uint8_t state;
  uint8_t error;
  uint16_t received;
  uint16_t from;
  uint8_t missing[OTA_MISSING_BITS / 8];
  uint32_t seen_ms;
};

OtaSendFn send_fn = nullptr;
Mode mode = M_IDLE;
uint16_t session = 0;
size_t total = 0;
uint16_t chunks = 0;
uint8_t sha[32];
const esp_partition_t *part = nullptr;
uint8_t only[6] = {0};
Ctrl ctrl[MAX_CTRL];
int nctrl = 0;
uint8_t need[OTA_MAX_CHUNKS / 8 + 1];
uint16_t cursor = 0;
uint32_t next_send_ms = 0, last_begin_ms = 0, pass_end_ms = 0;
uint32_t sent = 0;
uint8_t passes = 0;
String error;

inline bool getbit(const uint8_t *a, size_t i) { return a[i >> 3] & (1 << (i & 7)); }
inline void setb(uint8_t *a, size_t i) { a[i >> 3] |= (1 << (i & 7)); }

void send_begin() {
  OtaBeginPacket b{};
  b.type = PKT_OTA_BEGIN;
  b.session = session;
  b.size = (uint32_t)total;
  b.chunks = chunks;
  memcpy(b.sha256, sha, 32);
  memcpy(b.only_mac, only, 6);
  send_fn(reinterpret_cast<const uint8_t *>(&b), sizeof(b));
  last_begin_ms = millis();
}

void send_session(uint8_t type) {
  OtaSessionPacket p{type, session};
  for (int i = 0; i < 3; i++) {  // the receive side sees repeats as one
    send_fn(reinterpret_cast<const uint8_t *>(&p), sizeof(p));
    delay(20);
  }
}

void send_chunk(uint16_t idx) {
  OtaDataPacket d{};
  d.type = PKT_OTA_DATA;
  d.session = session;
  d.idx = idx;
  const size_t off = (size_t)idx * OTA_CHUNK;
  d.len = idx == chunks - 1 ? (uint8_t)(total - off) : OTA_CHUNK;
  if (esp_partition_read(part, off, d.data, d.len) != ESP_OK) return;
  send_fn(reinterpret_cast<const uint8_t *>(&d), OTA_DATA_HEADER + d.len);
  sent++;
}

// What every controller still lacks: the union of their reports.
void rebuild_need() {
  memset(need, 0, sizeof(need));
  for (int i = 0; i < nctrl; i++) {
    if (ctrl[i].state != OTA_ST_RECEIVING) continue;
    for (int b = 0; b < OTA_MISSING_BITS; b++)
      if (getbit(ctrl[i].missing, b) && ctrl[i].from + b < chunks) setb(need, ctrl[i].from + b);
  }
}

int count_state(uint8_t st) {
  int n = 0;
  for (int i = 0; i < nctrl; i++) n += ctrl[i].state == st;
  return n;
}

void finish_if_done() {
  if (!nctrl) return;
  int busy = 0;
  for (int i = 0; i < nctrl; i++)
    busy += ctrl[i].state == OTA_ST_RECEIVING || ctrl[i].state == OTA_ST_IDLE;
  if (busy) return;
  mode = count_state(OTA_ST_READY) ? M_READY : M_FAILED;
  if (mode == M_FAILED) error = "no controller took the image";
  hive_ota_set_ctl_running(mode == M_READY);
}

}  // namespace

void ota_ctl_begin(OtaSendFn send) { send_fn = send; }

bool ota_ctl_active() { return mode == M_FIRST || mode == M_REPAIR; }

void ota_ctl_command(JsonDocument &in, JsonDocument &out, bool busy) {
  out["buzzair"] = "ota_ctl";
  const char *action = in["action"] | "";
  auto fail = [&](const char *why) {
    out["ok"] = false;
    out["error"] = why;
  };
  if (!strcmp(action, "start")) {
    if (busy) return fail("a round is open: wait until it ends");
    if (mode == M_FIRST || mode == M_REPAIR || mode == M_READY)
      return fail("a controller update is already running: abort it first");
    if (!hive_ota_staged(&total, sha, &part)) return fail("no controller image staged");
    memset(only, 0, 6);
    const char *m = in["only"] | "";
    if (*m) {
      unsigned v[6];
      if (sscanf(m, "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6)
        return fail("bad MAC in only");
      for (int i = 0; i < 6; i++) only[i] = (uint8_t)v[i];
    }
    chunks = (uint16_t)((total + OTA_CHUNK - 1) / OTA_CHUNK);
    do { session = (uint16_t)esp_random(); } while (!session);
    nctrl = 0;
    cursor = 0;
    sent = 0;
    passes = 1;
    memset(need, 0, sizeof(need));
    error = "";
    mode = M_FIRST;
    hive_ota_set_ctl_running(true);
    for (int i = 0; i < 3; i++) {
      send_begin();
      delay(20);
    }
    next_send_ms = millis() + 100;
    out["ok"] = true;
    out["session"] = session;
    out["chunks"] = chunks;
  } else if (!strcmp(action, "activate")) {
    if (mode != M_READY && !(mode == M_REPAIR && count_state(OTA_ST_READY)))
      return fail("no controller is ready to install");
    if (busy) return fail("a round is open: wait until it ends");
    send_session(PKT_OTA_ACTIVATE);
    mode = M_ACTIVATED;
    hive_ota_set_ctl_running(false);
    out["ok"] = true;
    out["activated"] = count_state(OTA_ST_READY);
  } else if (!strcmp(action, "abort")) {
    if (mode != M_IDLE) send_session(PKT_OTA_ABORT);
    mode = M_IDLE;
    nctrl = 0;
    hive_ota_set_ctl_running(false);
    out["ok"] = true;
  } else if (!strcmp(action, "status")) {
    out["ok"] = true;
    ota_ctl_report(out["ota_ctl"].to<JsonObject>());
  } else {
    fail("unknown action");
  }
}

void ota_ctl_on_status(const OtaStatusPacket &s) {
  if (s.session != session || mode == M_IDLE) return;
  int i = 0;
  while (i < nctrl && memcmp(ctrl[i].mac, s.mac, 6)) i++;
  if (i == nctrl) {
    if (nctrl == MAX_CTRL) return;
    nctrl++;
  }
  Ctrl &c = ctrl[i];
  memcpy(c.mac, s.mac, 6);
  c.state = s.state;
  c.error = s.error;
  c.received = s.received;
  c.from = s.missing_from;
  memcpy(c.missing, s.missing, sizeof(c.missing));
  c.seen_ms = millis();
  rebuild_need();
  if (mode == M_REPAIR) finish_if_done();
}

void ota_ctl_tick(bool busy) {
  if (mode != M_FIRST && mode != M_REPAIR) return;
  if (busy) {  // a round, window or test: stop sending; carry on after
    next_send_ms = millis() + 500;
    return;
  }
  const uint32_t now = millis();
  if ((int32_t)(now - last_begin_ms) >= (int32_t)BEGIN_EVERY_MS) send_begin();
  if ((int32_t)(now - next_send_ms) < 0) return;
  next_send_ms = now + PACE_MS;
  if (mode == M_FIRST) {
    send_chunk(cursor++);
    if (cursor >= chunks) {
      mode = M_REPAIR;
      cursor = 0;
      pass_end_ms = now;
    }
    return;
  }
  // Repair: only what somebody lacks, round and round.
  uint16_t tries = 0;
  while (tries++ < chunks) {
    if (cursor >= chunks) cursor = 0;
    if (getbit(need, cursor)) {
      send_chunk(cursor++);
      return;
    }
    cursor++;
  }
  // Nothing needed. Wait for reports; if nobody has answered in a while,
  // run the whole image again, up to three passes.
  finish_if_done();
  if (mode == M_REPAIR && now - pass_end_ms > QUIET_RETRY_MS) {
    pass_end_ms = now;
    if (nctrl == 0 || count_state(OTA_ST_RECEIVING)) {
      if (passes >= 3) {
        mode = M_FAILED;
        error = nctrl ? "controllers stopped answering" : "no controller answered";
        hive_ota_set_ctl_running(false);
      } else {
        passes++;
        mode = M_FIRST;
        cursor = 0;
      }
    }
  }
}

void ota_ctl_report(JsonObject o) {
  static const char *const names[] = {"idle", "sending", "repairing", "ready", "activated", "failed"};
  o["state"] = names[mode];
  if (mode == M_IDLE) return;
  o["session"] = session;
  o["chunks"] = chunks;
  o["sent"] = sent;
  o["pass"] = passes;
  if (error.length()) o["error"] = error;
  JsonArray a = o["controllers"].to<JsonArray>();
  for (int i = 0; i < nctrl; i++) {
    JsonObject c = a.add<JsonObject>();
    char m[18];
    mac_to_str(ctrl[i].mac, m, sizeof(m));
    c["mac"] = m;
    c["state"] = ctrl[i].state;
    c["received"] = ctrl[i].received;
    c["error"] = ctrl[i].error;
  }
}
