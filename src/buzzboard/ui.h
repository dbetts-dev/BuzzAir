#pragma once

#include <Arduino.h>

void ui_begin();
void ui_loop();
void ui_set_rotation(uint8_t r);
void ui_set_touch(bool swap, bool mx, bool my);
void ui_redraw();
