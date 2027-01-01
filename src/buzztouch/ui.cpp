#include "ui.h"

#include <Preferences.h>

#include "board.h"
#include "game.h"
#include "hive_link.h"
#include "logo_png.h"
#include "podium.h"

namespace {
Screen tft;
Preferences prefs;

// --- Look ---------------------------------------------------------------
constexpr uint32_t BG = 0x0B0E13, BAR = 0x11151C, CARD = 0x1C2430, EDGE = 0x2E3B4E;
constexpr uint32_t TEXT = 0xE8EDF4, DIM = 0x8A97AB, FAINT = 0x5D6B80;
constexpr uint32_t HONEY = 0xFFD23F, GO = 0x2BB673, STOP = 0xE5484D, SKY = 0x3FA9FF;
constexpr uint32_t AMBER = 0xFF9F1C;
constexpr uint32_t INK = 0x101318, HONEY_INK = 0x6B5410;  // text on honey

const lgfx::IFont *F_S = &fonts::FreeSansBold9pt7b;
const lgfx::IFont *F_M = &fonts::FreeSansBold12pt7b;
const lgfx::IFont *F_L = &fonts::FreeSansBold18pt7b;
const lgfx::IFont *F_XL = &fonts::FreeSansBold24pt7b;
const lgfx::IFont *F_NUM = &fonts::Font8;  // 75 px digits
const lgfx::IFont *F_XL_IT = &fonts::FreeSansBoldOblique24pt7b;  // the "Air" of BuzzAir

constexpr int TOP = 30;        // top bar height
constexpr int BTN_H = 48;
int BTN_Y = 266;               // the bottom row of buttons: H - 54
bool portrait() { return H > W; }

uint32_t dim(uint32_t c, int pct) {
  uint32_t r = ((c >> 16) & 0xFF) * pct / 100, g = ((c >> 8) & 0xFF) * pct / 100,
           b = (c & 0xFF) * pct / 100;
  return (r << 16) | (g << 8) | b;
}

// Dark or light text, whichever reads on `bg`.
uint32_t ink(uint32_t bg) {
  uint32_t r = (bg >> 16) & 0xFF, g = (bg >> 8) & 0xFF, b = bg & 0xFF;
  return (r * 299 + g * 587 + b * 114) / 1000 > 150 ? 0x101318 : 0xFFFFFF;
}

// --- Buttons --------------------------------------------------------------
enum Act : uint8_t {
  A_NONE, A_JOIN_ALL, A_CLOCK, A_STEALS, A_WRONG_PTS, A_START, A_TILE, A_ARM, A_CANCEL,
  A_SKIP, A_CORRECT, A_WRONG, A_END, A_LOBBY, A_NEW, A_RESUME, A_ROW, A_PLUS, A_MINUS,
  A_BLINK, A_CLOSE,
  // Setup screen: screen and touch orientation, each on its own.
  A_SCR_TURN, A_SCR_MIRROR, A_T_CAL, A_T_PAD, A_SET_RESET, A_SET_DONE, A_SLEEP,
  // Home screen.
  A_PARTY, A_SETUP, A_SOON, A_PODIUM,
  // Remote mode.
  A_REMOTE, A_R_TAB, A_R_BLINK, A_R_BLINK_ALL, A_R_SHOW, A_R_STOP, A_R_STRIP, A_R_SECS,
};
struct Btn {
  int16_t x, y, w, h;
  Act act;
  uint8_t arg;
};
Btn btns[32];
int nbtn = 0;

void add_btn(int x, int y, int w, int h, Act a, uint8_t arg = 0) {
  if (nbtn < 32) btns[nbtn++] = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, a, arg};
}

void button(int x, int y, int w, int h, const char *label, uint32_t bg, Act a,
            uint8_t arg = 0, const lgfx::IFont *f = nullptr) {
  tft.fillRoundRect(x, y, w, h, 10, bg);
  tft.setFont(f ? f : F_M);
  tft.setTextDatum(middle_center);
  tft.setTextColor(ink(bg));
  tft.drawString(label, x + w / 2, y + h / 2 + 1);
  add_btn(x, y, w, h, a, arg);
}

// --- Shapes -----------------------------------------------------------------
void hexagon(int cx, int cy, int r, uint32_t c) {
  int hx = r * 866 / 1000;  // pointy top
  int x[6] = {cx, cx + hx, cx + hx, cx, cx - hx, cx - hx};
  int y[6] = {cy - r, cy - r / 2, cy + r / 2, cy + r, cy + r / 2, cy - r / 2};
  for (int i = 0; i < 6; i++) tft.fillTriangle(cx, cy, x[i], y[i], x[(i + 1) % 6], y[(i + 1) % 6], c);
}

// --- State the screen remembers ------------------------------------------
Phase shown = Phase::OVER;
bool first = true;
bool home = true;     // the home screen (logo and modes) instead of a game
bool remote = false;  // remote mode: controllers, LED shows, the Hive
bool on_podium = false;  // podium mode: a live view of the real game
// Screen sleep after this many idle seconds (0 = never); see sleep_loop().
constexpr uint16_t SLEEP_OPTS[] = {60, 120, 300, 600, 0};
uint16_t sleep_secs = 120;
const char *sleep_label() {
  static char b[20];
  if (!sleep_secs) return "Sleep: never";
  snprintf(b, sizeof(b), "Sleep: %d min", sleep_secs / 60);
  return b;
}

uint32_t seen_version = 0;
uint8_t modal_id = 0;  // score editor open for this player
float battery_v = 0;
uint32_t sig_tile[MAX_ID + 1];
uint32_t sig_row[8];
uint32_t sig_top = 0, sig_bottom = 0;
int tile_count = -1;
uint8_t tile_ids[MAX_ID];
int spin_angle = 0;
int last_secs = -1;
int last_clock_deg = -1;

uint32_t mix(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }

// Home is a tap on the top bar's left end, between questions only.
bool home_reachable() {
  return game.phase == Phase::LOBBY || game.phase == Phase::READY || game.phase == Phase::OVER;
}

// --- Home: logo, BuzzAir, the modes ------------------------------------------
// "Buzz" upright and "Air" in italic, centred on cx.
void wordmark(int cx, int cy) {
  tft.setTextDatum(middle_left);
  tft.setFont(F_XL);
  int wb = tft.textWidth("Buzz");
  tft.setFont(F_XL_IT);
  int wa = tft.textWidth("Air");
  int x = cx - (wb + wa) / 2;
  tft.setFont(F_XL);
  tft.setTextColor(TEXT);
  tft.drawString("Buzz", x, cy);
  tft.setFont(F_XL_IT);
  tft.setTextColor(SKY);
  tft.drawString("Air", x + wb, cy);
}

void logo(int x, int y) { tft.drawPng(LOGO_PNG, sizeof(LOGO_PNG), x, y); }

int home_status_y() { return H - 14; }
uint32_t sig_home = 0;

void home_status(bool force) {
  bool hive = hive_heard();
  char b[64];
  int n = snprintf(b, sizeof(b), "BuzzTouch " BUZZTOUCH_FW "   |   ");
  if (hive_updating()) snprintf(b + n, sizeof(b) - n, "Updating firmware...");
  else if (hive) snprintf(b + n, sizeof(b) - n, "Hive ch %d", game.hive_channel);
  else snprintf(b + n, sizeof(b) - n, "Looking for the Hive");
  if (battery_v > 0.5f) snprintf(b + strlen(b), sizeof(b) - strlen(b), "   |   %.2fV", battery_v);
  uint32_t s = 1;
  for (const char *p = b; *p; p++) s = mix(s, *p);
  if (!force && s == sig_home) return;
  sig_home = s;
  int cx = W / 2, y = home_status_y();
  tft.fillRect(0, y - 10, W, 20, BG);
  tft.setFont(&fonts::Font2);
  tft.setTextDatum(middle_center);
  tft.setTextColor(hive ? DIM : AMBER);
  tft.drawString(b, cx, y);
}

void home_draw() {
  nbtn = 0;
  tft.fillScreen(BG);
  int lx, ly, wy;  // logo, wordmark
  int bx, by, bw;  // the mode buttons
  if (portrait()) {
    lx = (W - LOGO_W) / 2, ly = 18, wy = ly + LOGO_H + 30;
    bx = 10, by = wy + 34, bw = W - 20;
  } else {
    lx = 131 - LOGO_W / 2, ly = 18, wy = ly + LOGO_H + 36;
    bx = 268, by = 18, bw = W - bx - 12;
  }
  logo(lx, ly);
  wordmark(portrait() ? W / 2 : 131, wy);
  int gap = 10, hp = 72, hs = 50;
  tft.fillRoundRect(bx, by, bw, hp, 12, HONEY);
  tft.setTextDatum(middle_center);
  tft.setFont(F_L);
  tft.setTextColor(INK);
  tft.drawString("Party", bx + bw / 2, by + 28);
  tft.setFont(F_S);
  tft.setTextColor(HONEY_INK);
  tft.drawString(game.question ? "back to your game" : "buzz-in quiz", bx + bw / 2, by + 55);
  add_btn(bx, by, bw, hp, A_PARTY);
  by += hp + gap;
  if (portrait()) {  // Podium and Remote side by side
    int hw = (bw - gap) / 2;
    button(bx, by, hw, hs, "Remote", SKY, A_REMOTE, 0, F_S);
    button(bx + hw + gap, by, hw, hs, "Podium", GO, A_PODIUM, 0, F_S);
    by += hs + gap;
  } else {
    button(bx, by, bw, hs, "Remote", SKY, A_REMOTE, 0, F_S);
    by += hs + gap;
    button(bx, by, bw, hs, "Podium", GO, A_PODIUM, 0, F_S);
    by += hs + gap;
  }
  button(bx, by, bw, hs, "Screen and touch", EDGE, A_SETUP, 0, F_S);
  home_status(true);
}

// --- Top bar ------------------------------------------------------------------
void top_bar(bool force) {
  bool hive = hive_heard();
  char mid[40] = "";
  switch (game.phase) {
    case Phase::LOBBY: snprintf(mid, sizeof(mid), "%d player%s", game_players(), game_players() == 1 ? "" : "s"); break;
    case Phase::OVER: strcpy(mid, "Final scores"); break;
    default:
      if (game.phase == Phase::LOCKED && game.time_up) strcpy(mid, "TIME!");
      else snprintf(mid, sizeof(mid), "Question %d", game.question);
  }
  if (hive_updating()) strcpy(mid, "Updating firmware...");
  uint32_t s = mix(mix(mix(hive, game.hive_channel), (uint32_t)(battery_v * 20)), home_reachable());
  for (const char *p = mid; *p; p++) s = mix(s, *p);
  if (!force && s == sig_top) return;
  sig_top = s;
  tft.fillRect(0, 0, W, TOP, BAR);
  hexagon(14, 15, 9, HONEY);
  tft.setFont(F_S);
  tft.setTextDatum(middle_left);
  tft.setTextColor(game.time_up && game.phase == Phase::LOCKED ? STOP : HONEY);
  if (portrait()) {  // no room for the name: the game state goes beside the hexagon
    tft.drawString(mid, 30, 15);
  } else {
    tft.setTextColor(TEXT);
    tft.drawString(home_reachable() ? "< Home" : "BuzzAir Party", 30, 15);
    tft.setTextDatum(middle_center);
    tft.setTextColor(game.time_up && game.phase == Phase::LOCKED ? STOP : HONEY);
    tft.drawString(mid, W / 2, 15);
  }
  tft.setFont(F_S);
  char right[32];
  if (hive) snprintf(right, sizeof(right), "Hive ch %d", game.hive_channel);
  else strcpy(right, "No Hive");
  tft.setTextDatum(middle_right);
  tft.setTextColor(hive ? TEXT : STOP);
  int bx = W - 10;
  if (battery_v > 0.5f) {
    char b[10];
    snprintf(b, sizeof(b), "%.2fV", battery_v);
    tft.setTextColor(battery_v < 3.5f ? AMBER : DIM);
    tft.drawString(b, bx, 15);
    bx -= tft.textWidth(b) + 12;
    tft.setTextColor(hive ? TEXT : STOP);
  }
  tft.drawString(right, bx, 15);
  tft.fillCircle(bx - tft.textWidth(right) - 9, 15, 4, hive ? GO : STOP);
}

// --- Lobby ------------------------------------------------------------------
const char *clock_label() {
  static char b[16];
  if (game.set.answer_secs) snprintf(b, sizeof(b), "Clock %ds", game.set.answer_secs);
  else strcpy(b, "No clock");
  return b;
}

// Where the lobby's buttons start: one row in landscape, three in portrait.
int lobby_bottom_top() { return portrait() ? BTN_Y - 108 : BTN_Y; }

void lobby_bottom(bool force) {
  uint32_t s = mix(mix(mix(game.set.answer_secs, game.set.steals), game.set.wrong_points + 9),
                   game_players() * 2 + (game.question > 0));
  if (!force && s == sig_bottom) return;
  sig_bottom = s;
  nbtn = 0;  // the lobby's tiles are added back below
  bool can = game_players() > 0;
  const char *steals = game.set.steals ? "Steals on" : "No steals";
  const char *wrong = game.set.wrong_points ? "Wrong -1" : "Wrong 0";
  if (portrait()) {  // settings two by two above a wide Start
    int y0 = lobby_bottom_top(), w = (W - 18) / 2, x2 = 12 + w;
    tft.fillRect(0, y0 - 4, W, H - y0 + 4, BG);
    button(6, y0, w, BTN_H, "All in", CARD, A_JOIN_ALL, 0, F_S);
    button(x2, y0, w, BTN_H, clock_label(), CARD, A_CLOCK, 0, F_S);
    button(6, y0 + 54, w, BTN_H, steals, CARD, A_STEALS, 0, F_S);
    button(x2, y0 + 54, w, BTN_H, wrong, CARD, A_WRONG_PTS, 0, F_S);
    button(6, BTN_Y, W - 12, BTN_H, game.question ? "Resume" : "Start", can ? HONEY : EDGE, A_START);
  } else {
    tft.fillRect(0, BTN_Y - 4, W, H - BTN_Y + 4, BG);
    int w = 88, gap = 6, x = 6;
    button(x, BTN_Y, w, BTN_H, "All in", CARD, A_JOIN_ALL, 0, F_S); x += w + gap;
    button(x, BTN_Y, w, BTN_H, clock_label(), CARD, A_CLOCK, 0, F_S); x += w + gap;
    button(x, BTN_Y, w, BTN_H, steals, CARD, A_STEALS, 0, F_S); x += w + gap;
    button(x, BTN_Y, w, BTN_H, wrong, CARD, A_WRONG_PTS, 0, F_S); x += w + gap;
    button(x, BTN_Y, W - x - 6, BTN_H, game.question ? "Resume" : "Start", can ? HONEY : EDGE, A_START);
  }
  tile_count = -1;  // buttons were reset: re-add the tiles too
}

void tile_rect(int i, int n, int &x, int &y, int &w, int &h) {
  int cols = 5, rows = n <= 10 ? 2 : 4;
  if (portrait()) {
    cols = n <= 9 ? 3 : 4;
    rows = max(3, (n + cols - 1) / cols);
  }
  int gx = 8, gy = 8, top = 62, bottom = lobby_bottom_top() - 10;
  w = (W - 12 - gx * (cols - 1)) / cols;
  h = (bottom - top - gy * (rows - 1)) / rows;
  x = 6 + (i % cols) * (w + gx);
  y = top + (i / cols) * (h + gy);
}

void draw_tile(int i, int n) {
  uint8_t id = tile_ids[i];
  const Player &p = game.p[id];
  int x, y, w, h;
  tile_rect(i, n, x, y, w, h);
  bool flash = p.pressed_ms && millis() - p.pressed_ms < 600;
  bool alive = !strcmp(p.health, "alive");
  uint32_t bg = p.joined ? p.color : CARD;
  tft.fillRoundRect(x, y, w, h, 10, flash ? 0xFFFFFF : bg);
  if (!flash) tft.drawRoundRect(x, y, w, h, 10, p.joined ? p.color : EDGE);
  uint32_t fg = ink(flash ? 0xFFFFFF : bg);
  tft.setFont(h > 60 ? F_XL : F_L);
  tft.setTextDatum(middle_center);
  tft.setTextColor(p.joined || flash ? fg : (alive ? TEXT : FAINT));
  char num[4];
  snprintf(num, sizeof(num), "%d", id);
  tft.drawString(num, x + w / 2, y + h / 2 - (h > 60 ? 8 : 0));
  tft.fillCircle(x + w - 10, y + 10, 4, alive ? GO : (p.health[0] ? AMBER : FAINT));
  if (h > 60) {
    tft.setFont(&fonts::Font2);
    char sub[20];
    if (!p.health[0]) strcpy(sub, "pressed");
    else if (!alive) strlcpy(sub, p.health, sizeof(sub));
    else if (p.battery_mv) snprintf(sub, sizeof(sub), "%d  %.1fV", p.rssi, p.battery_mv / 1000.0f);
    else snprintf(sub, sizeof(sub), "%d dBm", p.rssi);
    tft.setTextColor(p.joined || flash ? fg : DIM);
    tft.drawString(sub, x + w / 2, y + h - 16);
  }
}

void lobby_draw(bool force) {
  if (force) {
    tft.fillRect(0, TOP, W, lobby_bottom_top() - 4 - TOP, BG);
    tft.setFont(F_M);
    tft.setTextDatum(middle_center);
    tft.setTextColor(TEXT);
    tft.drawString("Press your buzzer to join", W / 2, TOP + 16);
  }
  lobby_bottom(force);
  int n = 0;
  for (int i = 1; i <= MAX_ID; i++)
    if (game.p[i].known) tile_ids[n++] = i;
  if (n != tile_count) {
    tile_count = n;
    tft.fillRect(0, 56, W, lobby_bottom_top() - 4 - 56, BG);
    for (int i = 0; i <= MAX_ID; i++) sig_tile[i] = 0;
    nbtn = 5;  // keep the bottom row
    for (int i = 0; i < n; i++) {
      int x, y, w, h;
      tile_rect(i, n, x, y, w, h);
      add_btn(x, y, w, h, A_TILE, tile_ids[i]);
    }
    if (!n) {
      tft.setFont(F_S);
      tft.setTextColor(DIM);
      tft.setTextDatum(middle_center);
      tft.drawString(hive_heard() ? "Waiting for the controller list..."
                                  : "Looking for the Hive's beacon...",
                     W / 2, (56 + lobby_bottom_top()) / 2);
    }
  }
  for (int i = 0; i < n; i++) {
    const Player &p = game.p[tile_ids[i]];
    uint32_t s = mix(mix(mix(p.joined, p.rssi + 200), p.battery_mv / 50),
                     (p.pressed_ms && millis() - p.pressed_ms < 600) + 7);
    for (const char *c = p.health; *c; c++) s = mix(s, *c);
    s |= 1;
    if (s != sig_tile[i]) {
      sig_tile[i] = s;
      draw_tile(i, n);
    }
  }
}

// --- Scoreboard (ready, over) --------------------------------------------------
void scoreboard(int x, int y, int w, int rows, bool force) {
  uint8_t ids[8];
  int n = game_ranking(ids, rows);
  int best = 1;
  for (int i = 0; i < n; i++) best = max(best, game.p[ids[i]].score);
  int rh = 36;
  for (int i = 0; i < rows; i++) {
    uint32_t s = i < n ? mix(mix(ids[i], game.p[ids[i]].score + 1000),
                             (game.p[ids[i]].pressed_ms && millis() - game.p[ids[i]].pressed_ms < 600)) | 1
                       : 2;
    if (!force && s == sig_row[i]) continue;
    sig_row[i] = s;
    int ry = y + i * rh;
    if (force) add_btn(x, ry, w, rh - 4, A_ROW, i);  // by place: looked up on tap
    tft.fillRect(x, ry, w, rh - 4, BG);
    if (i >= n) continue;
    const Player &p = game.p[ids[i]];
    bool flash = p.pressed_ms && millis() - p.pressed_ms < 600;
    tft.fillRoundRect(x, ry, w, rh - 4, 8, flash ? dim(p.color, 45) : CARD);
    tft.setFont(F_S);
    tft.setTextDatum(middle_left);
    tft.setTextColor(DIM);
    char b[16];
    snprintf(b, sizeof(b), "%d", i + 1);
    tft.drawString(b, x + 8, ry + rh / 2 - 2);
    hexagon(x + 40, ry + rh / 2 - 2, 13, p.color);
    tft.setTextDatum(middle_center);
    tft.setTextColor(ink(p.color));
    snprintf(b, sizeof(b), "%d", ids[i]);
    tft.drawString(b, x + 40, ry + rh / 2 - 1);
    int bx = x + 62, bw = w - 62 - 50;
    tft.fillRoundRect(bx, ry + rh / 2 - 6, bw, 8, 4, EDGE);
    if (p.score > 0) tft.fillRoundRect(bx, ry + rh / 2 - 6, max(8, bw * p.score / best), 8, 4, p.color);
    tft.setFont(F_M);
    tft.setTextDatum(middle_right);
    tft.setTextColor(TEXT);
    snprintf(b, sizeof(b), "%d", p.score);
    tft.drawString(b, x + w - 8, ry + rh / 2 - 1);
  }
}

// --- Ready --------------------------------------------------------------------
void ready_draw(bool force) {
  if (force) {
    tft.fillRect(0, TOP, W, H - TOP, BG);
    nbtn = 0;
    // GO on the left (landscape) or on top (portrait), scores beside or below.
    int cx = portrait() ? W / 2 : 125, cy = portrait() ? TOP + 112 : 148;
    tft.fillCircle(cx, cy, 104, dim(GO, 35));
    tft.fillCircle(cx, cy, 94, GO);
    tft.setTextColor(0xFFFFFF);
    tft.setTextDatum(middle_center);
    tft.setFont(F_XL);
    tft.drawString("GO", cx, cy - 16);
    tft.setFont(F_S);
    tft.drawString("open the buzzers", cx, cy + 28);
    add_btn(cx - 105, cy - 104, 210, 210, A_ARM);
    tft.setFont(F_S);
    tft.setTextColor(DIM);
    tft.setTextDatum(middle_left);
    int sx = portrait() ? 8 : 252, sy = portrait() ? TOP + 228 : TOP + 14;
    tft.drawString("Scores (tap to edit)", sx, sy);
    int bw = portrait() ? (W - 18) / 2 : 108, bx = portrait() ? 6 : 252;
    button(bx, BTN_Y, bw, BTN_H, "Players", CARD, A_LOBBY, 0, F_S);
    button(bx + bw + 6, BTN_Y, bw, BTN_H, "End game", CARD, A_END, 0, F_S);
  }
  if (portrait()) scoreboard(6, TOP + 244, W - 12, (BTN_Y - 6 - (TOP + 244)) / 36, force);
  else scoreboard(250, TOP + 30, 224, 6, force);
}

// --- Armed ----------------------------------------------------------------------
// The ring's centre: middle of the space above the buttons.
int ring_x() { return W / 2; }
int ring_y() { return portrait() ? (TOP + BTN_Y) / 2 - 10 : 140; }

void armed_draw(bool force) {
  if (force) {
    tft.fillRect(0, TOP, W, H - TOP, BG);
    nbtn = 0;
    int cx = ring_x(), cy = ring_y();
    tft.fillArc(cx, cy, 108, 96, 0, 360, dim(SKY, 25));
    tft.setTextDatum(middle_center);
    tft.setTextColor(SKY);
    tft.setFont(F_M);
    tft.drawString(game.steal ? "STEAL!" : "BUZZERS", cx, cy - 36);
    tft.drawString(game.steal ? "buzz to steal" : "OPEN", cx, cy - 8);
    if (game.steal) {
      char out[64] = "out:";
      for (int i = 1; i <= MAX_ID; i++)
        if (game.locked_out[i]) snprintf(out + strlen(out), sizeof(out) - strlen(out), " #%d", i);
      tft.setFont(F_S);
      tft.setTextColor(STOP);
      tft.drawString(out, cx, cy + 74);
    }
    button(6, BTN_Y, 150, BTN_H, "Cancel", CARD, A_CANCEL, 0, F_S);
    button(W - 156, BTN_Y, 150, BTN_H, "Skip question", CARD, A_SKIP, 0, F_S);
    last_secs = -1;
  }
}

void armed_tick() {
  // A bright arc chasing round the ring.
  int cx = ring_x(), cy = ring_y();
  tft.fillArc(cx, cy, 108, 96, spin_angle, spin_angle + 40, dim(SKY, 25));
  spin_angle = (spin_angle + 12) % 360;
  tft.fillArc(cx, cy, 108, 96, spin_angle, spin_angle + 40, SKY);
  int secs = (millis() - game.phase_ms) / 1000;
  if (secs != last_secs) {
    last_secs = secs;
    char b[8];
    snprintf(b, sizeof(b), "%d", secs);
    tft.setFont(F_XL);
    tft.setTextDatum(middle_center);
    tft.setTextColor(TEXT, BG);
    tft.setTextPadding(120);
    tft.drawString(b, cx, cy + 38);
    tft.setTextPadding(0);
  }
}

// --- Locked: someone is in ------------------------------------------------
// The winner's hexagon: left in landscape, on top in portrait, with the
// order of presses beside or below it.
constexpr int HR = 84;
int HX = 120, HY = 142;
void locked_layout() {
  HX = portrait() ? W / 2 : 120;
  HY = portrait() ? TOP + 112 : 142;
}
int order_rows() { return portrait() ? 4 : 5; }

void locked_order(bool force) {
  for (int i = 0; i < order_rows(); i++) {
    uint32_t s = i < game.order_n ? mix(game.order[i].id, game.order[i].gap_us) | 1 : 2;
    if (!force && s == sig_row[i]) continue;
    sig_row[i] = s;
    int x = 262, y = TOP + 10 + i * 44, w = 210, h = 38;
    if (portrait()) x = 6, y = TOP + 226 + i * 42, w = W - 12;
    tft.fillRect(x, y, w, h, BG);
    if (i >= game.order_n) continue;
    const Buzz &b = game.order[i];
    uint32_t c = game.p[b.id].color;
    uint32_t bg = i == 0 ? c : CARD;
    tft.fillRoundRect(x, y, w, h, 8, bg);
    if (i) tft.fillRoundRect(x, y, 6, h, 3, c);
    static const char *const place[] = {"1st", "2nd", "3rd", "4th", "5th"};
    tft.setFont(F_S);
    tft.setTextDatum(middle_left);
    tft.setTextColor(i == 0 ? ink(bg) : DIM);
    tft.drawString(place[i], x + 12, y + h / 2);
    char t[16];
    snprintf(t, sizeof(t), "#%d", b.id);
    tft.setFont(F_M);
    tft.setTextColor(i == 0 ? ink(bg) : TEXT);
    tft.drawString(t, x + 56, y + h / 2);
    if (i == 0) strcpy(t, "first");
    else if (b.gap_us < 10000) snprintf(t, sizeof(t), "+%.1f ms", b.gap_us / 1000.0f);
    else snprintf(t, sizeof(t), "+%ld ms", static_cast<long>(b.gap_us / 1000));
    tft.setFont(F_S);
    tft.setTextDatum(middle_right);
    tft.setTextColor(i == 0 ? ink(bg) : HONEY);
    tft.drawString(t, x + w - 10, y + h / 2);
  }
}

void locked_draw(bool force) {
  if (force) {
    tft.fillRect(0, TOP, W, H - TOP, BG);
    nbtn = 0;
    locked_layout();
    uint32_t c = game.p[game.winner].color;
    // The reveal: the hexagon grows in.
    for (int r = 20; r < HR; r += 16) {
      hexagon(HX, HY, r, dim(c, 40 + r * 60 / HR));
      delay(12);
    }
    hexagon(HX, HY, HR, c);
    tft.setTextDatum(middle_center);
    tft.setTextColor(ink(c));
    tft.setFont(F_S);
    tft.drawString("FIRST IN", HX, HY - 52);
    tft.setFont(F_NUM);
    char n[4];
    snprintf(n, sizeof(n), "%d", game.winner);
    tft.drawString(n, HX, HY + 6);
    if (portrait()) {
      button(6, BTN_Y, 120, BTN_H, "Correct", GO, A_CORRECT);
      button(130, BTN_Y, 112, BTN_H, "Wrong", STOP, A_WRONG);
      button(246, BTN_Y, W - 252, BTN_H, "Skip", CARD, A_SKIP, 0, F_S);
    } else {
      button(6, BTN_Y, 168, BTN_H, "Correct", GO, A_CORRECT);
      button(180, BTN_Y, 168, BTN_H, "Wrong", STOP, A_WRONG);
      button(354, BTN_Y, 120, BTN_H, "Skip", CARD, A_SKIP, 0, F_S);
    }
    last_clock_deg = -1;
  }
  locked_order(force);
}

void locked_tick() {
  if (!game.clock_end_ms) return;
  uint32_t total = game.set.answer_secs * 1000UL;
  int32_t left = static_cast<int32_t>(game.clock_end_ms - millis());
  if (left < 0) left = 0;
  int deg = static_cast<int>(360L * left / static_cast<long>(total));
  if (deg == last_clock_deg) return;
  // Ring drains clockwise from the top (LovyanGFX: 0 deg = 3 o'clock).
  if (last_clock_deg < 0) tft.fillArc(HX, HY, HR + 18, HR + 10, 0, 360, EDGE);
  uint32_t c = left < 3000 ? STOP : HONEY;
  if (deg > 0) tft.fillArc(HX, HY, HR + 18, HR + 10, 270, 270 + deg, c);
  if (deg < 360) tft.fillArc(HX, HY, HR + 18, HR + 10, 270 + deg, 270 + 360, EDGE);
  last_clock_deg = deg;
}

// --- Result -------------------------------------------------------------------
void result_draw() {
  uint32_t bg = game.result_right ? GO : STOP;
  tft.fillRect(0, TOP, W, H - TOP, bg);
  nbtn = 0;
  tft.setTextDatum(middle_center);
  tft.setTextColor(0xFFFFFF);
  char b[32];
  tft.setFont(F_NUM);
  snprintf(b, sizeof(b), "%d", game.winner);
  int hy = TOP + (H - TOP) * 34 / 100;  // 128 in landscape
  hexagon(W / 2, hy, 70, game.p[game.winner].color);
  tft.setTextColor(ink(game.p[game.winner].color));
  tft.drawString(b, W / 2, hy + 4);
  tft.setTextColor(0xFFFFFF);
  tft.setFont(F_XL);
  if (game.result_right) strcpy(b, "Correct! +1");
  else if (game.result_points) snprintf(b, sizeof(b), "Wrong  %d", game.result_points);
  else strcpy(b, "Wrong");
  tft.drawString(b, W / 2, hy + 108);
  if (!game.result_right && game.set.steals && game_eligible() > 0) {
    tft.setFont(F_S);
    tft.drawString("steal coming up...", W / 2, hy + 152);
  }
}

// --- Over -----------------------------------------------------------------------
void over_draw(bool force) {
  if (!force) return;
  tft.fillRect(0, TOP, W, H - TOP, BG);
  nbtn = 0;
  uint8_t ids[3];
  int n = game_ranking(ids, 3);
  // Podium: 2nd on the left, 1st in the middle, 3rd on the right.
  // Three columns across the screen, each (W - 30) / 3 wide.
  int cw = (W - 30) / 3, base = BTN_Y - 14 - (portrait() ? 40 : 0);
  const int px[3] = {15 + cw, 10, 20 + 2 * cw}, ph[3] = {130, 90, 60};
  for (int rank = 0; rank < n; rank++) {
    const Player &p = game.p[ids[rank]];
    int x = px[rank], h = portrait() ? ph[rank] * 3 / 2 : ph[rank];  // taller in portrait
    int cx = x + cw / 2;
    tft.fillRoundRect(x, base - h, cw, h, 8, dim(p.color, 55));
    hexagon(cx, base - h - 34, 30, p.color);
    char b[16];
    tft.setTextDatum(middle_center);
    tft.setFont(F_L);
    tft.setTextColor(ink(p.color));
    snprintf(b, sizeof(b), "%d", ids[rank]);
    tft.drawString(b, cx, base - h - 32);
    tft.setTextColor(0xFFFFFF);
    snprintf(b, sizeof(b), "%d pt%s", p.score, p.score == 1 || p.score == -1 ? "" : "s");
    tft.setFont(F_M);
    tft.drawString(b, cx, base - h / 2);
  }
  if (n) {
    tft.setFont(F_S);
    tft.setTextColor(HONEY);
    tft.setTextDatum(middle_center);
    tft.drawString("WINNER", px[0] + cw / 2, base - ph[0] * (portrait() ? 3 : 2) / 2 - 80);
  }
  int bw = (W - 18) / 2;
  button(6, BTN_Y, bw, BTN_H, "Keep playing", CARD, A_RESUME, 0, F_S);
  button(12 + bw, BTN_Y, bw, BTN_H, "New game", HONEY, A_NEW);
}

// --- Score editor (a card over the ready/over screen) -----------------------
void modal_draw() {
  const Player &p = game.p[modal_id];
  int w = 300, h = 200, x = (W - w) / 2, y = (H - h) / 2;
  tft.fillRoundRect(x, y, w, h, 14, CARD);
  tft.drawRoundRect(x, y, w, h, 14, p.color);
  hexagon(x + 50, y + 50, 32, p.color);
  char b[24];
  snprintf(b, sizeof(b), "%d", modal_id);
  tft.setFont(F_L);
  tft.setTextDatum(middle_center);
  tft.setTextColor(ink(p.color));
  tft.drawString(b, x + 50, y + 52);
  snprintf(b, sizeof(b), "%d pts", p.score);
  tft.setTextColor(TEXT);
  tft.setTextDatum(middle_left);
  tft.setTextPadding(150);
  tft.drawString(b, x + 100, y + 50);
  tft.setTextPadding(0);
  nbtn = 0;
  button(x + 16, y + 100, 84, 40, "-1", STOP, A_MINUS, modal_id);
  button(x + 108, y + 100, 84, 40, "+1", GO, A_PLUS, modal_id);
  button(x + 200, y + 100, 84, 40, "Blink", SKY, A_BLINK, modal_id, F_S);
  button(x + 16, y + 148, w - 32, 40, "Done", EDGE, A_CLOSE, 0, F_S);
}

// --- Touch --------------------------------------------------------------------
// Raw GT911 point -> screen: swap the raw axes if asked, then
// x = kx * raw x + bx and y = ky * raw y + by. The 4-corner calibration
// sets all of it; `touch S X Y` and the turn/mirror/swap commands set it
// from flips. Kept in NVS.
bool t_swap = DEFAULT_TOUCH_SWAP;
float t_kx = 1, t_bx = 0, t_ky = 1, t_by = 0;
bool was_down = false;
uint32_t last_tap = 0;
int tap_x = 0, tap_y = 0;  // where the last tap landed, after mapping

void save_touch() {
  prefs.putBool("tswap", t_swap);
  prefs.putFloat("tkx", t_kx);
  prefs.putFloat("tbx", t_bx);
  prefs.putFloat("tky", t_ky);
  prefs.putFloat("tby", t_by);
}

void set_touch(bool swap, bool mx, bool my) {
  t_swap = swap;
  t_kx = mx ? -1 : 1;
  t_bx = mx ? W - 1 : 0;
  t_ky = my ? -1 : 1;
  t_by = my ? H - 1 : 0;
  save_touch();
}

void touch_flip(bool fx, bool fy) {
  if (fx) t_kx = -t_kx, t_bx = W - 1 - t_bx;
  if (fy) t_ky = -t_ky, t_by = H - 1 - t_by;
  save_touch();
}

bool read_raw(int &rx, int &ry) {
  lgfx::touch_point_t tp;
  if (!tft.getTouchRaw(&tp, 1)) return false;
  rx = tp.x;
  ry = tp.y;
  return true;
}

bool read_touch(int &x, int &y) {
  int rx, ry;
  if (!read_raw(rx, ry)) return false;
  if (t_swap) std::swap(rx, ry);
  x = constrain(static_cast<int>(lroundf(t_kx * rx + t_bx)), 0, W - 1);
  y = constrain(static_cast<int>(lroundf(t_ky * ry + t_by)), 0, H - 1);
  return true;
}

// --- Touch calibration: press four targets ------------------------------------
// Hold a finger anywhere for 3 s (between questions), or `touch cal` over
// USB. A target shows in each corner in turn (top left, top right, bottom
// right, bottom left); press it. From where the four presses land the
// board works out the swap, the flips and the scale, so it fits the
// picture as it is now (turn or mirror the screen first). Holding 3 s
// cancels and keeps the old setting.
bool cal_on = false;
int cal_step = 0;
bool cal_wait_up = true;
int cal_raw[4][2];
constexpr int CM = 40;  // targets this far from the edges
int cal_x(int i) { return i == 1 || i == 2 ? W - 1 - CM : CM; }  // W and H follow the rotation
int cal_y(int i) { return i >= 2 ? H - 1 - CM : CM; }
const char *const CAL_NAME[4] = {"top left", "top right", "bottom right", "bottom left"};

void cal_draw(const char *note = nullptr) {
  nbtn = 0;
  tft.fillScreen(BG);
  tft.setTextDatum(middle_center);
  tft.setFont(F_M);
  tft.setTextColor(TEXT);
  int my = H / 2;
  tft.drawString("Touch calibration", W / 2, my - 48);
  char b[48];
  snprintf(b, sizeof(b), "Press the target: %s", CAL_NAME[cal_step]);
  tft.setFont(F_S);
  tft.setTextColor(HONEY);
  tft.drawString(b, W / 2, my - 12);
  snprintf(b, sizeof(b), "%d of 4", cal_step + 1);
  tft.drawString(b, W / 2, my + 10);
  if (note) {
    tft.setTextColor(STOP);
    tft.drawString(note, W / 2, my + 36);
  }
  tft.setTextColor(FAINT);
  tft.drawString("hold 3 s anywhere: cancel", W / 2, my + 62);
  int x = cal_x(cal_step), y = cal_y(cal_step);
  tft.drawCircle(x, y, 18, HONEY);
  tft.drawCircle(x, y, 17, HONEY);
  tft.drawFastHLine(x - 30, y, 61, HONEY);
  tft.drawFastVLine(x, y - 30, 61, HONEY);
  tft.fillCircle(x, y, 4, HONEY);
}

void cal_start() {
  modal_id = 0;
  cal_on = true;
  cal_step = 0;
  cal_wait_up = true;  // the finger that asked for it is likely still down
  cal_draw();
}

void cal_cancel() {
  cal_on = false;
  first = true;
}

void setup_draw();
bool setup_open = false;

void cal_finish() {
  // Along the top edge (target 1 -> 2) the screen x changes: whichever raw
  // axis moved more there is the screen's x.
  auto d = [](int a, int b, int k) { return abs(cal_raw[a][k] - cal_raw[b][k]); };
  bool swap = d(0, 1, 1) + d(3, 2, 1) > d(0, 1, 0) + d(3, 2, 0);
  auto rx = [&](int i) { return static_cast<float>(cal_raw[i][swap ? 1 : 0]); };
  auto ry = [&](int i) { return static_cast<float>(cal_raw[i][swap ? 0 : 1]); };
  float left = (rx(0) + rx(3)) / 2, right = (rx(1) + rx(2)) / 2;
  float top = (ry(0) + ry(1)) / 2, bottom = (ry(2) + ry(3)) / 2;
  if (fabsf(right - left) < 80 || fabsf(bottom - top) < 50) {
    cal_step = 0;
    cal_wait_up = true;
    cal_draw("Too close together: once more");
    return;
  }
  t_swap = swap;
  t_kx = (cal_x(1) - cal_x(0)) / (right - left);
  t_bx = cal_x(0) - t_kx * left;
  t_ky = (cal_y(3) - cal_y(0)) / (bottom - top);
  t_by = cal_y(0) - t_ky * top;
  save_touch();
  Serial.printf("[touch] calibrated: swap=%d x=%.3f*raw%+.1f y=%.3f*raw%+.1f\n", t_swap, t_kx, t_bx,
                t_ky, t_by);
  cal_on = false;
  setup_open = true;  // straight to the check pad
  setup_draw();
}

void cal_loop(bool down, int rx, int ry) {
  if (cal_wait_up) {
    if (!down) cal_wait_up = false;
    return;
  }
  if (!down) return;
  cal_raw[cal_step][0] = rx;
  cal_raw[cal_step][1] = ry;
  cal_wait_up = true;
  if (++cal_step == 4) cal_finish();
  else cal_draw();
}

// --- Setup: screen and touch -----------------------------------------------
// `setup` over USB, or after a calibration. Screen: rotate 90 (all four
// ways, portrait included) and mirror; after either the touch is
// calibrated again to fit. Touch: calibrate, and a pad that shows where
// taps land. Every change is kept at once.
int PAD_X = 10, PAD_Y = 172, PAD_W = 310, PAD_H = 140;

// LovyanGFX rotations: 0-3 turn by 90, 4-7 are the same mirrored.
uint8_t rotate_90(uint8_t r) { return (r & 4) | ((r + 1) & 3); }

// Degrees from the default way up (rotation 3 = 0).
int screen_degrees(uint8_t r) { return ((r - DEFAULT_ROTATION) & 3) * 90; }

void setup_state_line() {
  uint8_t r = tft.getRotation();
  char b[96];
  snprintf(b, sizeof(b), "Screen %d%s  Touch: x %s, y %s%s", screen_degrees(r), r & 4 ? " mirrored" : "",
           t_kx < 0 ? "flip" : "ok", t_ky < 0 ? "flip" : "ok", t_swap ? ", swap" : "");
  tft.fillRect(0, TOP + 2, W, 18, BG);
  tft.setFont(&fonts::Font2);
  tft.setTextDatum(middle_left);
  tft.setTextColor(DIM);
  tft.drawString(b, 10, TOP + 11);
}

void setup_pad() {
  tft.fillRoundRect(PAD_X, PAD_Y, PAD_W, PAD_H, 10, CARD);
  tft.drawRoundRect(PAD_X, PAD_Y, PAD_W, PAD_H, 10, EDGE);
  tft.setFont(F_S);
  tft.setTextDatum(middle_center);
  tft.setTextColor(FAINT);
  tft.drawString("Tap here: the dot should land", PAD_X + PAD_W / 2, PAD_Y + PAD_H / 2 - 10);
  tft.drawString("under your finger", PAD_X + PAD_W / 2, PAD_Y + PAD_H / 2 + 12);
}

void setup_draw() {
  nbtn = 0;
  tft.fillScreen(BG);
  tft.fillRect(0, 0, W, TOP, BAR);
  hexagon(14, 15, 9, HONEY);
  tft.setFont(F_S);
  tft.setTextDatum(middle_left);
  tft.setTextColor(TEXT);
  tft.drawString("Screen and touch", 30, 15);
  if (!portrait()) {
    tft.setTextDatum(middle_right);
    tft.setTextColor(DIM);
    tft.drawString("hold 3 s anywhere: done", W - 10, 15);
  }
  setup_state_line();
  uint8_t r = tft.getRotation();
  int bw = (W - 18) / 2;
  button(6, 56, bw, 48, "Rotate 90", CARD, A_SCR_TURN, 0, F_S);
  button(12 + bw, 56, bw, 48, r & 4 ? "Mirror: on" : "Mirror: off", r & 4 ? SKY : CARD, A_SCR_MIRROR, 0, F_S);
  button(6, 112, bw, 48, "Calibrate touch", CARD, A_T_CAL, 0, F_S);
  button(12 + bw, 112, bw, 48, sleep_label(), CARD, A_SLEEP, 0, F_S);
  if (portrait()) {  // pad, then Defaults and Done side by side
    PAD_X = 6, PAD_Y = 172, PAD_W = W - 12, PAD_H = BTN_Y - 8 - PAD_Y;
    button(6, BTN_Y, bw, BTN_H, "Defaults", CARD, A_SET_RESET, 0, F_S);
    button(12 + bw, BTN_Y, bw, BTN_H, "Done", HONEY, A_SET_DONE);
  } else {  // pad on the left, Defaults and Done on the right
    PAD_X = 6, PAD_Y = 172, PAD_W = W - 168, PAD_H = H - 6 - PAD_Y;
    button(W - 156, PAD_Y, 150, 64, "Defaults", CARD, A_SET_RESET, 0, F_S);
    button(W - 156, PAD_Y + 72, 150, 64, "Done", HONEY, A_SET_DONE);
  }
  setup_pad();
  add_btn(PAD_X, PAD_Y, PAD_W, PAD_H, A_T_PAD);
}

void setup_tap() {
  static bool marked = false;
  if (marked) setup_pad();
  marked = true;
  int x = constrain(tap_x, PAD_X + 8, PAD_X + PAD_W - 9), y = constrain(tap_y, PAD_Y + 8, PAD_Y + PAD_H - 9);
  tft.drawFastHLine(PAD_X + 4, y, PAD_W - 8, EDGE);
  tft.drawFastVLine(x, PAD_Y + 4, PAD_H - 8, EDGE);
  tft.fillCircle(x, y, 7, HONEY);
}

void setup_close() {
  setup_open = false;
  first = true;  // redraw the game screen
}


// --- Remote mode: the Bridge console's controls, on the screen ----------------
// Three tabs. Controllers: every number the Hive knows, with signal and
// battery; tap one to make it blink its number. Shows: the LED effects
// on every controller (and BuzzLight), stop, strip on/off, length.
// Hive: versions, channel, the link, and the Hive's last replies. All of
// it is {"buzzair":...} lines over the same radio link as party mode;
// the Hive refuses a show while a round is open.
enum RTab : uint8_t { R_CTL, R_SHOWS, R_HIVE };
RTab r_tab = R_CTL;
bool r_strip = true;
uint16_t r_secs = 60;
constexpr uint16_t R_SECS[] = {30, 60, 120, 300};
const char *const R_EFFECTS[] = {"rainbow", "wave", "chase", "bounce", "breathe", "sparkle",
                                 "fire", "police", "fill", "strobe", "sync", "demo",
                                 "christmas"};
constexpr int R_NEFF = sizeof(R_EFFECTS) / sizeof(R_EFFECTS[0]);
char r_log[6][48];  // the Hive's last replies, newest first
int r_nlog = 0;
uint32_t r_log_ver = 0, sig_remote = 0;
char r_running[12] = "";  // the show playing, from show_started / show_done

void r_note(const char *fmt, ...) {
  for (int i = 5; i > 0; i--) memcpy(r_log[i], r_log[i - 1], sizeof(r_log[0]));
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(r_log[0], sizeof(r_log[0]), fmt, ap);
  va_end(ap);
  if (r_nlog < 6) r_nlog++;
  r_log_ver++;
}

void r_send(JsonDocument &d) {
  char b[236];
  serializeJson(d, b, sizeof(b));
  hive_send(b);
}

void r_show(const char *effect, uint8_t id = 0) {
  JsonDocument d;
  d["buzzair"] = "show";
  d["effect"] = effect;
  if (strcmp(effect, "stop")) {
    d["secs"] = strcmp(effect, "count") ? r_secs : 8;
    if (id) d["ids"].to<JsonArray>().add(String(id));
    else d["strip"] = r_strip;
  }
  r_send(d);
}

int r_content_y() { return TOP + 52; }

void r_top_bar() {
  tft.fillRect(0, 0, W, TOP, BAR);
  hexagon(14, 15, 9, SKY);
  tft.setFont(F_S);
  tft.setTextDatum(middle_left);
  tft.setTextColor(TEXT);
  tft.drawString("< Home", 30, 15);
  if (!portrait()) {
    tft.setTextDatum(middle_center);
    tft.setTextColor(SKY);
    tft.drawString("Remote", W / 2, 15);
  }
  bool hive = hive_heard();
  char right[24];
  if (hive) snprintf(right, sizeof(right), "Hive ch %d", game.hive_channel);
  else strcpy(right, "No Hive");
  tft.setTextDatum(middle_right);
  tft.setTextColor(hive ? TEXT : STOP);
  tft.drawString(right, W - 10, 15);
  tft.fillCircle(W - 10 - tft.textWidth(right) - 9, 15, 4, hive ? GO : STOP);
}

void r_tabs() {
  static const char *const names[] = {"Controllers", "Shows", "Hive"};
  int w = (W - 24) / 3;
  for (int i = 0; i < 3; i++)
    button(6 + i * (w + 6), TOP + 6, w, 40, names[i], i == r_tab ? SKY : CARD, A_R_TAB, i, F_S);
}

int r_known(uint8_t *ids) {
  int n = 0;
  for (int i = 1; i <= MAX_ID; i++)
    if (game.p[i].known) ids[n++] = i;
  return n;
}

// Tile layout for n controllers.
void r_tile_rect(int i, int n, int &x, int &y, int &w, int &h) {
  int top = r_content_y(), bottom = BTN_Y - 8;
  int cols = portrait() ? 3 : 5, rows = max(2, (n + cols - 1) / cols);
  int gx = 6, gy = 6;
  w = (W - 12 - gx * (cols - 1)) / cols;
  h = min(70, (bottom - top - gy * (rows - 1)) / rows);
  x = 6 + (i % cols) * (w + gx);
  y = top + (i / cols) * (h + gy);
}

uint32_t r_sig_tile[MAX_ID];
int r_tiles = -1;  // ids shown; -1 = draw the tab from scratch

void r_tile(int i, int n, uint8_t id, bool force) {
  const Player &p = game.p[id];
  bool alive = !strcmp(p.health, "alive");
  uint32_t sig = mix(mix(mix(id, p.rssi + 200), p.battery_mv / 50), p.health[0] * 256 + p.health[1]);
  if (!force && sig == r_sig_tile[i]) return;
  r_sig_tile[i] = sig;
  int x, y, w, h;
  r_tile_rect(i, n, x, y, w, h);
  uint32_t dot = alive ? GO : !strcmp(p.health, "stale") ? AMBER : STOP;
  tft.startWrite();
  tft.fillRoundRect(x, y, w, h, 10, CARD);
  tft.drawRoundRect(x, y, w, h, 10, alive ? EDGE : dim(STOP, 60));
  char b[24];
  snprintf(b, sizeof(b), "%d", id);
  tft.setFont(F_L);
  tft.setTextDatum(top_left);
  tft.setTextColor(alive ? TEXT : FAINT);
  tft.drawString(b, x + 8, y + 6);
  tft.fillCircle(x + w - 12, y + 12, 5, dot);
  tft.setFont(&fonts::Font2);
  tft.setTextDatum(bottom_left);
  tft.setTextColor(DIM);
  if (alive) {
    if (p.battery_mv > 0) snprintf(b, sizeof(b), "%d dBm %.1fV", p.rssi, p.battery_mv / 1000.0f);
    else snprintf(b, sizeof(b), "%d dBm", p.rssi);
  } else {
    snprintf(b, sizeof(b), "%s", p.health[0] ? p.health : "unknown");
  }
  tft.drawString(b, x + 8, y + h - 5);
  tft.endWrite();
}

// Only the tiles whose numbers changed are drawn again: no flicker when
// the Hive's roster comes in every 2 s.
void r_controllers(bool force) {
  uint8_t ids[MAX_ID];
  int n = r_known(ids);
  bool all = force || n != r_tiles;
  if (all) {
    r_tiles = n;
    nbtn = 0;
    r_tabs();
    tft.fillRect(0, r_content_y() - 2, W, H - r_content_y() + 2, BG);
    if (!n) {
      tft.setFont(F_S);
      tft.setTextDatum(middle_center);
      tft.setTextColor(DIM);
      tft.drawString(hive_heard() ? "The Hive knows no controllers yet" : "Looking for the Hive...", W / 2,
                     (r_content_y() + BTN_Y) / 2);
    }
    int bw = (W - 18) / 2;
    button(6, BTN_Y, bw, BTN_H, "Blink all numbers", CARD, A_R_BLINK_ALL, 0, F_S);
    button(12 + bw, BTN_Y, bw, BTN_H, "Stop", STOP, A_R_STOP, 0, F_S);
  }
  for (int i = 0; i < n; i++) {
    r_tile(i, n, ids[i], all);
    if (all) {
      int x, y, w, h;
      r_tile_rect(i, n, x, y, w, h);
      add_btn(x, y, w, h, A_R_BLINK, ids[i]);
    }
  }
}

uint32_t r_sig_shows = 0;

void r_shows(bool force) {
  uint32_t sig = mix(mix(r_strip, r_secs), 7);
  for (const char *c = r_running; *c; c++) sig = mix(sig, *c);
  if (!force && sig == r_sig_shows) return;
  r_sig_shows = sig;
  nbtn = 0;
  r_tabs();
  int top = r_content_y(), bottom = BTN_Y - 8;
  int cols = portrait() ? 3 : 4, rows = (R_NEFF + cols - 1) / cols;
  int gx = 6, gy = 6;
  int w = (W - 12 - gx * (cols - 1)) / cols, h = min(56, (bottom - top - gy * (rows - 1)) / rows);
  for (int i = 0; i < R_NEFF; i++) {
    int x = 6 + (i % cols) * (w + gx), y = top + (i / cols) * (h + gy);
    bool on = !strcmp(r_running, R_EFFECTS[i]);
    char label[16];
    snprintf(label, sizeof(label), "%c%s", toupper(R_EFFECTS[i][0]), R_EFFECTS[i] + 1);
    button(x, y, w, h, label, on ? HONEY : CARD, A_R_SHOW, i, F_S);
  }
  int w3 = (W - 24) / 3;
  char secs[16];
  snprintf(secs, sizeof(secs), r_secs >= 60 ? "%d min" : "%d s", r_secs >= 60 ? r_secs / 60 : r_secs);
  button(6, BTN_Y, w3, BTN_H, secs, CARD, A_R_SECS, 0, F_S);
  button(12 + w3, BTN_Y, w3, BTN_H, r_strip ? "Strip: on" : "Strip: off", r_strip ? SKY : CARD, A_R_STRIP, 0, F_S);
  button(18 + 2 * w3, BTN_Y, w3, BTN_H, "Stop", STOP, A_R_STOP, 0, F_S);
}

uint32_t r_sig_hive = 0;

void r_hive(bool force) {
  uint8_t ids[MAX_ID];
  int n = r_known(ids), alive = 0;
  for (int i = 0; i < n; i++) alive += !strcmp(game.p[ids[i]].health, "alive");
  bool heard = hive_heard();
  uint32_t sig = mix(mix(mix(mix(n, alive), r_log_ver), heard + hive_updating() * 2), game.hive_channel);
  for (const char *c = game.hive_fw; *c; c++) sig = mix(sig, *c);
  if (!force && sig == r_sig_hive) return;
  r_sig_hive = sig;
  if (force) {
    nbtn = 0;
    r_tabs();
  }
  tft.fillRect(0, r_content_y() - 2, W, H - r_content_y() + 2, BG);
  int y = r_content_y() + 4;
  char b[64];
  auto row = [&](const char *k, const char *v, uint32_t c) {
    tft.setFont(F_S);
    tft.setTextDatum(middle_left);
    tft.setTextColor(DIM);
    tft.drawString(k, 12, y + 10);
    tft.setTextColor(c);
    tft.drawString(v, portrait() ? 120 : 150, y + 10);
    y += 26;
  };
  bool hive = hive_heard();
  row("Hive", hive ? (game.hive_fw[0] ? game.hive_fw : "heard") : "not heard", hive ? TEXT : STOP);
  snprintf(b, sizeof(b), "%d", game.hive_channel);
  row("Channel", hive ? b : "-", TEXT);
  snprintf(b, sizeof(b), "%d alive of %d", alive, n);
  row("Controllers", b, alive == n && n ? GO : AMBER);
  snprintf(b, sizeof(b), "%s%s", BUZZTOUCH_FW, hive_updating() ? ", updating" : "");
  row("BuzzTouch", b, TEXT);
  y += 4;
  tft.drawFastHLine(12, y, W - 24, EDGE);
  y += 8;
  tft.setFont(&fonts::Font2);
  tft.setTextDatum(top_left);
  tft.setTextColor(FAINT);
  tft.drawString(r_nlog ? "The Hive said, newest first:" : "Replies from the Hive show here.", 12, y);
  y += 20;
  for (int i = 0; i < r_nlog && y < H - 18; i++, y += 18) {
    tft.setTextColor(i ? DIM : TEXT);
    tft.drawString(r_log[i], 12, y);
  }
}

// The tab's content; force = from scratch (new tab or screen).
void r_content(bool force) {
  if (r_tab == R_CTL) r_controllers(force);
  else if (r_tab == R_SHOWS) r_shows(force);
  else r_hive(force);
}

void remote_draw() {
  tft.fillScreen(BG);
  sig_remote = 0;
  r_top_bar();
  r_content(true);
}

// Each part is drawn again only when what it shows has changed (checked
// at most 5 times a second), so nothing flickers.
void remote_loop(bool force) {
  static uint32_t last = 0;
  if (force) {
    remote_draw();
    sig_remote = mix(hive_heard(), game.hive_channel);
    return;
  }
  if (millis() - last < 200) return;
  last = millis();
  uint32_t top = mix(hive_heard(), game.hive_channel);
  if (top != sig_remote) {
    sig_remote = top;
    r_top_bar();
  }
  r_content(false);
}


// --- Podium mode: the real game, live -----------------------------------------
// What the judge (Brian's server, through the Pi or the Bridge) is doing,
// big: buzzers open, who is first in and the order behind, the steal,
// the answer clock. BuzzTouch only shows it; the Hive (1.3.0+) sends it a
// short copy of the judge's lines and refuses game lines from it.
uint32_t sig_pod = 0, sig_pod_top = 0;
int pod_bar_w = -1;

uint32_t pod_color(uint8_t id) {
  if (podium.winner == id && podium.winner_color) return podium.winner_color;
  return id >= 1 && id <= MAX_ID ? game.p[id].color : HONEY;
}

// The Hive's firmware, major*100 + minor (0 = not known yet).
int hive_ver() {
  int a = 0, b = 0;
  return sscanf(game.hive_fw, "%d.%d", &a, &b) == 2 ? a * 100 + b : 0;
}

void pod_top_bar(bool force) {
  bool hive = hive_heard();
  uint32_t s = mix(mix(hive, game.hive_channel), podium.question);
  if (!force && s == sig_pod_top) return;
  sig_pod_top = s;
  tft.fillRect(0, 0, W, TOP, BAR);
  hexagon(14, 15, 9, GO);
  tft.setFont(F_S);
  tft.setTextDatum(middle_left);
  tft.setTextColor(TEXT);
  tft.drawString("< Home", 30, 15);
  char mid[24];
  if (podium.question) snprintf(mid, sizeof(mid), "Podium: Q%d", podium.question);
  else strcpy(mid, "Podium");
  tft.setTextDatum(middle_center);
  tft.setTextColor(GO);
  if (!portrait()) tft.drawString(mid, W / 2, 15);
  char right[24];
  if (hive) snprintf(right, sizeof(right), "Hive ch %d", game.hive_channel);
  else strcpy(right, "No Hive");
  tft.setTextDatum(middle_right);
  tft.setTextColor(hive ? TEXT : STOP);
  tft.drawString(right, W - 10, 15);
  tft.fillCircle(W - 10 - tft.textWidth(right) - 9, 15, 4, hive ? GO : STOP);
}

void pod_center_text(const char *big, uint32_t c, const char *small, int cy) {
  tft.setTextDatum(middle_center);
  tft.setFont(tft.textWidth(big, F_L) > W - 20 ? F_M : F_L);
  tft.setTextColor(c);
  tft.drawString(big, W / 2, cy);
  if (small) {
    tft.setFont(F_S);
    tft.setTextColor(DIM);
    tft.drawString(small, W / 2, cy + 40);
  }
}

// The answer clock: a bar that empties, drawn a slice at a time (no flicker).
void pod_clock_rect(int &x, int &y, int &w) {
  if (portrait()) x = 20, y = TOP + 214, w = W - 40;
  else x = 20, y = H - 22, w = 200;
}

void pod_clock_tick(bool force) {
  if (podium.state != PodState::LOCKED || !podium.clock_ms) return;
  int x, y, w;
  pod_clock_rect(x, y, w);
  uint32_t el = millis() - podium.clock_start_ms;
  int fill = el >= podium.clock_ms ? 0 : (int)((int64_t)w * (podium.clock_ms - el) / podium.clock_ms);
  if (force || pod_bar_w < 0) {
    tft.fillRoundRect(x, y, w, 10, 5, CARD);
    tft.fillRoundRect(x, y, fill, 10, 5, fill < w / 4 ? STOP : HONEY);
  } else if (fill < pod_bar_w) {
    tft.fillRect(x + fill, y, pod_bar_w - fill, 10, CARD);
    if (fill < w / 4 && pod_bar_w >= w / 4) tft.fillRect(x, y, fill, 10, STOP);
  }
  pod_bar_w = fill;
}

void pod_order(int x, int y, int w, int rows) {
  static const char *const ORD[] = {"1st", "2nd", "3rd", "4th", "5th", "6th", "7th", "8th"};
  for (int i = 0; i < podium.order_n && i < rows; i++) {
    const PodiumBuzz &b = podium.order[i];
    int ry = y + i * 40;
    bool first = i == 0;
    uint32_t c = pod_color(b.id);
    tft.fillRoundRect(x, ry, w, 34, 8, first ? c : CARD);
    if (!first) tft.fillRect(x, ry, 5, 34, c);
    tft.setFont(F_S);
    tft.setTextDatum(middle_left);
    tft.setTextColor(first ? ink(c) : DIM);
    tft.drawString(ORD[i], x + 12, ry + 17);
    char b2[16];
    snprintf(b2, sizeof(b2), "#%d", b.id);
    tft.setFont(F_M);
    tft.setTextColor(first ? ink(c) : TEXT);
    tft.drawString(b2, x + 56, ry + 18);
    tft.setFont(F_S);
    tft.setTextDatum(middle_right);
    if (first) strcpy(b2, "first");
    else if (b.gap_us >= 0) snprintf(b2, sizeof(b2), "+%.1f ms", b.gap_us / 1000.0f);
    else strcpy(b2, "");
    tft.setTextColor(first ? ink(c) : HONEY);
    tft.drawString(b2, x + w - 10, ry + 17);
  }
}

void pod_draw() {
  nbtn = 0;
  tft.fillRect(0, TOP, W, H - TOP, BG);
  pod_bar_w = -1;
  int mid = (TOP + H) / 2;
  if (hive_heard() && hive_ver() && hive_ver() < 103) {
    pod_center_text("Hive update needed", AMBER, "Podium needs Hive fw 1.3.0 (Bridge > Updates)", mid - 20);
    return;
  }
  if (podium.state == PodState::WAITING) {
    hexagon(W / 2, mid - 40, 46, podium.line_ms ? GO : EDGE);
    pod_center_text(podium.line_ms ? "Next question soon" : "Waiting for the game", TEXT,
                    podium.line_ms ? "Following the live game" : "Nothing from the judge yet", mid + 40);
    return;
  }
  if (podium.state == PodState::ARMED) {
    int r = portrait() ? 120 : 100, cy = portrait() ? TOP + 150 : mid;
    uint32_t c = podium.steal ? AMBER : SKY;
    for (int i = 0; i < 8; i++) tft.drawCircle(W / 2, cy, r - i, c);
    tft.setTextDatum(middle_center);
    tft.setFont(F_L);
    tft.setTextColor(c);
    tft.drawString(podium.steal ? "STEAL!" : "BUZZERS", W / 2, cy - 18);
    if (podium.steal) tft.setFont(F_M);
    tft.drawString(podium.steal ? "buzz to steal" : "OPEN", W / 2, cy + 18);
    char outs[64] = "";
    int n = 0;
    for (int i = 1; i <= MAX_ID; i++)
      if (podium.out[i]) n += snprintf(outs + n, sizeof(outs) - n, n ? ", #%d" : "Out: #%d", i);
    if (n) {
      tft.setFont(F_S);
      tft.setTextColor(STOP);
      tft.drawString(outs, W / 2, portrait() ? cy + r + 30 : H - 16);
    }
    if (podium.order_n) pod_order(portrait() ? 10 : W - 170, portrait() ? cy + r + 50 : TOP + 20, portrait() ? W - 20 : 160, 3);
    return;
  }
  // LOCKED: who is in, big, and the order behind.
  uint8_t id = podium.winner ? podium.winner : podium.order_n ? podium.order[0].id : 0;
  int hx = portrait() ? W / 2 : 120, hy = portrait() ? TOP + 100 : mid - 6;
  if (id) {
    uint32_t c = pod_color(id);
    hexagon(hx, hy, 84, c);
    char b[8];
    snprintf(b, sizeof(b), "%d", id);
    tft.setFont(F_NUM);
    tft.setTextDatum(middle_center);
    tft.setTextColor(ink(c));
    tft.drawString(b, hx, hy + 6);
    tft.setFont(F_S);
    tft.drawString(podium.time_up ? "TIME!" : "FIRST IN", hx, hy - 52);
  } else {
    pod_center_text("Locked", TEXT, nullptr, mid);
  }
  if (portrait()) pod_order(10, TOP + 232, W - 20, 5);
  else pod_order(244, TOP + 12, W - 254, 6);
  pod_clock_tick(true);
}

void pod_loop(bool force) {
  pod_top_bar(force);
  uint32_t s = mix(mix(podium.version, hive_heard()), hive_ver());
  if (force || s != sig_pod) {
    sig_pod = s;
    pod_draw();
  }
  static uint32_t last = 0;
  if (millis() - last >= 50) {
    last = millis();
    pod_clock_tick(false);
  }
}

void act(const Btn &b) {
  switch (b.act) {
    case A_JOIN_ALL: game_join_all(); break;
    case A_CLOCK: {
      static const uint8_t opts[] = {0, 5, 10, 15, 20, 30};
      int i = 0;
      while (i < 6 && opts[i] != game.set.answer_secs) i++;
      game.set.answer_secs = opts[(i + 1) % 6];
      prefs.putUChar("clock", game.set.answer_secs);
      game.version++;
      break;
    }
    case A_STEALS:
      game.set.steals = !game.set.steals;
      prefs.putBool("steals", game.set.steals);
      game.version++;
      break;
    case A_WRONG_PTS:
      game.set.wrong_points = game.set.wrong_points ? 0 : -1;
      prefs.putChar("wrongpts", game.set.wrong_points);
      game.version++;
      break;
    case A_START: game_start(); break;
    case A_TILE: game_toggle_join(b.arg); break;
    case A_ARM: game_arm(); break;
    case A_CANCEL: game_cancel(); break;
    case A_SKIP: game_skip(); break;
    case A_CORRECT: game_correct(); break;
    case A_WRONG: game_wrong(); break;
    case A_END: game_end(); break;
    case A_LOBBY: game_lobby(); break;
    case A_NEW: game_new(); break;
    case A_RESUME: game_resume(); break;
    case A_ROW: {
      uint8_t ids[8];
      if (b.arg < game_ranking(ids, 8)) {
        modal_id = ids[b.arg];
        modal_draw();
      }
      break;
    }
    case A_PLUS:
    case A_MINUS:
      game_adjust(b.arg, b.act == A_PLUS ? 1 : -1);
      modal_draw();
      break;
    case A_BLINK: game_identify(b.arg); break;
    case A_CLOSE:
      modal_id = 0;
      first = true;  // redraw the screen under it
      break;
    // Screen: landscape is rotation 1 or 3; +4 mirrors it.
    // A new picture needs the touch fitted to it again: straight to the targets.
    case A_SCR_TURN:
    case A_SCR_MIRROR:
      setup_open = false;
      ui_set_rotation(b.act == A_SCR_TURN ? rotate_90(tft.getRotation()) : tft.getRotation() ^ 4);
      cal_start();
      break;
    case A_T_CAL:
      setup_open = false;
      cal_start();
      break;
    case A_T_PAD: setup_tap(); break;
    case A_SET_RESET:
      set_touch(DEFAULT_TOUCH_SWAP, DEFAULT_TOUCH_MX, DEFAULT_TOUCH_MY);
      ui_set_rotation(DEFAULT_ROTATION);  // redraws setup
      break;
    case A_SET_DONE: setup_close(); break;
    case A_SLEEP: {
      int i = 0;
      while (i < 5 && SLEEP_OPTS[i] != sleep_secs) i++;
      sleep_secs = SLEEP_OPTS[(i + 1) % 5];
      prefs.putUShort("sleep", sleep_secs);
      setup_draw();
      break;
    }
    case A_PARTY:
      home = false;
      first = true;
      break;
    case A_SETUP: ui_open_setup(); break;
    case A_PODIUM:
      home = false;
      on_podium = true;
      podium_reset();
      first = true;
      break;
    case A_REMOTE:
      home = false;
      remote = true;
      first = true;
      break;
    case A_R_TAB:
      r_tab = static_cast<RTab>(b.arg);
      tft.fillRect(0, TOP, W, H - TOP, BG);
      r_content(true);
      break;
    case A_R_BLINK:
      r_show("count", b.arg);
      r_note("> blink #%d", b.arg);
      break;
    case A_R_BLINK_ALL:
      r_show("count");
      r_note("> blink every number");
      break;
    case A_R_SHOW:
      r_show(R_EFFECTS[b.arg]);
      r_note("> show %s, %d s%s", R_EFFECTS[b.arg], r_secs, r_strip ? "" : ", no strip");
      break;
    case A_R_STOP:
      r_show("stop");
      r_note("> stop");
      break;
    case A_R_STRIP:
      r_strip = !r_strip;  // the Shows tab redraws itself
      break;
    case A_R_SECS: {
      int i = 0;
      while (i < 4 && R_SECS[i] != r_secs) i++;
      r_secs = R_SECS[(i + 1) % 4];
      break;
    }
    default: break;
  }
}

// --- Screen sleep ------------------------------------------------------------
// After sleep_secs with no touch and no game going on, the backlight dims
// for 15 s, then goes off and the panel sleeps (its picture is kept).
// A touch wakes it, and that touch does nothing else. A press in the
// lobby, a new phase, or a radio update wakes it too. Never while a
// question is armed, locked or showing its result.
constexpr uint32_t DIM_MS = 15000;
constexpr uint8_t BL_FULL = 255, BL_DIM = 40;
enum class Lit : uint8_t { ON, DIM, OFF } lit = Lit::ON;
uint32_t active_ms = 0;

void backlight(uint8_t level) { analogWrite(pin::BACKLIGHT, level); }

void wake_screen() {
  active_ms = millis();
  if (lit == Lit::ON) return;
  if (lit == Lit::OFF) {
    tft.wakeup();
    first = true;  // draw everything again: nothing was drawn while it slept
  }
  backlight(BL_FULL);
  lit = Lit::ON;
}

bool busy_game() {
  if (on_podium) return podium.state != PodState::WAITING;
  return !home && !remote &&
         (game.phase == Phase::ARMED || game.phase == Phase::LOCKED || game.phase == Phase::RESULT);
}

void sleep_loop() {
  // Things that count as someone being there.
  static Phase last_phase = Phase::LOBBY;
  static uint32_t last_press = 0;
  uint32_t press = 0;
  for (int i = 1; i <= MAX_ID; i++) press = max(press, game.p[i].pressed_ms);
  if (game.phase != last_phase || press != last_press || busy_game() || hive_updating() || cal_on) {
    last_phase = game.phase;
    last_press = press;
    wake_screen();
    return;
  }
  if (!sleep_secs) return;
  uint32_t idle = millis() - active_ms;
  if (lit == Lit::ON && idle >= sleep_secs * 1000UL) {
    backlight(BL_DIM);
    lit = Lit::DIM;
  } else if (lit == Lit::DIM && idle >= sleep_secs * 1000UL + DIM_MS) {
    backlight(0);
    tft.sleep();
    lit = Lit::OFF;
  }
}

void touch_loop() {
  static uint32_t down_ms = 0;
  static bool held = false;
  int rx = 0, ry = 0, x = 0, y = 0;
  bool down = read_raw(rx, ry);
  if (down) read_touch(x, y);
  if (down && lit != Lit::ON) {  // this touch only wakes the screen
    wake_screen();
    was_down = true;
    down_ms = millis();
    held = false;
    return;
  }
  if (down) active_ms = millis();
  if (down && !was_down) {
    down_ms = millis();
    held = false;
  }
  // Hold 3 s anywhere: start the touch calibration (or cancel it, or close
  // the setup screen). Anywhere, so it works with the touch mapped wrong.
  // Not while a question is running.
  if (down && !held && millis() - down_ms >= 3000) {
    held = true;
    if (cal_on) {
      cal_cancel();
    } else if (setup_open) {
      setup_close();
    } else if (home || remote || on_podium || home_reachable()) {
      cal_start();
    }
    was_down = down;
    return;
  }
  if (cal_on) {
    cal_loop(down, rx, ry);
    was_down = down;
    return;
  }
  if (down && !was_down && millis() - last_tap > 200) {
    last_tap = millis();
    tap_x = x;
    tap_y = y;
    // The top bar's left end (hexagon and "< Home"): back to the home screen.
    if (!home && !setup_open && !modal_id && (remote || on_podium || home_reachable()) && y < TOP + 6 && x < 140) {
      home = true;
      remote = false;
      on_podium = false;
      first = true;
      was_down = down;
      return;
    }
    for (int i = nbtn - 1; i >= 0; i--) {
      const Btn &b = btns[i];
      if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) {
        act(b);
        break;
      }
    }
  }
  was_down = down;
}

void read_battery() {
  static uint32_t last = 0;
  if (last && millis() - last < 5000) return;
  last = millis();
  uint32_t mv = 0;
  for (int i = 0; i < 8; i++) mv += analogReadMilliVolts(pin::BATTERY);
  battery_v = mv / 8 * 2 / 1000.0f;
}
}  // namespace

namespace {
// After a rotation: the picture's size and everything placed from it.
void fit_rotation() {
  W = tft.width();
  H = tft.height();
  BTN_Y = H - 54;
}
}  // namespace

void ui_set_rotation(uint8_t r) {
  tft.setRotation(r & 7);
  fit_rotation();
  prefs.putUChar("rot", r & 7);
  ui_redraw();
}

void ui_set_touch(bool swap, bool mx, bool my) {
  set_touch(swap, mx, my);
  if (setup_open) setup_draw();
}

bool ui_podium() { return on_podium; }

bool ui_orient_command(const char *cmd) {
  uint8_t r = tft.getRotation();
  if (!strcmp(cmd, "orient")) {
  } else if (!strcmp(cmd, "screen rotate")) {
    ui_set_rotation(rotate_90(r));
  } else if (!strcmp(cmd, "screen turn")) {
    ui_set_rotation(r ^ 2);
  } else if (!strcmp(cmd, "screen mirror")) {
    ui_set_rotation(r ^ 4);
  } else if (!strcmp(cmd, "touch turn")) {
    touch_flip(true, true);
  } else if (!strcmp(cmd, "touch mirror")) {
    touch_flip(true, false);
  } else if (!strcmp(cmd, "touch swap")) {
    t_swap = !t_swap;
    save_touch();
  } else if (!strcmp(cmd, "touch cal")) {
    setup_open = false;
    cal_start();
  } else if (!strcmp(cmd, "orient defaults")) {
    set_touch(DEFAULT_TOUCH_SWAP, DEFAULT_TOUCH_MX, DEFAULT_TOUCH_MY);
    ui_set_rotation(DEFAULT_ROTATION);
  } else {
    return false;
  }
  if (setup_open) setup_draw();
  return true;
}

void ui_print_orientation() {
  uint8_t r = tft.getRotation();
  Serial.printf("screen: rot %u, %d deg from default (%s), %s | touch: swap=%d x %s, y %s (x=%.3f*raw%+.1f y=%.3f*raw%+.1f)\n",
                r & 7, screen_degrees(r), portrait() ? "portrait" : "landscape",
                r & 4 ? "mirrored" : "not mirrored", t_swap, t_kx < 0 ? "flipped" : "normal",
                t_ky < 0 ? "flipped" : "normal", t_kx, t_bx, t_ky, t_by);
}

// Every line from the Hive: remote mode keeps the replies to its commands.
void ui_on_hive(JsonDocument &d) {
  const char *what = d["buzzair"] | "";
  if (!*what || !strcmp(what, "status") || !strcmp(what, "window") || !strcmp(what, "ready")) return;
  if (!strcmp(what, "show_started")) {
    strlcpy(r_running, d["effect"] | "", sizeof(r_running));
    r_note("show %s: %d controllers, %d s", r_running, d["controllers"] | 0, d["secs"] | 0);
  } else if (!strcmp(what, "show_done")) {
    r_running[0] = 0;
    r_note("show done (%s)", d["reason"] | "?");
  } else if (!strcmp(what, "show_step")) {
    r_note("demo: %s", d["effect"] | "?");
  } else if (d["error"].is<const char *>()) {
    r_note("%s: %s", what, d["error"].as<const char *>());
  } else if (!strcmp(what, "health")) {
    r_note("#%s is %s", d["id"] | "?", d["state"] | "?");
  } else {
    r_note("%s", what);
  }
}

void ui_set_sleep(uint16_t secs) {
  sleep_secs = secs;
  prefs.putUShort("sleep", secs);
  wake_screen();
  if (setup_open) setup_draw();
}

void ui_open_setup() {
  modal_id = 0;
  setup_open = true;
  setup_draw();
}

void ui_redraw() {
  first = true;
  modal_id = 0;
  if (cal_on) cal_draw();
  else if (setup_open) setup_draw();
}

void ui_begin() {
  backlight(BL_FULL);
  prefs.begin("buzztouch", false);
  game.set.answer_secs = prefs.getUChar("clock", game.set.answer_secs);
  sleep_secs = prefs.getUShort("sleep", sleep_secs);
  active_ms = millis();
  game.set.steals = prefs.getBool("steals", game.set.steals);
  game.set.wrong_points = prefs.getChar("wrongpts", game.set.wrong_points);
  if (prefs.isKey("tkx")) {  // calibrated (0.2.2+)
    t_swap = prefs.getBool("tswap", DEFAULT_TOUCH_SWAP);
    t_kx = prefs.getFloat("tkx", 1);
    t_bx = prefs.getFloat("tbx", 0);
    t_ky = prefs.getFloat("tky", 1);
    t_by = prefs.getFloat("tby", 0);
  } else {  // flips only (0.2.1 kept these)
    set_touch(prefs.getBool("tswap", DEFAULT_TOUCH_SWAP), prefs.getBool("tmx", DEFAULT_TOUCH_MX),
              prefs.getBool("tmy", DEFAULT_TOUCH_MY));
  }
  tft.init();
  tft.setRotation(prefs.getUChar("rot", DEFAULT_ROTATION));
  fit_rotation();
  tft.fillScreen(BG);
  // Splash: the logo and the name.
  logo((W - LOGO_W) / 2, H / 2 - LOGO_H / 2 - 40);
  wordmark(W / 2, H / 2 + 70);
  tft.setFont(F_S);
  tft.setTextDatum(middle_center);
  tft.setTextColor(DIM);
  tft.drawString("BuzzTouch " BUZZTOUCH_FW, W / 2, H / 2 + 110);
  delay(900);
}

void ui_loop() {
  hive_set_mode(home || setup_open || cal_on ? HOST_MODE_IDLE
                : remote                     ? HOST_MODE_REMOTE
                : on_podium                  ? HOST_MODE_PODIUM
                                             : HOST_MODE_PARTY);
  read_battery();
  touch_loop();
  sleep_loop();
  if (lit == Lit::OFF) return;  // asleep: draw when it wakes
  if (setup_open || cal_on) return;
  if (home) {
    if (first) {
      first = false;
      home_draw();
    }
    home_status(false);
    return;
  }
  if (remote) {
    remote_loop(first);
    first = false;
    return;
  }
  if (on_podium) {
    pod_loop(first);
    first = false;
    return;
  }
  if (modal_id) {
    if (game.phase != shown) modal_id = 0;  // the game moved on under it
    else return;
  }
  bool force = first || game.phase != shown;
  if (force) {
    first = false;
    shown = game.phase;
    for (auto &s : sig_row) s = 0;
    sig_bottom = 0;
    tile_count = -1;
  }
  bool changed = force || game.version != seen_version;
  seen_version = game.version;
  static uint32_t last_frame = 0;
  bool frame = millis() - last_frame >= 40;
  if (frame) last_frame = millis();
  // Pressed tiles and rows fade back on their own: check them each frame.
  if (changed || frame) {
    switch (game.phase) {
      case Phase::LOBBY: lobby_draw(force); break;
      case Phase::READY: ready_draw(force); break;
      case Phase::ARMED: armed_draw(force); break;
      case Phase::LOCKED: locked_draw(force); break;
      case Phase::RESULT: if (force) result_draw(); break;
      case Phase::OVER: over_draw(force); break;
    }
    top_bar(force);
  }
  if (frame) {
    if (game.phase == Phase::ARMED) armed_tick();
    if (game.phase == Phase::LOCKED) locked_tick();
  }
}
