#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

void ui_begin();
void ui_loop();
void ui_set_rotation(uint8_t r);
void ui_set_touch(bool swap, bool mx, bool my);
void ui_redraw();
void ui_on_hive(JsonDocument &line);  // every line from the Hive (remote mode keeps replies)
void ui_set_sleep(uint16_t secs);  // screen sleep after this many idle seconds; 0 = never
bool ui_podium();  // podium mode: lines go to podium_on_hive, not the party game
void ui_open_setup();  // screen and touch orientation (also: after a calibration)
// "orient", "screen turn", "screen mirror", "touch cal", "touch turn",
// "touch mirror", "touch swap", "orient defaults": false if it isn't one.
bool ui_orient_command(const char *cmd);
void ui_print_orientation();
