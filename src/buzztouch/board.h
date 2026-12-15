#pragma once

// Board #21: DFRobot FireBeetle 2 ESP32-C5 (DFR1222) with the DFR0669
// 3.5" 480x320 ILI9488 + GT911 capacitive touch on the GDI connector.
// Pin map from the schematic (dbettinger/ha_config,
// esphome/firebeetle-esp32c5-21.yaml): the GDI table there is the
// checked one, DFRobot's wiki numbers the connector backwards.
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

namespace pin {
constexpr int SCLK = 23, MOSI = 24, MISO = 25;  // SPI, also on J2
constexpr int LCD_DC = 8, LCD_RST = 26;
constexpr int LCD_CS = 27;   // also the BOOT button: don't hold BOOT while running
constexpr int BACKLIGHT = 15;  // same net as the onboard LED; on/off only
constexpr int SDA = 9, SCL = 10;  // GT911; INT (GPIO7) is a strapping pin, polled instead
constexpr int BATTERY = 1;     // 1M/1M divider off VBAT, always on
}  // namespace pin

class Screen : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9488 panel_;
  lgfx::Bus_SPI bus_;
  lgfx::Touch_GT911 touch_;

 public:
  Screen() {
    {
      auto c = bus_.config();
      c.spi_host = SPI2_HOST;
      c.spi_mode = 0;
      c.freq_write = 40000000;  // ESPHome ran it at 20 MHz; drop to that if it shows noise
      c.freq_read = 16000000;
      c.pin_sclk = pin::SCLK;
      c.pin_mosi = pin::MOSI;
      c.pin_miso = pin::MISO;
      c.pin_dc = pin::LCD_DC;
      c.dma_channel = SPI_DMA_CH_AUTO;
      bus_.config(c);
      panel_.setBus(&bus_);
    }
    {
      auto c = panel_.config();
      c.pin_cs = pin::LCD_CS;
      c.pin_rst = pin::LCD_RST;  // the GT911 shares this reset
      c.panel_width = 320;
      c.panel_height = 480;
      c.readable = false;
      c.bus_shared = false;
      panel_.config(c);
    }
    {
      auto c = touch_.config();
      c.i2c_port = 0;
      c.pin_sda = pin::SDA;
      c.pin_scl = pin::SCL;
      c.pin_int = -1;
      c.pin_rst = -1;
      c.i2c_addr = 0x5D;  // the driver tries 0x14 too
      c.freq = 400000;
      c.x_min = 0;
      c.x_max = 479;
      c.y_min = 0;
      c.y_max = 319;
      touch_.config(c);
      panel_.setTouch(&touch_);
    }
    setPanel(&panel_);
  }
};

// Landscape. Rotation 7 (the guess from ESPHome's mirror X + LVGL 270)
// came out mirrored left to right on the board (Dec 14), so 3: row and
// column swapped, rows mirrored. Settable over USB (`rot N`, kept in
// NVS), so a wrong value needs no reflash.
constexpr uint8_t DEFAULT_ROTATION = 3;

// GT911 raw -> screen. From two corner taps on this board (ha_config,
// Dec 4): top-left raw (461,21), bottom-right raw (33,295), so x runs
// backwards along the long side and y forwards: screen x = 479 - raw x,
// screen y = raw y. Also settable over USB (`touch SWAP MX MY`).
constexpr bool DEFAULT_TOUCH_SWAP = false, DEFAULT_TOUCH_MX = true, DEFAULT_TOUCH_MY = false;

// The picture's size: 480x320 landscape (rotation 1, 3, 5, 7), 320x480 in
// portrait (0, 2, 4, 6). ui.cpp sets them when the rotation changes.
inline int W = 480, H = 320;
