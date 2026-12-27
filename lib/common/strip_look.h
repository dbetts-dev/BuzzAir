#pragma once
// BuzzAir — what the controller's own LED strip shows (14 WS2812B on a
// battery-powered controller; builds with -D BUZZAIR_LED_STRIP).
//
// Pure math, no Arduino calls, so tests/strip_look_test.cpp can check it
// on a computer. src/controller/led_strip.cpp does the wiring side.
#include <stdint.h>

enum class StripLook : uint8_t {
  DARK,   // strip power cut
  ARMED,  // all pixels soft white
  WIN,    // three green flashes, then steady green
  SHOW,   // LED show: all pixels in this controller's show color
  LOST,   // first pixel only: amber (searching) or red (about to sleep)
};

struct StripPx {
  uint8_t r, g, b;
};

// Current estimate. WS2812B parts differ: about 12 to 20 mA per color at
// full. The high figure is used, so the real draw should come in under it.
// Estimates until the AirMeter has measured this strip.
inline constexpr uint32_t STRIP_UA_PER_COLOR = 20000;  // one color at 255
inline constexpr uint32_t STRIP_UA_DARK = 1000;        // per pixel, lit or not

inline uint32_t strip_ma(const StripPx *px, int n) {
  uint32_t sum = 0;
  for (int i = 0; i < n; i++) sum += px[i].r + px[i].g + px[i].b;
  return (sum * (STRIP_UA_PER_COLOR / 255) + n * STRIP_UA_DARK + 999) / 1000;
}

// Dim the whole frame evenly until its estimate fits the budget.
inline void strip_limit(StripPx *px, int n, uint32_t budget_ma) {
  uint32_t sum = 0;
  for (int i = 0; i < n; i++) sum += px[i].r + px[i].g + px[i].b;
  const uint32_t dark_ua = n * STRIP_UA_DARK;
  const uint32_t light_ua = budget_ma * 1000 > dark_ua ? budget_ma * 1000 - dark_ua : 0;
  const uint32_t max_sum = light_ua / (STRIP_UA_PER_COLOR / 255 + 1);
  if (sum <= max_sum) return;
  for (int i = 0; i < n; i++) {
    px[i].r = (uint8_t)(px[i].r * max_sum / sum);
    px[i].g = (uint8_t)(px[i].g * max_sum / sum);
    px[i].b = (uint8_t)(px[i].b * max_sum / sum);
  }
}

// One frame. t_ms: time since the look began. c: the color for SHOW and
// LOST (brightness already in it); ignored by the others.
inline void strip_frame(StripLook look, uint32_t t_ms, StripPx c, StripPx *px, int n) {
  StripPx fill{0, 0, 0};
  switch (look) {
    case StripLook::ARMED:
      fill = {26, 26, 26};  // 10 %: readable across a room, ~100 mA at most for 14
      break;
    case StripLook::WIN:
      // On first, so the winner lights at once: 150 ms on, 100 ms off.
      fill = {0, (uint8_t)(t_ms < 750 ? (t_ms % 250 < 150 ? 255 : 0) : 102), 0};
      break;
    case StripLook::SHOW:
    case StripLook::LOST:
      fill = c;
      break;
    case StripLook::DARK:
      break;
  }
  for (int i = 0; i < n; i++) {
    px[i] = (look == StripLook::LOST && i > 0) ? StripPx{0, 0, 0} : fill;
  }
}
