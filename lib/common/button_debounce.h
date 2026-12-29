#pragma once
#include <stdint.h>

// Button debounce fed from an interrupt on both edges (fw 1.9.17).
// A press is the first edge after the button has been up and quiet for
// DEBOUNCE_US, so it is stamped at once and nothing the contact does
// while it closes, is held, or opens can count again, however busy
// loop() is. The level read just after an edge can be the wrong one (the
// contact still bouncing: #52, Dec 29), so the first edge counts
// whatever the level reads, and settle() puts a wrong last level right.
struct ButtonDebounce {
  volatile bool up = true;
  volatile uint32_t edge_us = 0;

  // Every edge. True if it starts a press.
  __attribute__((always_inline)) bool edge(uint32_t now, bool level_up, uint32_t quiet_us) {
    const bool press = up && now - edge_us >= quiet_us;
    up = level_up;
    edge_us = now;
    return press;
  }

  // From loop(), interrupts off. Two passes in a row, because on one pass
  // the interrupt of a new press can still be waiting to run.
  void settle(uint32_t now, bool level_up, uint32_t quiet_us) {
    if (level_up == up || now - edge_us < quiet_us) {
      odd_ = 0;
    } else if (++odd_ >= 2) {
      up = level_up;
      odd_ = 0;
    }
  }

 private:
  uint8_t odd_ = 0;
};
