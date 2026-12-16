#pragma once

// Party mode: the screen is the judge and the scorekeeper. It sends the
// Hive the same judge lines Brian's server does (WINDOW_STATE,
// BUZZ_ACCEPTED, RESET, CLOCK_START/STOP), so controllers and BuzzLight
// light up exactly as in a real show, and takes the Hive's
// {"controllerId"} lines, which already arrive fairest first.
#include <Arduino.h>
#include <ArduinoJson.h>

constexpr int MAX_ID = 20;  // the Hive numbers controllers 1-20

enum class Phase : uint8_t {
  LOBBY,   // players join by pressing
  READY,   // between questions
  ARMED,   // buzzers open
  LOCKED,  // someone is in; host judges
  RESULT,  // brief right/wrong flash
  OVER,    // final scores
};

struct Player {
  bool known = false;   // the Hive has this number, or it pressed
  bool joined = false;  // in the game
  int score = 0;
  uint32_t color = 0;   // 0xRRGGBB
  // From the Hive's status.
  char health[8] = "";  // alive / stale / offline / unknown
  int rssi = 0;
  int battery_mv = 0;   // 0 = not reported
  uint32_t pressed_ms = 0;  // last press, for a flash on screen
};

struct Buzz {
  uint8_t id;
  int32_t gap_us;  // after the first press of the round
};

struct Settings {
  uint8_t answer_secs = 10;  // clock after a buzz; 0 = none
  bool steals = true;        // after a wrong answer, reopen for the rest
  int8_t wrong_points = 0;   // 0 or -1
};

struct Game {
  Phase phase = Phase::LOBBY;
  Player p[MAX_ID + 1];  // by number, 0 unused
  Settings set;
  int question = 0;
  bool steal = false;            // this window reopened after a wrong answer
  bool locked_out[MAX_ID + 1] = {};
  Buzz order[8];
  int order_n = 0;
  uint8_t winner = 0;
  uint32_t phase_ms = 0;         // when the phase began
  uint32_t clock_end_ms = 0;     // answer clock, 0 = none
  bool time_up = false;
  int result_points = 0;         // shown in RESULT
  bool result_right = false;
  // Hive.
  char hive_fw[12] = "";
  int hive_channel = 0;
  uint32_t status_ms = 0;
  // Bumped on every change the screen should redraw for.
  uint32_t version = 0;
};

extern Game game;

void game_begin();
void game_loop();
void game_on_hive(JsonDocument &line);

// Host actions (from the touch screen).
void game_join_all();
void game_toggle_join(uint8_t id);
void game_start();   // from the lobby: new game, or resume
void game_lobby();   // back to the lobby, scores kept
void game_resume();  // from the final scores, keep playing
void game_arm();
void game_cancel();
void game_correct();
void game_wrong();
void game_skip();
void game_end();
void game_new();
void game_identify(uint8_t id);
void game_adjust(uint8_t id, int delta);

int game_players();         // joined
int game_eligible();        // joined and not locked out this question
int game_ranking(uint8_t *ids, int max);  // joined, best score first
