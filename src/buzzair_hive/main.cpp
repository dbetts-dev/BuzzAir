// BuzzAirHive — drop-in replacement for Brian's Buzz Pico.
// Plugs into the venue Pi over native USB (ttyACM*) and speaks the
// Buzz Pico's USB-serial JSON-lines protocol exactly, so the Pi's
// game server (server/src/shared/buzzer/inputs/hardwareInput.ts in
// brianncunningham/game-show) needs no change. ESP-NOW only, no Wi-Fi.
//
// Up (BuzzAirHive -> Pi), same as pico/buzz_pico/main.py:
//   {"controllerId":"N"}          one line per press, N = "1".."20"
//   {"event":"CLOCK_EXPIRED"}     clock countdown ran out
// Down (Pi -> BuzzAirHive): judge events {type, timestamp, payload} and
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
//   agrees with BuzzAir's ranking. Cost: <= 15 ms on the winner.
// - Delivery: controllers send presses unicast and retry until this
//   board's radio acknowledges them. Repeats (same boot_id + seq) are
//   dropped here; gaps in seq are counted as lost presses.
// - IDs: controller MAC -> "N" is a fixed label stored in NVS, like
//   GP pin -> "N" on the Pico. Unknown MACs get the lowest free label.
// - Health: every packet from a controller marks it alive; it goes
//   stale / offline after STALE_AFTER_MS / OFFLINE_AFTER_MS of silence
//   ({"buzzair":"health",...} line on each change).
// - Diagnostics go out as JSON lines with an "buzzair" key. The Pi's
//   parser ignores JSON without controllerId/event, so they are
//   harmless there and readable on a laptop.
// - The perimeter LED strip is NOT wired here. The controllers' own
//   LEDs mirror the judge state (armed / winner / locked out / idle),
//   carried in the beacon so a controller that missed a change catches
//   up. The Pi's strip lines are passed on over ESP-NOW to a wireless
//   strip (src/strip, e.g. the Apollo MLED-1) when one is on the air
//   (fw 0.16.0, packet.h StripPacket); this board draws nothing.
//
// Pi-side extension commands (ignored by Brian's code, for setup):
//   {"buzzair":"labels"}                          list MAC -> label
//   {"buzzair":"set_label","mac":"AA:..","id":"3"}
//   {"buzzair":"forget","id":"3"}                 free one label
//   {"buzzair":"clear_labels"}
//   {"buzzair":"status"}        health + delivery stats; "ready" = all
//                               labelled controllers alive; "rx_drops" =
//                               presses lost to a full receive queue;
//                               "serial_short" = lines cut short on USB
//                               (lost to the Pi), "diag_skipped" =
//                               "window" lines skipped to keep room,
//                               "uart_junk" = bytes from the Bridge's
//                               wire that were no JSON line (fw 1.9.23)
//   {"buzzair":"clear_stats"}
//   {"buzzair":"survey"}        list nearby Wi-Fi per channel and
//                               recommend a quiet one (radio off-air ~3 s)
//   {"buzzair":"set_rate","mbps":12}  press PHY rate (1, 2, 11, 6, 9,
//                               12, 18, 24, 36, 48, 54), stored in NVS,
//                               sent in the beacon; 0.7.0+ controllers
//                               use it (older ones stay at 1 Mbps)
//   {"buzzair":"set_channel","channel":11}   fixed channel, stored in
//                               NVS; "channel":"auto" = scan now and at
//                               every boot, move only to a clearly
//                               quieter channel (default); controllers
//                               find the new channel within a few seconds
//   {"buzzair":"test","mode":"soak","count":500,"interval_ms":40}
//   {"buzzair":"test","mode":"tie","rounds":100,"spacing_us":1000}
//                               optional "ids":["1","5"] limits the tie
//                               to those controllers (default: all alive)
//   {"buzzair":"test","mode":"stop"}
//   {"buzzair":"nap","on":true}  Sleep all (fw 1.7.0): the beacon
//                               carries BEACON_FLAG_NAP and idle
//                               controllers deep-sleep, rechecking every
//                               2 min. "on":false wakes them (within
//                               2 min). A game command or a controller
//                               woken by its button ends the nap too.
//   {"buzzair":"rest","on":false}  radio rest (fw 1.9.0, default on,
//                               stored in NVS): the beacon allows idle
//                               controllers to turn their radio off
//                               between beacons (BEACON_FLAG_REST).
//                               Off = they listen all the time, as
//                               before 1.9.0. Answers {"buzzair":"rest"}
//   {"buzzair":"strip_level","pct":60}  brightness of the controllers'
//                               own LED strips in games and shows, 0-100
//                               (fw 1.9.14, default 100, stored in NVS;
//                               in the beacon). Without "pct": report it
//   {"buzzair":"nap","idle_min":30}  nap by itself after this long with
//                               no game command or press (0 = never,
//                               the default); stored in NVS
//   {"buzzair":"power","id":"1","hold_s":60,"radio":"ps",
//    "interval_ms":500,"window_ms":100,"cpu_mhz":160,"tx_dbm":8,
//    "led":"off","hello_s":15,"sensors":false,"marker":true}
//                               bench power lab (fw 1.5.0): one
//                               controller takes a test setting for
//                               hold_s, then goes back to normal by
//                               itself. radio: on, ps, light, off,
//                               deep; led: game, off, white.
//                               light_ps / light_wifi_off: light
//                               sleep with modem sleep on / Wi-Fi
//                               stopped per sleep. The controller
//                               reports {"buzzair":"power_done",
//                               "sleeps","rejected","early",
//                               "slept_ms",...} at the end. Omitted
//                               fields stay as they are. hold_s 0 =
//                               back to normal now. See packet.h
//                               PowerPacket, tools/power_matrix.py.
//   {"buzzair":"show","effect":"wave","secs":60}   LED light show on
//                               the controllers (fw 0.11.0+), game IDLE
//                               only; effects in packet.h SHOW_NAMES,
//                               "demo" steps through them, "stop" ends.
//                               Optional period_ms, color "#RRGGBB",
//                               brightness, step_secs (demo), ids
//                               (["1","2",..]: only these, in this
//                               order = the physical row). "sync"
//                               measures how far apart the flashes are
//                               ({"buzzair":"sync"} per flash, totals
//                               in {"buzzair":"show_done"}). Arming, a
//                               winner or a test stops a show.
// While a test runs, NO controllerId lines are sent (the Pi sees
// nothing); results come as {"buzzair":"test_result",...}.
// Add "e2e":true to soak or tie and the synthetic presses ALSO go
// through the real path (lockout, fairness window, controllerId
// lines), so the laptop can check what the Pi would see; tie rounds
// then print {"buzzair":"tie_fire","round":N,"order":["2","1",...]}
// first. Real button presses are still not forwarded during a test.
// Bench only (tools/integrity_suite.py) — never on show day.

#include <Arduino.h>
#include <freertos/stream_buffer.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Preferences.h>
#include <driver/gpio.h>
#include <ArduinoJson.h>

#include "identify_led.h"
#include "hive_ota.h"
#include "ota_ctl.h"
#include "config.h"
#include "line_in.h"
#include "packet.h"

static constexpr uint8_t MAX_LABELS = 20;  // Pico has GP0..GP19 -> "1".."20"

// --- MAC -> label map (NVS) ------------------------------------------
// labels[i] is the MAC for controllerId i+1; all-zero = free.
static uint8_t labels[MAX_LABELS][6];
static Preferences prefs;
// Press PHY rate in Mbps announced in the beacon (NVS "rate").
static uint8_t press_rate = PRESS_RATE_DEFAULT_MBPS;
// ESP-NOW channel in use (NVS "channel", default ESPNOW_CHANNEL).
static uint8_t channel = ESPNOW_CHANNEL;
// Scan at boot and move to a clearly quieter channel (see boot_channel).
static bool channel_auto = true;

static bool mac_is_zero(const uint8_t mac[6]) {
  for (int i = 0; i < 6; i++) if (mac[i]) return false;
  return true;
}

static void save_labels() {
  prefs.putBytes("labels", labels, sizeof(labels));
}

// --- USB serial out ----------------------------------------------------
// Writes never wait (setTxTimeoutMs(0) in setup): a Pi that is not
// reading must not stall the radio loop. So a line that does not fit
// the TX buffer is cut short, and the Pi loses it. Dec 7: 1 of 42 000
// controllerId lines went that way with the default 256-byte buffer,
// behind a long "window" diagnostic. Now: an 8 KB buffer (status with
// 20 controllers is ~6 KB), whole lines
// only, diagnostics skipped when space is short, and both counted.
// fw 1.9.12: 16 KB. Each controller's entry grew with the rest
// diagnostics (1.9.7) to ~700 bytes, so with 12 controllers the status
// line passed 8 KB and the Bridge got none (Dec 28, #52 joining).
// The Bridge's receive buffer is already 16 KB.
static constexpr size_t SERIAL_TX_BUF = 16384;
// Room kept free for game lines when deciding to print a diagnostic.
static constexpr size_t SERIAL_DIAG_RESERVE = 512;
static uint32_t serial_short = 0;    // lines cut short (lost to the Pi)
static uint32_t diag_skipped = 0;    // diagnostic lines not printed

// The same lines also go to a Hive Bridge on the UART, if one is
// wired. They queue here and a task sends them, so a press never waits
// on that wire either; a line that does not fit is dropped whole.
static StreamBufferHandle_t uart_queue;
static uint32_t uart_dropped = 0;
// Lines coming in on USB and from the Bridge.
static LineIn<String> usb_in, uart_in;

static void uart_task(void *) {
  uint8_t buf[256];
  for (;;) {
    size_t n = xStreamBufferReceive(uart_queue, buf, sizeof(buf), portMAX_DELAY);
    if (n) Serial1.write(buf, n);
  }
}

static void uart_put(const char *p, size_t n) {
  if (xStreamBufferSpacesAvailable(uart_queue) < n)
    uart_dropped++;
  else
    xStreamBufferSend(uart_queue, p, n, 0);
}

static void host_put(const char *p, size_t n);  // a wireless game host, below
static void host_window();

static void serial_put(const char *p, size_t n) {
  uart_put(p, n);
  host_put(p, n);
  if (Serial.write(reinterpret_cast<const uint8_t *>(p), n) != n) serial_short++;
}

// diag = a line only for the laptop ({"buzzair":...} the Pi ignores):
// skipped if it would eat into the room game lines need.
static void send_line(JsonDocument &doc, bool diag = false) {
  String out;
  serializeJson(doc, out);
  out += '\n';
  if (diag && (size_t)Serial.availableForWrite() < out.length() + SERIAL_DIAG_RESERVE) {
    diag_skipped++;  // no room (or nobody) on USB: the Bridge still gets it
    uart_put(out.c_str(), out.length());
    host_put(out.c_str(), out.length());
    return;
  }
  serial_put(out.c_str(), out.length());
}

static void log_label(uint8_t idx, const char *why) {
  JsonDocument doc;
  char m[18];
  mac_to_str(labels[idx], m, sizeof(m));
  doc["buzzair"] = "label";
  doc["mac"] = m;
  doc["id"] = String(idx + 1);
  doc["why"] = why;
  send_line(doc);
}

// --- Per-controller health and delivery stats (RAM, since boot) -------
struct CtrlStats {
  bool seen;            // any packet since this board booted
  uint32_t last_seen_ms;
  uint8_t health;       // HEALTH_*
  int8_t rssi;          // last packet
  // Press delivery, per controller boot.
  bool boot_known;
  uint16_t boot_id;
  bool seq_synced;      // last_seq is meaningful
  uint32_t last_seq;
  uint32_t presses;     // unique presses received
  uint32_t dups;        // repeats dropped (retry after a lost ack)
  uint32_t lost;        // seq gaps: presses that never arrived
  uint32_t retried;     // arrived on attempt > 0
  uint32_t reboots;
  // Last HELLO.
  uint32_t hello_seq;
  uint32_t hellos_lost;
  uint32_t fixes;          // PressFixPackets received
  uint32_t fixes_applied;  // ... that moved a press still in play
  uint32_t uptime_ms;
  uint8_t channel;
  int16_t battery_mv;
  char fw[8];
  uint32_t tx_retries;
  uint32_t tx_drops;
  uint32_t tx_slow;
  uint16_t round;  // last round the controller applied (from its HELLO)
  int16_t temp_c10;      // chip temperature (fw 0.9.0+), TEMP_NOT_PRESENT = none
  uint8_t reset_reason;  // esp_reset_reason_t (fw 0.9.0+)
  uint8_t rx_rate;  // wifi_phy_rate_t code of the last press received
  uint8_t rest_pct;      // radio-off share since its last HELLO (fw 1.9.0), 0xFF = n/a
  uint16_t radio_up_us;  // its longest radio restart in that time
  uint8_t last_sleep;      // SLEEP_WHY_* (fw 1.9.1), 0xFF = n/a
  uint16_t prev_rescans, prev_resyncs;
  RestDiag diag;  // fw 1.9.7+, ver 0 = n/a
};
static constexpr uint8_t HEALTH_UNKNOWN = 0, HEALTH_ALIVE = 1,
                         HEALTH_STALE = 2, HEALTH_OFFLINE = 3;
static const char *const HEALTH_NAMES[] = {"unknown", "alive", "stale",
                                           "offline"};
static CtrlStats stats[MAX_LABELS];

static void clear_label_stats(uint8_t i) { memset(&stats[i], 0, sizeof(CtrlStats)); }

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
      clear_label_stats(i);
      log_label(i, "auto");
      return i;
    }
  }
  return -1;
}

static void mark_seen(uint8_t label, int8_t rssi) {
  CtrlStats &s = stats[label];
  s.seen = true;
  s.last_seen_ms = millis();
  s.rssi = rssi;
}

// A different boot_id means the controller rebooted: its seq restarts.
static void check_boot(CtrlStats &s, uint16_t boot_id) {
  if (!s.boot_known) {
    s.boot_known = true;
    s.boot_id = boot_id;
    return;  // seq not synced until its first press
  }
  if (s.boot_id != boot_id) {
    s.boot_id = boot_id;
    s.reboots++;
    s.seq_synced = true;  // new boot: seq starts at 1
    s.last_seq = 0;
  }
}

// --- Radio receive: ESP-NOW callback (Wi-Fi task) -> loop -------------
struct QueuedPress {
  uint8_t mac[6];
  uint32_t press_us;  // Hive clock
  uint32_t age_us;
  uint32_t seq;
  uint16_t boot_id;
  uint8_t attempt;
  uint8_t flags;
  uint16_t test_round;
  int8_t rssi;
  uint8_t rate;  // wifi_phy_rate_t code the press arrived at
};
struct QueuedHello {
  HelloPacket pkt;
  int8_t rssi;
};
struct QueuedFix {
  PressFixPacket pkt;
};
// The radio acks a press before it is queued, so a full queue loses it
// for good (the controller never resends). 32 slots overflowed at
// ~900 presses/s with 14 controllers (Dec 7); 256 hold ~180 ms of that.
static constexpr uint16_t PRESS_Q_LEN = 256;
static constexpr uint16_t HELLO_Q_LEN = 16;
static QueuedPress press_q[PRESS_Q_LEN];
static volatile uint16_t q_head = 0, q_tail = 0;
static QueuedHello hello_q[HELLO_Q_LEN];
static volatile uint16_t hq_head = 0, hq_tail = 0;
// Controller update reports (OtaStatusPacket), about one a second each.
static constexpr uint16_t OTAQ_LEN = 32;
static OtaStatusPacket ota_q[OTAQ_LEN];
static volatile uint16_t oq_head = 0, oq_tail = 0;
static constexpr uint16_t FIX_Q_LEN = 32;
static QueuedFix fix_q[FIX_Q_LEN];
static volatile uint16_t fq_head = 0, fq_tail = 0;
static portMUX_TYPE q_mux = portMUX_INITIALIZER_UNLOCKED;
// Dropped on a full queue; reported in status, never silent.
static volatile uint32_t rx_drops = 0, hello_drops = 0;
// loop() sleeps on a task notification so a press wakes it at once.
static TaskHandle_t loop_task = nullptr;

// Wireless LED strip (packet.h StripHelloPacket / StripPacket).
static StripHelloPacket strip_hello_rx{};
static volatile bool strip_hello_pending = false;
// Loop side (strip_tick / strip_forward, and status).
static StripPacket strip_pkt{};
static bool strip_have = false;      // a line to send
static uint32_t strip_line_ms = 0;   // when the Hive got it
static uint8_t strip_burst_left = 0;
static uint32_t strip_burst_next_ms = 0;
static uint8_t strip_mac[6] = {0};   // from its hello
static bool strip_seen = false;
static uint32_t strip_seen_ms = 0;
static uint16_t strip_leds = 0;
static char strip_fw[12] = "";
static uint32_t strip_sent = 0, strip_too_big = 0;

// A wireless game host (BuzzTouch, fw 1.2.0; modes 1.3.0; packet.h HostLinePacket).
// Callback side.
static volatile bool host_hello_pending = false;
static HostHelloPacket host_hello_rx;
static uint8_t host_mac_rx[6];
struct QueuedHostLine {
  uint16_t boot, seq;
  uint8_t len;
  char json[HOST_JSON_MAX + 1];
};
static constexpr uint8_t HOSTQ_LEN = 6;
static QueuedHostLine host_q[HOSTQ_LEN];
static volatile uint8_t hlq_head = 0, hlq_tail = 0;
static volatile uint32_t host_q_drops = 0;
// Loop side.
static uint8_t host_mac[6] = {0};
static bool host_seen = false;
static uint32_t host_seen_ms = 0;
static char host_fw[12] = "";
static uint16_t host_boot = 0, host_seq = 0;  // our lines to it
static uint32_t host_sent = 0, host_rx = 0, host_too_big = 0;
static uint8_t host_mode = HOST_MODE_PARTY;
static uint32_t host_refused = 0;  // game lines from a host not in party mode

// Power lab report from a controller (packet.h PowerReportPacket).
static PowerReportPacket power_report_rx;
static uint8_t power_report_mac[6];
static volatile bool power_report_pending = false;

static void on_espnow_recv(const esp_now_recv_info_t *info,
                           const uint8_t *data, int len) {
  // Receive time on the Hive clock — first thing, before any work.
  const uint32_t rx_us = micros();
  if (len < 1) return;
  const int8_t rssi = info && info->rx_ctrl ? (int8_t)info->rx_ctrl->rssi : 0;
  if (data[0] == PKT_HELLO && len >= (int)HELLO_V1_SIZE) {
    portENTER_CRITICAL(&q_mux);
    uint16_t next = (hq_head + 1) % HELLO_Q_LEN;
    if (next != hq_tail) {
      // Before fw 0.9.0 the HELLO ends at HELLO_V1_SIZE.
      HelloPacket &p = hello_q[hq_head].pkt;
      p.temp_c10 = TEMP_NOT_PRESENT;
      p.reset_reason = RESET_REASON_NOT_PRESENT;
      p.wake_flags = 0;  // before fw 1.7.0
      p.rest_pct = 0xFF;  // before fw 1.9.0
      p.radio_up_us = 0;
      p.last_sleep = 0xFF;  // before fw 1.9.1
      p.prev_rescans = p.prev_resyncs = 0;
      memset(&p.diag, 0, sizeof(p.diag));  // before fw 1.9.7
      memcpy(&p, data, len < (int)sizeof(HelloPacket) ? len : sizeof(HelloPacket));
      hello_q[hq_head].rssi = rssi;
      hq_head = next;
    } else {
      hello_drops++;
    }
    portEXIT_CRITICAL(&q_mux);
    return;
  }
  if (data[0] == PKT_PRESS_FIX && len >= (int)sizeof(PressFixPacket)) {
    portENTER_CRITICAL(&q_mux);
    uint16_t next = (fq_head + 1) % FIX_Q_LEN;
    if (next != fq_tail) {
      memcpy(&fix_q[fq_head].pkt, data, sizeof(PressFixPacket));
      fq_head = next;
    }
    portEXIT_CRITICAL(&q_mux);
    if (loop_task) xTaskNotifyGive(loop_task);
    return;
  }
  if (data[0] == PKT_OTA_STATUS && len >= (int)sizeof(OtaStatusPacket)) {
    portENTER_CRITICAL(&q_mux);
    uint16_t next = (oq_head + 1) % OTAQ_LEN;
    if (next != oq_tail) {
      memcpy(&ota_q[oq_head], data, sizeof(OtaStatusPacket));
      oq_head = next;
    }
    portEXIT_CRITICAL(&q_mux);
    return;
  }
  if (data[0] == PKT_POWER_REPORT && len >= (int)sizeof(PowerReportPacket)) {
    if (power_report_pending) return;  // sent twice; one is enough
    portENTER_CRITICAL(&q_mux);
    memcpy(&power_report_rx, data, sizeof(PowerReportPacket));
    memcpy(power_report_mac, info->src_addr, 6);
    power_report_pending = true;
    portEXIT_CRITICAL(&q_mux);
    return;
  }
  if (data[0] == PKT_STRIP_HELLO && len >= (int)sizeof(StripHelloPacket)) {
    portENTER_CRITICAL(&q_mux);
    memcpy(&strip_hello_rx, data, sizeof(StripHelloPacket));
    memcpy(strip_mac, info->src_addr, 6);
    strip_hello_rx.fw[sizeof(strip_hello_rx.fw) - 1] = 0;
    strip_hello_pending = true;
    portEXIT_CRITICAL(&q_mux);
    return;
  }
  if (data[0] == PKT_HOST_HELLO && len >= HOST_HELLO_V1_LEN) {
    portENTER_CRITICAL(&q_mux);
    memset(&host_hello_rx, 0, sizeof(HostHelloPacket));  // no mode byte (1.2.0 host): party
    memcpy(&host_hello_rx, data, len < (int)sizeof(HostHelloPacket) ? len : sizeof(HostHelloPacket));
    memcpy(host_mac_rx, info->src_addr, 6);
    host_hello_rx.fw[sizeof(host_hello_rx.fw) - 1] = 0;
    host_hello_pending = true;
    portEXIT_CRITICAL(&q_mux);
    return;
  }
  if (data[0] == PKT_HOST_LINE && len >= HOST_LINE_HEADER_LEN) {
    const auto *h = reinterpret_cast<const HostLinePacket *>(data);
    if (h->len > HOST_JSON_MAX || HOST_LINE_HEADER_LEN + h->len > len) return;
    portENTER_CRITICAL(&q_mux);
    uint8_t next = (hlq_head + 1) % HOSTQ_LEN;
    if (next != hlq_tail) {
      QueuedHostLine &q = host_q[hlq_head];
      q.boot = h->boot;
      q.seq = h->seq;
      q.len = h->len;
      memcpy(q.json, h->json, h->len);
      q.json[h->len] = 0;
      hlq_head = next;
    } else {
      host_q_drops++;
    }
    portEXIT_CRITICAL(&q_mux);
    if (loop_task) xTaskNotifyGive(loop_task);
    return;
  }
  if (data[0] != PKT_PRESS || len < (int)sizeof(PressPacket)) return;
  const auto *p = reinterpret_cast<const PressPacket *>(data);
  portENTER_CRITICAL(&q_mux);
  uint16_t next = (q_head + 1) % PRESS_Q_LEN;
  bool queued = false;
  if (next != q_tail) {
    QueuedPress &q = press_q[q_head];
    memcpy(q.mac, p->mac, 6);
    q.press_us = rx_us - p->age_us;
    q.age_us = p->age_us;
    q.seq = p->seq;
    q.boot_id = p->boot_id;
    q.attempt = p->attempt;
    q.flags = p->flags;
    q.test_round = p->test_round;
    q.rssi = rssi;
    q.rate = info && info->rx_ctrl ? info->rx_ctrl->rate : 0xFF;
    q_head = next;
    queued = true;
  } else {
    rx_drops++;
  }
  portEXIT_CRITICAL(&q_mux);
  if (queued && loop_task) xTaskNotifyGive(loop_task);
}

static bool pop_press(QueuedPress &out) {
  bool ok = false;
  portENTER_CRITICAL(&q_mux);
  if (q_tail != q_head) {
    out = press_q[q_tail];
    q_tail = (q_tail + 1) % PRESS_Q_LEN;
    ok = true;
  }
  portEXIT_CRITICAL(&q_mux);
  return ok;
}

static bool pop_fix(QueuedFix &out) {
  bool ok = false;
  portENTER_CRITICAL(&q_mux);
  if (fq_tail != fq_head) {
    out = fix_q[fq_tail];
    fq_tail = (fq_tail + 1) % FIX_Q_LEN;
    ok = true;
  }
  portEXIT_CRITICAL(&q_mux);
  return ok;
}

static bool pop_ota_status(OtaStatusPacket &out) {
  bool ok = false;
  portENTER_CRITICAL(&q_mux);
  if (oq_tail != oq_head) {
    out = ota_q[oq_tail];
    oq_tail = (oq_tail + 1) % OTAQ_LEN;
    ok = true;
  }
  portEXIT_CRITICAL(&q_mux);
  return ok;
}

static bool pop_hello(QueuedHello &out) {
  bool ok = false;
  portENTER_CRITICAL(&q_mux);
  if (hq_tail != hq_head) {
    out = hello_q[hq_tail];
    hq_tail = (hq_tail + 1) % HELLO_Q_LEN;
    ok = true;
  }
  portEXIT_CRITICAL(&q_mux);
  return ok;
}

// Nap ("Sleep all", fw 1.7.0); the rest is by the beacon code below.
static bool nap_on = false;
static uint16_t nap_idle_min = 0;   // 0 = only from the console
// Radio rest (fw 1.9.0): see BEACON_FLAG_REST and rest_now.
static bool rest_on = true;
static uint8_t strip_pct = 100;  // controllers' LED strips (beacon v6)
static uint32_t activity_ms = 0;    // last game command or press
static void nap_set(bool on, const char *why);  // nap, below

static void handle_hello(const QueuedHello &h) {
  int label = label_for(h.pkt.mac);
  if (label < 0) return;
  // Woken from a nap by its button: everyone wakes (controller 1.7.0+).
  if (h.pkt.wake_flags & HELLO_WAKE_BUTTON) nap_set(false, "button");
  CtrlStats &s = stats[label];
  mark_seen((uint8_t)label, h.rssi);
  const bool was_known = s.boot_known;
  const uint16_t old_boot = s.boot_id;
  check_boot(s, h.pkt.boot_id);
  if (was_known && old_boot == h.pkt.boot_id && s.hello_seq &&
      h.pkt.hello_seq > s.hello_seq + 1) {
    s.hellos_lost += h.pkt.hello_seq - s.hello_seq - 1;
  }
  s.hello_seq = h.pkt.hello_seq;
  s.uptime_ms = h.pkt.uptime_ms;
  s.channel = h.pkt.channel;
  s.battery_mv = h.pkt.battery_mv;
  memcpy(s.fw, h.pkt.fw_version, sizeof(s.fw));
  s.fw[sizeof(s.fw) - 1] = 0;
  s.tx_retries = h.pkt.press_retries;
  s.tx_drops = h.pkt.press_drops;
  s.tx_slow = h.pkt.press_slow;
  s.round = h.pkt.round_id;
  s.temp_c10 = h.pkt.temp_c10;
  s.reset_reason = h.pkt.reset_reason;
  s.rest_pct = h.pkt.rest_pct;
  s.radio_up_us = h.pkt.radio_up_us;
  s.last_sleep = h.pkt.last_sleep;
  s.prev_rescans = h.pkt.prev_rescans;
  s.prev_resyncs = h.pkt.prev_resyncs;
  s.diag = h.pkt.diag;
}

// esp_reset_reason_t names, in enum order (ESP-IDF 5.x).
static const char *const RESET_NAMES[] = {
    "unknown", "power_on", "external", "software", "panic", "int_wdt",
    "task_wdt", "wdt", "deep_sleep", "brownout", "sdio", "usb", "jtag",
    "efuse", "power_glitch", "cpu_lockup"};

// --- Fairness window ------------------------------------------------
struct WindowPress {
  uint8_t label;  // 0-based
  uint32_t press_us;
  uint32_t age_us;
  uint32_t seq;   // to match a PressFixPacket
};
static WindowPress win[MAX_LABELS];
static uint8_t win_count = 0;
static bool win_open = false;
static uint32_t win_ends_ms = 0;

// Judge state mirrored from the Pi.
static bool failed[MAX_LABELS] = {false};  // WINDOW_STATE failedControllers
static uint16_t led_round = 0;

// Earliest first. Signed diff handles micros() wrap.
static void sort_window() {
  for (uint8_t i = 1; i < win_count; i++) {
    for (uint8_t j = i; j > 0 && (int32_t)(win[j].press_us - win[j - 1].press_us) < 0; j--) {
      WindowPress t = win[j];
      win[j] = win[j - 1];
      win[j - 1] = t;
    }
  }
}

// False when the controller already has a press in this window: one
// press per controller per window, as on the wired Pico.
static bool add_to_window(uint8_t label, uint32_t press_us, uint32_t age_us, uint32_t seq) {
  for (uint8_t i = 0; i < win_count; i++) {
    if (win[i].label == label) return false;  // one press per controller
  }
  if (win_count >= MAX_LABELS) return false;
  win[win_count++] = {label, press_us, age_us, seq};
  sort_window();
  return true;
}

static void close_window() {
  const uint32_t now_us = micros();
  // Presses first, earliest first: this is what the Pi's judge reads.
  for (uint8_t i = 0; i < win_count; i++) {
    char line[32];
    int n = snprintf(line, sizeof(line), "{\"controllerId\":\"%u\"}\n", win[i].label + 1);
    serial_put(line, (size_t)n);
  }
  host_window();
  // Then the diagnostic (ignored by the Pi).
  JsonDocument doc;
  doc["buzzair"] = "window";
  JsonArray arr = doc["presses"].to<JsonArray>();
  for (uint8_t i = 0; i < win_count; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["id"] = String(win[i].label + 1);
    o["delta_us"] = (int32_t)(win[i].press_us - win[0].press_us);
    o["age_us"] = win[i].age_us;
    // Press (Hive clock) -> line written: radio + window + queueing.
    o["lat_us"] = now_us - win[i].press_us;
  }
  send_line(doc, true);
  win_count = 0;
  win_open = false;
}

// --- Test mode (see packet.h TestPacket) ------------------------------
static const uint8_t bcast_mac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static uint8_t test_mode = TEST_STOP;
static uint16_t test_id = 0;
static bool test_e2e = false;  // test presses also go to the Pi path

// SOAK: per-label counts for the running test id.
struct SoakStats {
  uint32_t received;
  uint32_t retried;
  uint8_t max_attempt;
  uint64_t age_sum;
  uint32_t age_max;
  int32_t rssi_sum;
  int8_t rssi_min;
};
static SoakStats soak[MAX_LABELS];
static bool soak_in[MAX_LABELS];
static uint16_t soak_count = 0;
static uint32_t soak_ends_ms = 0;
static uint8_t soak_repeats_left = 0;
static uint32_t soak_next_repeat_ms = 0;
// After the first repeats, keep re-sending the start every 100 ms for
// up to 2 s to any controller that has not sent a test press yet: on a
// busy channel the broadcast start can be missed (Dec 7: one of 14 sat
// a whole soak out, which read as 400 lost presses).
static uint32_t soak_started_ms = 0;
static TestPacket soak_pkt;

// TIE: rounds of scheduled presses in a shuffled, known order.
static uint16_t tie_rounds = 0, tie_round = 0;
static uint32_t tie_spacing_us = 0;
static uint8_t tie_order[MAX_LABELS];
static uint8_t tie_n = 0;
static bool tie_waiting = false;
static uint32_t tie_deadline_ms = 0, tie_next_ms = 0;
struct TiePress { uint8_t label; uint32_t press_us; uint32_t seq; };
static uint32_t tie_all_got_ms = 0;  // when the round's last press came in
static TiePress tie_got[MAX_LABELS];
// Log a right tie round too when its timing error is over this.
static constexpr uint32_t TIE_LATE_LOG_US = 3000;
static uint8_t tie_got_n = 0;
static uint32_t tie_complete = 0, tie_correct = 0, tie_wrong = 0,
                tie_incomplete = 0;
static uint64_t tie_err_sum = 0;
static uint32_t tie_err_n = 0, tie_err_max = 0;

static bool is_alive(uint8_t i) {
  return !mac_is_zero(labels[i]) && stats[i].health == HEALTH_ALIVE;
}

static void soak_press(uint8_t label, const QueuedPress &q) {
  if (test_mode != TEST_SOAK || q.test_round != test_id) return;
  SoakStats &t = soak[label];
  if (t.received == 0) t.rssi_min = q.rssi;
  t.received++;
  if (q.attempt > 0) t.retried++;
  if (q.attempt > t.max_attempt) t.max_attempt = q.attempt;
  t.age_sum += q.age_us;
  if (q.age_us > t.age_max) t.age_max = q.age_us;
  t.rssi_sum += q.rssi;
  if (q.rssi < t.rssi_min) t.rssi_min = q.rssi;
}

static void tie_press(uint8_t label, const QueuedPress &q) {
  if (test_mode != TEST_TIE || !tie_waiting || q.test_round != tie_round) return;
  for (uint8_t i = 0; i < tie_got_n; i++) {
    if (tie_got[i].label == label) return;
  }
  if (tie_got_n < MAX_LABELS) tie_got[tie_got_n++] = {label, q.press_us, q.seq};
  if (tie_got_n == tie_n) tie_all_got_ms = millis();
}

static void test_report_soak() {
  JsonDocument doc;
  doc["buzzair"] = "test_result";
  doc["mode"] = "soak";
  doc["test_id"] = test_id;
  doc["count"] = soak_count;
  JsonArray arr = doc["controllers"].to<JsonArray>();
  for (uint8_t i = 0; i < MAX_LABELS; i++) {
    if (!soak_in[i]) continue;
    const SoakStats &t = soak[i];
    JsonObject o = arr.add<JsonObject>();
    o["id"] = String(i + 1);
    o["sent"] = soak_count;
    o["received"] = t.received;
    o["lost"] = (int32_t)soak_count - (int32_t)t.received;
    o["retried"] = t.retried;
    o["max_attempt"] = t.max_attempt;
    o["age_avg_us"] = t.received ? (uint32_t)(t.age_sum / t.received) : 0;
    o["age_max_us"] = t.age_max;
    o["rssi_avg"] = t.received ? (int32_t)(t.rssi_sum / (int32_t)t.received) : 0;
    o["rssi_min"] = t.rssi_min;
  }
  send_line(doc);
}

static void test_report_tie() {
  JsonDocument doc;
  doc["buzzair"] = "test_result";
  doc["mode"] = "tie";
  doc["rounds"] = tie_round;
  doc["spacing_us"] = tie_spacing_us;
  doc["controllers"] = tie_n;
  doc["complete"] = tie_complete;
  doc["correct"] = tie_correct;
  doc["wrong"] = tie_wrong;
  doc["incomplete"] = tie_incomplete;
  doc["err_avg_us"] = tie_err_n ? (uint32_t)(tie_err_sum / tie_err_n) : 0;
  doc["err_max_us"] = tie_err_max;
  send_line(doc);
}

static void test_stop(bool report) {
  if (report) {
    if (test_mode == TEST_SOAK) test_report_soak();
    if (test_mode == TEST_TIE) test_report_tie();
  }
  TestPacket pkt{};
  pkt.type = PKT_TEST;
  pkt.mode = TEST_STOP;
  esp_now_send(bcast_mac, reinterpret_cast<const uint8_t *>(&pkt), sizeof(pkt));
  test_mode = TEST_STOP;
  tie_waiting = false;
}

static void test_error(const char *msg) {
  JsonDocument doc;
  doc["buzzair"] = "error";
  doc["error"] = msg;
  send_line(doc);
}

static int label_from_id(const char *id);
static void show_stop(const char *reason);
static void strip_show_update(bool stop);

static void test_start(JsonDocument &in) {
  const char *mode = in["mode"] | "";
  if (strcmp(mode, "stop") == 0) {
    test_stop(true);
    return;
  }
  if (test_mode != TEST_STOP) test_stop(false);
  show_stop("test");
  // Abandon any half-open real window; the Pi gets nothing during tests.
  win_count = 0;
  win_open = false;
  test_id++;

  uint8_t n_alive = 0;
  for (uint8_t i = 0; i < MAX_LABELS; i++) if (is_alive(i)) n_alive++;
  if (n_alive == 0) {
    test_error("test: no alive controllers");
    return;
  }

  JsonDocument ack;
  ack["buzzair"] = "test_started";
  ack["test_id"] = test_id;
  ack["mode"] = mode;
  ack["controllers"] = n_alive;
  test_e2e = in["e2e"] | false;
  ack["e2e"] = test_e2e;

  if (strcmp(mode, "soak") == 0) {
    soak_count = in["count"] | 500;
    uint16_t interval = in["interval_ms"] | 40;
    if (interval < 5) interval = 5;
    memset(soak, 0, sizeof(soak));
    soak_pkt = {};
    soak_pkt.type = PKT_TEST;
    soak_pkt.mode = TEST_SOAK;
    soak_pkt.test_round = test_id;
    soak_pkt.count = soak_count;
    soak_pkt.interval_ms = interval;
    for (uint8_t i = 0; i < MAX_LABELS; i++) {
      soak_in[i] = is_alive(i);
      if (soak_in[i] && soak_pkt.mac_count < TEST_MAX_MACS) {
        memcpy(soak_pkt.macs[soak_pkt.mac_count++], labels[i], 6);
      }
    }
    esp_now_send(bcast_mac, reinterpret_cast<const uint8_t *>(&soak_pkt),
                 sizeof(soak_pkt));
    soak_repeats_left = 2;  // controllers start once per test id
    soak_next_repeat_ms = millis() + 20;
    soak_started_ms = millis();
    // Mean interval, at most 1.5x per press, plus time for retries.
    soak_ends_ms = millis() + (uint32_t)soak_count * interval * 3 / 2 + 3000;
    test_mode = TEST_SOAK;
    ack["count"] = soak_count;
    ack["interval_ms"] = interval;
    ack["max_duration_ms"] = soak_ends_ms - millis();
  } else if (strcmp(mode, "tie") == 0) {
    tie_rounds = in["rounds"] | 100;
    tie_spacing_us = in["spacing_us"] | 1000;
    tie_n = 0;
    JsonArrayConst only = in["ids"].as<JsonArrayConst>();
    for (uint8_t i = 0; i < MAX_LABELS; i++) {
      if (!is_alive(i)) continue;
      bool pick = only.isNull();
      for (JsonVariantConst v : only) {
        if (label_from_id(v.as<const char *>()) == i) pick = true;
      }
      if (pick) tie_order[tie_n++] = i;
    }
    if (tie_n < 2) {
      test_error("test: tie needs >= 2 alive controllers");
      return;
    }
    // Everyone must fit in one fairness window.
    if ((uint32_t)(tie_n - 1) * tie_spacing_us >= FAIRNESS_WINDOW_US) {
      test_error("test: (controllers-1) * spacing_us must be < window");
      return;
    }
    tie_round = 0;
    tie_complete = tie_correct = tie_wrong = tie_incomplete = 0;
    tie_err_sum = 0;
    tie_err_n = tie_err_max = 0;
    tie_waiting = false;
    tie_next_ms = millis();
    test_mode = TEST_TIE;
    ack["rounds"] = tie_rounds;
    ack["spacing_us"] = tie_spacing_us;
  } else {
    test_error("test: mode must be soak, tie or stop");
    return;
  }
  send_line(ack);
}

static void tie_evaluate() {
  tie_waiting = false;
  if (tie_got_n < tie_n) {
    tie_incomplete++;
    JsonDocument doc;
    doc["buzzair"] = "tie_round";
    doc["round"] = tie_round;
    doc["result"] = "incomplete";
    doc["got"] = tie_got_n;
    send_line(doc);
    return;
  }
  tie_complete++;
  // Sort what arrived by press time (as the fairness window does).
  for (uint8_t i = 1; i < tie_got_n; i++) {
    for (uint8_t j = i; j > 0 &&
         (int32_t)(tie_got[j].press_us - tie_got[j - 1].press_us) < 0; j--) {
      TiePress t = tie_got[j];
      tie_got[j] = tie_got[j - 1];
      tie_got[j - 1] = t;
    }
  }
  bool correct = true;
  for (uint8_t i = 0; i < tie_n; i++) {
    if (tie_got[i].label != tie_order[i]) correct = false;
  }
  // Timing error: measured gap between adjacent controllers vs spacing.
  // Uses the expected order, so it is meaningful even when wrong.
  uint32_t round_err_max = 0;
  for (uint8_t k = 1; k < tie_n; k++) {
    uint32_t a = 0, b = 0;
    for (uint8_t i = 0; i < tie_got_n; i++) {
      if (tie_got[i].label == tie_order[k - 1]) a = tie_got[i].press_us;
      if (tie_got[i].label == tie_order[k]) b = tie_got[i].press_us;
    }
    int32_t err = (int32_t)(b - a) - (int32_t)tie_spacing_us;
    uint32_t e = err < 0 ? -err : err;
    tie_err_sum += e;
    tie_err_n++;
    if (e > tie_err_max) tie_err_max = e;
    if (e > round_err_max) round_err_max = e;
  }
  if (correct) tie_correct++;
  else tie_wrong++;
  // Wrong rounds, and right ones with a timing error over
  // TIE_LATE_LOG_US ("late"), get a line with the measured gaps, to
  // match against the controllers' "[slow]" USB lines (bench only).
  if (!correct || round_err_max > TIE_LATE_LOG_US) {
    JsonDocument doc;
    doc["buzzair"] = "tie_round";
    doc["round"] = tie_round;
    doc["result"] = correct ? "late" : "wrong";
    doc["err_us"] = round_err_max;
    JsonArray exp = doc["expected"].to<JsonArray>();
    JsonArray got = doc["got"].to<JsonArray>();
    for (uint8_t i = 0; i < tie_n; i++) {
      exp.add(String(tie_order[i] + 1));
      got.add(String(tie_got[i].label + 1));
    }
    // Measured gap between each expected pair (spacing_us = on time;
    // negative = the later one ranked first). Says which press was late.
    JsonArray gaps = doc["gap_us"].to<JsonArray>();
    for (uint8_t k = 1; k < tie_n; k++) {
      uint32_t a = 0, b = 0;
      for (uint8_t i = 0; i < tie_got_n; i++) {
        if (tie_got[i].label == tie_order[k - 1]) a = tie_got[i].press_us;
        if (tie_got[i].label == tie_order[k]) b = tie_got[i].press_us;
      }
      gaps.add((int32_t)(b - a));
    }
    send_line(doc);
  }
}

static void test_tick() {
  if (test_mode == TEST_SOAK) {
    if (soak_repeats_left && (int32_t)(millis() - soak_next_repeat_ms) >= 0) {
      esp_now_send(bcast_mac, reinterpret_cast<const uint8_t *>(&soak_pkt),
                   sizeof(soak_pkt));
      soak_repeats_left--;
      soak_next_repeat_ms = millis() + 20;
    } else if (!soak_repeats_left && millis() - soak_started_ms < 2000 &&
               (int32_t)(millis() - soak_next_repeat_ms) >= 0) {
      bool missing = false;
      for (uint8_t i = 0; i < MAX_LABELS; i++) {
        if (soak_in[i] && soak[i].received == 0) missing = true;
      }
      if (missing) {
        esp_now_send(bcast_mac, reinterpret_cast<const uint8_t *>(&soak_pkt),
                     sizeof(soak_pkt));
      }
      soak_next_repeat_ms = millis() + 100;
    }
    // Done early when everyone has delivered everything.
    bool all = true;
    for (uint8_t i = 0; i < MAX_LABELS; i++) {
      if (soak_in[i] && soak[i].received < soak_count) all = false;
    }
    if (all || (int32_t)(millis() - soak_ends_ms) >= 0) test_stop(true);
  } else if (test_mode == TEST_TIE) {
    if (tie_waiting) {
      // All in: wait TIE_FIX_GRACE_MS for a late-press correction.
      if ((tie_got_n == tie_n && millis() - tie_all_got_ms >= TIE_FIX_GRACE_MS) ||
          (int32_t)(millis() - tie_deadline_ms) >= 0) {
        tie_evaluate();
        tie_next_ms = millis() + 150;
      }
      return;
    }
    if ((int32_t)(millis() - tie_next_ms) < 0) return;
    if (tie_round >= tie_rounds) {
      test_stop(true);
      return;
    }
    // New round: shuffle the order, fire.
    for (uint8_t i = tie_n - 1; i > 0; i--) {
      uint8_t j = esp_random() % (i + 1);
      uint8_t t = tie_order[i];
      tie_order[i] = tie_order[j];
      tie_order[j] = t;
    }
    tie_round++;
    TestPacket pkt{};
    pkt.type = PKT_TEST;
    pkt.mode = TEST_TIE;
    pkt.test_round = tie_round;
    pkt.spacing_us = tie_spacing_us;
    pkt.mac_count = tie_n;
    for (uint8_t i = 0; i < tie_n; i++) memcpy(pkt.macs[i], labels[tie_order[i]], 6);
    tie_got_n = 0;
    tie_waiting = true;
    // All presses plus retries (6 attempts, a few ms each).
    tie_deadline_ms = millis() + (tie_n * tie_spacing_us) / 1000 + 200;
    if (test_e2e) {
      JsonDocument doc;
      doc["buzzair"] = "tie_fire";
      doc["round"] = tie_round;
      JsonArray ord = doc["order"].to<JsonArray>();
      for (uint8_t i = 0; i < tie_n; i++) ord.add(String(tie_order[i] + 1));
      send_line(doc);
    }
    esp_now_send(bcast_mac, reinterpret_cast<const uint8_t *>(&pkt), sizeof(pkt));
  }
}

// --- LED shows (see packet.h ShowPacket) --------------------------------
// Bench / demo only, and only while the game is IDLE: started from the
// laptop, stopped by "stop", by its time running out, or by any game
// event (ARMED, a winner) or test. Presses still go to the Pi as
// usual during a show.
static bool show_active = false;
static ShowPacket show_pkt{};
static uint16_t show_id = 0;
static uint32_t show_start_us = 0;
static uint32_t show_ends_ms = 0;
static uint32_t show_last_send_ms = 0;
static uint8_t show_burst = 0;       // quick resends after a change
static uint8_t show_stop_left = 0;   // STOP packets still to send
static int8_t show_pos[MAX_LABELS];  // label -> position, -1 = not in
// Optional "ids":["1","2",...]: only those controllers, in that order
// (the physical row). Default: every alive controller, by number.
static uint8_t show_order[MAX_LABELS];
static uint8_t show_order_n = 0;
// Demo: steps through DEMO_EFFECTS, demo_step_ms each.
static bool show_strip = true;       // BuzzLight plays this show too
static bool show_demo = false;
static uint8_t demo_idx = 0;
static uint32_t demo_step_ms = 0, demo_next_ms = 0;
static const uint8_t DEMO_EFFECTS[] = {
    SHOW_RAINBOW, SHOW_WAVE, SHOW_CHASE,  SHOW_BOUNCE, SHOW_BREATHE,
    SHOW_SPARKLE, SHOW_FIRE, SHOW_POLICE, SHOW_FILL,   SHOW_STROBE};
// "christmas": the Christmas shows in turn (default 30 s each, 1 h).
static const uint8_t XMAS_EFFECTS[] = {SHOW_CANDY,    SHOW_BULBS, SHOW_TWINKLE,
                                       SHOW_REDGREEN, SHOW_SNOW,  SHOW_TREE};
static const uint8_t *demo_list = DEMO_EFFECTS;
static uint8_t demo_len = sizeof(DEMO_EFFECTS);
// SYNC: the controllers' flash times (test presses) per flash.
struct SyncFlash {
  bool used;
  uint16_t flash;
  uint8_t n;
  uint32_t first_us, last_us;
  uint32_t at_us[MAX_LABELS];  // per label, 0 = not in
};
static SyncFlash sync_f[4];
static uint32_t sync_flashes = 0, sync_incomplete = 0, sync_spread_max = 0;
static uint64_t sync_spread_sum = 0;

static bool game_idle();
static bool strip_present();

static void show_send() {
  show_pkt.type = PKT_SHOW;
  show_pkt.elapsed_us = micros() - show_start_us;  // stamp last
  esp_now_send(bcast_mac, reinterpret_cast<const uint8_t *>(&show_pkt),
               sizeof(show_pkt));
  show_last_send_ms = millis();
}

// Start an effect with the alive controllers, in number order.
static void show_effect(uint8_t effect) {
  show_pkt.effect = effect;
  show_pkt.show_id = ++show_id;
  show_pkt.ripple_pos = SHOW_NO_RIPPLE;
  show_pkt.count = 0;
  for (uint8_t i = 0; i < MAX_LABELS; i++) show_pos[i] = -1;
  auto add = [](uint8_t i) {
    if (!is_alive(i) || show_pos[i] >= 0 || show_pkt.count >= SHOW_MAX_MACS) return;
    show_pos[i] = (int8_t)show_pkt.count;
    show_pkt.ids[show_pkt.count] = i + 1;
    memcpy(show_pkt.macs[show_pkt.count++], labels[i], 6);
  };
  for (uint8_t j = 0; j < show_order_n; j++) add(show_order[j]);
  if (show_order_n == 0) {
    for (uint8_t i = 0; i < MAX_LABELS; i++) add(i);
  }
  memset(sync_f, 0, sizeof(sync_f));
  show_start_us = micros();
  show_send();
  show_burst = 2;
  strip_show_update(false);
}

static void sync_close(SyncFlash &f) {
  if (!f.used) return;
  f.used = false;
  if (f.n < show_pkt.count) {
    sync_incomplete++;
    return;
  }
  const uint32_t spread = f.last_us - f.first_us;
  sync_flashes++;
  sync_spread_sum += spread;
  if (spread > sync_spread_max) sync_spread_max = spread;
  JsonDocument doc;
  doc["buzzair"] = "sync";
  doc["flash"] = f.flash;
  doc["controllers"] = f.n;
  doc["spread_us"] = spread;
  // How much later than the first each controller lit, by number.
  JsonObject late = doc["late_us"].to<JsonObject>();
  for (uint8_t i = 0; i < MAX_LABELS; i++) {
    if (f.at_us[i]) late[String(i + 1)] = f.at_us[i] - f.first_us;
  }
  send_line(doc, true);
}

// A SYNC test press: one controller's flash lit at q.press_us.
static void show_sync_press(uint8_t label, const QueuedPress &q) {
  if (!show_active || show_pkt.effect != SHOW_SYNC) return;
  SyncFlash &f = sync_f[q.test_round % 4];
  if (f.used && f.flash != q.test_round) sync_close(f);
  if (!f.used) f = {true, q.test_round, 0, q.press_us, q.press_us, {}};
  f.n++;
  f.at_us[label] = q.press_us | 1;  // never 0
  if ((int32_t)(q.press_us - f.first_us) < 0) f.first_us = q.press_us;
  if ((int32_t)(q.press_us - f.last_us) > 0) f.last_us = q.press_us;
}

// A real press during a show: a pulse spreads out from it.
static void show_ripple(uint8_t label) {
  if (!show_active || show_pos[label] < 0) return;
  show_pkt.ripple_pos = (uint8_t)show_pos[label];
  show_pkt.ripple_us = micros() - show_start_us;
  show_send();
  show_burst = 1;
}

static void show_stop(const char *reason) {
  if (!show_active) return;
  for (SyncFlash &f : sync_f) sync_close(f);
  show_active = false;
  show_demo = false;
  show_pkt.effect = SHOW_STOP;
  show_send();
  show_stop_left = 2;
  strip_show_update(true);
  JsonDocument doc;
  doc["buzzair"] = "show_done";
  doc["reason"] = reason;
  if (sync_flashes || sync_incomplete) {
    doc["flashes"] = sync_flashes;
    doc["incomplete"] = sync_incomplete;
    doc["spread_avg_us"] = sync_flashes ? (uint32_t)(sync_spread_sum / sync_flashes) : 0;
    doc["spread_max_us"] = sync_spread_max;
  }
  send_line(doc);
}

static void show_tick() {
  if (!show_active) {
    if (show_stop_left && millis() - show_last_send_ms >= 20) {
      show_send();
      show_stop_left--;
    }
    return;
  }
  if ((int32_t)(millis() - show_ends_ms) >= 0) {
    show_stop("done");
    return;
  }
  if (show_demo && (int32_t)(millis() - demo_next_ms) >= 0) {
    demo_idx = (demo_idx + 1) % demo_len;
    demo_next_ms = millis() + demo_step_ms;
    show_effect(demo_list[demo_idx]);
    JsonDocument doc;
    doc["buzzair"] = "show_step";
    doc["effect"] = SHOW_NAMES[show_pkt.effect];
    send_line(doc, true);
    return;
  }
  if (millis() - show_last_send_ms >= (show_burst ? 20 : SHOW_RESEND_MS)) {
    show_send();
    if (show_burst) show_burst--;
  }
}

// {"buzzair":"show","effect":"wave","secs":60,"period_ms":3000,
//  "color":"#FF8000","brightness":120}; "effect":"demo" steps through
// the effects ("step_secs", default 8); "effect":"christmas" steps through
// the Christmas ones (step 30 s, 1 h); "effect":"stop". "secs" up to
// 12 h. With no controller alive, a show still plays on BuzzLight alone.
static void show_start(JsonDocument &in) {
  const char *name = in["effect"] | "";
  if (strcmp(name, "stop") == 0) {
    if (show_active) {
      show_stop("stopped");
    } else {
      test_error("show: no show running");
    }
    return;
  }
  uint8_t effect = 0;
  const bool xmas = strcmp(name, "christmas") == 0;
  const bool demo = xmas || strcmp(name, "demo") == 0;
  for (uint8_t e = 1; e < SHOW_EFFECTS && !demo; e++) {
    if (strcmp(name, SHOW_NAMES[e]) == 0) effect = e;
  }
  if (!demo && effect == 0) {
    test_error("show: effect must be demo, christmas, stop, rainbow, wave, chase, "
               "bounce, breathe, strobe, sparkle, fire, police, fill, count, sync, "
               "candycane, bulbs, twinkle, redgreen, snow or tree");
    return;
  }
  if (!game_idle()) {
    test_error("show: the game is not idle");
    return;
  }
  if (test_mode != TEST_STOP) {
    test_error("show: a test is running");
    return;
  }
  if (show_active) show_stop("replaced");

  uint32_t secs = in["secs"] | (xmas ? 3600 : demo ? 120 : 60);
  if (secs < 1) secs = 1;
  if (secs > 43200) secs = 43200;  // 12 h, an evening of Christmas lights
  show_pkt = {};
  show_pkt.period_ms = in["period_ms"] | 0;
  show_pkt.brightness = in["brightness"] | 120;
  if (show_pkt.brightness == 0) show_pkt.brightness = 1;
  // "color": "#RRGGBB" or [r, g, b].
  if (in["color"].is<const char *>()) {
    const char *c = in["color"];
    if (*c == '#') c++;
    const uint32_t v = strtoul(c, nullptr, 16);
    show_pkt.rgb[0] = v >> 16;
    show_pkt.rgb[1] = v >> 8;
    show_pkt.rgb[2] = v;
  } else if (in["color"].is<JsonArrayConst>()) {
    for (uint8_t i = 0; i < 3; i++) show_pkt.rgb[i] = in["color"][i] | 0;
  }
  show_order_n = 0;
  for (JsonVariantConst v : in["ids"].as<JsonArrayConst>()) {
    const int idx = label_from_id(v.as<const char *>());
    if (idx >= 0 && show_order_n < MAX_LABELS) show_order[show_order_n++] = idx;
  }
  // BuzzLight joins a show for every controller; a show for chosen ids
  // ("ids") leaves it dark unless "strip":true says otherwise.
  show_strip = in["strip"].is<bool>() ? in["strip"].as<bool>() : show_order_n == 0;
  sync_flashes = sync_incomplete = sync_spread_max = 0;
  sync_spread_sum = 0;
  show_demo = demo;
  demo_list = xmas ? XMAS_EFFECTS : DEMO_EFFECTS;
  demo_len = xmas ? sizeof(XMAS_EFFECTS) : sizeof(DEMO_EFFECTS);
  demo_idx = 0;
  demo_step_ms = (uint32_t)(in["step_secs"] | (xmas ? 30 : 8)) * 1000;
  demo_next_ms = millis() + demo_step_ms;
  show_active = true;
  show_stop_left = 0;
  show_ends_ms = millis() + secs * 1000;
  show_effect(demo ? demo_list[0] : effect);
  // No controller to play it: fine if BuzzLight does (decorations).
  if (show_pkt.count == 0 && !(show_strip && strip_present() && effect != SHOW_COUNT &&
                               effect != SHOW_SYNC)) {
    show_active = false;
    show_demo = false;
    strip_show_update(true);
    test_error("show: no alive controllers (in ids) and no BuzzLight");
    return;
  }

  JsonDocument ack;
  ack["buzzair"] = "show_started";
  ack["effect"] = xmas ? "christmas" : demo ? "demo" : SHOW_NAMES[effect];
  ack["show_id"] = show_id;
  ack["controllers"] = show_pkt.count;
  ack["secs"] = secs;
  send_line(ack);
}

static void handle_press(const QueuedPress &q) {
  nap_set(false, "press");  // also restarts the idle timer
  int label = label_for(q.mac);
  if (label < 0) {
    JsonDocument doc;
    char m[18];
    mac_to_str(q.mac, m, sizeof(m));
    doc["buzzair"] = "dropped";
    doc["mac"] = m;
    doc["reason"] = "no_free_label";
    send_line(doc);
    return;
  }
  // Delivery bookkeeping: drop repeats, count gaps.
  CtrlStats &s = stats[label];
  mark_seen((uint8_t)label, q.rssi);
  check_boot(s, q.boot_id);
  if (!s.seq_synced) {
    s.seq_synced = true;
    s.last_seq = q.seq - 1;  // first press seen from this boot
  }
  if ((int32_t)(q.seq - s.last_seq) <= 0) {
    s.dups++;
    return;
  }
  if (q.seq > s.last_seq + 1) s.lost += q.seq - s.last_seq - 1;
  s.last_seq = q.seq;
  s.presses++;
  s.rx_rate = q.rate;
  if (q.attempt > 0) s.retried++;

  if (q.flags & PRESS_FLAG_TEST) {
    soak_press((uint8_t)label, q);
    tie_press((uint8_t)label, q);
    show_sync_press((uint8_t)label, q);
    if (!test_e2e || test_mode == TEST_STOP) return;
  } else if (test_mode != TEST_STOP) {
    return;  // real presses are not forwarded during tests
  } else {
    show_ripple((uint8_t)label);  // and on to the Pi as usual
  }

  if (failed[label]) {
    // Same as the Pico: a locked-out controller's press is not sent.
    JsonDocument doc;
    doc["buzzair"] = "dropped";
    doc["id"] = String(label + 1);
    doc["reason"] = "failed";
    send_line(doc);
    return;
  }
  if (!win_open) {
    win_open = true;
    win_ends_ms = millis() + FAIRNESS_WINDOW_MS;
  }
  if (!add_to_window((uint8_t)label, q.press_us, q.age_us, q.seq)) {
    // Said, not silent (fw 1.9.4): the Dec 23 integrity e2e counted 2 of
    // #16's 1000 presses missing with no trace. A second press from the
    // same controller inside one window (a late press, then the next on
    // time) is dropped by design; the Pi ignores this line.
    JsonDocument doc;
    doc["buzzair"] = "dropped";
    doc["id"] = String(label + 1);
    doc["reason"] = "same_window";
    doc["seq"] = q.seq;
    doc["age_us"] = q.age_us;
    send_line(doc);
  }
}

// A controller's radio held a press longer than usual (PressFixPacket):
// move that press earlier, if it is still in an open window or tie
// round. Too late to matter otherwise; counted either way.
static void handle_fix(const QueuedFix &f) {
  int label = label_for(f.pkt.mac);
  if (label < 0) return;
  CtrlStats &s = stats[label];
  s.fixes++;
  if (s.boot_id != f.pkt.boot_id) return;
  const uint32_t extra = f.pkt.extra_us > PRESS_FIX_MAX_US ? PRESS_FIX_MAX_US : f.pkt.extra_us;
  bool applied = false;
  for (uint8_t i = 0; i < win_count; i++) {
    if (win[i].label == label && win[i].seq == f.pkt.seq) {
      win[i].press_us -= extra;
      win[i].age_us += extra;
      sort_window();
      applied = true;
      break;
    }
  }
  if (tie_waiting) {
    for (uint8_t i = 0; i < tie_got_n; i++) {
      if (tie_got[i].label == label && tie_got[i].seq == f.pkt.seq) {
        tie_got[i].press_us -= extra;
        applied = true;
      }
    }
  }
  if (applied) s.fixes_applied++;
}

// --- Health ---------------------------------------------------------
static void health_tick() {
  static uint32_t last_ms = 0;
  if (millis() - last_ms < 1000) return;
  last_ms = millis();
  for (uint8_t i = 0; i < MAX_LABELS; i++) {
    if (mac_is_zero(labels[i])) continue;
    CtrlStats &s = stats[i];
    uint8_t h;
    if (!s.seen) {
      // Labelled but not heard since this board booted.
      h = millis() > OFFLINE_AFTER_MS ? HEALTH_OFFLINE : HEALTH_UNKNOWN;
    } else {
      uint32_t quiet = millis() - s.last_seen_ms;
      h = quiet < STALE_AFTER_MS     ? HEALTH_ALIVE
          : quiet < OFFLINE_AFTER_MS ? HEALTH_STALE
                                     : HEALTH_OFFLINE;
    }
    if (h != s.health) {
      s.health = h;
      JsonDocument doc;
      doc["buzzair"] = "health";
      doc["id"] = String(i + 1);
      doc["state"] = HEALTH_NAMES[h];
      send_line(doc);
    }
  }
}

// wifi_phy_rate_t code (11b/g) -> Mbps for status; 0 = unknown / 11n.
static float rate_code_mbps(uint8_t code) {
  switch (code) {
    case WIFI_PHY_RATE_1M_L: return 1;
    case WIFI_PHY_RATE_2M_L: case WIFI_PHY_RATE_2M_S: return 2;
    case WIFI_PHY_RATE_5M_L: case WIFI_PHY_RATE_5M_S: return 5.5;
    case WIFI_PHY_RATE_11M_L: case WIFI_PHY_RATE_11M_S: return 11;
    case WIFI_PHY_RATE_6M: return 6;
    case WIFI_PHY_RATE_9M: return 9;
    case WIFI_PHY_RATE_12M: return 12;
    case WIFI_PHY_RATE_18M: return 18;
    case WIFI_PHY_RATE_24M: return 24;
    case WIFI_PHY_RATE_36M: return 36;
    case WIFI_PHY_RATE_48M: return 48;
    case WIFI_PHY_RATE_54M: return 54;
  }
  return 0;
}

static void add_boot_scan(JsonDocument &doc);

// fw 1.9.11: grid beacon health, in the status line. The controllers
// all missed beacons together every 5-15 min on 1.9.10 (Dec 25-26) and
// the Hive kept no trace of a late or failed send.
static uint32_t grid_sent = 0;      // grid beacons sent
static uint32_t grid_late = 0;      // sent more than GRID_LATE_MS after their slot
static uint32_t grid_skipped = 0;   // slots never sent (the loop fell behind)
static uint32_t grid_send_fail = 0; // esp_now_send refused it
static uint32_t grid_late_max_ms = 0;
static constexpr uint32_t GRID_LATE_MS = 3;

static void send_status() {
  JsonDocument doc;
  doc["buzzair"] = "status";
  doc["fw"] = BUZZAIR_FW_VERSION;
  doc["uptime_s"] = millis() / 1000;
  doc["channel"] = channel;
  doc["channel_auto"] = channel_auto;
  add_boot_scan(doc);
  doc["press_rate"] = press_rate;
  doc["nap"] = nap_on;
  doc["nap_idle_min"] = nap_idle_min;
  doc["rest"] = rest_on;
  doc["strip_level"] = strip_pct;
  JsonObject gb = doc["grid"].to<JsonObject>();
  gb["sent"] = grid_sent;
  gb["late"] = grid_late;
  gb["skipped"] = grid_skipped;
  gb["fail"] = grid_send_fail;
  gb["late_max_ms"] = grid_late_max_ms;
  doc["round"] = led_round;
  doc["rx_drops"] = rx_drops;
  doc["hello_drops"] = hello_drops;
  doc["serial_short"] = serial_short;
  doc["uart_dropped"] = uart_dropped;
  doc["uart_junk"] = uart_in.junk;  // bytes from the Bridge that were no JSON line
  doc["free_heap"] = ESP.getFreeHeap();
  hive_ota_report(doc["ota"].to<JsonObject>());
  ota_ctl_report(doc["ota_ctl"].to<JsonObject>());
  doc["min_free_heap"] = ESP.getMinFreeHeap();
  doc["max_block"] = ESP.getMaxAllocHeap();  // largest piece left: fragmentation
  doc["diag_skipped"] = diag_skipped;
  if (strip_seen) {
    JsonObject st = doc["strip"].to<JsonObject>();
    st["last_seen_ms"] = millis() - strip_seen_ms;
    st["leds"] = strip_leds;
    st["fw"] = strip_fw;
    { char m[18]; mac_to_str(strip_mac, m, sizeof(m)); st["mac"] = m; }
    st["sent"] = strip_sent;
    st["too_big"] = strip_too_big;
  } else {
    doc["strip"] = nullptr;
  }
  if (host_seen) {
    JsonObject ho = doc["host"].to<JsonObject>();
    char m[18];
    mac_to_str(host_mac, m, sizeof(m));
    ho["mac"] = m;
    ho["fw"] = host_fw;
    ho["last_seen_ms"] = millis() - host_seen_ms;
    ho["sent"] = host_sent;
    ho["rx"] = host_rx;
    ho["too_big"] = host_too_big;
    ho["dropped"] = host_q_drops;
    static const char *const MODES[] = {"party", "podium", "remote", "idle"};
    ho["mode"] = host_mode < 4 ? MODES[host_mode] : "?";
    ho["refused"] = host_refused;
  } else {
    doc["host"] = nullptr;
  }
  bool ready = true;
  uint8_t n = 0;
  JsonArray arr = doc["controllers"].to<JsonArray>();
  for (uint8_t i = 0; i < MAX_LABELS; i++) {
    if (mac_is_zero(labels[i])) continue;
    const CtrlStats &s = stats[i];
    n++;
    if (s.health != HEALTH_ALIVE) ready = false;
    JsonObject o = arr.add<JsonObject>();
    char m[18];
    mac_to_str(labels[i], m, sizeof(m));
    o["id"] = String(i + 1);
    o["mac"] = m;
    o["health"] = HEALTH_NAMES[s.health];
    if (!s.seen) continue;
    o["last_seen_ms"] = millis() - s.last_seen_ms;
    o["rssi"] = s.rssi;
    o["press_mbps"] = rate_code_mbps(s.rx_rate);
    o["fw"] = s.fw;
    o["uptime_s"] = s.uptime_ms / 1000;
    o["channel"] = s.channel;
    if (s.battery_mv == BATTERY_MV_NOT_PRESENT) {
      o["battery_mv"] = nullptr;
    } else {
      o["battery_mv"] = s.battery_mv;
    }
    o["presses"] = s.presses;
    o["dups"] = s.dups;
    o["lost"] = s.lost;
    o["retried"] = s.retried;
    o["tx_retries"] = s.tx_retries;
    o["tx_drops"] = s.tx_drops;
    o["tx_slow"] = s.tx_slow;
    o["round"] = s.round;
    o["hellos_lost"] = s.hellos_lost;
    o["reboots"] = s.reboots;
    o["fixes"] = s.fixes;
    o["fixes_applied"] = s.fixes_applied;
    if (!s.hello_seq || s.temp_c10 == TEMP_NOT_PRESENT) {
      o["temp_c"] = nullptr;
    } else {
      o["temp_c"] = s.temp_c10 / 10.0;
    }
    if (!s.hello_seq || s.rest_pct == 0xFF) {
      o["rest_pct"] = nullptr;
      o["radio_up_us"] = nullptr;
    } else {
      o["rest_pct"] = s.rest_pct;
      o["radio_up_us"] = s.radio_up_us;
    }
    static const char *const SLEEP_NAMES[] = {"none", "no_hive", "nap", "low_battery",
                                              "brownout", "deaf_restart"};
    if (!s.hello_seq || s.last_sleep == 0xFF) {
      o["last_sleep"] = nullptr;
    } else {
      if (s.last_sleep < 6) o["last_sleep"] = SLEEP_NAMES[s.last_sleep];
      else o["last_sleep"] = s.last_sleep;
      o["prev_rescans"] = s.prev_rescans;
      o["prev_resyncs"] = s.prev_resyncs;
    }
    if (s.hello_seq && s.diag.ver) {
      // fw 1.9.7+: awake ms since its previous HELLO, by reason.
      JsonObject d = o["rest_diag"].to<JsonObject>();
      static const char *const BLOCK_NAMES[REST_BLOCK_N] = {"off", "game", "busy", "link",
                                                            "button", "usb", "quiet"};
      d["listen_ms"] = s.diag.listen_ms;
      d["close_ms"] = s.diag.close_ms;
      d["other_ms"] = s.diag.other_ms;
      for (uint8_t i = 0; i < REST_BLOCK_N; i++)
        if (s.diag.block_ms[i]) d[String(BLOCK_NAMES[i]) + "_ms"] = s.diag.block_ms[i];
      d["sleeps"] = s.diag.sleeps;
      d["rest_wakes"] = s.diag.rest_wakes;
      d["wait_avg_us"] = s.diag.wait_avg_us;
      d["wait_max_us"] = s.diag.wait_max_us;
      d["misses"] = s.diag.misses;
      if (s.diag.ver >= 2) {
        d["period_adj_us"] = s.diag.period_adj_us;
        d["late_avg_us"] = s.diag.late_avg_us;
        d["jumps"] = s.diag.jumps;
      }
    }
    if (!s.hello_seq || s.reset_reason == RESET_REASON_NOT_PRESENT) {
      o["reset_reason"] = nullptr;
    } else if (s.reset_reason < sizeof(RESET_NAMES) / sizeof(RESET_NAMES[0])) {
      o["reset_reason"] = RESET_NAMES[s.reset_reason];
    } else {
      o["reset_reason"] = s.reset_reason;
    }
  }
  doc["ready"] = ready && n > 0;
  send_line(doc);
}

// --- Controller LEDs: mirror judge state over ESP-NOW ----------------
// The current state rides in every beacon (see BeaconPacket). On a
// change, state_seq moves on and the beacon goes out at once, then
// twice more 20 ms apart; after that every BEACON_INTERVAL_MS. A
// controller that misses all three still converges on the next beacon.
static constexpr uint8_t STATE_BURST = 3;
static constexpr uint32_t STATE_BURST_GAP_MS = 20;
static BeaconPacket beacon{};
static uint8_t burst_left = 0;
static uint32_t burst_next_ms = 0;
static uint32_t last_beacon_ms = 0;
// Regular beacons on a fixed grid (fw 1.9.0), so resting controllers
// know when the next one comes; state-change repeats go in between and
// don't move it. fw 1.9.6: the grid sits on whole 500 ms of the Hive's
// clock, the same boundaries as the controllers' blink edges, so a
// resting controller's blink edge falls in its beacon wake instead of
// costing a wake of its own.
static uint64_t grid_next_ms = 0;
static uint64_t now_ms64() { return (uint64_t)esp_timer_get_time() / 1000ULL; }
// The blink clock sent in beacons (host_us). Until 1.9.6 this was
// micros(), which wraps at 2^32 us, not a whole number of blink
// periods: every ~71.6 min the blink phase jumped 33 ms against the
// beacon grid, so the blink edge walked all the way round the beacon
// slot every ~18 h. The S3s rested about 2 points less for half of that
// cycle (Dec 22-25 run: 4.5 <-> 6.5 mA in ~8-9 h stretches, all S3s at
// once). Wrapping at a whole number of seconds keeps the phase fixed.
static constexpr uint64_t HOST_CLOCK_WRAP_US = 4294000000ULL;
// The Pi has a round on (armed or locked): no firmware update then.
static bool round_on = false;
static bool rest_now() {
  return rest_on && beacon.cmd == CMD_RESET && !round_on && !win_open &&
         !show_active && test_mode == TEST_STOP && !ota_ctl_active();
}

// --- Nap: "Sleep all" (fw 1.7.0) -----------------------------------------
static void beacon_burst();

static void nap_report(const char *why) {
  JsonDocument doc;
  doc["buzzair"] = "nap";
  doc["on"] = nap_on;
  doc["why"] = why;
  doc["idle_min"] = nap_idle_min;
  send_line(doc);
}

static void nap_set(bool on, const char *why) {
  activity_ms = millis();  // idle timer starts again either way
  if (on == nap_on) return;
  nap_on = on;
  beacon_burst();          // tell the controllers now, not in a second
  nap_report(why);
}

static void nap_activity() { activity_ms = millis(); }

static void send_beacon(bool grid = false) {
  beacon.type = PKT_BEACON;
  beacon.channel = channel;
  beacon.round_id = led_round;
  beacon.flags = BEACON_FLAG_FORWARD_ALL | (nap_on ? BEACON_FLAG_NAP : 0) |
                 (rest_now() ? BEACON_FLAG_REST : 0) | (grid ? BEACON_FLAG_GRID : 0);
  beacon.press_rate = press_rate;
  beacon.strip_pct = strip_pct;
  beacon.host_us = (uint32_t)((uint64_t)esp_timer_get_time() % HOST_CLOCK_WRAP_US);  // stamp last: blink clock
  const esp_err_t err = esp_now_send(bcast_mac, reinterpret_cast<const uint8_t *>(&beacon),
                                     sizeof(beacon));
  if (grid && err != ESP_OK) grid_send_fail++;
  last_beacon_ms = millis();
}

static bool game_idle() { return beacon.cmd == CMD_RESET; }

static void set_state(uint8_t cmd, const uint8_t (*macs)[6], uint8_t mac_count) {
  if (cmd != CMD_RESET) {
    show_stop("game");  // the game always wins
    nap_set(false, "game");
  }
  nap_activity();
  beacon.state_seq++;
  beacon.cmd = cmd;
  beacon.mac_count = mac_count > STATE_MAX_MACS ? STATE_MAX_MACS : mac_count;
  memset(beacon.macs, 0, sizeof(beacon.macs));
  for (uint8_t i = 0; i < beacon.mac_count; i++) memcpy(beacon.macs[i], macs[i], 6);
  beacon_burst();
}

// Beacon now, then twice more 20 ms apart.
static void beacon_burst() {
  send_beacon();
  burst_left = STATE_BURST - 1;
  burst_next_ms = millis() + STATE_BURST_GAP_MS;
}

static void beacon_tick() {
  if (burst_left && (int32_t)(millis() - burst_next_ms) >= 0) {
    send_beacon();
    burst_left--;
    burst_next_ms = millis() + STATE_BURST_GAP_MS;
  } else if (now_ms64() >= grid_next_ms) {
    const uint64_t at = now_ms64();
    if (grid_next_ms) {
      const uint32_t late_ms = (uint32_t)(at - grid_next_ms);
      if (late_ms > GRID_LATE_MS) grid_late++;
      if (late_ms > grid_late_max_ms) grid_late_max_ms = late_ms;
    }
    send_beacon(true);
    grid_sent++;
    grid_next_ms += BEACON_INTERVAL_MS;
    // First beacon, or fell behind (a long block): back onto the next
    // whole BEACON_INTERVAL_MS of the clock.
    const uint64_t now = now_ms64();
    if (now >= grid_next_ms) {
      const uint64_t next = (now / BEACON_INTERVAL_MS + 1) * BEACON_INTERVAL_MS;
      if (grid_sent > 1) grid_skipped += (uint32_t)((next - grid_next_ms) / BEACON_INTERVAL_MS);
      grid_next_ms = next;
    }
  }
}

// ARMED: eligible controllers solid, failed ones slow-blink. The arm
// list only matters for the LED — forward_all controllers send every
// press anyway, and this board drops failed ones itself.
static void nap_tick() {
  if (nap_on || !nap_idle_min || !game_idle() || round_on) return;
  if (test_mode != TEST_STOP || ota_ctl_active()) return;
  if (millis() - activity_ms >= (uint32_t)nap_idle_min * 60000UL) nap_set(true, "idle");
}

static void leds_armed() {
  round_on = true;
  led_round++;
  uint8_t macs[STATE_MAX_MACS][6];
  uint8_t n = 0;
  bool any_failed = false;
  for (uint8_t i = 0; i < MAX_LABELS; i++) {
    if (mac_is_zero(labels[i])) continue;
    if (failed[i]) { any_failed = true; continue; }
    memcpy(macs[n++], labels[i], 6);
  }
  // No one failed: arm all (mac_count 0 also covers controllers that
  // get a label later in the round).
  if (!any_failed) n = 0;
  set_state(CMD_ARM, macs, n);
}

static void leds_winner(uint8_t label) {
  uint8_t mac[1][6];
  memcpy(mac[0], labels[label], 6);
  set_state(CMD_LOCK, mac, 1);
}

static void leds_idle() {
  round_on = false;
  set_state(CMD_RESET, nullptr, 0);
}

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

// --- Channel survey / selection ----------------------------------------
// Scan for Wi-Fi access points (the radio leaves the ESP-NOW channel
// while it scans — setup and boot only, never during a game), score
// each channel and recommend the quietest of 1 / 6 / 11. Interference
// score per channel: signal power of every AP within 4 channels,
// weighted by overlap. It counts networks, not how busy they are, so
// a walk test and a short soak are still the real check.
//
// Channel mode (NVS "ch_auto", default auto, fw 0.12.0):
// - auto: at every boot, before going on air, scan and move to a
//   clearly quieter channel (SWITCH_MARGIN_DB). The margin keeps a
//   Hive that reboots mid-show on the same channel unless the venue
//   really changed, so controllers rarely have to search.
// - fixed: set_channel N; no scan at boot.
static double ch_score[14];  // mW, from the last scan
// Below -90 dBm counts as quiet, so two near-empty channels never
// look 6 dB apart.
static constexpr double SCORE_FLOOR_MW = 1e-9;
static constexpr double SWITCH_MARGIN_DB = 6;  // 4x less interference
// Boot scan: 13 channels x 100 ms, ~1.5 s off air. Controllers only
// start searching after BEACON_LOST_MS (3 s) without beacons.
static constexpr uint32_t BOOT_SCAN_MS_PER_CHAN = 100;
// The boot scan's result, also in status (the "ready" line is often
// sent before anyone has the port open).
static bool boot_scanned = false;
static uint8_t boot_was = 0, boot_chose = 0;
static int boot_dbm[3];  // channels 1, 6, 11

static int score_dbm(uint8_t c) {
  // In dBm for reading; -100 = nothing heard.
  return ch_score[c] > 0 ? (int)lround(10 * log10(ch_score[c])) : -100;
}

// Scan and score; list each AP in aps if given. Returns the quietest
// of 1 / 6 / 11.
static uint8_t scan_channels(JsonArray *aps, uint32_t ms_per_chan) {
  memset(ch_score, 0, sizeof(ch_score));
  int n = WiFi.scanNetworks(false, true, false, ms_per_chan);
  esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);  // back on air
  for (int i = 0; i < n; i++) {
    int ch = WiFi.channel(i);
    int rssi = WiFi.RSSI(i);
    if (aps) {
      JsonObject o = aps->add<JsonObject>();
      o["ssid"] = WiFi.SSID(i);
      o["ch"] = ch;
      o["rssi"] = rssi;
    }
    for (int c = 1; c <= 13; c++) {
      int d = abs(c - ch);
      if (d <= 4) ch_score[c] += pow(10.0, rssi / 10.0) * (5 - d) / 5.0;
    }
  }
  WiFi.scanDelete();
  uint8_t best = 1;
  for (uint8_t c : {1, 6, 11}) {
    if (ch_score[c] < ch_score[best]) best = c;
  }
  return best;
}

static void add_scores(JsonDocument &doc) {
  JsonObject sc = doc["score_dbm"].to<JsonObject>();
  for (uint8_t c : {1, 6, 11}) sc[String(c)] = score_dbm(c);
}

static void add_boot_scan(JsonDocument &doc) {
  if (!boot_scanned) return;
  JsonObject b = doc["boot_scan"].to<JsonObject>();
  b["channel_was"] = boot_was;
  b["channel"] = boot_chose;
  JsonObject sc = b["score_dbm"].to<JsonObject>();
  sc["1"] = boot_dbm[0];
  sc["6"] = boot_dbm[1];
  sc["11"] = boot_dbm[2];
}

static void survey_channels() {
  JsonDocument start;
  start["buzzair"] = "survey_started";
  send_line(start);
  JsonDocument doc;
  doc["buzzair"] = "survey";
  doc["channel"] = channel;
  JsonArray aps = doc["aps"].to<JsonArray>();
  doc["recommend"] = scan_channels(&aps, 300);
  add_scores(doc);
  send_line(doc);
}

static void use_channel(uint8_t ch) {
  channel = ch;
  prefs.putUChar("channel", ch);
  esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
}

// Boot, auto mode: scan before the first beacon; move only if another
// channel is at least SWITCH_MARGIN_DB quieter. Reported in "ready".
static void boot_channel(JsonDocument &ready) {
  ready["channel_auto"] = channel_auto;
  if (!channel_auto) return;
  const uint8_t was = channel;
  const uint8_t best = scan_channels(nullptr, BOOT_SCAN_MS_PER_CHAN);
  const double cur = max(ch_score[was], SCORE_FLOOR_MW);
  const double alt = max(ch_score[best], SCORE_FLOOR_MW);
  if (best != was && 10 * log10(cur / alt) >= SWITCH_MARGIN_DB) use_channel(best);
  boot_scanned = true;
  boot_was = was;
  boot_chose = channel;
  boot_dbm[0] = score_dbm(1);
  boot_dbm[1] = score_dbm(6);
  boot_dbm[2] = score_dbm(11);
  add_boot_scan(ready);
}

static void set_rate(uint8_t mbps) {
  press_rate = mbps;
  prefs.putUChar("rate", mbps);
  send_beacon();  // controllers switch on this beacon
  JsonDocument doc;
  doc["buzzair"] = "rate";
  doc["press_rate"] = press_rate;
  send_line(doc);
}

static void set_channel_auto(bool on) {
  channel_auto = on;
  prefs.putBool("ch_auto", on);
}

static void reply_channel() {
  JsonDocument doc;
  doc["buzzair"] = "channel";
  doc["channel"] = channel;
  doc["channel_auto"] = channel_auto;
  send_line(doc);
}

// {"buzzair":"set_channel","channel":11}      fixed on 11 (no boot scan)
// {"buzzair":"set_channel","channel":"auto"}  auto: scan now, move to the
//                                             quietest of 1 / 6 / 11
// "keep_mode":true with a number: move, keep auto / fixed as it was
// (the integrity suite's channel test).
static void set_channel_cmd(JsonDocument &in) {
  show_stop("channel");
  if (in["channel"].is<const char *>() && strcmp(in["channel"], "auto") == 0) {
    set_channel_auto(true);
    use_channel(scan_channels(nullptr, 300));
    JsonDocument doc;
    doc["buzzair"] = "channel";
    doc["channel"] = channel;
    doc["channel_auto"] = true;
    add_scores(doc);
    send_line(doc);
    return;
  }
  int ch = in["channel"] | 0;
  if (ch < 1 || ch > 13) {
    test_error("set_channel needs channel 1..13 or \"auto\"");
    return;
  }
  if (!(in["keep_mode"] | false)) set_channel_auto(false);
  use_channel((uint8_t)ch);
  reply_channel();
}

// Bench power lab: see the command list at the top and packet.h.
static void power_command(JsonDocument &in) {
  const int idx = label_from_id(in["id"] | "");
  JsonDocument doc;
  if (idx < 0 || !is_alive((uint8_t)idx)) {
    test_error("power: id must be an alive controller");
    return;
  }
  static uint16_t power_seq = 0;
  PowerPacket p{};
  p.type = PKT_POWER;
  p.seq = ++power_seq;
  memcpy(p.mac, labels[idx], 6);
  p.hold_s = in["hold_s"] | 60;
  const char *radio = in["radio"] | "on";
  p.radio = strcmp(radio, "ps") == 0      ? POWER_RADIO_PS
            : strcmp(radio, "light") == 0 ? POWER_RADIO_LIGHT
            : strcmp(radio, "off") == 0   ? POWER_RADIO_OFF
            : strcmp(radio, "deep") == 0  ? POWER_RADIO_DEEP
                                          : POWER_RADIO_ON;
  p.interval_ms = in["interval_ms"] | 0;
  p.window_ms = in["window_ms"] | 0;
  p.cpu_mhz = in["cpu_mhz"] | 0;
  const float dbm = in["tx_dbm"] | 0.0f;
  p.tx_qdbm = dbm > 0 ? (uint8_t)constrain((int)(dbm * 4 + 0.5f), 8, 84) : 0;
  const char *led = in["led"] | "game";
  p.led = strcmp(led, "off") == 0     ? POWER_LED_OFF
          : strcmp(led, "white") == 0 ? POWER_LED_WHITE
                                      : POWER_LED_GAME;
  p.hello_s = in["hello_s"] | 0;
  if (!(in["sensors"] | true)) p.flags |= POWER_FLAG_NO_SENSORS;
  if (in["marker"] | false) p.flags |= POWER_FLAG_MARKER;
  if (in["light_ps"] | false) p.flags |= POWER_FLAG_LIGHT_PS;
  if (in["light_wifi_off"] | false) p.flags |= POWER_FLAG_LIGHT_WIFI_OFF;
  // 3x, 20 ms apart, like the OTA session packets; the controller acts
  // once per seq. Bench only, so the short block is fine. With radio
  // rest on, spread it over just over a beacon interval (8x, 80 ms) so a
  // resting controller (awake around each beacon) hears one.
  const int sends = rest_on ? 8 : 3;
  const int gap = rest_on ? 80 : 20;
  for (int i = 0; i < sends; i++) {
    esp_now_send(bcast_mac, reinterpret_cast<const uint8_t *>(&p), sizeof(p));
    if (i < sends - 1) delay(gap);
  }
  doc["buzzair"] = "power_sent";
  doc["id"] = in["id"];
  doc["seq"] = p.seq;
  doc["hold_s"] = p.hold_s;
  doc["radio"] = radio;
  send_line(doc);
}

static void strip_command(JsonDocument &in);
static bool strip_present();
static void handle_buzzair_cmd(JsonDocument &in) {
  const char *cmd = in["buzzair"];
  if (strcmp(cmd, "labels") == 0) {
    JsonDocument doc;
    doc["buzzair"] = "labels";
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
      doc["buzzair"] = "error";
      doc["error"] = "set_label needs mac and id 1..20";
      send_line(doc);
      return;
    }
    uint8_t mac[6];
    for (int i = 0; i < 6; i++) mac[i] = (uint8_t)b[i];
    // A MAC has one label: free its old slot first.
    for (uint8_t i = 0; i < MAX_LABELS; i++) {
      if (mac_equal(labels[i], mac)) {
        memset(labels[i], 0, 6);
        clear_label_stats(i);
      }
    }
    memcpy(labels[idx], mac, 6);
    clear_label_stats(idx);
    save_labels();
    log_label(idx, "set");
  } else if (strcmp(cmd, "forget") == 0) {
    int idx = label_from_id(in["id"] | "");
    if (idx < 0) {
      test_error("forget needs id 1..20");
      return;
    }
    memset(labels[idx], 0, 6);
    clear_label_stats(idx);
    save_labels();
    JsonDocument doc;
    doc["buzzair"] = "forgot";
    doc["id"] = String(idx + 1);
    send_line(doc);
  } else if (strcmp(cmd, "clear_labels") == 0) {
    memset(labels, 0, sizeof(labels));
    memset(stats, 0, sizeof(stats));
    save_labels();
    JsonDocument doc;
    doc["buzzair"] = "labels_cleared";
    send_line(doc);
  } else if (strcmp(cmd, "status") == 0) {
    send_status();
  } else if (strcmp(cmd, "clear_stats") == 0) {
    // Keep what health and dedup need; zero the counters.
    for (uint8_t i = 0; i < MAX_LABELS; i++) {
      CtrlStats &s = stats[i];
      s.presses = s.dups = s.lost = s.retried = s.reboots = s.hellos_lost = 0;
    }
    portENTER_CRITICAL(&q_mux);
    rx_drops = hello_drops = 0;
    portEXIT_CRITICAL(&q_mux);
    serial_short = diag_skipped = 0;
    JsonDocument doc;
    doc["buzzair"] = "stats_cleared";
    send_line(doc);
  } else if (strncmp(cmd, "ota_", 4) == 0 &&
             (strcmp(cmd, "ota_begin") == 0 || strcmp(cmd, "ota_data") == 0 ||
              strcmp(cmd, "ota_end") == 0 || strcmp(cmd, "ota_abort") == 0)) {
    const char *why = nullptr;
    if (round_on || win_open) why = "a round is open: wait until it ends";
    else if (test_mode != TEST_STOP) why = "a test is running: stop it first";
    JsonDocument doc;
    hive_ota_command(cmd, in, doc, why);
    send_line(doc);
  } else if (strcmp(cmd, "ota_ctl") == 0) {
    JsonDocument doc;
    // "target":"buzzlight" sends the staged image to the strip only,
    // "buzztouch" to the touch screen (the host) only.
    const char *target = in["target"] | "";
    const bool bl = !strcmp(target, "buzzlight");
    const bool bt = !strcmp(target, "buzztouch");
    bool ok = true;
    if (!strcmp(in["action"] | "", "start")) {
      const char *staged = hive_ota_staged_kind();
      const char *want = bl ? "buzzlight" : bt ? "buzztouch" : "controller";
      const bool host_here = host_seen && millis() - host_seen_ms < HOST_SEEN_MS;
      doc["buzzair"] = "ota_ctl";
      if (bl && !strip_present()) {
        doc["ok"] = false; doc["error"] = "no BuzzLight on the air";
        ok = false;
      } else if (bt && !host_here) {
        doc["ok"] = false; doc["error"] = "no BuzzTouch on the air";
        ok = false;
      } else if (strcmp(staged, want) &&
                 !(!bl && !bt && !strncmp(staged, "controller", 10))) {
        // Any controller image (S3, C3, C5) goes out with no target;
        // each controller refuses an image for another chip.
        doc["ok"] = false;
        doc["error"] = String("the staged image is for ") + staged + ", not " + want +
                       ": start it with target " + (strncmp(staged, "controller", 10) ? staged : "(none)");
        ok = false;
      } else if (bl || bt) {
        char m[18];
        mac_to_str(bl ? strip_mac : host_mac, m, sizeof(m));
        in["only"] = m;
      }
      if (ok) doc.clear();
    }
    if (ok) ota_ctl_command(in, doc, round_on || win_open || test_mode != TEST_STOP);
    send_line(doc);
  } else if (strcmp(cmd, "identify_hive") == 0) {
    identify_led_start();
    JsonDocument doc;
    doc["buzzair"] = "identify_hive";
    send_line(doc);
  } else if (strcmp(cmd, "nap") == 0) {
    if (in["idle_min"].is<int>()) {
      int m = in["idle_min"];
      nap_idle_min = m < 0 ? 0 : (m > 1440 ? 1440 : m);
      prefs.putUShort("nap_idle", nap_idle_min);
      nap_activity();
    }
    if (in["on"].is<bool>()) {
      bool on = in["on"];
      if (on && (round_on || !game_idle())) {
        test_error("nap: a round is on; reset the game first");
        return;
      }
      if (on != nap_on) {
        nap_set(on, "console");
        return;  // nap_set reported
      }
    }
    nap_report("status");
  } else if (strcmp(cmd, "rest") == 0) {
    if (in["on"].is<bool>()) {
      rest_on = in["on"];
      prefs.putBool("rest", rest_on);
      beacon_burst();  // tell the controllers now
    }
    JsonDocument doc;
    doc["buzzair"] = "rest";
    doc["on"] = rest_on;
    send_line(doc);
  } else if (strcmp(cmd, "strip_level") == 0) {
    if (in["pct"].is<int>()) {
      const int p = in["pct"];
      strip_pct = p < 0 ? 0 : (p > 100 ? 100 : p);
      prefs.putUChar("strip_pct", strip_pct);
      // The next grid beacon carries it (<= 500 ms); no burst needed.
    }
    JsonDocument doc;
    doc["buzzair"] = "strip_level";
    doc["pct"] = strip_pct;
    send_line(doc);
  } else if (strcmp(cmd, "power") == 0) {
    power_command(in);
  } else if (strcmp(cmd, "test") == 0) {
    test_start(in);
  } else if (strcmp(cmd, "show") == 0) {
    show_start(in);
  } else if (strcmp(cmd, "strip") == 0) {
    strip_command(in);
  } else if (strcmp(cmd, "survey") == 0) {
    if (test_mode != TEST_STOP) test_stop(false);
    show_stop("survey");
    survey_channels();
  } else if (strcmp(cmd, "set_channel") == 0) {
    if (test_mode != TEST_STOP) test_stop(false);
    set_channel_cmd(in);
  } else if (strcmp(cmd, "set_rate") == 0) {
    int mbps = in["mbps"] | -1;
    wifi_phy_mode_t m;
    wifi_phy_rate_t r;
    if (mbps < 1 || mbps > 54 || !espnow_rate((uint8_t)mbps, m, r)) {
      test_error("set_rate needs mbps 1, 2, 11, 6, 9, 12, 18, 24, 36, 48 or 54");
      return;
    }
    set_rate((uint8_t)mbps);
  }
}

// --- Wireless LED strip ----------------------------------------------
// The Pi's strip lines go out over ESP-NOW (packet.h StripPacket) to a
// strip that has said hello lately; nothing is sent otherwise. Only the
// latest line is kept. Never touches presses, the window or serial.

static bool strip_present() {
  return strip_seen && millis() - strip_seen_ms < STRIP_SEEN_MS;
}

static void strip_send() {
  strip_pkt.type = PKT_STRIP;
  strip_pkt.elapsed_ms = millis() - strip_line_ms;
  esp_now_send(bcast_mac, reinterpret_cast<const uint8_t *>(&strip_pkt),
               STRIP_HEADER_LEN + strip_pkt.len);
  strip_sent++;
}

// Lines the Buzz Pico's strip reacts to (its handle_event()).
static bool strip_event(const char *e) {
  static const char *const events[] = {
      "WINDOW_STATE", "BUZZ_ACCEPTED", "CORRECT",  "WRONG",
      "STEAL",        "BUZZ_REJECTED", "RESET",    "CLOCK_START",
      "CLOCK_STOP",   "LED_EFFECT",    "LED_TEST", "LED_PIXEL"};
  for (const char *x : events) {
    if (strcmp(e, x) == 0) return true;
  }
  return false;
}

// Fields the strip uses from judge lines; LED_EFFECT keeps all of its
// params. Judge-only fields (timestamps, eligible lists) would only
// make the line too long.
static bool strip_key(const char *k) {
  static const char *const keys[] = {"windowState", "windowId", "teamColor",
                                     "controllerId", "reason", "durationMs",
                                     "segment", "mode", "active", "index"};
  for (const char *x : keys) {
    if (strcmp(k, x) == 0) return true;
  }
  return false;
}

static void strip_emit(JsonDocument &out);
static void strip_forward(JsonDocument &in, const char *event, JsonVariant payload) {
  if (!strip_event(event)) return;
  const bool fx = strcmp(event, "LED_EFFECT") == 0;
  JsonDocument out;
  out["event"] = event;
  // Like the Pico: payload first, then top-level fields over it.
  auto copy = [&](JsonObjectConst src) {
    for (JsonPairConst kv : src) {
      const char *k = kv.key().c_str();
      if (!strcmp(k, "type") || !strcmp(k, "payload") || !strcmp(k, "event") ||
          !strcmp(k, "timestamp")) {
        continue;
      }
      if (fx || strip_key(k)) out[k] = kv.value();
    }
  };
  copy(payload.as<JsonObjectConst>());
  copy(in.as<JsonObjectConst>());
  // The strip only checks the "ttoto-" prefix (no armed pulse there).
  if (out["windowId"].is<const char *>()) {
    out["windowId"] = String(out["windowId"].as<const char *>()).substring(0, 6);
  }
  strip_emit(out);
}

// Queue a line for the strip: sent now (3 times) if one is on the air,
// and again on every strip hello so a late strip catches up.
static void strip_emit(JsonDocument &out) {
  size_t n = measureJson(out);
  if (n >= STRIP_JSON_MAX) {  // room for the NUL serializeJson writes
    strip_too_big++;
    return;
  }
  serializeJson(out, strip_pkt.json, STRIP_JSON_MAX);
  strip_pkt.len = (uint8_t)n;
  strip_pkt.seq++;
  strip_line_ms = millis();
  strip_have = true;
  if (!strip_present()) return;
  strip_send();
  strip_burst_left = STRIP_BURST - 1;
  strip_burst_next_ms = millis() + STRIP_BURST_GAP_MS;
}

static bool strip_show_on = false;  // the strip has been told a show is running

// The Hive's own LED show, as a line the strip understands (BUZZ_SHOW):
// the effect and its settings, and how long it has left. COUNT (identify)
// is for finding a controller, so it is not played on the strip.
static void strip_show_update(bool stop) {
  if (stop || !show_strip || show_pkt.effect == SHOW_COUNT || show_pkt.effect == SHOW_STOP) {
    if (!strip_show_on) return;
    strip_show_on = false;
    JsonDocument out;
    out["event"] = "BUZZ_SHOW";
    out["effect"] = 0;
    strip_emit(out);
    return;
  }
  JsonDocument out;
  out["event"] = "BUZZ_SHOW";
  out["effect"] = show_pkt.effect;
  out["show_id"] = show_pkt.show_id;
  out["period"] = show_pkt.period_ms;
  if (show_pkt.rgb[0] || show_pkt.rgb[1] || show_pkt.rgb[2]) {
    JsonArray c = out["rgb"].to<JsonArray>();
    c.add(show_pkt.rgb[0]);
    c.add(show_pkt.rgb[1]);
    c.add(show_pkt.rgb[2]);
  }
  const int32_t left_ms = (int32_t)(show_ends_ms - millis());
  out["secs"] = left_ms > 0 ? (left_ms + 999) / 1000 : 1;
  strip_emit(out);
  strip_show_on = true;
}

// {"buzzair":"strip","mode":"off|solid|rainbow|armed|clock|reject|test|test_stop|flash",
//  "color":"#RRGGBB" or [r,g,b], "secs":N}: try the strip from the console.
// Only while the game is idle, like a show.
static void strip_command(JsonDocument &in) {
  const char *mode = in["mode"] | "";
  if (!game_idle()) {
    test_error("strip: the game is not idle");
    return;
  }
  if (!strip_present()) {
    test_error("strip: no BuzzLight on the air");
    return;
  }
  uint8_t rgb[3] = {255, 255, 255};
  if (in["color"].is<const char *>()) {
    const char *c = in["color"];
    if (*c == '#') c++;
    const uint32_t v = strtoul(c, nullptr, 16);
    rgb[0] = v >> 16; rgb[1] = v >> 8; rgb[2] = v;
  } else if (in["color"].is<JsonArrayConst>()) {
    for (uint8_t i = 0; i < 3; i++) rgb[i] = in["color"][i] | 0;
  }
  uint32_t secs = in["secs"] | 10;
  if (secs < 1) secs = 1;
  if (secs > 600) secs = 600;
  JsonDocument out;
  auto color = [&](const char *key) {
    JsonArray c = out[key].to<JsonArray>();
    c.add(rgb[0]); c.add(rgb[1]); c.add(rgb[2]);
  };
  if (strcmp(mode, "off") == 0) {
    out["event"] = "LED_EFFECT";
    out["effect"] = "off";
  } else if (strcmp(mode, "solid") == 0) {
    out["event"] = "LED_EFFECT";
    out["effect"] = "solid";
    color("color");
  } else if (strcmp(mode, "flash") == 0) {
    out["event"] = "LED_EFFECT";
    out["effect"] = "flash";
    out["flashes"] = 5;
    color("color");
  } else if (strcmp(mode, "rainbow") == 0) {
    out["event"] = "LED_EFFECT";
    out["effect"] = "rainbow";
    out["duration_ms"] = secs * 1000;
  } else if (strcmp(mode, "armed") == 0) {
    out["event"] = "WINDOW_STATE";
    out["windowState"] = "ARMED";
    out["windowId"] = "test";
  } else if (strcmp(mode, "clock") == 0) {
    out["event"] = "CLOCK_START";
    out["durationMs"] = secs * 1000;
    out["segment"] = "top";
    out["mode"] = "inward";
  } else if (strcmp(mode, "reject") == 0) {
    out["event"] = "BUZZ_REJECTED";
    out["reason"] = "PENALIZED";
  } else if (strcmp(mode, "test") == 0) {
    out["event"] = "LED_TEST";
    out["active"] = true;
  } else if (strcmp(mode, "test_stop") == 0) {
    out["event"] = "LED_TEST";
    out["active"] = false;
  } else {
    test_error("strip: mode must be off, solid, flash, rainbow, armed, clock, reject, test or test_stop");
    return;
  }
  // A show in progress would be drawn over by this; end it first.
  if (show_active) show_stop("strip");
  strip_emit(out);
  JsonDocument ack;
  ack["buzzair"] = "strip_sent";
  ack["mode"] = mode;
  send_line(ack);
}

static void power_report_tick() {
  if (!power_report_pending) return;
  static uint16_t last_seq = 0;
  static uint8_t last_mac[6];
  PowerReportPacket r;
  uint8_t mac[6];
  portENTER_CRITICAL(&q_mux);
  r = power_report_rx;
  memcpy(mac, power_report_mac, 6);
  power_report_pending = false;
  portEXIT_CRITICAL(&q_mux);
  if (r.seq == last_seq && memcmp(mac, last_mac, 6) == 0) return;  // the repeat
  last_seq = r.seq;
  memcpy(last_mac, mac, 6);
  JsonDocument doc;
  doc["buzzair"] = "power_done";
  char m[18];
  mac_to_str(mac, m, sizeof(m));
  doc["mac"] = m;
  for (uint8_t i = 0; i < MAX_LABELS; i++) {
    if (memcmp(labels[i], mac, 6) == 0) { doc["id"] = String(i + 1); break; }
  }
  doc["seq"] = r.seq;
  doc["radio"] = r.radio;
  doc["held_ms"] = r.held_ms;
  doc["sleeps"] = r.sleeps;
  doc["rejected"] = r.rejected;
  doc["early"] = r.early;
  doc["slept_ms"] = r.slept_ms;
  send_line(doc);
}

static void strip_tick() {
  power_report_tick();
  if (strip_hello_pending) {
    StripHelloPacket h;
    portENTER_CRITICAL(&q_mux);
    h = strip_hello_rx;
    strip_hello_pending = false;
    portEXIT_CRITICAL(&q_mux);
    if (!strip_present()) {
      JsonDocument doc;
      doc["buzzair"] = "strip";
      doc["leds"] = h.leds;
      doc["fw"] = h.fw;
      send_line(doc, true);
    }
    strip_seen = true;
    strip_seen_ms = millis();
    strip_leds = h.leds;
    strncpy(strip_fw, h.fw, sizeof(strip_fw) - 1);
    // Catch-up copy of the latest line; the strip ignores it if it has it.
    if (strip_have && !strip_burst_left) strip_send();
  }
  if (strip_burst_left && (int32_t)(millis() - strip_burst_next_ms) >= 0) {
    strip_send();
    strip_burst_left--;
    strip_burst_next_ms = millis() + STRIP_BURST_GAP_MS;
  }
}

// --- A wireless game host (BuzzTouch) ------------------------------------
// Same lines as the Pi, over the radio (packet.h HostLinePacket). Only
// while a host has said hello lately; it never touches press ranking.
static void handle_pi_line(const String &line, bool from_host = false);

static bool host_present() {
  return host_seen && millis() - host_seen_ms < HOST_SEEN_MS;
}

static void host_send_json(const char *p, size_t n) {
  if (n > HOST_JSON_MAX) {
    host_too_big++;
    return;
  }
  HostLinePacket pkt;
  pkt.type = PKT_HOST_LINE;
  pkt.boot = host_boot;
  pkt.seq = ++host_seq;
  pkt.len = (uint8_t)n;
  memcpy(pkt.json, p, n);
  if (esp_now_send(host_mac, reinterpret_cast<const uint8_t *>(&pkt), HOST_LINE_HEADER_LEN + n) == ESP_OK)
    host_sent++;
}

// Every line for USB passes here: the host gets the short ones. Status
// is too big (the host gets HostRoster instead) and the window
// diagnostic goes as the compact "w" line.
static void host_put(const char *p, size_t n) {
  if (!host_present()) return;
  while (n && (p[n - 1] == '\n' || p[n - 1] == '\r')) n--;
  if (!n) return;
  if (!strncmp(p, "{\"buzzair\":\"status\"", 19) || !strncmp(p, "{\"buzzair\":\"window\"", 19)) return;
  host_send_json(p, n);
}

static void host_window() {
  if (!host_present() || !win_count) return;
  char line[HOST_JSON_MAX + 1];
  int n = snprintf(line, sizeof(line), "{\"w\":[");
  for (uint8_t i = 0; i < win_count && n < (int)sizeof(line) - 24; i++)
    n += snprintf(line + n, sizeof(line) - n, "%s[%u,%ld]", i ? "," : "", win[i].label + 1,
                  (long)(int32_t)(win[i].press_us - win[0].press_us));
  n += snprintf(line + n, sizeof(line) - n, "]}");
  if (n < (int)sizeof(line)) host_send_json(line, n);
}

static void host_roster() {
  HostRosterPacket r{};
  r.type = PKT_HOST_ROSTER;
  r.channel = channel;
  strncpy(r.fw, BUZZAIR_FW_VERSION, sizeof(r.fw) - 1);
  for (uint8_t i = 0; i < MAX_LABELS && r.count < 20; i++) {
    if (mac_is_zero(labels[i])) continue;
    const CtrlStats &s = stats[i];
    HostRosterEntry &e = r.c[r.count++];
    e.id = i + 1;
    e.health = s.health;
    e.rssi = s.seen ? s.rssi : 0;
    e.battery_mv = s.seen && s.battery_mv != BATTERY_MV_NOT_PRESENT ? (uint16_t)s.battery_mv : 0;
  }
  esp_now_send(host_mac, reinterpret_cast<const uint8_t *>(&r),
               HOST_ROSTER_HEADER_LEN + r.count * sizeof(HostRosterEntry));
}

static void host_tick() {
  if (host_hello_pending) {
    HostHelloPacket h;
    uint8_t mac[6];
    portENTER_CRITICAL(&q_mux);
    h = host_hello_rx;
    memcpy(mac, host_mac_rx, 6);
    host_hello_pending = false;
    portEXIT_CRITICAL(&q_mux);
    bool was = host_present();
    if (!mac_equal(mac, host_mac)) {
      if (!mac_is_zero(host_mac)) esp_now_del_peer(host_mac);
      memcpy(host_mac, mac, 6);
      esp_now_peer_info_t peer{};
      memcpy(peer.peer_addr, host_mac, 6);
      peer.channel = 0;  // follow the radio's current channel
      peer.encrypt = false;
      esp_now_add_peer(&peer);
    }
    host_seen = true;
    host_seen_ms = millis();
    strncpy(host_fw, h.fw, sizeof(host_fw) - 1);
    host_mode = h.mode;
    if (!was) {
      JsonDocument doc;
      char m[18];
      mac_to_str(host_mac, m, sizeof(m));
      doc["buzzair"] = "host";
      doc["mac"] = m;
      doc["fw"] = host_fw;
      send_line(doc, true);
      host_roster();
    }
  }
  // Lines from the host, each applied once (it sends each twice).
  static bool any = false;
  static uint16_t last_boot = 0, last_seq = 0;
  for (;;) {
    QueuedHostLine q;
    bool got = false;
    portENTER_CRITICAL(&q_mux);
    if (hlq_tail != hlq_head) {
      q = host_q[hlq_tail];
      hlq_tail = (hlq_tail + 1) % HOSTQ_LEN;
      got = true;
    }
    portEXIT_CRITICAL(&q_mux);
    if (!got) break;
    if (any && q.boot == last_boot && (int16_t)(q.seq - last_seq) <= 0) continue;
    any = true;
    last_boot = q.boot;
    last_seq = q.seq;
    host_rx++;
    // Only a party host judges: a podium or a remote never moves the game,
    // whatever it sends.
    if (host_mode != HOST_MODE_PARTY && strncmp(q.json, "{\"buzzair\"", 10) != 0) {
      host_refused++;
      continue;
    }
    handle_pi_line(String(q.json), true);
  }
  static uint32_t last_roster = 0;
  if (host_present() && millis() - last_roster >= HOST_ROSTER_MS) {
    last_roster = millis();
    host_roster();
  }
}

// A podium host: the judge lines from the Pi or Bridge, cut down to what a
// live view needs so they fit a radio line (no timestamp or window id).
static void host_podium(JsonDocument &in, const char *event, JsonVariant payload) {
  if (!host_present() || host_mode != HOST_MODE_PODIUM) return;
  static const char *const EVENTS[] = {"WINDOW_STATE", "BUZZ_ACCEPTED", "RESET", "CLOCK_START", "CLOCK_STOP"};
  bool want = false;
  for (const char *e : EVENTS) want |= strcmp(event, e) == 0;
  if (!want) return;
  static const char *const KEYS[] = {"windowState", "isSteal", "controllerId", "durationMs", "failedControllers"};
  for (int pass = 0; pass < 2; pass++) {  // a second go without failedControllers if too long
    JsonDocument out;
    out["type"] = event;
    JsonObject p = out["payload"].to<JsonObject>();
    for (const char *k : KEYS) {
      if (pass && !strcmp(k, "failedControllers")) continue;
      JsonVariant v = in[k].isNull() ? JsonVariant(payload[k]) : JsonVariant(in[k]);
      if (!v.isNull()) p[k] = v;
    }
    JsonVariant tc = in["teamColor"].isNull() ? JsonVariant(payload["teamColor"]) : JsonVariant(in["teamColor"]);
    if (!tc.isNull()) out["teamColor"] = tc;
    char line[HOST_JSON_MAX + 1];
    size_t n = serializeJson(out, line, sizeof(line));
    if (n < sizeof(line) - 1) {
      host_send_json(line, n);
      return;
    }
  }
  host_too_big++;
}

static void handle_pi_line(const String &line, bool from_host) {
  JsonDocument in;
  if (deserializeJson(in, line)) return;  // not JSON: ignore
  // Before fw 0.10.0 the key was "airbuzz" (the old name); still accepted.
  if (!in["buzzair"].is<const char *>() && in["airbuzz"].is<const char *>()) {
    in["buzzair"] = in["airbuzz"];
  }
  if (in["buzzair"].is<const char *>()) {
    handle_buzzair_cmd(in);
    return;
  }
  // Judge protocol uses "type" + nested "payload"; LED commands use a
  // flat "event". Look in both, like the Pico's handle_event().
  const char *event = in["event"] | (const char *)nullptr;
  if (!event) event = in["type"] | "";
  JsonVariant payload = in["payload"];
  if (!from_host) host_podium(in, event, payload);
  strip_forward(in, event, payload);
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

// Tells a Bridge there is a Hive on the wire, and which one.
static void bridge_hello_tick() {
  static uint32_t last = 0;
  if (millis() - last < 4000) return;
  last = millis();
  uint8_t mac[6];
  char m[18], line[56];
  WiFi.macAddress(mac);
  mac_to_str(mac, m, sizeof(m));
  int n = snprintf(line, sizeof(line), "{\"relay\":{\"hive_mac\":\"%s\"}}\n", m);
  uart_put(line, (size_t)n);
}

void setup() {
  hive_ota_boot_check();
#ifdef BUZZAIR_TEST_CRASH
  // Bench only: an image that crashes at every start, to prove the
  // rollback (build with -DBUZZAIR_TEST_CRASH).
  delay(1500);
  abort();
#endif
  Serial.setTxBufferSize(SERIAL_TX_BUF);  // must come before begin()
  Serial.setRxBufferSize(4096);  // firmware chunks are ~1.4 KB lines (default 256)
  Serial.begin(115200);
  // Never block the radio/fairness loop on USB: if the Pi is not
  // reading (or not plugged in), drop output instead of stalling.
  Serial.setTxTimeoutMs(0);
  Serial1.setRxBufferSize(4096);
  Serial1.begin(HIVE_UART_BAUD, SERIAL_8N1, HIVE_UART_RX_PIN, HIVE_UART_TX_PIN);
  // Idle is high: with the Bridge stopped or unplugged, the pin would
  // float and read as noise.
  gpio_pullup_en((gpio_num_t)HIVE_UART_RX_PIN);
  uart_queue = xStreamBufferCreate(SERIAL_TX_BUF, 1);
  xTaskCreate(uart_task, "uart_out", 3072, nullptr, 1, nullptr);

  // NVS namespace keeps the old name: renaming it would lose the
  // stored labels, channel and rate on every BuzzAirHive.
  prefs.begin("airbuzz", false);
  memset(labels, 0, sizeof(labels));
  prefs.getBytes("labels", labels, sizeof(labels));
  channel = prefs.getUChar("channel", ESPNOW_CHANNEL);
  channel_auto = prefs.getBool("ch_auto", true);
  press_rate = prefs.getUChar("rate", PRESS_RATE_DEFAULT_MBPS);
  nap_idle_min = prefs.getUShort("nap_idle", 0);
  rest_on = prefs.getBool("rest", true);
  strip_pct = prefs.getUChar("strip_pct", 100);
  if (channel < 1 || channel > 13) channel = ESPNOW_CHANNEL;
  memset(stats, 0, sizeof(stats));
  // Random start, so controllers see a Hive reboot as a state change.
  beacon.state_seq = (uint16_t)esp_random();
  strip_pkt.hive_boot = (uint16_t)esp_random();
  host_boot = (uint16_t)esp_random();
  beacon.cmd = CMD_RESET;

  WiFi.mode(WIFI_STA);
  // disconnect() only — NOT disconnect(true), which turns Wi-Fi off
  // on Arduino-ESP32 3.x/4.x and leaves ESP-NOW deaf.
  WiFi.disconnect();
  // Modem sleep OFF. Arduino turns it on by default on C3/S3; then the
  // radio dozes, misses frames, and each unicast press needs radio
  // retries - 6-38 ms per press on the bench, which age_us cannot see.
  WiFi.setSleep(false);
  esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);

  JsonDocument doc;
  doc["buzzair"] = "ready";
  doc["role"] = "BuzzAirHive";
  doc["fw"] = BUZZAIR_FW_VERSION;
  boot_channel(doc);  // auto mode: scan, maybe move, before going on air
  doc["channel"] = channel;
  doc["window_ms"] = FAIRNESS_WINDOW_MS;
  if (esp_now_init() != ESP_OK) {
    doc["buzzair"] = "fatal";
    doc["error"] = "esp_now_init failed";
    send_line(doc);
    return;
  }
  loop_task = xTaskGetCurrentTaskHandle();  // setup() runs in loop's task
  esp_now_register_recv_cb(on_espnow_recv);
  esp_now_peer_info_t peer{};
  memset(peer.peer_addr, 0xFF, 6);
  peer.channel = 0;  // follow the radio's current channel
  peer.encrypt = false;
  esp_now_add_peer(&peer);
  ota_ctl_begin([](const uint8_t *d, size_t n) { return esp_now_send(bcast_mac, d, n) == ESP_OK; });
  send_line(doc);
}

void loop() {
  // Lines from the Pi (USB) and from a Hive Bridge (UART).
  const auto on_line = [](const String &line) { handle_pi_line(line); };
  usb_in.read(Serial, on_line);
  uart_in.read(Serial1, on_line);
  bridge_hello_tick();
  identify_led_tick();
  hive_ota_tick();

  // Presses and hellos from the radio.
  QueuedPress q;
  while (pop_press(q)) handle_press(q);
  QueuedFix fx;
  while (pop_fix(fx)) handle_fix(fx);
  QueuedHello h;
  while (pop_hello(h)) handle_hello(h);
  OtaStatusPacket os;
  while (pop_ota_status(os)) ota_ctl_on_status(os);
  ota_ctl_tick(round_on || win_open || test_mode != TEST_STOP);

  // End of the fairness window: send presses, earliest first.
  if (win_open && (int32_t)(millis() - win_ends_ms) >= 0) close_window();

  if (clock_running && (int32_t)(millis() - clock_ends_ms) >= 0) {
    clock_running = false;
    static const char expired[] = "{\"event\":\"CLOCK_EXPIRED\"}\n";
    serial_put(expired, sizeof(expired) - 1);
  }

  health_tick();
  test_tick();
  show_tick();
  strip_tick();
  host_tick();

  nap_tick();
  beacon_tick();
  // Up to 1 ms idle (lets lower-priority tasks run), but a press from
  // the radio wakes us immediately.
  ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1));
}
