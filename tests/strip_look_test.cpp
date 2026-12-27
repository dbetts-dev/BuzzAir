// Checks the LED strip math on a computer:
//   g++ -std=c++17 -Wall -Ilib/common tests/strip_look_test.cpp -o /tmp/t && /tmp/t
#include <cstdio>
#include <initializer_list>

#include "strip_look.h"

static int bad = 0;
#define CHECK(c) \
  do { \
    if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); bad++; } \
  } while (0)

int main() {
  constexpr int N = 14;
  StripPx px[N];

  // No color, at any budget used, goes over it; hue is kept.
  for (uint32_t budget : {80u, 200u}) {
    for (int r = 0; r < 256; r += 15)
      for (int g = 0; g < 256; g += 15)
        for (int b = 0; b < 256; b += 15) {
          strip_frame(StripLook::SHOW, 0, {(uint8_t)r, (uint8_t)g, (uint8_t)b}, px, N);
          strip_limit(px, N, budget);
          CHECK(strip_ma(px, N) <= budget);
          if (r > g) CHECK(px[0].r >= px[0].g);
        }
  }
  // A budget under the dark draw: black, no wrap-around.
  strip_frame(StripLook::SHOW, 0, {255, 255, 255}, px, N);
  strip_limit(px, N, 5);
  CHECK(px[0].r == 0 && px[13].b == 0);

  // Armed is not dimmed at the normal budget.
  strip_frame(StripLook::ARMED, 0, {}, px, N);
  printf("armed %u mA\n", strip_ma(px, N));
  strip_limit(px, N, 200);
  CHECK(px[0].r == 26 && px[13].b == 26);

  // Winner: lit at once, three flashes, then steady green.
  int flashes = 0;
  bool on = false;
  for (uint32_t t = 0; t < 750; t++) {
    strip_frame(StripLook::WIN, t, {}, px, N);
    if (px[0].g && !on) flashes++;
    on = px[0].g;
    if (t == 0) CHECK(on);
  }
  CHECK(flashes == 3);
  for (uint32_t t : {750u, 5000u, 4000000000u}) {
    strip_frame(StripLook::WIN, t, {}, px, N);
    CHECK(px[0].g == 102 && px[0].r == 0 && px[13].g == 102);
  }
  printf("winner steady %u mA\n", strip_ma(px, N));

  // Hive lost: one pixel.
  strip_frame(StripLook::LOST, 0, {102, 36, 0}, px, N);
  CHECK(px[0].r == 102 && px[1].r == 0 && px[13].r == 0);
  printf(bad ? "%d failed\n" : "all passed\n", bad);
  return bad != 0;
}
