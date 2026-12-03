// AirBuzz controller — ESP32-C3 SuperMini HW-466AB, USB-powered, no battery.
// Role: wait for ARM, timestamp the BOOT-button press in the ISR,
// broadcast the press over ESP-NOW. Nothing else decides anything here.
//
// Button: BOOT, GPIO9, active-low. Press AFTER boot only.
// LED: blue, GPIO8, active-low. Blink patterns only on this board:
//   slow blink = IDLE, solid = ARMED, fast blink = winner/LOCKED,
//   off = locked-out (someone else won).
//   Per-state COLOURS are for the S3 production board (WS2812, GPIO48).
//
// All controllers flash the SAME binary. Identity is the MAC address;
// the host / game maps MAC -> player name / colour via POST /api/v1/config.

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

#include "config.h"
#include "packet.h"

// --- State shared with the ISR -------------------------------------------
// ISR does the minimum: capture micros(), set a flag. No Serial, no
// Wi-Fi, no allocation in the ISR — that is what keeps the timestamp fair.
static volatile uint32_t isr_ts_us = 0;
static volatile bool isr_press_pending = false;
static volatile uint32_t isr_last_us = 0;

static void IRAM_ATTR on_button_isr() {
  uint32_t now = micros();
  if (now - isr_last_us < DEBOUNCE_US) return;  // bounce, ignore
  isr_last_us = now;
  isr_ts_us = now;
  isr_press_pending = true;
}

// --- Local state ----------------------------------------------------------
static GameState game_state = GameState::IDLE;
static bool armed_for_this_round = false;
static uint16_t current_round = 0;
static uint32_t press_seq = 0;
static uint32_t hello_seq = 0;
static bool button_was_down_at_arm = false;
static uint8_t my_mac[6] = {0};
static LedPattern led_pattern = LedPattern::SLOW_BLINK;
static uint32_t led_last_toggle_ms = 0;
static bool led_on = false;
// ESP-NOW channel actually in use. Default 6; at boot the controller
// scans for the host's beacon and follows the channel it is on, so a
// host_single on a venue AP channel (e.g. 1 or 11) still works.
static uint8_t espnow_channel = ESPNOW_CHANNEL;
static volatile uint8_t beacon_channel_seen = 0;
static volatile bool beacon_seen = false;

static void led_write(bool on) {
  // Active-low: LOW = on.
  digitalWrite(LED_PIN, on ? LOW : HIGH);
}

static void led_update() {
  uint32_t now = millis();
  switch (led_pattern) {
    case LedPattern::OFF:
      led_write(false);
      break;
    case LedPattern::SOLID:
      led_write(true);
      break;
    case LedPattern::SLOW_BLINK:
      if (now - led_last_toggle_ms >= 500) {
        led_last_toggle_ms = now;
        led_on = !led_on;
        led_write(led_on);
      }
      break;
    case LedPattern::FAST_BLINK:
      if (now - led_last_toggle_ms >= 100) {
        led_last_toggle_ms = now;
        led_on = !led_on;
        led_write(led_on);
      }
      break;
  }
}

// Battery — PRODUCTION S3 STUB. C3 prototype is USB-powered with no
// battery pads, so this returns BATTERY_MV_NOT_PRESENT (-1). On the
// S3 production board, replace this body with an ADC read of the
// battery divider (see config.h) returning millivolts.
static int16_t read_battery_mv() { return BATTERY_MV_NOT_PRESENT; }

static void send_hello() {
  HelloPacket pkt{};
  pkt.type = PKT_HELLO;
  memcpy(pkt.mac, my_mac, 6);
  pkt.round_id = current_round;
  pkt.hello_seq = ++hello_seq;
  pkt.uptime_ms = millis();
  pkt.press_count = press_seq;
  pkt.channel = espnow_channel;
  pkt.battery_mv = read_battery_mv();
  strncpy(pkt.fw_version, AIRBUZZ_FW_VERSION, sizeof(pkt.fw_version) - 1);
  static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  esp_now_send(bcast, reinterpret_cast<const uint8_t *>(&pkt), sizeof(pkt));
}

static void send_press(uint32_t ts_us) {
  PressPacket pkt{};
  pkt.type = PKT_PRESS;
  memcpy(pkt.mac, my_mac, 6);
  pkt.seq = ++press_seq;
  pkt.ts_us = ts_us;
  pkt.round_id = current_round;
  static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  esp_err_t err = esp_now_send(bcast, reinterpret_cast<const uint8_t *>(&pkt),
                               sizeof(pkt));
  char mac_str[18];
  mac_to_str(my_mac, mac_str, sizeof(mac_str));
  Serial.printf("[press] seq=%lu ts_us=%lu round=%u err=%d mac=%s\n",
                (unsigned long)pkt.seq, (unsigned long)ts_us,
                current_round, (int)err, mac_str);
}

// ESP-NOW receive: host commands and beacons. Runs in the Wi-Fi
// task, not the ISR.
static void on_espnow_recv(const esp_now_recv_info_t *info,
                           const uint8_t *data, int len) {
  if (len < 1) return;
  // Host beacon: record the channel it is on. Used by the boot scan;
  // also seen in normal operation (ignored there).
  if (data[0] == PKT_BEACON && len >= (int)sizeof(BeaconPacket)) {
    const auto *b = reinterpret_cast<const BeaconPacket *>(data);
    if (b->channel >= 1 && b->channel <= 13) {
      beacon_channel_seen = b->channel;
      beacon_seen = true;
    }
    return;
  }
  if (data[0] != PKT_COMMAND) return;
  if (len < (int)sizeof(CommandPacket)) return;
  const auto *cmd = reinterpret_cast<const CommandPacket *>(data);

  switch (cmd->cmd) {
    case CMD_ARM: {
      current_round = cmd->round_id;
      game_state = GameState::ARMED;
      // Individual arming: mac_count == 0 means all.
      armed_for_this_round = (cmd->mac_count == 0);
      if (!armed_for_this_round) {
        for (uint8_t i = 0; i < cmd->mac_count && i < 8; i++) {
          if (mac_equal(cmd->macs[i], my_mac)) armed_for_this_round = true;
        }
      }
      // Held-at-arm: if the button is already down when ARM arrives,
      // this controller must not count that hold as a press.
      button_was_down_at_arm = (digitalRead(BUTTON_PIN) == LOW);
      led_pattern = armed_for_this_round ? LedPattern::SOLID
                                         : LedPattern::SLOW_BLINK;
      Serial.printf("[cmd] ARM round=%u armed=%d held_at_arm=%d\n",
                    current_round, (int)armed_for_this_round,
                    (int)button_was_down_at_arm);
      break;
    }
    case CMD_RESET:
      current_round = cmd->round_id;
      game_state = GameState::IDLE;
      armed_for_this_round = false;
      button_was_down_at_arm = false;
      led_pattern = LedPattern::SLOW_BLINK;
      Serial.println("[cmd] RESET -> IDLE");
      break;
    case CMD_LOCK:
      game_state = GameState::LOCKED;
      // The LOCK packet carries the winner MAC in macs[0] (if any).
      // Winner blinks fast, everyone else goes dark.
      if (cmd->mac_count > 0 && mac_equal(cmd->macs[0], my_mac)) {
        led_pattern = LedPattern::FAST_BLINK;
        Serial.println("[cmd] LOCK — I won");
      } else {
        led_pattern = LedPattern::OFF;
        Serial.println("[cmd] LOCK — locked out");
      }
      break;
    case CMD_UNLOCK:
      game_state = GameState::ARMED;
      led_pattern = armed_for_this_round ? LedPattern::SOLID
                                         : LedPattern::SLOW_BLINK;
      Serial.println("[cmd] UNLOCK -> ARMED");
      break;
    default:
      break;
  }
  (void)info;
}

static void on_espnow_sent(const wifi_tx_info_t *info,
                           esp_now_send_status_t status) {
  (void)info;
  (void)status;
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n[airbuzz] controller starting");

  pinMode(LED_PIN, OUTPUT);
  led_write(false);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  WiFi.macAddress(my_mac);
  char mac_str[18];
  mac_to_str(my_mac, mac_str, sizeof(mac_str));

  // ESP-NOW needs Wi-Fi in STA mode, but no AP association.
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true);
  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);

  if (esp_now_init() != ESP_OK) {
    Serial.println("[airbuzz] FATAL: esp_now_init failed");
    led_pattern = LedPattern::FAST_BLINK;
    return;
  }
  esp_now_register_recv_cb(on_espnow_recv);
  esp_now_register_send_cb(on_espnow_sent);
  static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  esp_now_peer_info_t peer{};
  memcpy(peer.peer_addr, bcast, 6);
  peer.channel = ESPNOW_CHANNEL;
  peer.encrypt = false;
  if (esp_now_add_peer(&peer) != ESP_OK) {
    Serial.println("[airbuzz] FATAL: broadcast peer add failed");
  }

  // Channel scan: the host beacons every 500 ms on its ESP-NOW
  // channel. Listen 300 ms per channel (1, 6, 11 first — the usual
  // 2.4 GHz channels — then the rest). Power the host first; if no
  // beacon is found, fall back to the default channel 6 and the
  // host can still be found when it comes up on 6.
  static const uint8_t scan_channels[] = {1, 6, 11, 2, 3, 4,
                                          5, 7, 8, 9, 10, 12, 13};
  for (uint8_t ch : scan_channels) {
    beacon_seen = false;
    esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
    uint32_t scan_start = millis();
    while (millis() - scan_start < 300) delay(10);
    if (beacon_seen) {
      espnow_channel = beacon_channel_seen;
      Serial.printf("[airbuzz] host beacon on ch=%u\n", espnow_channel);
      break;
    }
  }
  if (!beacon_seen) {
    espnow_channel = ESPNOW_CHANNEL;
    Serial.println("[airbuzz] no host beacon — defaulting to ch 6");
  }
  if (espnow_channel != ESPNOW_CHANNEL) {
    esp_wifi_set_channel(espnow_channel, WIFI_SECOND_CHAN_NONE);
    esp_now_del_peer(bcast);
    peer.channel = espnow_channel;
    esp_now_add_peer(&peer);
  }
  Serial.printf("[airbuzz] MAC=%s channel=%u\n", mac_str, espnow_channel);

  attachInterrupt(digitalPinToInterrupt(BUTTON_PIN), on_button_isr, FALLING);
  send_hello();
  Serial.println("[airbuzz] controller ready — waiting for ARM");
}

void loop() {
  led_update();

  // Held-at-arm release: this must be polled every loop, NOT only
  // when a press interrupt fires. The button interrupt is FALLING
  // only, so releasing a held button generates no interrupt — polling
  // here is what clears the held flag. Until the button is released
  // the hold is still ignored; after release a fresh press counts,
  // in the same round, with no reset / re-arm needed.
  if (button_was_down_at_arm && digitalRead(BUTTON_PIN) == HIGH) {
    button_was_down_at_arm = false;
    Serial.println("[press] held button released — fresh press counts");
  }

  // The ISR only set a flag. Do the ESP-NOW send here, in loop context.
  if (isr_press_pending) {
    isr_press_pending = false;
    uint32_t ts = isr_ts_us;
    if (game_state == GameState::ARMED && armed_for_this_round) {
      if (button_was_down_at_arm) {
        // Held-at-arm: ignore until the button is released and
        // pressed again. Clear the flag once the button is up.
        if (digitalRead(BUTTON_PIN) == HIGH) button_was_down_at_arm = false;
        Serial.println("[press] ignored — held at ARM");
      } else {
        send_press(ts);
      }
    } else {
      Serial.println("[press] ignored — not armed");
    }
  }

  // Re-announce every HELLO_INTERVAL_MS so the host can learn /
  // re-learn MACs and track liveness (see /api/v1/health).
  static uint32_t last_hello_ms = 0;
  if (millis() - last_hello_ms > HELLO_INTERVAL_MS) {
    last_hello_ms = millis();
    send_hello();
  }
  delay(1);
}
