#pragma once
// BuzzAir — Christmas light shows (packet.h SHOW_CANDY .. SHOW_TREE).
//
// One implementation for both the controllers (src/controller, one LED
// per controller, k of n = its place in the row) and BuzzLight
// (src/strip, every LED is one position of the row), so the two can't
// drift apart. Pure math: no Arduino calls, the same color on every
// board for the same inputs.
//
// Long-strip looks: when the row has XMAS_STRIP_MIN positions or more
// (the 160-LED strip), effects use bands and gaps like a real light
// string (candy stripes 4 wide, C9 bulbs with dark gaps, marching
// red/green). A short row (a handful of controllers) gets the
// one-light-per-position version of the same idea.
#include <math.h>
#include <stdint.h>

#include "packet.h"

struct XmasRgb {
  uint8_t r, g, b;
};

inline constexpr int XMAS_STRIP_MIN = 24;

inline bool show_is_xmas(uint8_t effect) {
  return effect >= SHOW_CANDY && effect <= SHOW_TREE;
}

inline uint16_t xmas_default_period(uint8_t effect) {
  switch (effect) {
    case SHOW_CANDY: return 2000;     // stripes move one red+white pair
    case SHOW_BULBS: return 6000;     // colors step one bulb along
    case SHOW_TWINKLE: return 3000;   // one slow twinkle
    case SHOW_REDGREEN: return 1000;  // two marching steps
    case SHOW_SNOW: return 6000;      // a flake crosses the row
    case SHOW_TREE: return 4000;      // ornaments glow up and down
    default: return 1000;
  }
}

// Repeatable 0..1 (same hash as the other shows).
inline float xmas_rand01(uint32_t a, uint32_t b, uint32_t c) {
  uint32_t h = a * 0x9E3779B1u ^ b * 0x85EBCA77u ^ c * 0xC2B2AE3Du;
  h ^= h >> 15;
  h *= 0x2C1B3C6Du;
  h ^= h >> 12;
  return (h & 0xFFFF) / 65535.0f;
}

inline XmasRgb xmas_scale(XmasRgb c, float v) {
  if (v <= 0) return {0, 0, 0};
  if (v > 1) v = 1;
  return {(uint8_t)(c.r * v), (uint8_t)(c.g * v), (uint8_t)(c.b * v)};
}
inline XmasRgb xmas_max(XmasRgb a, XmasRgb b) {
  return {a.r > b.r ? a.r : b.r, a.g > b.g ? a.g : b.g, a.b > b.b ? a.b : b.b};
}

// Old-fashioned C9 bulb colors.
inline constexpr XmasRgb XMAS_BULBS[5] = {
    {255, 0, 0}, {0, 200, 0}, {0, 50, 255}, {255, 110, 0}, {255, 190, 0}};
inline constexpr XmasRgb XMAS_RED{255, 0, 0};
inline constexpr XmasRgb XMAS_GREEN{0, 200, 0};
inline constexpr XmasRgb XMAS_WHITE{255, 255, 255};
inline constexpr XmasRgb XMAS_WARM{255, 140, 40};  // fairy-light white

// effect: SHOW_*; id: show_id (seeds the random looks); period_ms 0 =
// default; c / custom: the show's color, if one was given (replaces the
// red of candycane, the warm white of twinkle, the green of tree);
// t_ms: show time; k of n: this position in the row.
inline XmasRgb xmas_color(uint8_t effect, uint32_t id, uint16_t period_ms, XmasRgb c,
                          bool custom, uint32_t t_ms, int k, int n) {
  const uint32_t P = period_ms ? period_ms : xmas_default_period(effect);
  const float ph = (float)(t_ms % P) / P;
  const uint32_t cycle = t_ms / P;
  const bool strip = n >= XMAS_STRIP_MIN;
  if (n < 1) n = 1;

  switch (effect) {
    case SHOW_CANDY: {
      // Red and white stripes rolling along the row.
      const int w = strip ? 4 : 1;
      const float pos = k + ph * 2 * w;
      const int band = (int)floorf(pos / w);
      return (band % 2) == 0 ? (custom ? c : XMAS_RED) : XMAS_WHITE;
    }
    case SHOW_BULBS: {
      // A string of colored C9 bulbs: on the strip one lit LED in three,
      // each bulb glowing a little on its own; the colors step along
      // one bulb every period.
      int bulb = k;
      if (strip) {
        if (k % 3 != 0) return {0, 0, 0};
        bulb = k / 3;
      }
      const XmasRgb col = XMAS_BULBS[(bulb + cycle) % 5];
      const uint32_t slot = t_ms / 400;
      const float a = xmas_rand01(id, bulb, slot), b = xmas_rand01(id, bulb, slot + 1);
      const float glow = a + (b - a) * (t_ms % 400) / 400.0f;
      return xmas_scale(col, 0.75f + 0.25f * glow);
    }
    case SHOW_TWINKLE: {
      // Warm-white fairy lights, each twinkling at its own pace.
      const float r1 = xmas_rand01(id, k, 1), r2 = xmas_rand01(id, k, 2);
      const float s = sinf(2 * (float)M_PI * ((float)t_ms / P * (0.6f + 0.8f * r2) + r1));
      const float u = 0.5f + 0.5f * s;
      return xmas_scale(custom ? c : XMAS_WARM, 0.12f + 0.88f * u * u * u);
    }
    case SHOW_REDGREEN: {
      // Red and green marching: on the strip red, dark, green, dark
      // stepping along; on a short row neighbours swap red and green.
      const uint32_t step = t_ms * 2 / P;
      if (strip) {
        const int m = (int)((k + step) % 4);
        if (m == 0) return XMAS_RED;
        if (m == 2) return XMAS_GREEN;
        return {0, 0, 0};
      }
      return ((k + step) % 2) == 0 ? XMAS_RED : XMAS_GREEN;
    }
    case SHOW_SNOW: {
      // Soft white flakes drifting down the row over an icy blue, each
      // at its own speed.
      const int flakes = n / 12 > 0 ? n / 12 : 1;
      float v = 0;
      for (int f = 0; f < flakes; f++) {
        const float start = xmas_rand01(id, f, 3) * n;
        const float speed = 0.5f + xmas_rand01(id, f, 4);
        float p = start - (float)t_ms / P * n * speed;
        p -= floorf(p / n) * n;  // 0..n
        float d = fabsf(p - k);
        if (d > n / 2.0f) d = n - d;
        const float w = d < 1.5f ? 1 - d / 1.5f : 0;
        if (w > v) v = w;
      }
      return xmas_max({0, 12, 45}, xmas_scale(XMAS_WHITE, v * v));
    }
    case SHOW_TREE: {
      // Evergreen with colored ornaments glowing, and the odd white
      // glint like tinsel.
      const XmasRgb green = custom ? c : XmasRgb{0, 110, 10};
      const bool ornament = strip ? xmas_rand01(id, k, 5) < 0.18f : (k % 2) == 1;
      if (ornament) {
        // Any bulb color but green, which would vanish in the tree.
        static constexpr XmasRgb ORN[4] = {{255, 0, 0}, {0, 50, 255}, {255, 110, 0},
                                           {255, 190, 0}};
        const XmasRgb col = ORN[(int)(xmas_rand01(id, k, 6) * 3.999f)];
        const float off = xmas_rand01(id, k, 7);
        const float u = 0.5f + 0.5f * sinf(2 * (float)M_PI * (ph + off));
        return xmas_scale(col, 0.45f + 0.55f * u);
      }
      XmasRgb out = xmas_scale(green, 0.55f);
      const uint32_t slot = t_ms / 60;
      float g = 0;
      for (uint32_t j = 0; j < 4 && j <= slot; j++) {
        if (xmas_rand01(id + 77, k, slot - j) < 0.012f) {
          const float f = 1 - (float)(t_ms - (slot - j) * 60) / 240;
          if (f > g) g = f;
        }
      }
      return xmas_max(out, xmas_scale(XMAS_WHITE, g));
    }
  }
  return {0, 0, 0};
}
