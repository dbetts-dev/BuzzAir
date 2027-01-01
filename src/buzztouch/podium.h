#pragma once

// Podium mode: a live view of someone else's game (Brian's server through
// the Pi or the Bridge). The Hive (fw 1.3.0+) sends BuzzTouch a short
// copy of the judge's lines; BuzzTouch only shows them and never judges:
// the Hive refuses game lines from a host that is not in party mode.
#include <Arduino.h>
#include <ArduinoJson.h>

struct PodiumBuzz {
  uint8_t id;
  int32_t gap_us;  // after the first press of the window
};

enum class PodState : uint8_t { WAITING, ARMED, LOCKED };

struct Podium {
  PodState state = PodState::WAITING;
  bool steal = false;
  int question = 0;            // counted from what we saw: each non-steal ARMED
  uint8_t winner = 0;          // BUZZ_ACCEPTED
  uint32_t winner_color = 0;   // the judge's teamColor, 0 = none
  PodiumBuzz order[8];         // the fairness window, fairest first
  int order_n = 0;
  bool out[21] = {};           // locked out this question (failedControllers)
  uint32_t clock_start_ms = 0, clock_ms = 0;  // answer clock, 0 = none
  bool time_up = false;
  uint32_t line_ms = 0;        // last judge line
  uint32_t version = 0;        // bumped on every change worth drawing
};

extern Podium podium;

void podium_reset();                    // entering podium mode: nothing seen yet
void podium_on_hive(JsonDocument &d);   // every line from the Hive while in podium mode
