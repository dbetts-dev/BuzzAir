#pragma once
// "Which one is this?": blink the board's own LED for a few seconds so a
// person can find it. Call identify_led_start() from a command and
// identify_led_tick() from loop(). The ESP32-S3 SuperMini has an RGB
// pixel on GPIO48; the XIAO ESP32-C3 has a yellow LED on GPIO10 (low = on).
#include <Arduino.h>

inline uint32_t &identify_until() {
  static uint32_t t = 0;
  return t;
}

inline void identify_led_set(bool on) {
#if defined(CONFIG_IDF_TARGET_ESP32S3)
  neopixelWrite(48, on ? 60 : 0, on ? 40 : 0, 0);  // bee yellow
#else
  pinMode(10, OUTPUT);
  digitalWrite(10, on ? LOW : HIGH);
#endif
}

inline void identify_led_start(uint32_t ms = 6000) { identify_until() = millis() + ms; }

inline void identify_led_tick() {
  static bool was_on = false, active = false;
  uint32_t until = identify_until();
  bool run = until && (int32_t)(until - millis()) > 0;
  if (run) {
    bool on = (millis() / 150) % 2 == 0;
    if (on != was_on || !active) identify_led_set(on);
    was_on = on;
    active = true;
  } else if (active) {
    identify_led_set(false);
    identify_until() = 0;
    active = false;
    was_on = false;
  }
}
