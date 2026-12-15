#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
namespace pin { constexpr int BACKLIGHT=15, BATTERY=1; }
class Screen : public lgfx::LGFX_Sprite {
 public:
  void init(){ setColorDepth(24); createSprite(480,320); }
  void setRotation(int){}
  int getTouchRaw(lgfx::touch_point_t*,int){return 0;}
};
constexpr uint8_t DEFAULT_ROTATION = 7;
constexpr bool DEFAULT_TOUCH_SWAP=false, DEFAULT_TOUCH_MX=true, DEFAULT_TOUCH_MY=false;
constexpr int W=480,H=320;
