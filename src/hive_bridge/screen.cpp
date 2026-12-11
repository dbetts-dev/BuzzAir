#include "screen.h"

#if defined(HIVE_BRIDGE_NO_SCREEN)
// No panel fitted: the console is the only display.
bool screen_begin() { return false; }
void screen_lines(const String &, const String &, const String &,
                  const String &) {}

#elif defined(HIVE_BRIDGE_TFT)
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <SPI.h>
#include <math.h>

#include "theme.h"
using namespace theme_light;  // the mark is drawn for light grounds

namespace {

Adafruit_ST7789 tft(TFT_CS, TFT_DC, TFT_RST);
// Drawn straight to the panel: an off-screen buffer is 65 KB, which the
// S2 can't spare from its web server.
Adafruit_ST7789 &canvas = tft;

// design/buzzair-mark.svg at half size, as primitives.
void draw_mark(int ox, int oy) {
  auto X = [&](float x) { return ox + int(x / 2 + 0.5f); };
  auto Y = [&](float y) { return oy + int(y / 2 + 0.5f); };
  canvas.drawEllipse(X(82), Y(50), 12, 7, INK_SOFT);  // wings
  canvas.drawEllipse(X(112), Y(47), 13, 8, INK_SOFT);
  canvas.drawLine(X(46), Y(66), X(26), Y(38), INK);  // antennae
  canvas.drawLine(X(54), Y(60), X(46), Y(30), INK);
  canvas.fillCircle(X(26), Y(38), 2, INK);
  canvas.fillCircle(X(46), Y(30), 2, INK);
  canvas.fillCircle(X(50), Y(80), 8, INK);  // head
  canvas.fillEllipse(X(102), Y(80), 22, 13, INK);
  for (int stripe : {74, 97, 120}) {  // clipped to the abdomen
    for (int x = X(stripe); x < X(stripe + 11); x++) {
      float u = (x - X(102)) / 22.0f;
      if (fabsf(u) >= 1) continue;
      int h = int(13 * sqrtf(1 - u * u));
      canvas.drawFastVLine(x, Y(80) - h, 2 * h + 1, HONEY);
    }
  }
  canvas.drawEllipse(X(102), Y(80), 22, 13, HONEY_DEEP);
  canvas.fillTriangle(X(140), Y(70), X(140), Y(90), X(170), Y(80), INK);
  // The three signal arcs: center x, radius, dot size (SVG units).
  const float arcs[][3] = {{178.6f - 8.6f, 14, 1.4f}, {186.6f - 16.6f, 27, 1.0f},
                           {195.2f - 25.2f, 41, 0.7f}};
  for (const auto &a : arcs) {
    for (float t = -0.9f; t <= 0.9f; t += 0.04f)
      canvas.fillCircle(X(a[0] + a[1] * cosf(t)), Y(80 + a[1] * sinf(t)),
                        int(a[2] + 0.2f), SIGNAL);
  }
}

}  // namespace

bool screen_begin() {
  pinMode(TFT_I2C_POWER, OUTPUT);  // also powers the TFT
  digitalWrite(TFT_I2C_POWER, HIGH);
  pinMode(TFT_BACKLITE, OUTPUT);
  digitalWrite(TFT_BACKLITE, HIGH);
  delay(20);
  tft.init(135, 240);
  tft.setRotation(3);
  canvas.setTextWrap(false);
  return true;  // the panel can't be read back
}

void screen_lines(const String &l1, const String &l2, const String &l3,
                  const String &l4) {
  canvas.fillScreen(PAPER);
  draw_mark(0, 0);
  canvas.setTextColor(INK);
  canvas.setTextSize(3);
  canvas.setCursor(112, 14);
  canvas.print("BuzzAir");
  canvas.setTextSize(2);
  canvas.setTextColor(INK_SOFT);
  canvas.setCursor(108, 46);
  canvas.print(l1);
  canvas.fillRect(0, 76, 240, 59, COMB);
  canvas.setTextColor(INK);
  const String *lines[] = {&l2, &l3, &l4};
  for (int i = 0; i < 3; i++) {
    canvas.setCursor(4, 80 + 19 * i);
    canvas.print(*lines[i]);
  }
}

#else
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Wire.h>

namespace {

Adafruit_SSD1306 display(128, 64, &Wire, -1);

// The BuzzAir bee, 40x30, drawn with primitives: the panel is one color.
void draw_bee(int x, int y) {
  display.drawCircle(x + 15, y + 8, 7, SSD1306_WHITE);   // wings
  display.drawCircle(x + 25, y + 8, 7, SSD1306_WHITE);
  display.fillRoundRect(x + 7, y + 13, 26, 17, 8, SSD1306_WHITE);  // body
  display.fillRect(x + 17, y + 13, 3, 17, SSD1306_BLACK);  // stripes
  display.fillRect(x + 24, y + 13, 3, 17, SSD1306_BLACK);
  display.fillCircle(x + 7, y + 21, 6, SSD1306_WHITE);   // head
  display.fillCircle(x + 5, y + 19, 1, SSD1306_BLACK);   // eye
  display.drawLine(x + 5, y + 15, x + 1, y + 8, SSD1306_WHITE);   // antennae
  display.drawLine(x + 9, y + 15, x + 8, y + 7, SSD1306_WHITE);
  display.fillTriangle(x + 32, y + 19, x + 39, y + 21, x + 32, y + 23,
                       SSD1306_WHITE);  // sting
}

}  // namespace

bool screen_begin() {
  Wire.begin();  // Feather's STEMMA QT pins, wired by the board variant
  delay(250);  // the panel is still powering up and ignores I2C until then
  display.begin(SSD1306_SWITCHCAPVCC, 0x3D);
  Wire.beginTransmission(0x3D);
  bool ok = Wire.endTransmission() == 0;  // begin() succeeds with no panel
  display.setTextColor(SSD1306_WHITE);
  return ok;
}

// Bee and name on top, then up to three lines of state.
void screen_lines(const String &l1, const String &l2, const String &l3,
                  const String &l4) {
  display.clearDisplay();
  draw_bee(0, 0);
  display.setTextSize(2);
  display.setCursor(44, 2);
  display.print("BuzzAir");
  display.setTextSize(1);
  display.setCursor(44, 22);
  display.print(l1);
  const String *lines[] = {&l2, &l3, &l4};
  for (int i = 0; i < 3; i++) {
    display.setCursor(0, 36 + 10 * i);
    display.print(*lines[i]);
  }
  display.display();
}
#endif
