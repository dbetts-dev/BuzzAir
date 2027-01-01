#pragma once
// BuzzAir — current and brightness math for the controller's own LED
// strip (WS2812B on a battery-powered controller; builds with
// -D BUZZAIR_LED_STRIP). The strip copies the onboard LED, all pixels
// alike.
//
// Pure math, no Arduino calls, so tests/strip_look_test.cpp can check it
// on a computer. src/controller/led_strip.cpp does the wiring side.
#include <stdint.h>

struct StripPx {
  uint8_t r, g, b;
};

// Current, from the AirMeter on board #38 (Dec 28, 13 pixels on a cell at
// 4.0 V): full white took ~224 mA over the board's own ~100, so ~5.6 mA per
// color; dark ~8 mA for the strip. Rounded up a little. Other WS2812B
// parts can take 12 to 20 mA per color: measure a new kind of strip.
inline constexpr uint32_t STRIP_UA_PER_COLOR = 6000;  // one color at 255
inline constexpr uint32_t STRIP_UA_DARK = 600;        // per pixel, lit or not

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

// All pixels one color, at the console's strip brightness (0 to 100 %).
inline void strip_fill(StripPx *px, int n, StripPx c, uint8_t pct) {
  if (pct > 100) pct = 100;
  c = {(uint8_t)(c.r * pct / 100), (uint8_t)(c.g * pct / 100), (uint8_t)(c.b * pct / 100)};
  for (int i = 0; i < n; i++) px[i] = c;
}

// How much current the strip may use now.
// - The cell: less as it runs down (a sagging cell restarts the board).
//   Going back up takes STRIP_HYST_MV more, as the load itself pulls the
//   reading down and would make the light pump.
// - Heat: 13 pixels at full white are ~0.9 W inside a small PLA cap. A
//   running average (STRIP_AVG_MS) over warm_ma brings the budget down
//   to warm_ma, until the average is well under it again. From cold, full
//   white lasts about a minute; the colors of a show are never held back.
inline constexpr int STRIP_HYST_MV = 100;
inline constexpr float STRIP_AVG_MS = 60000.0f;

struct StripBudget {
  uint32_t max_ma, mid_ma, low_ma, warm_ma;
  int mid_mv, low_mv;
  uint8_t tier = 1;  // 0 full, 1 mid, 2 low; mid until the first reading
  float avg_ma = 0;
  bool warm = false;

  void cell(int mv) {
    const int up_mid = tier >= 1 ? STRIP_HYST_MV : 0;
    const int up_low = tier >= 2 ? STRIP_HYST_MV : 0;
    tier = mv < low_mv + up_low ? 2 : mv < mid_mv + up_mid ? 1 : 0;
  }
  // drawn_ma: what the strip has been drawing for the last dt_ms.
  void spent(uint32_t drawn_ma, uint32_t dt_ms) {
    const float k = dt_ms >= STRIP_AVG_MS ? 1.0f : dt_ms / STRIP_AVG_MS;
    avg_ma += (drawn_ma - avg_ma) * k;
    if (avg_ma >= warm_ma) warm = true;
    else if (avg_ma < warm_ma * 2 / 3) warm = false;
  }
  uint32_t ma() const {
    const uint32_t b = tier == 0 ? max_ma : tier == 1 ? mid_ma : low_ma;
    return warm && b > warm_ma ? warm_ma : b;
  }
};
