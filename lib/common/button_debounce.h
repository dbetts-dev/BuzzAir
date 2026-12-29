#pragma once
#include <stdint.h>

// Button debounce fed from an interrupt on both edges (fw 1.9.18).
// A press is the first edge after the button has been up and quiet for
// quiet_us, at least repeat_us after the last press that counted. It is
// stamped at once, however busy loop() is.
// quiet_us covers the contact bouncing. repeat_us covers a light press
// on a small button, where the contact opens for tens of milliseconds
// and closes again (#52, Dec 29: closed 64 ms, open 53 ms, closed 68 ms).
// repeat_us runs from the last counted press, not the last edge, so
// someone tapping fast still counts.
// The level read just after an edge can be the wrong one, so the first
// edge counts whatever the level reads, and settle() puts a wrong last
// level right.
struct ButtonDebounce {
  volatile bool up = true;
  volatile bool ready = true;  // settle() saw both times pass, so a long
                               // idle can't wrap micros() into a lost press
  volatile uint32_t edge_us = 0;
  volatile uint32_t press_us = 0;

  // Every edge. True if it starts a press.
  __attribute__((always_inline)) bool edge(uint32_t now, bool level_up, uint32_t quiet_us,
                                           uint32_t repeat_us) {
    const bool press =
        up && (ready || (now - edge_us >= quiet_us && now - press_us >= repeat_us));
    up = level_up;
    ready = false;
    edge_us = now;
    if (press) press_us = now;
    return press;
  }

  // A press found by other means (it woke the chip).
  void pressed(uint32_t now) {
    up = false;
    ready = false;
    edge_us = press_us = now;
  }

  // From loop(), interrupts off. Two passes in a row, because on one pass
  // the interrupt of a new press can still be waiting to run.
  void settle(uint32_t now, bool level_up, uint32_t quiet_us, uint32_t repeat_us) {
    if (ready && level_up) return;
    const bool quiet = now - edge_us >= quiet_us;
    if (level_up == up || !quiet) {
      odd_ = 0;
    } else if (++odd_ >= 2) {
      up = level_up;
      odd_ = 0;
    }
    if (up && quiet && now - press_us >= repeat_us) ready = true;
  }

 private:
  uint8_t odd_ = 0;
};
