// What the meter keeps for its own web console (fw 3.0): the recent
// lines, marks, the last comment lines and commands from the web page.
// Filled by loop() in main.cpp, read by the web task in meter_net.cpp.
#pragma once
#include <Arduino.h>

#define METER_FW "3.1.0"

struct MeterRec {
  float t, ma, peak, mn, v, mah, mwh;
  float ma2, peak2, mn2, v2, mah2, mwh2;  // channel B (0x41); NAN without it
};

void store_begin();                       // allocates the history
uint32_t store_capacity();
void store_add(const MeterRec &r);
void store_clear(bool has_b);             // on reset: new epoch
void store_note_b();                      // channel B appeared
bool store_has_b();                       // channel B seen since the reset
uint32_t store_epoch();
// Index range held now: [first, end). Indexes count up from the last clear.
void store_range(uint32_t *first, uint32_t *end);
// Copies up to max records starting at index from (must be >= first).
uint32_t store_copy(uint32_t from, MeterRec *out, uint32_t max);

struct MeterMark {
  float t;
  char label[28];
};
float store_mark(const char *label);      // at the latest line's time
uint32_t store_marks(MeterMark *out, uint32_t max);

// "# ..." comment lines: printed to USB and kept for the page's log.
void meter_note(const char *fmt, ...);
uint32_t store_log(String *out, float *t, uint32_t max);

void store_queue_cmd(char c);              // from the web task
bool store_take_cmd(char *c);              // in loop()

float meter_now_s();                      // meter time, as in t_s
