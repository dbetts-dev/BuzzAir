#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <cstdlib>
namespace pin { constexpr int BACKLIGHT=15, BATTERY=1; }
class Screen : public lgfx::LGFX_Sprite {
 public:
  void init(){ setColorDepth(24); bool p=getenv("PORTRAIT"); createSprite(p?320:480,p?480:320); }
  void setRotation(int){}
  void sleep(){}
  void wakeup(){}
  int getTouchRaw(lgfx::touch_point_t*,int){return 0;}
};
constexpr uint8_t DEFAULT_ROTATION = 3;
constexpr bool DEFAULT_TOUCH_SWAP=false, DEFAULT_TOUCH_MX=true, DEFAULT_TOUCH_MY=false;
inline int W=480,H=320;
