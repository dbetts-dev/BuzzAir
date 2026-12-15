#include "game.h"

#include "hive_link.h"

Game game;

namespace {
constexpr uint32_t STATUS_EVERY_MS = 4000;
constexpr uint32_t RESULT_MS = 1600;

const uint32_t PALETTE[] = {0xFFD23F, 0x3FA9FF, 0xFF5F5F, 0x3DDC84, 0xBE78FF,
                            0xFF9F1C, 0x00DCDC, 0xFF78C8, 0xAADC3C, 0xF0F0F0};

uint32_t round_t0_us = 0;            // arrival of the round's first press
uint32_t arrival_us[MAX_ID + 1] = {};  // this round
bool any_press = false;
char window_id[8] = "";

void changed() { game.version++; }

void set_phase(Phase p) {
  game.phase = p;
  game.phase_ms = millis();
  changed();
}

void send_doc(JsonDocument &d) {
  char line[512];
  serializeJson(d, line, sizeof(line));
  hive_send(line);
}

void team_color(JsonDocument &d, uint8_t id) {
  uint32_t c = game.p[id].color;
  JsonArray tc = d["teamColor"].to<JsonArray>();
  tc.add((c >> 16) & 0xFF);
  tc.add((c >> 8) & 0xFF);
  tc.add(c & 0xFF);
}

void send_window(const char *state) {
  JsonDocument d;
  d["type"] = "WINDOW_STATE";
  d["timestamp"] = millis();
  JsonObject p = d["payload"].to<JsonObject>();
  p["windowId"] = window_id;
  p["windowState"] = state;
  p["isSteal"] = game.steal;
  p["earlyBuzzPenalty"] = false;
  JsonArray failed = p["failedControllers"].to<JsonArray>();
  for (int i = 1; i <= MAX_ID; i++)
    if (game.locked_out[i]) failed.add(String(i));
  send_doc(d);
}

void send_event(const char *type, uint8_t id) {
  JsonDocument d;
  d["type"] = type;
  d["timestamp"] = millis();
  JsonObject p = d["payload"].to<JsonObject>();
  p["windowId"] = window_id;
  p["controllerId"] = String(id);
  if (!strcmp(type, "BUZZ_ACCEPTED")) p["elapsedMs"] = millis() - game.phase_ms;
  team_color(d, id);
  send_doc(d);
}

void send_reset() {
  JsonDocument d;
  d["type"] = "RESET";
  d["timestamp"] = millis();
  d["payload"].to<JsonObject>();
  send_doc(d);
}

void send_clock(uint32_t ms) {
  char line[96];
  if (ms)
    snprintf(line, sizeof(line),
             "{\"event\":\"CLOCK_START\",\"durationMs\":%lu,\"segment\":\"top\",\"mode\":\"smooth\"}",
             static_cast<unsigned long>(ms));
  else
    snprintf(line, sizeof(line), "{\"event\":\"CLOCK_STOP\"}");
  hive_send(line);
}

// A light show on some controllers (only plays while the game is idle).
void send_show(const char *effect, uint8_t id, uint32_t color, int secs) {
  JsonDocument d;
  d["buzzair"] = "show";
  d["effect"] = effect;
  d["secs"] = secs;
  if (color) {
    char hex[8];
    snprintf(hex, sizeof(hex), "#%06lX", static_cast<unsigned long>(color));
    d["color"] = hex;
  }
  if (id) d["ids"].to<JsonArray>().add(String(id));
  send_doc(d);
}

void open_window() {
  snprintf(window_id, sizeof(window_id), "p%d%c", game.question, game.steal ? 's' : 'a');
  game.order_n = 0;
  game.winner = 0;
  game.time_up = false;
  game.clock_end_ms = 0;
  any_press = false;
  memset(arrival_us, 0, sizeof(arrival_us));
  set_phase(Phase::ARMED);
  send_window("ARMED");
}

void add_to_order(uint8_t id, uint32_t now_us) {
  for (int i = 0; i < game.order_n; i++)
    if (game.order[i].id == id) return;
  if (game.order_n >= static_cast<int>(sizeof(game.order) / sizeof(game.order[0]))) return;
  arrival_us[id] = now_us;
  game.order[game.order_n++] = {id, static_cast<int32_t>(now_us - round_t0_us)};
  changed();
}

void on_press(uint8_t id) {
  uint32_t now_us = micros();
  Player &pl = game.p[id];
  if (!pl.known) {
    pl.known = true;
    changed();
  }
  pl.pressed_ms = millis();
  changed();
  switch (game.phase) {
    case Phase::LOBBY:
      if (!pl.joined) {
        pl.joined = true;
        changed();
      }
      break;
    case Phase::ARMED:
      if (!pl.joined || game.locked_out[id]) break;
      round_t0_us = now_us;
      any_press = true;
      add_to_order(id, now_us);
      game.winner = id;
      send_event("BUZZ_ACCEPTED", id);
      send_window("LOCKED");
      set_phase(Phase::LOCKED);
      if (game.set.answer_secs) {
        game.clock_end_ms = millis() + game.set.answer_secs * 1000UL;
        send_clock(game.set.answer_secs * 1000UL);
      }
      break;
    case Phase::LOCKED:
      if (pl.joined && !game.locked_out[id] && any_press) add_to_order(id, now_us);
      break;
    default:
      break;
  }
}

// The Hive's own gaps for the presses that shared the winner's fairness
// window: far finer than when the lines reached this board.
void on_window(JsonArray presses) {
  if (!game.winner || presses.size() == 0) return;
  if (atoi(presses[0]["id"] | "0") != game.winner) return;
  for (JsonObject pr : presses) {
    int id = atoi(pr["id"] | "0");
    for (int i = 0; i < game.order_n; i++)
      if (game.order[i].id == id) game.order[i].gap_us = pr["delta_us"] | 0;
  }
  changed();
}

void on_status(JsonDocument &d) {
  game.status_ms = millis();
  strlcpy(game.hive_fw, d["fw"] | "", sizeof(game.hive_fw));
  game.hive_channel = d["channel"] | 0;
  for (JsonObject c : d["controllers"].as<JsonArray>()) {
    int id = atoi(c["id"] | "0");
    if (id < 1 || id > MAX_ID) continue;
    Player &pl = game.p[id];
    pl.known = true;
    strlcpy(pl.health, c["health"] | "", sizeof(pl.health));
    pl.rssi = c["rssi"] | 0;
    pl.battery_mv = c["battery_mv"] | 0;
  }
  changed();
}

void finish_answer(bool right) {
  uint8_t id = game.winner;
  int pts = right ? 1 : game.set.wrong_points;
  game.p[id].score += pts;
  game.result_points = pts;
  game.result_right = right;
  send_clock(0);
  send_event(right ? "CORRECT" : "WRONG", id);
  if (!right) game.locked_out[id] = true;
  set_phase(Phase::RESULT);
}

void next_question() {
  game.question++;
  game.steal = false;
  memset(game.locked_out, 0, sizeof(game.locked_out));
  game.order_n = 0;
  game.winner = 0;
  set_phase(Phase::READY);
}
}  // namespace

void game_begin() {
  for (int i = 1; i <= MAX_ID; i++) game.p[i].color = PALETTE[(i - 1) % 10];
  send_reset();
  hive_send("{\"buzzair\":\"status\"}");
  set_phase(Phase::LOBBY);
}

void game_loop() {
  uint32_t now = millis();
  bool busy = game.phase == Phase::ARMED || game.phase == Phase::LOCKED;
  static uint32_t last_ask = 0;
  if (!busy && now - last_ask > STATUS_EVERY_MS) {
    last_ask = now;
    hive_send("{\"buzzair\":\"status\"}");
  }
  if (game.phase == Phase::LOCKED && game.clock_end_ms && !game.time_up &&
      static_cast<int32_t>(now - game.clock_end_ms) >= 0) {
    game.time_up = true;
    changed();
  }
  if (game.phase == Phase::RESULT && now - game.phase_ms > RESULT_MS) {
    if (game.result_right) {
      send_reset();
      send_show("breathe", game.winner, game.p[game.winner].color, 3);
      next_question();
    } else if (game.set.steals && game_eligible() > 0) {
      game.steal = true;
      open_window();
    } else {
      send_reset();
      next_question();
    }
  }
}

void game_on_hive(JsonDocument &d) {
  if (d["controllerId"].is<const char *>()) {
    int id = atoi(d["controllerId"]);
    if (id >= 1 && id <= MAX_ID) on_press(static_cast<uint8_t>(id));
    return;
  }
  if (d["event"] == "CLOCK_EXPIRED") {
    if (game.phase == Phase::LOCKED) {
      game.time_up = true;
      changed();
    }
    return;
  }
  const char *what = d["buzzair"] | "";
  if (!strcmp(what, "status")) on_status(d);
  else if (!strcmp(what, "window")) on_window(d["presses"].as<JsonArray>());
  else if (!strcmp(what, "ready")) {  // the Hive restarted: put it back in step
    if (game.phase == Phase::ARMED) send_window("ARMED");
    if (game.phase == Phase::LOCKED) send_event("BUZZ_ACCEPTED", game.winner);
  }
}

void game_join_all() {
  bool any_out = false;
  for (int i = 1; i <= MAX_ID; i++)
    if (game.p[i].known && !game.p[i].joined && !strcmp(game.p[i].health, "alive")) any_out = true;
  for (int i = 1; i <= MAX_ID; i++)
    if (game.p[i].known) game.p[i].joined = any_out ? (game.p[i].joined || !strcmp(game.p[i].health, "alive")) : false;
  changed();
}

void game_toggle_join(uint8_t id) {
  if (id < 1 || id > MAX_ID) return;
  game.p[id].joined = !game.p[id].joined;
  changed();
}

void game_start() {
  if (game_players() == 0) return;
  if (game.question == 0)  // a new game; otherwise resume with the scores kept
    for (int i = 1; i <= MAX_ID; i++) game.p[i].score = 0;
  next_question();
}

void game_lobby() {
  if (game.phase != Phase::READY && game.phase != Phase::OVER) return;
  set_phase(Phase::LOBBY);
}

void game_resume() {
  if (game.phase == Phase::OVER) set_phase(Phase::READY);
}

void game_arm() {
  if (game.phase != Phase::READY) return;
  game.steal = false;
  open_window();
}

void game_cancel() {
  if (game.phase != Phase::ARMED && game.phase != Phase::LOCKED) return;
  send_clock(0);
  send_reset();
  // The question stays the same: open it again when ready.
  game.steal = false;
  memset(game.locked_out, 0, sizeof(game.locked_out));
  set_phase(Phase::READY);
}

void game_correct() {
  if (game.phase == Phase::LOCKED) finish_answer(true);
}

void game_wrong() {
  if (game.phase == Phase::LOCKED) finish_answer(false);
}

void game_skip() {
  if (game.phase != Phase::LOCKED && game.phase != Phase::ARMED) return;
  send_clock(0);
  send_reset();
  next_question();
}

void game_end() {
  send_clock(0);
  send_reset();
  set_phase(Phase::OVER);
  uint8_t top[1];
  if (game_ranking(top, 1)) send_show("rainbow", 0, 0, 12);
}

void game_new() {
  game.question = 0;
  send_reset();
  hive_send("{\"buzzair\":\"show\",\"effect\":\"stop\"}");
  set_phase(Phase::LOBBY);
}

void game_identify(uint8_t id) {
  if (game.phase == Phase::ARMED || game.phase == Phase::LOCKED) return;
  send_show("count", id, 0, 8);
}

void game_adjust(uint8_t id, int delta) {
  if (id < 1 || id > MAX_ID) return;
  game.p[id].score += delta;
  changed();
}

int game_players() {
  int n = 0;
  for (int i = 1; i <= MAX_ID; i++) n += game.p[i].joined;
  return n;
}

int game_eligible() {
  int n = 0;
  for (int i = 1; i <= MAX_ID; i++) n += game.p[i].joined && !game.locked_out[i];
  return n;
}

int game_ranking(uint8_t *ids, int max) {
  int n = 0;
  uint8_t all[MAX_ID];
  for (int i = 1; i <= MAX_ID; i++)
    if (game.p[i].joined) all[n++] = i;
  // Insertion sort: best score first, then lower number.
  for (int i = 1; i < n; i++) {
    uint8_t v = all[i];
    int j = i - 1;
    while (j >= 0 && game.p[all[j]].score < game.p[v].score) {
      all[j + 1] = all[j];
      j--;
    }
    all[j + 1] = v;
  }
  int k = n < max ? n : max;
  memcpy(ids, all, k);
  return k;
}
