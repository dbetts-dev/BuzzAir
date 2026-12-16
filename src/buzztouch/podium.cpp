#include "podium.h"

Podium podium;

namespace {
void changed() { podium.version++; }

int id_of(JsonVariant v) {
  if (v.is<const char *>()) return atoi(v.as<const char *>());
  return v | 0;
}

uint32_t color_of(JsonVariant tc) {
  if (!tc.is<JsonArray>() || tc.size() < 3) return 0;
  return (uint32_t)(tc[0] | 0) << 16 | (uint32_t)(tc[1] | 0) << 8 | (uint32_t)(tc[2] | 0);
}

void add_press(uint8_t id, int32_t gap_us) {
  for (int i = 0; i < podium.order_n; i++)
    if (podium.order[i].id == id) return;
  if (podium.order_n < 8) podium.order[podium.order_n++] = {id, gap_us};
}
}  // namespace

void podium_reset() {
  podium = Podium();
  changed();
}

void podium_on_hive(JsonDocument &d) {
  // A press: the Hive's own line, fairest first.
  if (d["controllerId"].is<const char *>()) {
    int id = id_of(d["controllerId"]);
    if (id >= 1 && id <= 20 && podium.state == PodState::ARMED && !podium.out[id]) {
      add_press(id, podium.order_n ? -1 : 0);
      changed();
    }
    return;
  }
  // The fairness window, with the real gaps (the first window of a question).
  if (!strcmp(d["buzzair"] | "", "window")) {
    if (podium.state == PodState::WAITING) return;
    for (JsonObject p : d["presses"].as<JsonArray>()) {
      int id = id_of(p["id"]);
      if (id < 1 || id > 20) continue;
      int32_t gap = p["delta_us"] | 0;
      bool found = false;
      for (int i = 0; i < podium.order_n; i++)
        if (podium.order[i].id == id) podium.order[i].gap_us = gap, found = true;
      if (!found) add_press(id, gap);
    }
    changed();
    return;
  }
  if (d["event"] == "CLOCK_EXPIRED") {
    podium.time_up = true;
    changed();
    return;
  }
  const char *type = d["type"] | (d["event"] | "");
  JsonVariant pl = d["payload"];
  if (!*type) return;
  podium.line_ms = millis();
  if (!strcmp(type, "WINDOW_STATE")) {
    const char *ws = pl["windowState"] | "";
    if (!strcmp(ws, "ARMED")) {
      bool steal = pl["isSteal"] | false;
      if (!steal) {
        podium.question++;
        memset(podium.out, 0, sizeof(podium.out));
      }
      for (JsonVariant f : pl["failedControllers"].as<JsonArray>()) {
        int id = id_of(f);
        if (id >= 1 && id <= 20) podium.out[id] = true;
      }
      podium.state = PodState::ARMED;
      podium.steal = steal;
      podium.winner = 0;
      podium.winner_color = 0;
      podium.order_n = 0;
      podium.clock_ms = 0;
      podium.time_up = false;
    } else if (!strcmp(ws, "LOCKED")) {
      podium.state = PodState::LOCKED;
    } else {  // IDLE and anything else: between questions
      podium.state = PodState::WAITING;
    }
  } else if (!strcmp(type, "BUZZ_ACCEPTED")) {
    int id = id_of(pl["controllerId"]);
    if (id >= 1 && id <= 20) {
      podium.winner = id;
      podium.winner_color = color_of(d["teamColor"]);
      podium.state = PodState::LOCKED;
      add_press(id, 0);
    }
  } else if (!strcmp(type, "RESET")) {
    podium.state = PodState::WAITING;
    podium.winner = 0;
    podium.order_n = 0;
    podium.clock_ms = 0;
    podium.time_up = false;
  } else if (!strcmp(type, "CLOCK_START")) {
    podium.clock_ms = pl["durationMs"] | (d["durationMs"] | 0);
    podium.clock_start_ms = millis();
    podium.time_up = false;
  } else if (!strcmp(type, "CLOCK_STOP")) {
    podium.clock_ms = 0;
  } else {
    return;
  }
  changed();
}
