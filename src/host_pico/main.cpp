// AirBuzz host_pico — drop-in replacement for Brian's Buzz Pico.
// Plugs into the venue Pi over native USB (ttyACM*) and speaks the
// Buzz Pico's USB-serial JSON-lines protocol exactly, so the Pi's
// game server (server/src/shared/buzzer/inputs/hardwareInput.ts in
// brianncunningham/game-show) needs no change. ESP-NOW only, no Wi-Fi.
//
// Up (host_pico -> Pi), same as pico/buzz_pico/main.py:
//   {"controllerId":"N"}          one line per press, N = "1".."20"
//   {"event":"CLOCK_EXPIRED"}     clock countdown ran out
// Down (Pi -> host_pico): judge events {type, timestamp, payload} and
// flat LED commands {"event": ...}. Used here: WINDOW_STATE
// (windowState, failedControllers), BUZZ_ACCEPTED (controllerId),
// RESET, CLOCK_START / CLOCK_STOP, LED_EFFECT clock / other. Every
// other line is ignored, never fatal.
//
// Differences from the wired Pico, on purpose:
// - Fairness: presses are put on this board's clock (receive time -
//   age_us, see PressPacket) and held for FAIRNESS_WINDOW_MS after the
//   first one; then every press in the window is sent, earliest
//   first. The Pi's judge accepts the first line it reads, so it
//   agrees with AirBuzz's ranking. Cost: <= 15 ms on the winner.
// - IDs: controller MAC -> "N" is a fixed label stored in NVS, like
//   GP pin -> "N" on the Pico. Unknown MACs get the lowest free label.
// - Diagnostics go out as JSON lines with an "airbuzz" key. The Pi's
//   parser ignores JSON without controllerId/event, so they are
//   harmless there and readable on a laptop.
// - The 320-LED strip is NOT driven here (open item, see
//   docs/recommendations.md). The controllers' own LEDs mirror the
//   judge state instead (armed / winner / locked out / idle).
//
// Pi-side extension commands (ignored by Brian's code, for setup):
//   {"airbuzz":"labels"}                          list MAC -> label
//   {"airbuzz":"set_label","mac":"AA:..","id":"3"}
//   {"airbuzz":"clear_labels"}

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Preferences.h>
#include <ArduinoJson.h>

#include "config.h"
#include "packet.h"

static constexpr uint8_t MAX_LABELS = 20;  // Pico has GP0..GP19 -> "1".."20"

// --- MAC -> label map (NVS) ------------------------------------------
// labels[i] is the MAC for controllerId i+1; all-zero = free.
static uint8_t labels[MAX_LABELS][6];
static Preferences prefs;

static bool mac_is_zero(const uint8_t mac[6]) {
  for (int i = 0; i < 6; i++) if (mac[i]) return false;
  return true;
}

static void save_labels() {
  prefs.putBytes("labels", labels, sizeof(labels));
}

static void send_line(JsonDocument &doc) {
  serializeJson(doc, Serial);
  Serial.print('\n');
}

static void log_label(uint8_t idx, const char *why) {
  JsonDocument doc;
  char m[18];
  mac_to_str(labels[idx], m, sizeof(m));
  doc["airbuzz"] = "label";
  doc["mac"] = m;
  doc["id"] = String(idx + 1);
  doc["why"] = why;
  send_line(doc);
}

// Label index (0-based) for a MAC, assigning the lowest free one if
// new. -1 when all 20 are taken.
static int label_for(const uint8_t mac[6]) {
  for (uint8_t i = 0; i < MAX_LABELS; i++) {
    if (mac_equal(labels[i], mac)) return i;
  }
  for (uint8_t i = 0; i < MAX_LABELS; i++) {
    if (mac_is_zero(labels[i])) {
      memcpy(labels[i], mac, 6);
      save_labels();
      log_label(i, "auto");
      return i;
    }
  }
  return -1;
}

// --- Press queue: ESP-NOW callback (Wi-Fi task) -> loop ---------------
struct QueuedPress {
  uint8_t mac[6];
  uint32_t press_us;  // host clock
  uint32_t age_us;
  uint32_t seq;
};
static QueuedPress press_q[32];
static volatile uint8_t q_head = 0, q_tail = 0;
static uint8_t hello_q[8][6];
static volatile uint8_t hq_head = 0, hq_tail = 0;
static portMUX_TYPE q_mux = portMUX_INITIALIZER_UNLOCKED;

static void on_espnow_recv(const esp_now_recv_info_t *info,
                           const uint8_t *data, int len) {
  // Receive time on the host clock — first thing, before any work.
  const uint32_t rx_us = micros();
  (void)info;
  if (len < 1) return;
  if (data[0] == PKT_HELLO && len >= (int)sizeof(HelloPacket)) {
    const auto *h = reinterpret_cast<const HelloPacket *>(data);
    portENTER_CRITICAL(&q_mux);
    uint8_t next = (hq_head + 1) % 8;
    if (next != hq_tail) {
      memcpy(hello_q[hq_head], h->mac, 6);
      hq_head = next;
    }
    portEXIT_CRITICAL(&q_mux);
    return;
  }
  if (data[0] != PKT_PRESS || len < (int)sizeof(PressPacket)) return;
  const auto *p = reinterpret_cast<const PressPacket *>(data);
  portENTER_CRITICAL(&q_mux);
  uint8_t next = (q_head + 1) % 32;
  if (next != q_tail) {
    QueuedPress &q = press_q[q_head];
    memcpy(q.mac, p->mac, 6);
    q.press_us = rx_us - p->age_us;
    q.age_us = p->age_us;
    q.seq = p->seq;
    q_head = next;
  }
  portEXIT_CRITICAL(&q_mux);
}

static bool pop_press(QueuedPress &out) {
  bool ok = false;
  portENTER_CRITICAL(&q_mux);
  if (q_tail != q_head) {
    out = press_q[q_tail];
    q_tail = (q_tail + 1) % 32;
    ok = true;
  }
  portEXIT_CRITICAL(&q_mux);
  return ok;
}

static bool pop_hello(uint8_t mac[6]) {
  bool ok = false;
  portENTER_CRITICAL(&q_mux);
  if (hq_tail != hq_head) {
    memcpy(mac, hello_q[hq_tail], 6);
    hq_tail = (hq_tail + 1) % 8;
    ok = true;
  }
  portEXIT_CRITICAL(&q_mux);
  return ok;
}

// --- Fairness window ------------------------------------------------
struct WindowPress {
  uint8_t label;  // 0-based
  uint32_t press_us;
  uint32_t age_us;
};
static WindowPress win[MAX_LABELS];
static uint8_t win_count = 0;
static bool win_open = false;
static uint32_t win_ends_ms = 0;

// Judge state mirrored from the Pi.
static bool failed[MAX_LABELS] = {false};  // WINDOW_STATE failedControllers
static uint16_t led_round = 0;

static void add_to_window(uint8_t label, uint32_t press_us, uint32_t age_us) {
  for (uint8_t i = 0; i < win_count; i++) {
    if (win[i].label == label) return;  // one press per controller
  }
  if (win_count >= MAX_LABELS) return;
  win[win_count++] = {label, press_us, age_us};
  // Insertion sort, earliest first. Signed diff handles micros() wrap.
  for (int i = win_count - 1; i > 0; i--) {
    if ((int32_t)(win[i].press_us - win[i - 1].press_us) < 0) {
      WindowPress t = win[i];
      win[i] = win[i - 1];
      win[i - 1] = t;
    } else {
      break;
    }
  }
}

static void close_window() {
  // Presses first, earliest first: this is what the Pi's judge reads.
  for (uint8_t i = 0; i < win_count; i++) {
    Serial.printf("{\"controllerId\":\"%u\"}\n", win[i].label + 1);
  }
  // Then the diagnostic (ignored by the Pi).
  JsonDocument doc;
  doc["airbuzz"] = "window";
  JsonArray arr = doc["presses"].to<JsonArray>();
  for (uint8_t i = 0; i < win_count; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["id"] = String(win[i].label + 1);
    o["delta_us"] = (int32_t)(win[i].press_us - win[0].press_us);
    o["age_us"] = win[i].age_us;
  }
  send_line(doc);
  win_count = 0;
  win_open = false;
}

static void handle_press(const QueuedPress &q) {
  int label = label_for(q.mac);
  if (label < 0) {
    JsonDocument doc;
    char m[18];
    mac_to_str(q.mac, m, sizeof(m));
    doc["airbuzz"] = "dropped";
    doc["mac"] = m;
    doc["reason"] = "no_free_label";
    send_line(doc);
    return;
  }
  if (failed[label]) {
    // Same as the Pico: a locked-out controller's press is not sent.
    JsonDocument doc;
    doc["airbuzz"] = "dropped";
    doc["id"] = String(label + 1);
    doc["reason"] = "failed";
    send_line(doc);
    return;
  }
  if (!win_open) {
    win_open = true;
    win_ends_ms = millis() + FAIRNESS_WINDOW_MS;
  }
  add_to_window((uint8_t)label, q.press_us, q.age_us);
}

// --- Controller LEDs: mirror judge state over ESP-NOW ----------------
// Broadcasts are not acknowledged and one was lost on the bench, so
// each command is sent CMD_REPEATS times, CMD_REPEAT_GAP_MS apart. All
// commands are idempotent on the controller; LED-only in this mode.
static constexpr uint8_t CMD_REPEATS = 3;
static constexpr uint32_t CMD_REPEAT_GAP_MS = 20;
static CommandPacket last_cmd{};
static uint8_t cmd_repeats_left = 0;
static uint32_t cmd_next_ms = 0;
static const uint8_t bcast_mac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static void broadcast_command(uint8_t cmd, const uint8_t (*macs)[6],
                              uint8_t mac_count) {
  CommandPacket pkt{};
  pkt.type = PKT_COMMAND;
  pkt.cmd = cmd;
  pkt.round_id = led_round;
  pkt.mac_count = mac_count > 8 ? 8 : mac_count;
  for (uint8_t i = 0; i < pkt.mac_count; i++) memcpy(pkt.macs[i], macs[i], 6);
  esp_now_send(bcast_mac, reinterpret_cast<const uint8_t *>(&pkt), sizeof(pkt));
  last_cmd = pkt;
  cmd_repeats_left = CMD_REPEATS - 1;
  cmd_next_ms = millis() + CMD_REPEAT_GAP_MS;
}

static void repeat_command() {
  if (cmd_repeats_left == 0 || (int32_t)(millis() - cmd_next_ms) < 0) return;
  esp_now_send(bcast_mac, reinterpret_cast<const uint8_t *>(&last_cmd),
               sizeof(last_cmd));
  cmd_repeats_left--;
  cmd_next_ms = millis() + CMD_REPEAT_GAP_MS;
}

// ARMED: eligible controllers solid, failed ones slow-blink. The arm
// list only matters for the LED — forward_all controllers send every
// press anyway, and this board drops failed ones itself.
static void leds_armed() {
  led_round++;
  uint8_t macs[8][6];
  uint8_t n = 0;
  bool any_failed = false;
  for (uint8_t i = 0; i < MAX_LABELS; i++) {
    if (mac_is_zero(labels[i])) continue;
    if (failed[i]) { any_failed = true; continue; }
    if (n < 8) memcpy(macs[n++], labels[i], 6);
  }
  // No one failed (or too many to list): arm all.
  if (!any_failed || n == 0) n = 0;
  broadcast_command(CMD_ARM, macs, n);
}

static void leds_winner(uint8_t label) {
  uint8_t mac[1][6];
  memcpy(mac[0], labels[label], 6);
  broadcast_command(CMD_LOCK, mac, 1);
}

static void leds_idle() { broadcast_command(CMD_RESET, nullptr, 0); }

// --- Clock countdown (the Pico reports CLOCK_EXPIRED) ----------------
static bool clock_running = false;
static uint32_t clock_ends_ms = 0;

static void clock_start(uint32_t duration_ms) {
  clock_running = true;
  clock_ends_ms = millis() + duration_ms;
}

// --- Lines from the Pi ----------------------------------------------
static int label_from_id(const char *id) {
  if (!id) return -1;
  int n = atoi(id);
  return (n >= 1 && n <= MAX_LABELS) ? n - 1 : -1;
}

static void handle_airbuzz_cmd(JsonDocument &in) {
  const char *cmd = in["airbuzz"];
  if (strcmp(cmd, "labels") == 0) {
    JsonDocument doc;
    doc["airbuzz"] = "labels";
    JsonObject map = doc["map"].to<JsonObject>();
    for (uint8_t i = 0; i < MAX_LABELS; i++) {
      if (mac_is_zero(labels[i])) continue;
      char m[18];
      mac_to_str(labels[i], m, sizeof(m));
      map[String(i + 1)] = m;
    }
    send_line(doc);
  } else if (strcmp(cmd, "set_label") == 0) {
    int idx = label_from_id(in["id"] | "");
    unsigned int b[6];
    const char *s = in["mac"] | "";
    if (idx < 0 || sscanf(s, "%02x:%02x:%02x:%02x:%02x:%02x", &b[0], &b[1],
                          &b[2], &b[3], &b[4], &b[5]) != 6) {
      JsonDocument doc;
      doc["airbuzz"] = "error";
      doc["error"] = "set_label needs mac and id 1..20";
      send_line(doc);
      return;
    }
    uint8_t mac[6];
    for (int i = 0; i < 6; i++) mac[i] = (uint8_t)b[i];
    // A MAC has one label: free its old slot first.
    for (uint8_t i = 0; i < MAX_LABELS; i++) {
      if (mac_equal(labels[i], mac)) memset(labels[i], 0, 6);
    }
    memcpy(labels[idx], mac, 6);
    save_labels();
    log_label(idx, "set");
  } else if (strcmp(cmd, "clear_labels") == 0) {
    memset(labels, 0, sizeof(labels));
    save_labels();
    JsonDocument doc;
    doc["airbuzz"] = "labels_cleared";
    send_line(doc);
  }
}

static void handle_pi_line(const String &line) {
  JsonDocument in;
  if (deserializeJson(in, line)) return;  // not JSON: ignore
  if (in["airbuzz"].is<const char *>()) {
    handle_airbuzz_cmd(in);
    return;
  }
  // Judge protocol uses "type" + nested "payload"; LED commands use a
  // flat "event". Look in both, like the Pico's handle_event().
  const char *event = in["event"] | (const char *)nullptr;
  if (!event) event = in["type"] | "";
  JsonVariant payload = in["payload"];
  auto field = [&](const char *k) -> JsonVariant {
    if (!in[k].isNull()) return in[k];
    return payload[k];
  };

  if (strcmp(event, "WINDOW_STATE") == 0) {
    memset(failed, 0, sizeof(failed));
    for (JsonVariant v : field("failedControllers").as<JsonArray>()) {
      int idx = label_from_id(v.as<String>().c_str());
      if (idx >= 0) failed[idx] = true;
    }
    const char *st = field("windowState") | "";
    if (strcmp(st, "ARMED") == 0) {
      leds_armed();
    } else if (strcmp(st, "IDLE") == 0 || strcmp(st, "WAITING") == 0) {
      leds_idle();
    }
    // LOCKED: BUZZ_ACCEPTED (sent just before) already set the LEDs.
  } else if (strcmp(event, "BUZZ_ACCEPTED") == 0) {
    int idx = label_from_id(field("controllerId") | "");
    if (idx >= 0 && !mac_is_zero(labels[idx])) leds_winner((uint8_t)idx);
  } else if (strcmp(event, "RESET") == 0) {
    memset(failed, 0, sizeof(failed));
    leds_idle();
  } else if (strcmp(event, "CLOCK_START") == 0) {
    clock_start(field("durationMs") | 30000);
  } else if (strcmp(event, "CLOCK_STOP") == 0) {
    clock_running = false;
  } else if (strcmp(event, "LED_EFFECT") == 0) {
    // On the Pico any new effect replaces the clock; a "clock" effect
    // starts one (params use duration_ms).
    const char *effect = field("effect") | "";
    if (strcmp(effect, "clock") == 0) {
      clock_start(field("duration_ms") | 30000);
    } else {
      clock_running = false;
    }
  } else if (strcmp(event, "LED_TEST") == 0 ||
             strcmp(event, "LED_PIXEL") == 0) {
    clock_running = false;  // Pico stops the running effect for these
  }
}

static void send_beacon() {
  BeaconPacket pkt{};
  pkt.type = PKT_BEACON;
  pkt.channel = ESPNOW_CHANNEL;
  pkt.round_id = led_round;
  pkt.flags = BEACON_FLAG_FORWARD_ALL;
  static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  esp_now_send(bcast, reinterpret_cast<const uint8_t *>(&pkt), sizeof(pkt));
}

void setup() {
  Serial.begin(115200);
  // Never block the radio/fairness loop on USB: if the Pi is not
  // reading (or not plugged in), drop output instead of stalling.
  Serial.setTxTimeoutMs(0);

  prefs.begin("airbuzz", false);
  memset(labels, 0, sizeof(labels));
  prefs.getBytes("labels", labels, sizeof(labels));

  WiFi.mode(WIFI_STA);
  // disconnect() only — NOT disconnect(true), which turns Wi-Fi off
  // on Arduino-ESP32 3.x/4.x and leaves ESP-NOW deaf.
  WiFi.disconnect();
  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);

  JsonDocument doc;
  doc["airbuzz"] = "ready";
  doc["role"] = "host_pico";
  doc["fw"] = AIRBUZZ_FW_VERSION;
  doc["channel"] = ESPNOW_CHANNEL;
  doc["window_ms"] = FAIRNESS_WINDOW_MS;
  if (esp_now_init() != ESP_OK) {
    doc["airbuzz"] = "fatal";
    doc["error"] = "esp_now_init failed";
    send_line(doc);
    return;
  }
  esp_now_register_recv_cb(on_espnow_recv);
  esp_now_peer_info_t peer{};
  memset(peer.peer_addr, 0xFF, 6);
  peer.channel = ESPNOW_CHANNEL;
  peer.encrypt = false;
  esp_now_add_peer(&peer);
  send_line(doc);
}

void loop() {
  // Lines from the Pi.
  static String line;
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n') {
      if (line.length() > 0) handle_pi_line(line);
      line = "";
    } else if (c != '\r') {
      line += c;
      if (line.length() > 2048) line = "";
    }
  }

  // Presses and hellos from the radio.
  QueuedPress q;
  while (pop_press(q)) handle_press(q);
  uint8_t mac[6];
  while (pop_hello(mac)) label_for(mac);

  // End of the fairness window: send presses, earliest first.
  if (win_open && (int32_t)(millis() - win_ends_ms) >= 0) close_window();

  if (clock_running && (int32_t)(millis() - clock_ends_ms) >= 0) {
    clock_running = false;
    Serial.print("{\"event\":\"CLOCK_EXPIRED\"}\n");
  }

  repeat_command();

  static uint32_t last_beacon_ms = 0;
  if (millis() - last_beacon_ms >= BEACON_INTERVAL_MS) {
    last_beacon_ms = millis();
    send_beacon();
  }
  delay(1);
}
