#pragma once

#include "config.h"
#include "strip_look.h"

// The controller's own LED strip (config.h LED_STRIP_*). The strip's power
// goes through a switch on LED_STRIP_POWER_PIN, off whenever it is dark:
// each WS2812B draws up to ~1 mA doing nothing. A strip wired without
// the switch works too, it just keeps that draw.
#ifdef BUZZAIR_LED_STRIP
// Bench check, first thing in setup() after a power-on: with the game
// button (GPIO4) held for LED_STRIP_DEMO_HOLD_MS, steps through the looks,
// one per press, radio off. Does not return once it starts.
void led_strip_demo_check();
void led_strip_begin();
// Show a look; call every loop pass. Writes only when the frame changed.
void led_strip_show(StripLook look, StripPx c = {0, 0, 0});
bool led_strip_lit();
// Reported cell voltage, or BATTERY_MV_NOT_PRESENT: a low cell gets less.
void led_strip_battery(int16_t mv);
// Bench test over USB serial, one command per line:
//   strip test   run the test sequence round and round (10 min at most)
//   strip <n>    hold step n      strip stop   back to the game
//   strip state  counters: writes, failed writes, longest write
// Returns true while a test owns the strip.
bool led_strip_serial_test(bool allowed);
#else
inline void led_strip_demo_check() {}
inline void led_strip_begin() {}
inline void led_strip_show(StripLook, StripPx = {0, 0, 0}) {}
inline bool led_strip_lit() { return false; }
inline void led_strip_battery(int16_t) {}
inline bool led_strip_serial_test(bool) { return false; }
#endif
