// Power lab: see power_lab.h and packet.h PowerPacket.
#include "power_lab.h"

#include <Arduino.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_sleep.h>
#include <esp_timer.h>
#include <driver/gpio.h>

#include "config.h"
#include "packet.h"

static PowerPacket rx_pkt;
static volatile bool rx_new = false;
static uint16_t last_seq = 0;
static bool have_seq = false;

static bool active = false;
static PowerPacket cur;
static uint32_t started_ms = 0;
static uint32_t awake_since_ms = 0;
static int8_t normal_tx_qdbm = 0;
static uint32_t light_sleeps = 0, light_rejects = 0, light_early = 0;
static uint64_t light_slept_us = 0;

void power_lab_on_recv(const uint8_t *data, int len, const uint8_t *my_mac) {
  if (len < (int)sizeof(PowerPacket) || rx_new) return;
  const auto *p = reinterpret_cast<const PowerPacket *>(data);
  if (memcmp(p->mac, my_mac, 6) != 0) return;
  memcpy(&rx_pkt, p, sizeof(PowerPacket));
  rx_new = true;
}

bool power_lab_active() { return active; }

bool power_lab_radio_quiet() {
  return active && (cur.radio == POWER_RADIO_OFF || cur.radio == POWER_RADIO_LIGHT ||
                    cur.radio == POWER_RADIO_PS);
}

uint8_t power_lab_led() { return active ? cur.led : POWER_LED_GAME; }

uint32_t power_lab_hello_ms(uint32_t normal_ms) {
  if (active && cur.radio == POWER_RADIO_OFF) return 0xFFFFFFFFUL;  // no radio
  return active && cur.hello_s ? (uint32_t)cur.hello_s * 1000 : normal_ms;
}

bool power_lab_sensors_off() {
  return active && (cur.flags & POWER_FLAG_NO_SENSORS);
}

static const char *radio_name(uint8_t r) {
  switch (r) {
    case POWER_RADIO_ON: return "on";
    case POWER_RADIO_PS: return "ps";
    case POWER_RADIO_LIGHT: return "light";
    case POWER_RADIO_OFF: return "off";
    case POWER_RADIO_DEEP: return "deep";
    default: return "?";
  }
}

static void radio_power_save(uint16_t interval_ms, uint16_t window_ms) {
  esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
  if (window_ms >= interval_ms) window_ms = interval_ms;
  esp_now_set_wake_window(window_ms);
  esp_wifi_connectionless_module_set_wake_interval(interval_ms);
}

static void radio_full() {
  esp_now_set_wake_window(65535);  // always awake
  esp_wifi_set_ps(WIFI_PS_NONE);   // as at boot (main.cpp setup)
}

// Back to normal. Radio off cannot be undone cleanly in place: restart.
// The counts go back by radio (USB serial is dead after a light sleep).
static void send_report() {
  PowerReportPacket r{};
  r.type = PKT_POWER_REPORT;
  r.seq = cur.seq;
  r.radio = cur.radio;
  r.held_ms = millis() - started_ms;
  r.sleeps = light_sleeps;
  r.rejected = light_rejects;
  r.early = light_early;
  r.slept_ms = (uint32_t)(light_slept_us / 1000);
  static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  for (int i = 0; i < 2; i++) {
    esp_now_send(bcast, reinterpret_cast<const uint8_t *>(&r), sizeof(r));
    delay(15);
  }
}

static void revert(const char *why) {
  Serial.printf("[power] back to normal (%s), light sleeps=%lu rejected=%lu early=%lu\n",
                why, (unsigned long)light_sleeps, (unsigned long)light_rejects,
                (unsigned long)light_early);
  if (cur.radio == POWER_RADIO_OFF) {
    Serial.flush();
    esp_restart();
  }
  active = false;
  radio_full();
  if (cur.tx_qdbm) esp_wifi_set_max_tx_power(normal_tx_qdbm);
  if (cur.cpu_mhz) setCpuFrequencyMhz(CONTROLLER_CPU_MHZ);
  send_report();
}

static void apply(const PowerPacket &p, const PowerLabHooks &h) {
  if (active) revert("new setting");
  if (p.hold_s == 0) return;  // "stop": revert only
  cur = p;
  active = true;
  started_ms = awake_since_ms = millis();
  light_sleeps = light_rejects = light_early = 0;
  light_slept_us = 0;
  Serial.printf("[power] radio=%s interval=%u window=%u cpu=%u tx=%u led=%u "
                "hello=%u flags=%u for %u s\n",
                radio_name(p.radio), p.interval_ms, p.window_ms, p.cpu_mhz,
                p.tx_qdbm, p.led, p.hello_s, p.flags, p.hold_s);
  if (p.flags & POWER_FLAG_MARKER) {
    h.led_white(true);
    delay(200);
    h.led_white(false);
  }
  if (p.cpu_mhz) setCpuFrequencyMhz(p.cpu_mhz);
  if (p.tx_qdbm) {
    esp_wifi_get_max_tx_power(&normal_tx_qdbm);
    esp_wifi_set_max_tx_power((int8_t)constrain(p.tx_qdbm, 8, 84));
  }
  switch (p.radio) {
    case POWER_RADIO_PS:
      radio_power_save(p.interval_ms ? p.interval_ms : 500,
                       p.window_ms ? p.window_ms : 100);
      break;
    case POWER_RADIO_LIGHT:
      if (p.flags & POWER_FLAG_LIGHT_PS) esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
      break;
    case POWER_RADIO_OFF:
      esp_wifi_stop();
      break;
    case POWER_RADIO_DEEP:
      Serial.flush();
      h.prepare_deep_sleep();
      esp_now_deinit();
      esp_wifi_stop();
      esp_sleep_enable_timer_wakeup((uint64_t)p.hold_s * 1000000ULL);
      esp_deep_sleep_start();
      break;
    default:
      break;
  }
}

// One light sleep for the rest of the interval. The radio listens at
// full power while awake (no modem sleep), so the window is a real
// listening window. The buttons wake it
// (level wake-up); their edge interrupt is paused meanwhile so the
// level setting can't fire it over and over.
static void light_sleep_once(uint32_t ms, bool wifi_off) {
#ifdef BUZZAIR_C5
  // The C5 core (IDF 6.1, PM off) loses the radio after a light sleep
  // with Wi-Fi left running: no TX ever again until a reset (#16,
  // Dec 17). Stopping Wi-Fi around each sleep avoids it (fw 1.5.3).
  wifi_off = true;
#endif
  const gpio_num_t pins[] = {(gpio_num_t)BUTTON_PIN,
                             (gpio_num_t)CUSTOMER_BUTTON_PIN};
  for (gpio_num_t g : pins) {
    gpio_intr_disable(g);
    gpio_wakeup_enable(g, GPIO_INTR_LOW_LEVEL);
  }
  esp_sleep_enable_gpio_wakeup();
  esp_sleep_enable_timer_wakeup((uint64_t)ms * 1000ULL);
  uint8_t ch = 0;
  wifi_second_chan_t ch2;
  if (wifi_off) {
    esp_wifi_get_channel(&ch, &ch2);
    esp_wifi_stop();
  }
  const int64_t t0 = esp_timer_get_time();
  if (esp_light_sleep_start() == ESP_OK) {
    const int64_t slept = esp_timer_get_time() - t0;
    light_sleeps++;
    light_slept_us += slept;
    if (slept < (int64_t)ms * 900) light_early++;
  } else {
    light_rejects++;
  }
  if (wifi_off) {
    esp_wifi_start();
    // A restart puts the radio back on its default channel: return to
    // the Hive's, or the window listens on the wrong one (fw 1.5.2).
    if (ch) esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
  }
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
  for (gpio_num_t g : pins) {
    gpio_wakeup_disable(g);
    gpio_set_intr_type(g, GPIO_INTR_NEGEDGE);
    gpio_intr_enable(g);
  }
}

void power_lab_tick(const PowerLabHooks &h) {
  if (rx_new) {
    PowerPacket p;
    memcpy(&p, &rx_pkt, sizeof(p));
    rx_new = false;
    if (!have_seq || p.seq != last_seq) {  // sent 3x: act once
      have_seq = true;
      last_seq = p.seq;
      apply(p, h);
    }
  }
  if (!active) return;
  if (millis() - started_ms >= (uint32_t)cur.hold_s * 1000) {
    revert("hold time up");
    return;
  }
  if (cur.radio == POWER_RADIO_LIGHT) {
    const uint16_t interval = cur.interval_ms ? cur.interval_ms : 500;
    const uint16_t window = cur.window_ms ? cur.window_ms : 100;
    if (window < interval && millis() - awake_since_ms >= window) {
      light_sleep_once(interval - window, cur.flags & POWER_FLAG_LIGHT_WIFI_OFF);
      awake_since_ms = millis();
    }
  }
}
