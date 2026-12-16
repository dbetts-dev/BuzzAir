#include "hive_link.h"

#include <esp_event.h>
#include <esp_mac.h>
#include <esp_now.h>
#include <esp_random.h>
#include <esp_wifi.h>

#include "../controller/ota.h"
#include "config.h"
#include "packet.h"

// The Hive over ESP-NOW, no wire (packet.h HostLinePacket): find it by
// its beacon like BuzzLight does, follow its channel, say hello, and
// swap the same JSON lines the Pi does over USB.
namespace {
HiveLineFn handler = nullptr;
bool echo = false;

// --- Callback side -------------------------------------------------------
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t beacon_ms = 0;
volatile uint8_t beacon_channel = 0;
volatile bool beacon_heard = false;
uint8_t beacon_mac[6] = {0};

struct Rx {
  uint8_t len;
  uint8_t data[sizeof(HostRosterPacket) > sizeof(HostLinePacket) ? sizeof(HostRosterPacket)
                                                                  : sizeof(HostLinePacket)];
};
constexpr uint8_t RXQ_LEN = 12;
Rx rxq[RXQ_LEN];
volatile uint8_t rx_head = 0, rx_tail = 0;
volatile uint32_t rx_drops = 0;

void on_recv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len < 1) return;
  if (data[0] >= PKT_OTA_BEGIN && data[0] <= PKT_OTA_ABORT && data[0] != PKT_OTA_STATUS) {
    ota_on_recv(data, len);  // an update from the Hive (only when addressed to this board)
    return;
  }
  if (data[0] == PKT_BEACON && len >= BEACON_V3_LEN) {
    const auto *b = reinterpret_cast<const BeaconPacket *>(data);
    if (b->channel < 1 || b->channel > 13) return;
    portENTER_CRITICAL(&mux);
    beacon_channel = b->channel;
    beacon_ms = millis();
    beacon_heard = true;
    memcpy(beacon_mac, info->src_addr, 6);
    portEXIT_CRITICAL(&mux);
    return;
  }
  if (data[0] != PKT_HOST_LINE && data[0] != PKT_HOST_ROSTER) return;
  if (len > (int)sizeof(Rx::data)) len = sizeof(Rx::data);
  portENTER_CRITICAL(&mux);
  uint8_t next = (rx_head + 1) % RXQ_LEN;
  if (next != rx_tail) {
    rxq[rx_head].len = len;
    memcpy(rxq[rx_head].data, data, len);
    rx_head = next;
  } else {
    rx_drops++;
  }
  portEXIT_CRITICAL(&mux);
}

// --- Loop side ------------------------------------------------------------
uint8_t channel = ESPNOW_CHANNEL;
uint8_t my_mac[6] = {0};
uint8_t hive_mac[6] = {0};
bool have_peer = false;
uint16_t my_boot = 0, my_seq = 0;
// Each line goes twice, HOST_REPEAT_MS apart (the Hive applies it once).
struct Repeat {
  HostLinePacket pkt;
  uint32_t due_ms;
  bool used;
};
Repeat repeats[8];

bool heard() { return beacon_heard && millis() - beacon_ms < BEACON_LOST_MS; }

void send_pkt(const HostLinePacket &p) {
  if (!have_peer) return;
  esp_now_send(hive_mac, reinterpret_cast<const uint8_t *>(&p), HOST_LINE_HEADER_LEN + p.len);
}

// Non-blocking scan, one channel per beacon interval, as the strip does.
void scan_tick() {
  static const uint8_t order[] = {1, 6, 11, 2, 3, 4, 5, 7, 8, 9, 10, 12, 13};
  static uint8_t pos = 0;
  static uint32_t since = 0;
  static bool was_heard = false;
  if (heard()) {
    uint8_t mac[6];
    portENTER_CRITICAL(&mux);
    memcpy(mac, beacon_mac, 6);
    portEXIT_CRITICAL(&mux);
    if (!was_heard || beacon_channel != channel) {
      channel = beacon_channel;
      esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
      Serial.printf("[board] Hive on ch %u\n", channel);
    }
    if (!have_peer || memcmp(mac, hive_mac, 6)) {
      if (have_peer) esp_now_del_peer(hive_mac);
      memcpy(hive_mac, mac, 6);
      esp_now_peer_info_t peer{};
      memcpy(peer.peer_addr, hive_mac, 6);
      peer.channel = 0;  // follow the radio's current channel
      peer.encrypt = false;
      have_peer = esp_now_add_peer(&peer) == ESP_OK;
    }
    was_heard = true;
    return;
  }
  if (was_heard) {
    Serial.println("[board] Hive beacon lost, scanning");
    was_heard = false;
    since = millis();
    pos = 0;
  }
  if (millis() - since < BEACON_INTERVAL_MS + 100) return;
  since = millis();
  channel = order[pos];
  pos = (pos + 1) % sizeof(order);
  esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
}

uint8_t my_mode = HOST_MODE_IDLE;
bool mode_changed = false;

void hello_tick() {
  static uint32_t last = 0;
  static bool was = false;
  bool h = heard() && have_peer;
  // At once on a new mode, so the Hive takes (or refuses) our game lines from the first.
  bool due = h && (!was || mode_changed || millis() - last >= HOST_HELLO_MS);
  was = h;
  if (!due) return;
  last = millis();
  HostHelloPacket p{};
  p.type = PKT_HOST_HELLO;
  strncpy(p.fw, BUZZTOUCH_FW, sizeof(p.fw) - 1);
  p.mode = my_mode;
  mode_changed = false;
  esp_now_send(hive_mac, reinterpret_cast<const uint8_t *>(&p), sizeof(p));
}

void deliver(const char *json, size_t len) {
  if (echo) {
    Serial.print("< ");
    Serial.write(json, len);
    Serial.println();
  }
  JsonDocument d;
  if (deserializeJson(d, json, len) || !d.is<JsonObject>()) return;
  // The Hive's compact window, {"w":[[id,delta_us],...]}, in the shape of
  // its USB window line.
  if (d["w"].is<JsonArray>()) {
    JsonDocument w;
    w["buzzair"] = "window";
    JsonArray presses = w["presses"].to<JsonArray>();
    for (JsonArray e : d["w"].as<JsonArray>()) {
      JsonObject o = presses.add<JsonObject>();
      o["id"] = String(e[0].as<int>());
      o["delta_us"] = e[1].as<long>();
    }
    if (handler) handler(w, json);
    return;
  }
  if (handler) handler(d, json);
}

// The roster stands in for the status line: same shape, fewer fields.
void deliver_roster(const HostRosterPacket &r, int len) {
  static const char *const health[] = {"unknown", "alive", "stale", "offline"};
  int n = (len - HOST_ROSTER_HEADER_LEN) / (int)sizeof(HostRosterEntry);
  if (n > r.count) n = r.count;
  JsonDocument d;
  d["buzzair"] = "status";
  char fw[13] = {0};
  memcpy(fw, r.fw, sizeof(r.fw));
  d["fw"] = fw;
  d["channel"] = r.channel;
  JsonArray arr = d["controllers"].to<JsonArray>();
  for (int i = 0; i < n; i++) {
    const HostRosterEntry &e = r.c[i];
    JsonObject o = arr.add<JsonObject>();
    o["id"] = String(e.id);
    o["health"] = health[e.health < 4 ? e.health : 0];
    o["rssi"] = e.rssi;
    o["battery_mv"] = e.battery_mv;
  }
  if (handler) handler(d, "");
}

void rx_tick() {
  static bool any = false;
  static uint16_t last_boot = 0, last_seq = 0;
  for (;;) {
    Rx r;
    bool got = false;
    portENTER_CRITICAL(&mux);
    if (rx_tail != rx_head) {
      r = rxq[rx_tail];
      rx_tail = (rx_tail + 1) % RXQ_LEN;
      got = true;
    }
    portEXIT_CRITICAL(&mux);
    if (!got) return;
    if (r.data[0] == PKT_HOST_ROSTER && r.len >= HOST_ROSTER_HEADER_LEN) {
      deliver_roster(*reinterpret_cast<const HostRosterPacket *>(r.data), r.len);
      continue;
    }
    if (r.len < HOST_LINE_HEADER_LEN) continue;
    const auto *p = reinterpret_cast<const HostLinePacket *>(r.data);
    if (p->len > HOST_JSON_MAX || HOST_LINE_HEADER_LEN + p->len > r.len) continue;
    if (any && p->boot == last_boot && (int16_t)(p->seq - last_seq) <= 0) continue;
    bool rebooted = any && p->boot != last_boot;
    any = true;
    last_boot = p->boot;
    last_seq = p->seq;
    if (rebooted) {  // the Hive restarted: the game puts it back in step
      static const char ready[] = "{\"buzzair\":\"ready\"}";
      deliver(ready, sizeof(ready) - 1);
    }
    deliver(p->json, p->len);
  }
}

void repeat_tick() {
  for (Repeat &r : repeats) {
    if (r.used && (int32_t)(millis() - r.due_ms) >= 0) {
      send_pkt(r.pkt);
      r.used = false;
    }
  }
}
}  // namespace

void hive_begin(HiveLineFn on_line) {
  handler = on_line;
  my_boot = (uint16_t)esp_random();
  // The radio straight from ESP-IDF, not Arduino's WiFi class: that pulls
  // in the IP stack, ~100 KB this board never uses, and the image has to
  // fit the Hive's spare slot to update over the air.
  esp_event_loop_create_default();
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  esp_wifi_init(&cfg);
  esp_wifi_set_storage(WIFI_STORAGE_RAM);
  esp_wifi_set_mode(WIFI_MODE_STA);
  esp_wifi_start();
  esp_wifi_set_ps(WIFI_PS_NONE);  // no modem sleep: it misses frames
#if SOC_WIFI_SUPPORT_5G
  // The C5 is dual band; the Hive is 2.4 GHz only.
  esp_wifi_set_band_mode(WIFI_BAND_MODE_2G_ONLY);
#endif
  esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) {
    Serial.println("[board] FATAL: esp_now_init failed");
    return;
  }
  esp_now_register_recv_cb(on_recv);
  esp_read_mac(my_mac, ESP_MAC_WIFI_STA);
  // Broadcast, for the update receiver's status packets.
  esp_now_peer_info_t peer{};
  memset(peer.peer_addr, 0xFF, 6);
  peer.channel = 0;
  peer.encrypt = false;
  esp_now_add_peer(&peer);
}

void hive_loop(bool idle) {
  scan_tick();
  hello_tick();
  rx_tick();
  repeat_tick();
  ota_tick(idle, -1, my_mac);  // a Hive-driven update, in the background
}

bool hive_updating() { return ota_busy(); }

void hive_set_mode(uint8_t mode) {
  if (mode == my_mode) return;
  my_mode = mode;
  mode_changed = true;
  hello_tick();  // now, not in up to a second
}

void hive_send(const char *line) {
  size_t n = strlen(line);
  if (echo) {
    Serial.print("> ");
    Serial.println(line);
  }
  if (n > HOST_JSON_MAX) {
    Serial.printf("[board] line too long for the radio (%u bytes)\n", (unsigned)n);
    return;
  }
  HostLinePacket p;
  p.type = PKT_HOST_LINE;
  p.boot = my_boot;
  p.seq = ++my_seq;
  p.len = (uint8_t)n;
  memcpy(p.json, line, n);
  send_pkt(p);
  for (Repeat &r : repeats) {
    if (!r.used) {
      r.pkt = p;
      r.due_ms = millis() + HOST_REPEAT_MS;
      r.used = true;
      break;
    }
  }
}

bool hive_heard(uint32_t within_ms) {
  return beacon_heard && millis() - beacon_ms < within_ms && have_peer;
}

void hive_set_echo(bool on) { echo = on; }
