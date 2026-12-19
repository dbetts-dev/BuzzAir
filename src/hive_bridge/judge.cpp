#include "judge.h"

#include <Arduino.h>

#include <algorithm>
#include <vector>

namespace {

enum class State { WAITING, ARMED, LOCKED };

struct Window {
  bool open = false;
  String id;
  std::vector<String> eligible;    // shrinks as early buzzers are taken out
  bool all = true;                 // opened with nobody listed: everyone
  std::vector<String> locked_out;  // buzzed early with the penalty on
  bool penalty = false;
  bool steal = false;
  State state = State::WAITING;
  uint32_t armed_at = 0;
} win;

SemaphoreHandle_t lock;
void (*send)(JsonDocument &) = nullptr;

const char *state_name() {
  if (!win.open) return "IDLE";
  return win.state == State::WAITING ? "WAITING" : win.state == State::ARMED ? "ARMED" : "LOCKED";
}

void fill_state(JsonObject o) {
  if (win.open)
    o["windowId"] = win.id;
  else
    o["windowId"] = nullptr;
  o["windowState"] = state_name();
}

bool has(const std::vector<String> &list, const String &id) {
  return std::find(list.begin(), list.end(), id) != list.end();
}

// An event whose payload is {windowId, controllerId}.
void about(const char *type, const char *id, const char *reason = nullptr) {
  JsonDocument d;
  d["type"] = type;
  JsonObject p = d["payload"].to<JsonObject>();
  if (win.open)
    p["windowId"] = win.id;
  else
    p["windowId"] = nullptr;
  p["controllerId"] = id;
  if (reason) p["reason"] = reason;
  send(d);
}

void bare(const char *type) {
  JsonDocument d;
  d["type"] = type;
  send(d);
}

void window_state() {
  JsonDocument d;
  d["type"] = "WINDOW_STATE";
  JsonObject p = d["payload"].to<JsonObject>();
  fill_state(p);
  // A listed window sends its list even once early buzzers have emptied it
  // ([] = nobody left); a window for everyone sends none.
  bool listed = win.open && !win.all;
  if (listed) {
    JsonArray a = p["eligibleControllers"].to<JsonArray>();
    for (const String &c : win.eligible) a.add(c);
  }
  if (win.open && !win.locked_out.empty()) {
    JsonArray a = p["lockedOutControllers"].to<JsonArray>();
    for (const String &c : win.locked_out) a.add(c);
  }
  p["isSteal"] = (win.open && win.steal) || (listed && !win.eligible.empty());
  p["earlyBuzzPenalty"] = win.open && win.penalty;
  send(d);
}

void closed() {
  JsonDocument d;
  d["type"] = "WINDOW_CLOSED";
  d["payload"]["windowId"] = win.id;
  send(d);
}

void open_window(const char *id, JsonArrayConst list, bool penalty, bool steal) {
  if (win.open) closed();
  win.open = true;
  win.id = id;
  win.eligible.clear();
  for (JsonVariantConst v : list) win.eligible.push_back(v.as<String>());
  win.all = win.eligible.empty();
  win.locked_out.clear();
  win.penalty = penalty;
  win.steal = steal;
  win.state = State::WAITING;
  window_state();
}

void arm(const char *id) {
  if (!win.open || win.id != id || win.state != State::WAITING) return;
  win.state = State::ARMED;
  win.armed_at = millis();
  bare("READY");
  window_state();
}

void buzz(const char *id) {
  about("BUZZ_RECEIVED", id);
  if (!win.open) return about("BUZZ_REJECTED", id, "DISABLED");
  if (has(win.locked_out, id) || (!win.all && !has(win.eligible, id)))
    return about("BUZZ_REJECTED", id, "INELIGIBLE");
  if (win.state == State::WAITING) {
    if (!win.penalty) return about("BUZZ_REJECTED", id, "NOT_ARMED");
    win.locked_out.push_back(id);
    if (!win.all) win.eligible.erase(std::find(win.eligible.begin(), win.eligible.end(), String(id)));
    about("BUZZ_EARLY", id);
    return window_state();
  }
  if (win.state == State::LOCKED) return about("BUZZ_REJECTED", id, "LOCKED");
  uint32_t elapsed = millis() - win.armed_at;
  win.state = State::LOCKED;
  JsonDocument d;
  d["type"] = "BUZZ_ACCEPTED";
  d["payload"]["windowId"] = win.id;
  d["payload"]["controllerId"] = id;
  d["payload"]["elapsedMs"] = elapsed;
  send(d);
  window_state();
}

}  // namespace

void judge_begin(void (*emit)(JsonDocument &event)) {
  send = emit;
  lock = xSemaphoreCreateMutex();
}

void judge_buzz(const char *controller_id) {
  xSemaphoreTake(lock, portMAX_DELAY);
  buzz(controller_id);
  xSemaphoreGive(lock);
}

bool judge_command(const char *cmd, JsonVariantConst body) {
  const char *id = body["windowId"] | "";
  bool known = true;
  xSemaphoreTake(lock, portMAX_DELAY);
  if (!strcmp(cmd, "open-window")) {
    open_window(id, body["eligibleControllers"], body["earlyBuzzPenalty"] | false,
                body["isSteal"] | false);
  } else if (!strcmp(cmd, "arm-window")) {
    arm(id);
  } else if (!strcmp(cmd, "close-window")) {
    if (win.open && win.id == id) {
      closed();
      win.open = false;
      window_state();
    }
  } else if (!strcmp(cmd, "reset")) {
    if (win.open) {
      closed();
      win.open = false;
    }
    bare("RESET");
    window_state();
  } else if (!strcmp(cmd, "arm")) {  // the legacy catch-all
    open_window("legacy-arm", JsonArrayConst(), false, false);
    arm("legacy-arm");
  } else if (!strcmp(cmd, "simulate")) {
    buzz(body["controllerId"] | "");
  } else {
    known = false;
  }
  xSemaphoreGive(lock);
  return known;
}

bool judge_window_open() { return win.open; }

void judge_state(JsonObject out) {
  xSemaphoreTake(lock, portMAX_DELAY);
  fill_state(out);
  xSemaphoreGive(lock);
}
