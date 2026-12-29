#pragma once
#include <stdint.h>

// Button debounce fed from an interrupt on both edges (fw 1.9.19).
// A press counts at its first edge, stamped at once however busy loop()
// is, unless one of these says it is the same press as before:
//   quiet_us   the contact is still bouncing
//   repeat_us  a light press, where the contact opened for tens of
//              milliseconds and closed again (#52, Dec 29: closed 64 ms,
//              open 53 ms, closed 68 ms). Runs from the last counted press.
//   gap_us     the same in a long hold (closed for hold_us or more). Only
//              once: the next press then counts, so that someone hammering
//              the button is never locked out.
// The level read just after an edge can be the wrong one, so the first
// edge counts whatever the level reads, and settle() puts a wrong last
// level right.
struct DebounceTimes {
  uint32_t quiet_us, repeat_us, gap_us, hold_us;
};

struct ButtonDebounce {
  volatile bool up = true;
  volatile bool ready = true;    // settle() saw every time pass, so a long
                                 // idle can't wrap micros() into a lost press
  volatile bool skipped = false;  // the last closure was taken for a long hold
  volatile uint32_t edge_us = 0;
  volatile uint32_t press_us = 0;  // last counted press
  volatile uint32_t close_us = 0;  // start of the last closure, counted or not
  volatile uint32_t held_us = 0;   // how long that one lasted

  // Every edge. True if it starts a press.
  __attribute__((always_inline)) bool edge(uint32_t now, bool level_up, const DebounceTimes &t) {
    const uint32_t quiet = now - edge_us;
    bool press = false;
    if (up && (ready || quiet >= t.quiet_us)) {  // a closure, not a bounce
      if (ready) {
        press = true;
      } else if (now - press_us >= t.repeat_us) {
        press = skipped || quiet >= t.gap_us || held_us < t.hold_us;
        skipped = !press;
      }
      close_us = now;
      if (press) {
        press_us = now;
        skipped = false;
      }
    }
    if (level_up) held_us = now - close_us;
    up = level_up;
    ready = false;
    edge_us = now;
    return press;
  }

  // A press found by other means (it woke the chip).
  void pressed(uint32_t now) {
    up = false;
    ready = false;
    skipped = false;
    edge_us = press_us = close_us = now;
  }

  // From loop(), interrupts off. Two passes in a row, because on one pass
  // the interrupt of a new press can still be waiting to run.
  void settle(uint32_t now, bool level_up, const DebounceTimes &t) {
    if (ready && level_up) return;
    const uint32_t quiet = now - edge_us;
    if (level_up == up || quiet < t.quiet_us) {
      odd_ = 0;
    } else if (++odd_ >= 2) {
      up = level_up;
      if (up) held_us = edge_us - close_us;
      odd_ = 0;
    }
    if (up && quiet >= t.gap_us && now - press_us >= t.repeat_us) ready = true;
  }

 private:
  uint8_t odd_ = 0;
};
