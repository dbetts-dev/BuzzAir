// BuzzLight, the BuzzAir wireless LED strip: the Buzz Pico's perimeter strip
// (brianncunningham/game-show, pico/buzz_pico/main.py), driven over
// ESP-NOW from BuzzAirHive instead of a wire. Target: the Apollo MLED-1
// (ESP32-PICO-V3-02, 160 WS2812 LEDs), or any ESP32 with a WS2812 strip.
// No Wi-Fi network, nothing to set up: it finds the Hive the way the
// controllers do.
//
// Updates: the Hive can send a new BuzzLight image over ESP-NOW (the same
// receiver as the controllers, src/controller/ota.cpp, with this board's own
// marker and chip). Checked as a whole, installed on the Hive's say-so, on
// trial for a minute, back to the old one after three crashes.
//
// Radio:
// - Scans 1, 6, 11, then the rest, for the Hive's beacon and stays on
//   that channel; scans again after BEACON_LOST_MS without one (the
//   Hive picks its channel per venue).
// - Hears StripPacket lines from the Hive (packet.h): the Pi's strip
//   lines, flattened. Applies each once (hive_boot + seq), started
//   elapsed_ms in, so a late copy lands at the right point.
// - Sends a StripHelloPacket every STRIP_HELLO_MS while it hears the
//   Hive. That is all it sends: no presses, no controller label.
//
// Drawing: a C++ port of the Pico's handle_event() and effect ticks
// (solid, pulse, marquee, sparkle, rainbow, wipe, clock / clock_bar,
// spin, flash, LED test, pixel). Each effect is drawn from the time
// since it started, not from a tick count, so a line that arrives late
// still shows the right frame. Brian's strip is a rectangle (right 36,
// top 71, left 36, bottom 69 of 212 visible LEDs); the segments here
// are the same proportions of STRIP_LEDS unless set with
// STRIP_TOP_START / STRIP_LEFT_START / STRIP_BOTTOM_START.
//
// Shows: when the Hive runs an LED show (rainbow, wave, chase, ...) it also
// sends BUZZ_SHOW lines, and the strip plays the same effect along its whole
// length, each LED being one "controller" of the row (draw_show, a port of
// the controller's show_color).
//
// Differences from the Pico, on purpose:
// - The red "rejected" flash (BUZZ_REJECTED) is drawn over the running
//   effect and then the effect comes back; on the Pico a solid color
//   stayed dark after it.
// - CLOCK_EXPIRED is not sent from here: the Hive already sends it.

#include <Adafruit_NeoPixel.h>
#include <Arduino.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_random.h>
#include <esp_mac.h>
#include <esp_wifi.h>
#include <math.h>

#include "../controller/ota.h"  // the same receiver the controllers use
#include "config.h"
#include "packet.h"
#include "show_xmas.h"

#ifndef STRIP_PIN
#error "Set -D STRIP_PIN to the strip's data GPIO (platformio.ini)"
#endif
#ifndef STRIP_LEDS
#define STRIP_LEDS 160
#endif
#ifndef STRIP_ORDER
#define STRIP_ORDER NEO_GRB
#endif
// The Pico runs at BRIGHTNESS 0.4.
#ifndef STRIP_BRIGHTNESS
#define STRIP_BRIGHTNESS 102
#endif
// First LED of each side after "right", which starts at 0.
// On its own (fw 1.8.0): with no Hive heard for STRIP_ALONE_MS (since
// boot or since the Hive went), BuzzLight plays the Christmas shows by
// itself, STRIP_ALONE_STEP_MS each, until the Hive is back. 0 = off.
#ifndef STRIP_ALONE_XMAS
#define STRIP_ALONE_XMAS 1
#endif
#ifndef STRIP_ALONE_MS
#define STRIP_ALONE_MS 60000
#endif
#ifndef STRIP_ALONE_STEP_MS
#define STRIP_ALONE_STEP_MS 30000
#endif
#ifndef STRIP_TOP_START
#define STRIP_TOP_START ((36 * STRIP_LEDS + 106) / 212)
#endif
#ifndef STRIP_LEFT_START
#define STRIP_LEFT_START ((107 * STRIP_LEDS + 106) / 212)
#endif
#ifndef STRIP_BOTTOM_START
#define STRIP_BOTTOM_START ((143 * STRIP_LEDS + 106) / 212)
#endif

static constexpr int N = STRIP_LEDS;
static Adafruit_NeoPixel pixels(N, STRIP_PIN, STRIP_ORDER + NEO_KHZ800);

// --- Pixel buffer -----------------------------------------------------
struct RGB {
  uint8_t r, g, b;
  bool operator==(const RGB &o) const { return r == o.r && g == o.g && b == o.b; }
};
static constexpr RGB OFF{0, 0, 0};
static constexpr RGB WHITE{255, 255, 255};
static constexpr RGB RED{220, 30, 0};
static RGB buf[N];

static void px(int i, RGB c) {
  if (i >= 0 && i < N) buf[i] = c;
}
static void fill(RGB c, int start = 0, int end = N - 1) {
  for (int i = start; i <= end; i++) px(i, c);
}
static RGB scale(RGB c, float f) {
  return RGB{(uint8_t)(c.r * f), (uint8_t)(c.g * f), (uint8_t)(c.b * f)};
}
static RGB hsv(float h, float s, float v) {
  h = fmodf(h, 360.0f);
  if (h < 0) h += 360.0f;
  int i = (int)(h / 60.0f);
  float f = h / 60.0f - i;
  float p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
  float r, g, b;
  switch (i % 6) {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
  }
  return RGB{(uint8_t)(r * 255), (uint8_t)(g * 255), (uint8_t)(b * 255)};
}

// --- Segments (the Pico's SEGMENTS) -------------------------------------
struct Seg {
  int s, e;
};
static constexpr int TOP0 = STRIP_TOP_START, LEFT0 = STRIP_LEFT_START,
                     BOT0 = STRIP_BOTTOM_START;
static Seg seg_named(const char *name) {
  if (!name || !strcmp(name, "all")) return {0, N - 1};
  if (!strcmp(name, "right")) return {0, TOP0 - 1};
  if (!strcmp(name, "top")) return {TOP0, LEFT0 - 1};
  if (!strcmp(name, "left")) return {LEFT0, BOT0 - 1};
  if (!strcmp(name, "bottom")) return {BOT0, N - 1};
  return {0, N - 1};
}

// --- Params -----------------------------------------------------------
static RGB color_of(JsonVariantConst v, RGB def) {
  JsonArrayConst a = v.as<JsonArrayConst>();
  if (a.isNull() || a.size() < 3) return def;
  auto c8 = [](JsonVariantConst x) { return (uint8_t)constrain(x.as<int>(), 0, 255); };
  return RGB{c8(a[0]), c8(a[1]), c8(a[2])};
}
static float num(JsonVariantConst p, const char *k, float def) {
  JsonVariantConst v = p[k];
  return v.is<float>() || v.is<int>() ? v.as<float>() : def;
}
static Seg seg_of(JsonVariantConst p, const char *def = "all") {
  return seg_named(p["segment"] | def);
}

// --- Effect state (the Pico's _effect_*) ---------------------------------
static String fx_name = "off";
static JsonDocument fx;          // params
static uint32_t fx_start_ms = 0;  // may be in the past (late line)
static int32_t fx_frame = -1;     // last frame drawn, for frame-stepped effects
static uint32_t hold_until_ms = 0;
// BUZZ_REJECTED: red flashes over the effect, then the effect again.
static bool overlay = false;
static uint32_t overlay_start_ms = 0;
static RGB overlay_saved[N];
static constexpr uint32_t OVERLAY_ON_MS = 80, OVERLAY_OFF_MS = 60, OVERLAY_COUNT = 2;

static void fx_stop() {
  fx_name = "off";
  fx.clear();
  fx_frame = -1;
}
static void fx_start(const char *name, JsonVariantConst params, uint32_t start_ms) {
  JsonDocument p;
  p.set(params);  // params may point into fx itself
  fx_name = name;
  fx = p;
  fx_start_ms = start_ms;
  fx_frame = -1;
}
// End of a timed effect: solid end_color, or dark.
static void fx_finish(uint32_t at_ms) {
  JsonVariantConst ec = fx["end_color"];
  if (!ec.isNull()) {
    JsonDocument p;
    p["color"] = ec;
    fx_start("solid", p.as<JsonVariantConst>(), at_ms);
  } else {
    fx_stop();
    fill(OFF);
  }
}

// --- Effects: draw the frame at t ms since start ------------------------
static void draw_solid(JsonVariantConst p) {
  Seg s = seg_of(p);
  fill(OFF);
  fill(color_of(p["color"], WHITE), s.s, s.e);
}

static void draw_pulse(JsonVariantConst p, uint32_t t) {
  float period = 60000.0f / num(p, "bpm", 30);
  float lo = num(p, "min_bright", 0.05f), hi = num(p, "max_bright", 1.0f);
  float phase = fmodf((float)t, period) / period;
  float bright = lo + (hi - lo) * (0.5f - 0.5f * cosf(phase * 2 * (float)M_PI));
  Seg s = seg_of(p);
  fill(OFF);
  fill(scale(color_of(p["color"], WHITE), bright), s.s, s.e);
}

static void draw_marquee(JsonVariantConst p, uint32_t t, RGB c1) {
  uint32_t speed = (uint32_t)max(1.0f, num(p, "speed_ms", 30));
  int bulb = (int)num(p, "bulb_size", 4), gap = (int)num(p, "gap_size", 4);
  int period = max(1, bulb + gap);
  RGB c2 = color_of(p["color2"], OFF);
  Seg s = seg_of(p);
  bool rev = !strcmp(p["direction"] | "fwd", "rev");
  int offset = (int)((t / speed) % period);
  fill(OFF);
  for (int i = 0; i <= s.e - s.s; i++) {
    int pos = (i + offset) % period;
    int idx = rev ? s.e - i : s.s + i;
    if (pos < bulb) {
      int group = !(c2 == OFF) ? (i / period) % 2 : 0;
      px(idx, group ? c2 : c1);
    }
  }
}

// Returns false when the effect has ended.
static bool draw_sparkle(JsonVariantConst p, uint32_t t) {
  float duration = num(p, "duration_ms", 0);
  if (duration > 0 && t >= duration) {
    fx_finish(fx_start_ms + (uint32_t)duration);
    return false;
  }
  uint32_t speed = (uint32_t)max(1.0f, num(p, "speed_ms", 50));
  int32_t frame = (int32_t)(t / speed);
  if (frame == fx_frame) return true;
  fx_frame = frame;
  RGB c1 = color_of(p["color"], WHITE);
  bool has2 = !p["color2"].isNull();
  RGB c2 = color_of(p["color2"], c1);
  float density = num(p, "density", 0.05f);
  Seg s = seg_of(p);
  fill(OFF, s.s, s.e);
  for (int i = s.s; i <= s.e; i++) {
    if (esp_random() / 4294967296.0f < density) {
      px(i, has2 && (esp_random() & 1) ? c2 : c1);
    }
  }
  return true;
}

static bool draw_rainbow(JsonVariantConst p, uint32_t t) {
  float duration = num(p, "duration_ms", 0);
  if (duration > 0 && t >= duration) {
    fx_finish(fx_start_ms + (uint32_t)duration);
    return false;
  }
  uint32_t speed = (uint32_t)max(1.0f, num(p, "speed_ms", 20));
  float bright = num(p, "brightness", 1.0f);
  Seg s = seg_of(p);
  int count = s.e - s.s + 1;
  float offset = (float)(((t / speed) * 2) % 360);
  fill(OFF);
  for (int i = 0; i < count; i++) px(s.s + i, hsv(i * 360.0f / count + offset, 1, bright));
  return true;
}

// Left-to-right wipe across the rectangle, one column per step; a
// column is one top-edge and one bottom-edge pixel. It paints over
// what was there (no clear), like the Pico.
static bool draw_wipe(JsonVariantConst p, uint32_t t) {
  uint32_t speed = (uint32_t)max(1.0f, num(p, "speed_ms", 5));
  RGB end_color = color_of(p["end_color"], OFF);
  int skew = (int)num(p, "skew", 0);
  bool ccw = !strcmp(p["direction"] | "cw", "ccw");
  const int L = BOT0 - LEFT0, M = LEFT0 - TOP0, R = TOP0;
  const int bot_len = N - BOT0;
  const int n_cols = L + M + R;
  const int total = n_cols + skew;
  auto top_led = [&](int i) {
    if (i < L) return LEFT0 + i;               // left side, top to bottom
    if (i < L + M) return LEFT0 - 1 - (i - L);  // top row, left to right
    return TOP0 - 1 - (i - L - M);              // right side, top to bottom
  };
  auto bot_led = [&](int i) {
    if (i < L) return LEFT0 + i;
    if (i < L + M) return BOT0 + min((i - L) * bot_len / max(1, M), bot_len - 1);
    return i - L - M;  // right side, bottom to top
  };
  int done = (int)min<uint32_t>(t / speed, (uint32_t)total);
  for (int col = max(0, (int)fx_frame); col < done; col++) {
    int top_i = ccw ? n_cols - 1 - col : col;
    int bot_i = ccw ? top_i + skew : top_i - skew;
    if (top_i >= 0 && top_i < n_cols) px(top_led(top_i), end_color);
    if (bot_i >= 0 && bot_i < n_cols) px(bot_led(bot_i), end_color);
  }
  fx_frame = done;
  if (done >= total) {
    fx_finish(fx_start_ms + (uint32_t)total * speed);
    return false;
  }
  return true;
}

static bool draw_clock(JsonVariantConst p, uint32_t t) {
  float duration = max(1.0f, num(p, "duration_ms", 30000));
  const char *mode = p["mode"] | "inward";
  int chunks = max(1, (int)num(p, "chunks", 10));
  Seg s = seg_of(p, "top");
  int count = s.e - s.s + 1;
  float remaining = max(0.0f, duration - (float)t);
  float frac = remaining / duration;
  RGB c = frac > 0.5f ? RGB{(uint8_t)((1 - frac) * 2 * 255), 255, 0}
                      : RGB{255, (uint8_t)(frac * 2 * 255), 0};
  fill(OFF, s.s, s.e);
  if (!strcmp(mode, "chunked")) {
    int lit = (int)(frac * chunks + 0.999f);
    float size = (float)count / chunks;
    int outer = (chunks - lit) / 2;
    for (int ci = outer; ci < chunks - outer; ci++) {
      int a = s.s + (int)(ci * size), b = s.s + (int)((ci + 1) * size) - 1;
      fill(c, a, min(b, s.e));
    }
  } else {  // "smooth" and "inward" are the same on the Pico
    int lit = (int)(frac * count);
    int pad = (count - lit) / 2;
    fill(c, s.s + pad, s.s + count - pad - 1);
  }
  if (remaining <= 0) {
    fx_stop();
    fill(OFF);
    return false;
  }
  return true;
}

// Rapid color changes that slow down, then the settle colors, then the
// sides painted in the team colors.
static void draw_spin(JsonVariantConst p, uint32_t t) {
  float duration = max(1.0f, num(p, "duration_ms", 3000));
  JsonArrayConst colors = p["colors"].as<JsonArrayConst>();
  JsonArrayConst settle = p["settle_colors"].isNull() ? colors : p["settle_colors"].as<JsonArrayConst>();
  int nc = colors.isNull() ? 0 : (int)colors.size();
  int ns = settle.isNull() ? 0 : (int)settle.size();
  auto col = [&](JsonArrayConst a, int i) { return color_of(a[i], WHITE); };
  float frac = min(1.0f, t / duration);
  // Replay the Pico's ticks: phase 1 steps every 40 -> 190 ms.
  int steps = 0;
  float tick = 0;
  const float p1_end = 0.75f * duration;
  while (true) {
    float next = tick + 40 + (tick / duration) * 200;
    if (next > min((float)t, p1_end)) break;
    tick = next;
    steps++;
  }
  if (frac < 0.75f) {
    if (steps > 0 && nc > 0) fill(col(colors, steps % nc));
  } else if (frac < 1.0f) {
    int idx = steps + 1 + (int)((t - p1_end) / 300);
    if (ns > 0) fill(col(settle, idx % ns));
  } else {
    if (fx_frame == 1) return;  // settled, painted once
    fx_frame = 1;
    fill(OFF);
    Seg r = seg_named("right"), tp = seg_named("top"), l = seg_named("left"),
        b = seg_named("bottom");
    if (ns >= 4) {
      fill(col(settle, 0), r.s, r.e);
      fill(col(settle, 1), tp.s, tp.e);
      fill(col(settle, 2), l.s, l.e);
      fill(col(settle, 3), b.s, b.e);
    } else if (ns == 3) {
      fill(col(settle, 0), r.s, r.e);
      fill(col(settle, 1), tp.s, tp.e);
      fill(col(settle, 2), l.s, l.e);
    } else if (ns == 2) {
      // Team 0 on the right, team 1 on the left; the top row runs
      // right to left, the bottom row left to right.
      fill(col(settle, 0), r.s, r.e);
      fill(col(settle, 1), l.s, l.e);
      int tm = (tp.s + tp.e) / 2, bm = (b.s + b.e) / 2;
      fill(col(settle, 0), tp.s, tm);
      fill(col(settle, 1), tm + 1, tp.e);
      fill(col(settle, 1), b.s, bm);
      fill(col(settle, 0), bm + 1, b.e);
    } else if (ns == 1) {
      fill(col(settle, 0));
    }
  }
}

static bool draw_flash(JsonVariantConst p, uint32_t t) {
  uint32_t flashes = (uint32_t)num(p, "flashes", 3);
  uint32_t on = (uint32_t)num(p, "on_ms", 100), off = (uint32_t)num(p, "off_ms", 80);
  uint32_t cycle = max<uint32_t>(1, on + off);
  if (t / cycle >= flashes) {
    fx_finish(fx_start_ms + flashes * cycle);
    return false;
  }
  fill((t % cycle) < on ? color_of(p["color"], WHITE) : OFF);
  return true;
}

// LED_TEST: white marquee that changes color every 2 s.
static void draw_test(uint32_t t) {
  static const RGB colors[] = {{255, 255, 255}, {255, 200, 0}, {0, 180, 255}, {0, 255, 100}};
  JsonDocument p;
  p["bulb_size"] = 4;
  p["gap_size"] = 4;
  p["speed_ms"] = 30;
  draw_marquee(p.as<JsonVariantConst>(), t, colors[(t / 2000) % 4]);
}

// --- Shows (the Hive's LED shows, packet.h SHOW_*) ----------------------
// The same look as the controllers' show_color() in src/controller/main.cpp,
// with every LED as one position of the row (k of n). Keep the two in step.
static RGB show_hue(float h) {
  h -= floorf(h);
  const float x = h * 6;
  const int i = (int)x;
  const float f = x - i;
  const uint8_t up = (uint8_t)(255 * f), down = (uint8_t)(255 * (1 - f));
  switch (i) {
    case 0: return RGB{255, up, 0};
    case 1: return RGB{down, 255, 0};
    case 2: return RGB{0, 255, up};
    case 3: return RGB{0, down, 255};
    case 4: return RGB{up, 0, 255};
    default: return RGB{255, 0, down};
  }
}
static float show_rand01(uint32_t a, uint32_t b, uint32_t c) {
  uint32_t h = a * 0x9E3779B1u ^ b * 0x85EBCA77u ^ c * 0xC2B2AE3Du;
  h ^= h >> 15;
  h *= 0x2C1B3C6Du;
  h ^= h >> 12;
  return (h & 0xFFFF) / 65535.0f;
}
static uint16_t show_default_period(uint8_t effect) {
  switch (effect) {
    case SHOW_RAINBOW: return 4000;
    case SHOW_WAVE: return 3000;
    case SHOW_CHASE: return 1500;
    case SHOW_BOUNCE: return 2000;
    case SHOW_BREATHE: return 3000;
    case SHOW_POLICE: return 1000;
    case SHOW_FILL: return 4000;
    default: return 1000;
  }
}
static RGB show_color(uint8_t effect, uint32_t id, uint16_t period_ms, RGB c, bool custom,
                      uint32_t t_ms, int k, int n) {
  if (show_is_xmas(effect)) {
    const XmasRgb x = xmas_color(effect, id, period_ms, {c.r, c.g, c.b}, custom, t_ms, k, n);
    return RGB{x.r, x.g, x.b};
  }
  const uint32_t P = period_ms ? period_ms : show_default_period(effect);
  const float ph = (float)(t_ms % P) / P;
  const uint32_t cycle = t_ms / P;
  switch (effect) {
    case SHOW_RAINBOW: return show_hue((float)t_ms / P);
    case SHOW_WAVE: return show_hue((float)t_ms / P - (float)k / n);
    case SHOW_CHASE: {
      float d = ph * n - k;
      if (d < 0) d += n;
      float v = d < 3 ? 1 - d / 3 : 0;
      return scale(custom ? c : show_hue(cycle * 0.13f), v * v);
    }
    case SHOW_BOUNCE: {
      float p = (ph < 0.5f ? ph * 2 : 2 - ph * 2) * (n - 1);
      float d = fabsf(p - k);
      float v = d < 1.5f ? 1 - d / 1.5f : 0;
      return scale(custom ? c : RGB{255, 0, 0}, v * v);
    }
    case SHOW_BREATHE: {
      float v = (1 - cosf(2 * PI * ph)) / 2;
      return scale(custom ? c : show_hue(cycle * 0.17f), v * v);
    }
    case SHOW_STROBE: return (t_ms % P) < 40 ? (custom ? c : WHITE) : OFF;
    case SHOW_SYNC: return (t_ms % P) < 50 ? WHITE : OFF;
    case SHOW_SPARKLE: {
      const uint32_t slot = t_ms / 60;
      float v = 0;
      for (uint32_t j = 0; j < 3 && j <= slot; j++) {
        if (show_rand01(id, k, slot - j) < 0.07f) {
          float f = 1 - (float)(t_ms - (slot - j) * 60) / 180;
          if (f > v) v = f;
        }
      }
      RGB bg = scale(custom ? c : RGB{0, 40, 255}, 0.15f);
      RGB sp = scale(WHITE, v);
      return RGB{max(bg.r, sp.r), max(bg.g, sp.g), max(bg.b, sp.b)};
    }
    case SHOW_FIRE: {
      const uint32_t slot = t_ms / 80;
      const float a = show_rand01(id, k, slot), b = show_rand01(id, k, slot + 1);
      float v = a + (b - a) * (t_ms % 80) / 80.0f;
      v = 0.3f + 0.7f * v;
      return RGB{(uint8_t)(255 * v), (uint8_t)(255 * v * v * 0.45f), 0};
    }
    case SHOW_POLICE: {
      const bool first_half = ph < 0.5f;
      const float in = (first_half ? ph : ph - 0.5f) * 2;
      const bool flash = in < 0.15f || (in > 0.25f && in < 0.4f);
      const bool even = (k % 2) == 0;
      if (!flash || even != first_half) return OFF;
      return even ? RGB{255, 0, 0} : RGB{0, 0, 255};
    }
    case SHOW_FILL: {
      const float step = ph * (n + 3);
      const RGB col = custom ? c : show_hue(cycle * 0.21f);
      if (step < n) {
        if (k < (int)step) return col;
        if (k == (int)step) return scale(col, step - k);
        return OFF;
      }
      if (step < n + 2) return ((int)((step - n) * 6) % 2) ? col : WHITE;
      return OFF;
    }
  }
  return OFF;
}

// BUZZ_SHOW: {"effect":N,"show_id":..,"period":ms,"rgb":[r,g,b],"secs":s}
static bool draw_show(JsonVariantConst p, uint32_t t) {
  const float secs = num(p, "secs", 0);
  if (secs > 0 && t >= secs * 1000.0f) {
    fx_finish(fx_start_ms + (uint32_t)(secs * 1000));
    return false;
  }
  const uint8_t effect = (uint8_t)num(p, "effect", 0);
  const uint32_t id = (uint32_t)num(p, "show_id", 0);
  const uint16_t period = (uint16_t)num(p, "period", 0);
  RGB c = color_of(p["rgb"], OFF);
  const bool custom = c.r || c.g || c.b;
  for (int i = 0; i < N; i++) px(i, show_color(effect, id, period, c, custom, t, i, N));
  return true;
}

// One frame of the running effect. A timed effect that ends switches
// to its end state, which is drawn on the same frame.
static void draw_frame(uint32_t now) {
  for (int guard = 0; guard < 3; guard++) {
    JsonVariantConst p = fx.as<JsonVariantConst>();
    uint32_t t = (int32_t)(now - fx_start_ms) > 0 ? now - fx_start_ms : 0;
    const String &n = fx_name;
    if (n == "solid") draw_solid(p);
    else if (n == "pulse") draw_pulse(p, t);
    else if (n == "marquee") draw_marquee(p, t, color_of(p["color"], WHITE));
    else if (n == "sparkle") { if (!draw_sparkle(p, t)) continue; }
    else if (n == "rainbow") { if (!draw_rainbow(p, t)) continue; }
    else if (n == "wipe") { if (!draw_wipe(p, t)) continue; }
    else if (n == "clock" || n == "clock_bar") draw_clock(p, t);
    else if (n == "spin") draw_spin(p, t);
    else if (n == "flash") { if (!draw_flash(p, t)) continue; }
    else if (n == "test") draw_test(t);
    else if (n == "show") { if (!draw_show(p, t)) continue; }
    return;  // "off" and unknown: leave the buffer as it is
  }
}

static bool known_effect(const char *e) {
  static const char *const names[] = {"solid",   "pulse", "marquee", "sparkle",
                                      "rainbow", "wipe",  "clock",   "clock_bar",
                                      "spin",    "flash"};
  for (const char *x : names) {
    if (!strcmp(e, x)) return true;
  }
  return false;
}

// --- Game events (the Pico's handle_event()) ----------------------------
static void game_idle() {
  fx_stop();
  fill(OFF);
}

static void game_armed(uint32_t start_ms) {
  JsonDocument p;
  JsonArray c = p["color"].to<JsonArray>();
  c.add(0); c.add(60); c.add(180);
  p["bpm"] = 60;
  p["min_bright"] = 0.1;
  p["max_bright"] = 0.8;
  fx_start("pulse", p.as<JsonVariantConst>(), start_ms);
}

static void hold_idle(uint32_t start_ms, uint32_t ms) { hold_until_ms = start_ms + ms; }

static void handle_event(JsonDocument &m, uint32_t elapsed_ms) {
  const uint32_t now = millis();
  const uint32_t start = now - elapsed_ms;
  const char *event = m["event"] | "";
  Serial.printf("[strip] %s (+%lu ms)\n", event, (unsigned long)elapsed_ms);

  if (!strcmp(event, "WINDOW_STATE")) {
    const char *st = m["windowState"] | "";
    if (!strcmp(st, "ARMED")) {
      // Trivia (TToTO) stays dark when armed; other modes pulse blue.
      if (!strncmp(m["windowId"] | "", "ttoto-", 6)) game_idle();
      else game_armed(start);
    } else if (!strcmp(st, "LOCKED")) {
      hold_idle(start, 15000);
    }
  } else if (!strcmp(event, "BUZZ_ACCEPTED") || !strcmp(event, "WRONG")) {
    hold_idle(start, 15000);  // the Pi's LED_EFFECT follows
  } else if (!strcmp(event, "CORRECT") || !strcmp(event, "STEAL")) {
    hold_idle(start, 30000);
  } else if (!strcmp(event, "BUZZ_REJECTED")) {
    const char *reason = m["reason"] | "";
    const uint32_t len = OVERLAY_COUNT * (OVERLAY_ON_MS + OVERLAY_OFF_MS);
    if ((!strcmp(reason, "PENALIZED") || !strcmp(reason, "LOCKED")) && elapsed_ms < len) {
      if (!overlay) memcpy(overlay_saved, buf, sizeof(buf));
      overlay = true;
      overlay_start_ms = start;
    }
  } else if (!strcmp(event, "RESET")) {
    bool hold_active = (int32_t)(hold_until_ms - now) > 0;
    bool effect_active = fx_name != "off" && fx_name != "pulse";
    if (!hold_active && !effect_active) game_idle();
  } else if (!strcmp(event, "CLOCK_START")) {
    fill(OFF);
    JsonDocument p;
    p["duration_ms"] = m["durationMs"] | 30000;
    p["segment"] = m["segment"] | "top";
    p["mode"] = m["mode"] | "inward";
    fx_start("clock", p.as<JsonVariantConst>(), start);
  } else if (!strcmp(event, "CLOCK_STOP")) {
    String seg = fx_name.startsWith("clock") ? String(fx["segment"] | "top") : String("top");
    fx_stop();
    Seg s = seg_named(seg.c_str());
    fill(OFF, s.s, s.e);
  } else if (!strcmp(event, "LED_EFFECT")) {
    String effect = m["effect"] | "";
    if (effect == "off") {
      fx_stop();
      fill(OFF);
    } else if (known_effect(effect.c_str())) {
      hold_idle(start, 10000);
      m.remove("event");
      if (effect.startsWith("clock")) {
        fx_stop();
        fill(OFF);
      }
      fx_start(effect.c_str(), m.as<JsonVariantConst>(), start);
    }
  } else if (!strcmp(event, "BUZZ_SHOW")) {
    // The Hive's LED show; effect 0 = it ended. It also ends on its own
    // after "secs", in case the stop line is lost.
    if ((int)(m["effect"] | 0) == 0) {
      if (fx_name == "show") game_idle();
    } else {
      m.remove("event");
      fx_start("show", m.as<JsonVariantConst>(), start);
    }
  } else if (!strcmp(event, "LED_TEST")) {
    if (m["active"] | false) {
      fx_start("test", JsonVariantConst(), start);
    } else {
      fx_stop();
      fill(OFF);
    }
  } else if (!strcmp(event, "LED_PIXEL")) {
    int idx = m["index"] | -1;
    if (idx >= 0 && idx < N) {
      fx_stop();
      fill(OFF);
      px(idx, WHITE);
    }
  }
}

// --- Radio --------------------------------------------------------------
static volatile uint32_t beacon_ms = 0;      // last beacon heard
static volatile uint8_t beacon_channel = 0;  // channel it was sent on
static volatile bool beacon_heard = false;
static uint8_t channel = ESPNOW_CHANNEL;
static uint8_t my_mac[6];

struct QueuedStrip {
  StripPacket pkt;
  uint32_t rx_ms;
};
static constexpr uint8_t STRIP_Q_LEN = 8;
static QueuedStrip strip_q[STRIP_Q_LEN];
static volatile uint8_t sq_head = 0, sq_tail = 0;
static volatile uint32_t strip_q_drops = 0;
static portMUX_TYPE q_mux = portMUX_INITIALIZER_UNLOCKED;

static void on_espnow_recv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len < 1) return;
  if (data[0] == PKT_BEACON && len >= BEACON_V3_LEN) {
    const auto *b = reinterpret_cast<const BeaconPacket *>(data);
    if (b->channel >= 1 && b->channel <= 13) {
      beacon_channel = b->channel;
      beacon_ms = millis();
      beacon_heard = true;
    }
    return;
  }
  if (data[0] >= PKT_OTA_BEGIN && data[0] <= PKT_OTA_ABORT && data[0] != PKT_OTA_STATUS) {
    ota_on_recv(data, len);  // firmware updates from the Hive (only when addressed to this strip)
    return;
  }
  if (data[0] == PKT_STRIP && len >= STRIP_HEADER_LEN) {
    const auto *s = reinterpret_cast<const StripPacket *>(data);
    if (s->len > STRIP_JSON_MAX || STRIP_HEADER_LEN + s->len > len) return;
    portENTER_CRITICAL(&q_mux);
    uint8_t next = (sq_head + 1) % STRIP_Q_LEN;
    if (next != sq_tail) {
      memcpy(&strip_q[sq_head].pkt, data, STRIP_HEADER_LEN + s->len);
      strip_q[sq_head].rx_ms = millis();
      sq_head = next;
    } else {
      strip_q_drops++;
    }
    portEXIT_CRITICAL(&q_mux);
  }
}

static bool pop_strip(QueuedStrip &out) {
  bool ok = false;
  portENTER_CRITICAL(&q_mux);
  if (sq_tail != sq_head) {
    out = strip_q[sq_tail];
    sq_tail = (sq_tail + 1) % STRIP_Q_LEN;
    ok = true;
  }
  portEXIT_CRITICAL(&q_mux);
  return ok;
}

static bool hive_heard() {
  return beacon_heard && millis() - beacon_ms < BEACON_LOST_MS;
}

// Non-blocking scan: one channel per beacon interval (+ margin) until a
// beacon is heard, so the strip keeps drawing while it searches.
static void scan_tick() {
  static const uint8_t order[] = {1, 6, 11, 2, 3, 4, 5, 7, 8, 9, 10, 12, 13};
  static uint8_t pos = 0;
  static uint32_t since = 0;
  static bool was_heard = false;
  bool heard = hive_heard();
  if (heard) {
    if (!was_heard || beacon_channel != channel) {
      channel = beacon_channel;
      esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
      Serial.printf("[strip] Hive on ch %u\n", channel);
    }
    was_heard = true;
    return;
  }
  if (was_heard) {
    Serial.println("[strip] Hive beacon lost, scanning");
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

static void hello_tick() {
  static uint32_t last = 0;
  static bool was_heard = false;
  bool heard = hive_heard();
  // At once when the Hive is found, so the latest line comes right away.
  bool due = heard && (!was_heard || millis() - last >= STRIP_HELLO_MS);
  was_heard = heard;
  if (!due) return;
  last = millis();
  static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  StripHelloPacket h{};
  h.type = PKT_STRIP_HELLO;
  h.leds = N;
  strncpy(h.fw, BUZZAIR_FW_VERSION, sizeof(h.fw) - 1);
  esp_now_send(bcast, reinterpret_cast<const uint8_t *>(&h), sizeof(h));
}

// Each line once: a new Hive boot, or a seq ahead of the last one.
static bool have_line = false;
static uint16_t line_boot = 0, line_seq = 0;

static bool alone = false;
static uint32_t alone_since_ms = 0;  // last time the Hive was heard (or boot)

static void apply_line(const QueuedStrip &q) {
  const StripPacket &s = q.pkt;
  if (have_line && s.hive_boot == line_boot && (int16_t)(s.seq - line_seq) <= 0) return;
  have_line = true;
  line_boot = s.hive_boot;
  line_seq = s.seq;
  JsonDocument m;
  if (deserializeJson(m, s.json, s.len)) return;
  alone = false;  // the Hive is talking: its lines win over our own show
  alone_since_ms = millis();
  handle_event(m, s.elapsed_ms + (millis() - q.rx_ms));
}

// --- Output -------------------------------------------------------------
// --- On its own: Christmas shows while there is no Hive --------------
static uint32_t alone_step_ms = 0;
static uint8_t alone_idx = 0;

static void alone_play(uint32_t now) {
  static const uint8_t list[] = {SHOW_CANDY,    SHOW_BULBS, SHOW_TWINKLE,
                                 SHOW_REDGREEN, SHOW_SNOW,  SHOW_TREE};
  JsonDocument p;
  p["effect"] = list[alone_idx % sizeof(list)];
  p["show_id"] = (uint32_t)(esp_random() & 0xFFFF);
  p["secs"] = 0;  // until the next step
  fx_start("show", p.as<JsonVariantConst>(), now);
  alone_step_ms = now;
  Serial.printf("[strip] on its own: %s\n", SHOW_NAMES[list[alone_idx % sizeof(list)]]);
  alone_idx++;
}

static void alone_tick(uint32_t now) {
  if (!STRIP_ALONE_XMAS) return;
  if (hive_heard()) {
    alone_since_ms = now;
    if (alone) {
      alone = false;
      Serial.println("[strip] Hive back, Christmas shows off");
      game_idle();  // the Hive's next line (or hello catch-up) takes over
    }
    return;
  }
  if (!alone) {
    if (now - alone_since_ms < STRIP_ALONE_MS) return;
    alone = true;
    alone_play(now);
    return;
  }
  if (now - alone_step_ms >= STRIP_ALONE_STEP_MS) alone_play(now);
}

static void show(uint32_t now) {
  const RGB *src = buf;
  static RGB out[N];
  if (overlay) {
    uint32_t t = now - overlay_start_ms;
    const uint32_t cycle = OVERLAY_ON_MS + OVERLAY_OFF_MS;
    if (t >= OVERLAY_COUNT * cycle) {
      overlay = false;
    } else {
      RGB c = (t % cycle) < OVERLAY_ON_MS ? RED : OFF;
      for (int i = 0; i < N; i++) out[i] = c;
      src = out;
    }
  }
  // Searching for the Hive and never told anything: LED 0 blinks dim
  // blue, so a dark strip is not mistaken for a dead one.
  if (src == buf && !have_line && !hive_heard() && !alone) {
    memcpy(out, buf, sizeof(buf));
    out[0] = (now / 500) % 2 ? RGB{0, 0, 40} : OFF;
    src = out;
  }
  for (int i = 0; i < N; i++) pixels.setPixelColor(i, src[i].r, src[i].g, src[i].b);
  pixels.show();
}

void setup() {
  ota_boot_check();
#ifdef BUZZAIR_TEST_CRASH
  // Bench only: an image that crashes at every start, to prove the
  // rollback (build with -DBUZZAIR_TEST_CRASH).
  delay(1500);
  abort();
#endif
  Serial.begin(115200);
  delay(200);
  Serial.printf("\n[strip] BuzzLight fw %s, %d LEDs on GPIO %d\n",
                BUZZAIR_FW_VERSION, N, STRIP_PIN);
  Serial.printf("[strip] segments right 0-%d, top %d-%d, left %d-%d, bottom %d-%d\n",
                TOP0 - 1, TOP0, LEFT0 - 1, LEFT0, BOT0 - 1, BOT0, N - 1);
  pixels.begin();
  pixels.setBrightness(STRIP_BRIGHTNESS);
  // White flash on boot, like the Pico, to show the strip is alive.
  fill(WHITE);
  show(millis());
  delay(300);
  fill(OFF);
  show(millis());

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();  // not disconnect(true): that turns Wi-Fi off
  WiFi.setSleep(false);
  esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) {
    Serial.println("[strip] FATAL: esp_now_init failed");
    return;
  }
  esp_now_register_recv_cb(on_espnow_recv);
  esp_read_mac(my_mac, ESP_MAC_WIFI_STA);  // not WiFi.macAddress(): that gave zeros here
  esp_now_peer_info_t peer{};
  memset(peer.peer_addr, 0xFF, 6);
  peer.channel = 0;  // follow the radio's current channel
  peer.encrypt = false;
  esp_now_add_peer(&peer);
  Serial.println("[strip] looking for the Hive");
}

void loop() {
  QueuedStrip q;
  while (pop_strip(q)) apply_line(q);
  scan_tick();
  hello_tick();
  ota_tick(true, -1, my_mac);  // a Hive update, taken in the background

  static uint32_t last_frame = 0;
  uint32_t now = millis();
  if (now - last_frame >= 10) {  // ~100 frames/s at most, like the Pico's loop
    last_frame = now;
    alone_tick(now);
    draw_frame(now);
    show(now);
  }
  delay(1);
}
