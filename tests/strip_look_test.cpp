// Checks the LED strip math on a computer:
//   g++ -std=c++17 -Wall -Ilib/common tests/strip_look_test.cpp -o /tmp/t && /tmp/t
// Add -D LED_STRIP_COUNT=14 for the 14-LED build.
#include <cstdio>
#include <initializer_list>

#include "strip_look.h"

#ifndef LED_STRIP_COUNT
#define LED_STRIP_COUNT 13
#endif

static int bad = 0;
#define CHECK(c) \
  do { \
    if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); bad++; } \
  } while (0)

int main() {
  constexpr int N = LED_STRIP_COUNT;
  StripPx px[N];

  // No color, at any budget used, goes over it; hue is kept.
  for (uint32_t budget : {80u, 150u, 160u, N * 20u}) {
    for (int r = 0; r < 256; r += 15)
      for (int g = 0; g < 256; g += 15)
        for (int b = 0; b < 256; b += 15) {
          strip_fill(px, N, {(uint8_t)r, (uint8_t)g, (uint8_t)b}, 100);
          strip_limit(px, N, budget);
          CHECK(strip_ma(px, N) <= budget);
          if (r > g) CHECK(px[0].r >= px[0].g);
        }
  }
  // A budget under the dark draw: black, no wrap-around.
  strip_fill(px, N, {255, 255, 255}, 100);
  strip_limit(px, N, 5);
  CHECK(px[0].r == 0 && px[N - 1].b == 0);

  // 100 % is really full white at the full budget, on every pixel.
  strip_fill(px, N, {255, 255, 255}, 100);
  printf("white %u mA\n", strip_ma(px, N));
  strip_limit(px, N, N * 20);
  CHECK(px[0].r == 255 && px[N - 1].b == 255);
  strip_fill(px, N, {0, 255, 0}, 100);
  printf("green %u mA\n", strip_ma(px, N));
  strip_fill(px, N, {0, 0, 40}, 100);
  printf("idle blue %u mA while lit\n", strip_ma(px, N));

  // The console's level: 0 is off, over 100 is 100.
  strip_fill(px, N, {255, 100, 0}, 50);
  CHECK(px[5].r == 127 && px[5].g == 50 && px[5].b == 0);
  strip_fill(px, N, {255, 255, 255}, 0);
  CHECK(px[0].r == 0);
  strip_fill(px, N, {255, 255, 255}, 200);
  CHECK(px[0].r == 255);

  // Cell tiers: mid until a reading, and 100 mV to climb back.
  StripBudget b{N * 20, 160, 80, 150, 3700, 3500};
  CHECK(b.ma() == 160);
  b.cell(3750); CHECK(b.ma() == 160);
  b.cell(3800); CHECK(b.ma() == N * 20);
  b.cell(3710); CHECK(b.ma() == N * 20);
  b.cell(3690); CHECK(b.ma() == 160);
  b.cell(3790); CHECK(b.ma() == 160);
  b.cell(3490); CHECK(b.ma() == 80);
  b.cell(3590); CHECK(b.ma() == 80);
  b.cell(3610); CHECK(b.ma() == 160);
  b.cell(4200); CHECK(b.ma() == N * 20);

  // Full white: held back after about a minute, and it stays held back
  // (no pumping); free again after a dark rest.
  strip_fill(px, N, {255, 255, 255}, 100);
  const uint32_t white = strip_ma(px, N);
  uint32_t ms = 0, held = 0;
  int changes = 0;
  bool was = false;
  for (; ms < 600000; ms += 20) {
    b.spent(b.ma() < white ? b.ma() : white, 20);
    if (b.warm && !held) held = ms;
    if (b.warm != was) changes++;
    was = b.warm;
  }
  printf("full white for %u s\n", held / 1000);
  CHECK(held > 40000 && held < 80000 && changes == 1 && b.ma() == 150);
  for (ms = 0; ms < 60000; ms += 500) b.spent(0, 500);
  CHECK(b.ma() == N * 20);
  // Show colors (one and a half of three lit on average), 10 min: never.
  for (ms = 0; ms < 600000; ms += 20) b.spent(125, 20);
  CHECK(!b.warm);

  printf(bad ? "%d failed\n" : "all passed\n", bad);
  return bad != 0;
}
