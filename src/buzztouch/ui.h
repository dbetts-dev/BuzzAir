#pragma once

#include <Arduino.h>

void ui_begin();
void ui_loop();
void ui_set_rotation(uint8_t r);
void ui_set_touch(bool swap, bool mx, bool my);
void ui_redraw();
void ui_open_setup();  // screen and touch orientation (also: hold 3 s anywhere)
// "orient", "screen turn", "screen mirror", "touch turn", "touch mirror",
// "touch swap", "orient defaults": false if it isn't one of these.
bool ui_orient_command(const char *cmd);
void ui_print_orientation();
