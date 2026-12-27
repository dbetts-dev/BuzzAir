#ifdef BUZZAIR_LED_STRIP
#include "led_strip.h"

#include <Arduino.h>
#include <esp_system.h>

namespace {

constexpr int N = LED_STRIP_COUNT;
// Not Adafruit_NeoPixel: all its strips share one RMT channel, so using
// it for the onboard LED (GPIO48) too would release and re-claim both
// pins on every write. A bigger RMT buffer also rides out Wi-Fi
// interrupts better: S3 3 of its 4 blocks (the onboard LED has the
// other), C3 both.
#ifdef BUZZAIR_S3
constexpr rmt_reserve_memsize_t RMT_BLOCKS = RMT_MEM_NUM_BLOCKS_3;
#else
constexpr rmt_reserve_memsize_t RMT_BLOCKS = RMT_MEM_NUM_BLOCKS_2;
#endif

bool ready = false;
bool powered = false;
StripLook look_now = StripLook::DARK;
uint32_t look_since = 0;
uint32_t wrote_ms = 0;
uint32_t budget_ma = LED_STRIP_MAX_MA;
StripPx drawn[N];
uint32_t writes = 0, write_fails = 0, write_max_us = 0;

void power(bool on) {
  if (on == powered) return;
  // Off: the data line idles low, so it can't feed the unpowered strip.
  digitalWrite(LED_STRIP_POWER_PIN, on ? HIGH : LOW);
  powered = on;
  if (on) delay(LED_STRIP_POWER_UP_MS);
}

void write_px(const StripPx *px) {
  static rmt_data_t sym[N * 24];
  int k = 0;
  for (int i = 0; i < N; i++) {
    const uint8_t grb[3] = {px[i].g, px[i].r, px[i].b};
    for (uint8_t v : grb) {
      for (int bit = 7; bit >= 0; bit--) {  // 0.1 us ticks
        const bool one = v & (1 << bit);
        sym[k].level0 = 1;
        sym[k].duration0 = one ? 8 : 4;
        sym[k].level1 = 0;
        sym[k].duration1 = one ? 4 : 8;
        k++;
      }
    }
  }
  const uint32_t t0 = micros();
  if (!rmtWrite(LED_STRIP_PIN, sym, k, 20)) write_fails++;
  const uint32_t took = micros() - t0;
  if (took > write_max_us) write_max_us = took;
  writes++;
  memcpy(drawn, px, sizeof(drawn));
  wrote_ms = millis();
}

void draw(StripPx *px) {
  strip_limit(px, N, budget_ma);
  const bool was_off = !powered;
  power(true);
  // Repeat an unchanged frame now and then: a pixel that caught a bad
  // bit would otherwise stay wrong for the whole round.
  if (was_off || memcmp(px, drawn, sizeof(drawn)) != 0 || millis() - wrote_ms > 500)
    write_px(px);
}

}  // namespace

void led_strip_begin() {
  pinMode(LED_STRIP_POWER_PIN, OUTPUT);
  digitalWrite(LED_STRIP_POWER_PIN, LOW);
  ready = rmtInit(LED_STRIP_PIN, RMT_TX_MODE, RMT_BLOCKS, 10000000);
  if (!ready) {
    Serial.println("[strip] RMT init failed, strip stays dark");
    return;
  }
  // Clear it once: without the power switch it may still show the frame
  // from before a restart.
  StripPx px[N] = {};
  power(true);
  write_px(px);
  power(false);
}

bool led_strip_lit() { return powered; }

void led_strip_battery(int16_t mv) {
  budget_ma = mv != BATTERY_MV_NOT_PRESENT && mv < LED_STRIP_LOW_MV ? LED_STRIP_LOW_MA
                                                                     : LED_STRIP_MAX_MA;
}

void led_strip_show(StripLook look, StripPx c) {
  if (!ready) return;
  if (look != look_now) {
    look_now = look;
    look_since = millis();
  } else if (powered && millis() - wrote_ms < LED_STRIP_FRAME_MS) {
    return;
  }
  if (look == StripLook::LOST && !(c.r | c.g | c.b)) look = StripLook::DARK;  // between blinks
  if (look == StripLook::DARK) {
    if (!powered) return;
    StripPx px[N] = {};
    write_px(px);  // dark even without the power switch
    power(false);
    return;
  }
  StripPx px[N];
  strip_frame(look, millis() - look_since, c, px, N);
  draw(px);
}

// --- Test over serial ------------------------------------------------------
namespace {

struct TestStep {
  const char *name;
  uint16_t ms;
};
constexpr TestStep TEST[] = {
    {"count: one white pixel walks the strip", N * 400},
    {"all red", 3000},
    {"all green", 3000},
    {"all blue", 3000},
    {"armed: soft white", 4000},
    {"winner: three green flashes, then steady", 4000},
    {"hive lost: first pixel amber", 3000},
    {"white at the limit", 3000},
    {"dark", 3000},
};
constexpr int TEST_N = sizeof(TEST) / sizeof(TEST[0]);
constexpr uint32_t TEST_MAX_MS = 10UL * 60UL * 1000UL;
bool test_on = false, test_hold = false;
int test_step = 0;
uint32_t test_from = 0, test_step_from = 0;

void test_go(int step) {
  test_step = step;
  test_step_from = millis();
  Serial.printf("[strip] test %d: %s\n", step, TEST[step].name);
}

void test_stop(const char *why) {
  if (!test_on) return;
  test_on = false;
  StripPx px[N] = {};
  write_px(px);
  power(false);
  look_now = StripLook::DARK;
  Serial.printf("[strip] test stopped (%s)\n", why);
}

void test_command(const char *line) {
  if (strncmp(line, "strip ", 6) != 0) return;
  const char *arg = line + 6;
  if (!strcmp(arg, "state")) {
    Serial.printf("[strip] ready=%d power=%d limit=%u mA writes=%u failed=%u longest_us=%u\n",
                  ready, powered, (unsigned)budget_ma, (unsigned)writes,
                  (unsigned)write_fails, (unsigned)write_max_us);
  } else if (!strcmp(arg, "stop")) {
    test_stop("asked");
  } else if (ready && (!strcmp(arg, "test") || (arg[0] >= '0' && arg[0] < '0' + TEST_N && !arg[1]))) {
    test_on = true;
    test_hold = arg[0] != 't';
    test_from = millis();
    test_go(test_hold ? arg[0] - '0' : 0);
  } else {
    Serial.println("[strip] commands: strip test | strip 0-8 | strip stop | strip state");
  }
}

void test_draw() {
  StripPx px[N] = {};
  const uint32_t t = millis() - test_step_from;
  switch (test_step) {
    case 0: px[(t / 400) % N] = {40, 40, 40}; break;
    case 1: strip_frame(StripLook::SHOW, t, {64, 0, 0}, px, N); break;
    case 2: strip_frame(StripLook::SHOW, t, {0, 64, 0}, px, N); break;
    case 3: strip_frame(StripLook::SHOW, t, {0, 0, 64}, px, N); break;
    case 4: strip_frame(StripLook::ARMED, t, {}, px, N); break;
    case 5: strip_frame(StripLook::WIN, t, {}, px, N); break;
    case 6: strip_frame(StripLook::LOST, t, {102, 36, 0}, px, N); break;
    case 7: strip_frame(StripLook::SHOW, t, {255, 255, 255}, px, N); break;
    default: break;
  }
  draw(px);
}

}  // namespace

bool led_strip_serial_test(bool allowed) {
  static char line[24];
  static uint8_t len = 0;
  while (Serial.available()) {
    const char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      line[len] = 0;
      if (len) test_command(line);
      len = 0;
    } else if (len < sizeof(line) - 1) {
      line[len++] = c;
    }
  }
  if (!test_on) return false;
  if (!allowed) test_stop("a game or update started");
  else if (millis() - test_from > TEST_MAX_MS) test_stop("10 minutes");
  if (!test_on) return false;
  if (!test_hold && millis() - test_step_from >= TEST[test_step].ms)
    test_go((test_step + 1) % TEST_N);
  if (millis() - wrote_ms >= LED_STRIP_FRAME_MS) test_draw();
  return true;
}

void led_strip_demo_check() {
  if (esp_reset_reason() != ESP_RST_POWERON) return;  // never after a sleep
  pinMode(CUSTOMER_BUTTON_PIN, INPUT_PULLUP);
  const uint32_t t0 = millis();
  while (millis() - t0 < LED_STRIP_DEMO_HOLD_MS) {
    if (digitalRead(CUSTOMER_BUTTON_PIN) == HIGH) return;
    delay(5);
  }
  led_strip_begin();
  static const char *const names[] = {"power cut", "powered, dark", "armed", "winner",
                                      "red 40 %", "blue 40 %", "white at the limit"};
  constexpr int STEPS = sizeof(names) / sizeof(names[0]);
  int step = 2;  // start with something visible
  bool was_down = true;
  uint32_t since = millis(), idle_from = since;
  Serial.println("[strip] demo: press the game button for the next look");
  for (int shown = -1;;) {
    if (shown != step) {
      shown = step;
      since = millis();
    }
    StripPx px[N] = {};
    StripPx full{255, 255, 255};
    const uint32_t t = millis() - since;
    switch (step) {
      case 2: strip_frame(StripLook::ARMED, t, {}, px, N); break;
      case 3: strip_frame(StripLook::WIN, t, {}, px, N); break;
      case 4: strip_frame(StripLook::SHOW, t, {102, 0, 0}, px, N); break;
      case 5: strip_frame(StripLook::SHOW, t, {0, 0, 102}, px, N); break;
      case 6: strip_frame(StripLook::SHOW, t, full, px, N); break;
      default: break;
    }
    if (step == 0) {
      if (powered) {
        write_px(px);
        power(false);
      }
    } else {
      draw(px);
    }
    static int told = -1;
    if (told != step && t > 1000) {
      told = step;
      Serial.printf("[strip] demo %d: %s, estimated %u mA\n", step, names[step],
                    step ? (unsigned)strip_ma(px, N) : 0);
    }
    const bool down = digitalRead(CUSTOMER_BUTTON_PIN) == LOW;
    if (down && !was_down) {
      step = (step + 1) % STEPS;
      idle_from = millis();
    }
    was_down = down;
    if (millis() - idle_from > LED_STRIP_DEMO_IDLE_MS) esp_restart();  // forgotten: play on
    delay(20);  // also debounces the button
  }
}
#endif
