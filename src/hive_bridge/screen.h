#pragma once

#include <Arduino.h>

// The bridge's screen: the 1.3" OLED on the S3 Feather, or the built-in
// color TFT on the S2 TFT Feather (-D HIVE_BRIDGE_TFT).
bool screen_begin();  // false if the panel doesn't answer
void screen_lines(const String &l1, const String &l2, const String &l3,
                  const String &l4);
