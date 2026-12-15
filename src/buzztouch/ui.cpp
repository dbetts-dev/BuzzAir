#include "ui.h"

#include <Preferences.h>

#include "board.h"
#include "game.h"
#include "hive_link.h"

namespace {
Screen tft;
Preferences prefs;

// --- Look ---------------------------------------------------------------
constexpr uint32_t BG = 0x0B0E13, BAR = 0x11151C, CARD = 0x1C2430, EDGE = 0x2E3B4E;
constexpr uint32_t TEXT = 0xE8EDF4, DIM = 0x8A97AB, FAINT = 0x5D6B80;
constexpr uint32_t HONEY = 0xFFD23F, GO = 0x2BB673, STOP = 0xE5484D, SKY = 0x3FA9FF;
constexpr uint32_t AMBER = 0xFF9F1C;

const lgfx::IFont *F_S = &fonts::FreeSansBold9pt7b;
const lgfx::IFont *F_M = &fonts::FreeSansBold12pt7b;
const lgfx::IFont *F_L = &fonts::FreeSansBold18pt7b;
const lgfx::IFont *F_XL = &fonts::FreeSansBold24pt7b;
const lgfx::IFont *F_NUM = &fonts::Font8;  // 75 px digits

constexpr int TOP = 30;        // top bar height
constexpr int BTN_Y = 266, BTN_H = 48;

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
  A_SCR_TURN, A_SCR_MIRROR, A_T_CAL, A_T_PAD, A_SET_RESET, A_SET_DONE,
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
  uint32_t s = mix(mix(hive, game.hive_channel), (uint32_t)(battery_v * 20));
  for (const char *p = mid; *p; p++) s = mix(s, *p);
  if (!force && s == sig_top) return;
  sig_top = s;
  tft.fillRect(0, 0, W, TOP, BAR);
  hexagon(14, 15, 9, HONEY);
  tft.setFont(F_S);
  tft.setTextDatum(middle_left);
  tft.setTextColor(TEXT);
  tft.drawString("BuzzAir Party", 30, 15);
  tft.setTextDatum(middle_center);
  tft.setTextColor(game.time_up && game.phase == Phase::LOCKED ? STOP : HONEY);
  tft.drawString(mid, W / 2, 15);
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

void lobby_bottom(bool force) {
  uint32_t s = mix(mix(mix(game.set.answer_secs, game.set.steals), game.set.wrong_points + 9),
                   game_players() * 2 + (game.question > 0));
  if (!force && s == sig_bottom) return;
  sig_bottom = s;
  nbtn = 0;  // the lobby's tiles are added back below
  tft.fillRect(0, BTN_Y - 4, W, H - BTN_Y + 4, BG);
  int w = 88, gap = 6, x = 6;
  button(x, BTN_Y, w, BTN_H, "All in", CARD, A_JOIN_ALL, 0, F_S); x += w + gap;
  button(x, BTN_Y, w, BTN_H, clock_label(), CARD, A_CLOCK, 0, F_S); x += w + gap;
  button(x, BTN_Y, w, BTN_H, game.set.steals ? "Steals on" : "No steals", CARD, A_STEALS, 0, F_S); x += w + gap;
  button(x, BTN_Y, w, BTN_H, game.set.wrong_points ? "Wrong -1" : "Wrong 0", CARD, A_WRONG_PTS, 0, F_S); x += w + gap;
  bool can = game_players() > 0;
  button(x, BTN_Y, W - x - 6, BTN_H, game.question ? "Resume" : "Start", can ? HONEY : EDGE, A_START);
  tile_count = -1;  // buttons were reset: re-add the tiles too
}

void tile_rect(int i, int n, int &x, int &y, int &w, int &h) {
  int cols = 5, rows = n <= 10 ? 2 : 4;
  int gx = 8, gy = 8, top = 62, bottom = BTN_Y - 10;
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
    tft.fillRect(0, TOP, W, BTN_Y - 4 - TOP, BG);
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
    tft.fillRect(0, 56, W, BTN_Y - 4 - 56, BG);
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
      tft.drawString(hive_heard() ? "Waiting for the Hive's controller list..."
                                  : "Looking for the Hive's beacon...",
                     W / 2, 150);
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
    tft.fillCircle(125, 148, 104, dim(GO, 35));
    tft.fillCircle(125, 148, 94, GO);
    tft.setTextColor(0xFFFFFF);
    tft.setTextDatum(middle_center);
    tft.setFont(F_XL);
    tft.drawString("GO", 125, 132);
    tft.setFont(F_S);
    tft.drawString("open the buzzers", 125, 176);
    add_btn(20, 44, 210, 210, A_ARM);
    tft.setFont(F_S);
    tft.setTextColor(DIM);
    tft.setTextDatum(middle_left);
    tft.drawString("Scores (tap to edit)", 252, TOP + 14);
    button(252, BTN_Y, 108, BTN_H, "Players", CARD, A_LOBBY, 0, F_S);
    button(366, BTN_Y, 108, BTN_H, "End game", CARD, A_END, 0, F_S);
  }
  scoreboard(250, TOP + 30, 224, 6, force);
}

// --- Armed ----------------------------------------------------------------------
void armed_draw(bool force) {
  if (force) {
    tft.fillRect(0, TOP, W, H - TOP, BG);
    nbtn = 0;
    tft.fillArc(240, 140, 108, 96, 0, 360, dim(SKY, 25));
    tft.setTextDatum(middle_center);
    tft.setTextColor(SKY);
    tft.setFont(F_M);
    tft.drawString(game.steal ? "STEAL!" : "BUZZERS", 240, 104);
    tft.drawString(game.steal ? "buzz to steal" : "OPEN", 240, 132);
    if (game.steal) {
      char out[64] = "out:";
      for (int i = 1; i <= MAX_ID; i++)
        if (game.locked_out[i]) snprintf(out + strlen(out), sizeof(out) - strlen(out), " #%d", i);
      tft.setFont(F_S);
      tft.setTextColor(STOP);
      tft.drawString(out, 240, 214);
    }
    button(6, BTN_Y, 150, BTN_H, "Cancel", CARD, A_CANCEL, 0, F_S);
    button(W - 156, BTN_Y, 150, BTN_H, "Skip question", CARD, A_SKIP, 0, F_S);
    last_secs = -1;
  }
}

void armed_tick() {
  // A bright arc chasing round the ring.
  tft.fillArc(240, 140, 108, 96, spin_angle, spin_angle + 40, dim(SKY, 25));
  spin_angle = (spin_angle + 12) % 360;
  tft.fillArc(240, 140, 108, 96, spin_angle, spin_angle + 40, SKY);
  int secs = (millis() - game.phase_ms) / 1000;
  if (secs != last_secs) {
    last_secs = secs;
    char b[8];
    snprintf(b, sizeof(b), "%d", secs);
    tft.setFont(F_XL);
    tft.setTextDatum(middle_center);
    tft.setTextColor(TEXT, BG);
    tft.setTextPadding(120);
    tft.drawString(b, 240, 178);
    tft.setTextPadding(0);
  }
}

// --- Locked: someone is in ------------------------------------------------
constexpr int HX = 120, HY = 142, HR = 84;

void locked_order(bool force) {
  for (int i = 0; i < 5; i++) {
    uint32_t s = i < game.order_n ? mix(game.order[i].id, game.order[i].gap_us) | 1 : 2;
    if (!force && s == sig_row[i]) continue;
    sig_row[i] = s;
    int x = 262, y = TOP + 10 + i * 44, w = 210, h = 38;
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
    button(6, BTN_Y, 168, BTN_H, "Correct", GO, A_CORRECT);
    button(180, BTN_Y, 168, BTN_H, "Wrong", STOP, A_WRONG);
    button(354, BTN_Y, 120, BTN_H, "Skip", CARD, A_SKIP, 0, F_S);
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
  hexagon(W / 2, 128, 70, game.p[game.winner].color);
  tft.setTextColor(ink(game.p[game.winner].color));
  tft.drawString(b, W / 2, 132);
  tft.setTextColor(0xFFFFFF);
  tft.setFont(F_XL);
  if (game.result_right) strcpy(b, "Correct! +1");
  else if (game.result_points) snprintf(b, sizeof(b), "Wrong  %d", game.result_points);
  else strcpy(b, "Wrong");
  tft.drawString(b, W / 2, 236);
  if (!game.result_right && game.set.steals && game_eligible() > 0) {
    tft.setFont(F_S);
    tft.drawString("steal coming up...", W / 2, 280);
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
  const int px[3] = {165, 10, 320}, ph[3] = {130, 90, 60};
  for (int rank = 0; rank < n; rank++) {
    const Player &p = game.p[ids[rank]];
    int x = px[rank], h = ph[rank], base = 252;
    tft.fillRoundRect(x, base - h, 150, h, 8, dim(p.color, 55));
    hexagon(x + 75, base - h - 34, 30, p.color);
    char b[16];
    tft.setTextDatum(middle_center);
    tft.setFont(F_L);
    tft.setTextColor(ink(p.color));
    snprintf(b, sizeof(b), "%d", ids[rank]);
    tft.drawString(b, x + 75, base - h - 32);
    tft.setTextColor(0xFFFFFF);
    snprintf(b, sizeof(b), "%d pt%s", p.score, p.score == 1 || p.score == -1 ? "" : "s");
    tft.setFont(F_M);
    tft.drawString(b, x + 75, base - h / 2);
  }
  if (n) {
    tft.setFont(F_S);
    tft.setTextColor(HONEY);
    tft.setTextDatum(middle_center);
    tft.drawString("WINNER", 235, TOP + 14);
  }
  button(6, BTN_Y, 230, BTN_H, "Keep playing", CARD, A_RESUME, 0, F_S);
  button(244, BTN_Y, 230, BTN_H, "New game", HONEY, A_NEW);
}

// --- Score editor (a card over the ready/over screen) -----------------------
void modal_draw() {
  const Player &p = game.p[modal_id];
  int x = 90, y = 60, w = 300, h = 200;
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
const int CAL_X[4] = {CM, W - 1 - CM, W - 1 - CM, CM};
const int CAL_Y[4] = {CM, CM, H - 1 - CM, H - 1 - CM};
const char *const CAL_NAME[4] = {"top left", "top right", "bottom right", "bottom left"};

void cal_draw(const char *note = nullptr) {
  nbtn = 0;
  tft.fillScreen(BG);
  tft.setTextDatum(middle_center);
  tft.setFont(F_M);
  tft.setTextColor(TEXT);
  tft.drawString("Touch calibration", W / 2, 112);
  char b[48];
  snprintf(b, sizeof(b), "Press the target: %s (%d of 4)", CAL_NAME[cal_step], cal_step + 1);
  tft.setFont(F_S);
  tft.setTextColor(HONEY);
  tft.drawString(b, W / 2, 148);
  if (note) {
    tft.setTextColor(STOP);
    tft.drawString(note, W / 2, 178);
  }
  tft.setTextColor(FAINT);
  tft.drawString("hold 3 s anywhere: cancel", W / 2, 208);
  int x = CAL_X[cal_step], y = CAL_Y[cal_step];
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
    cal_draw("Those presses didn't spread out: once more");
    return;
  }
  t_swap = swap;
  t_kx = (CAL_X[1] - CAL_X[0]) / (right - left);
  t_bx = CAL_X[0] - t_kx * left;
  t_ky = (CAL_Y[3] - CAL_Y[0]) / (bottom - top);
  t_by = CAL_Y[0] - t_ky * top;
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
// `setup` over USB, or after a calibration. Screen: turn 180 and mirror
// (after either, the touch is calibrated again to fit). Touch: calibrate,
// and a pad that shows where taps land. Every change is kept at once.
constexpr int PAD_X = 10, PAD_Y = 188, PAD_W = 310, PAD_H = 124;

void setup_state_line() {
  uint8_t r = tft.getRotation();
  char b[96];
  snprintf(b, sizeof(b), "Screen: rot %u%s    Touch: x %s, y %s%s", r & 7, r & 4 ? ", mirrored" : "",
           t_kx < 0 ? "flipped" : "normal", t_ky < 0 ? "flipped" : "normal", t_swap ? ", swapped" : "");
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
  tft.setTextDatum(middle_right);
  tft.setTextColor(DIM);
  tft.drawString("hold 3 s anywhere: done", W - 10, 15);
  setup_state_line();
  tft.setFont(F_S);
  tft.setTextColor(DIM);
  tft.setTextDatum(middle_left);
  tft.drawString("SCREEN", 10, 72);
  tft.drawString("TOUCH", 10, 134);
  uint8_t r = tft.getRotation();
  button(90, 50, 150, 44, "Turn 180", CARD, A_SCR_TURN, 0, F_S);
  button(246, 50, 150, 44, r & 4 ? "Mirror: on" : "Mirror: off", r & 4 ? SKY : CARD, A_SCR_MIRROR, 0, F_S);
  button(90, 112, 306, 44, "Calibrate touch", CARD, A_T_CAL, 0, F_S);
  setup_pad();
  add_btn(PAD_X, PAD_Y, PAD_W, PAD_H, A_T_PAD);
  button(330, PAD_Y, 144, 56, "Defaults", CARD, A_SET_RESET, 0, F_S);
  button(330, PAD_Y + 68, 144, 56, "Done", HONEY, A_SET_DONE);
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
      ui_set_rotation(tft.getRotation() ^ (b.act == A_SCR_TURN ? 2 : 4));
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
    default: break;
  }
}

void touch_loop() {
  static uint32_t down_ms = 0;
  static bool held = false;
  int rx = 0, ry = 0, x = 0, y = 0;
  bool down = read_raw(rx, ry);
  if (down) read_touch(x, y);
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
    } else if (game.phase == Phase::LOBBY || game.phase == Phase::READY || game.phase == Phase::OVER) {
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

void ui_set_rotation(uint8_t r) {
  tft.setRotation(r & 7);
  prefs.putUChar("rot", r & 7);
  ui_redraw();
}

void ui_set_touch(bool swap, bool mx, bool my) {
  set_touch(swap, mx, my);
  if (setup_open) setup_draw();
}

bool ui_orient_command(const char *cmd) {
  uint8_t r = tft.getRotation();
  if (!strcmp(cmd, "orient")) {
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
  Serial.printf("screen: rot %u, %s, %s | touch: swap=%d x %s, y %s (x=%.3f*raw%+.1f y=%.3f*raw%+.1f)\n",
                r & 7,
                (r & 3) == (DEFAULT_ROTATION & 3) ? "default way up" : (r & 1) ? "turned 180" : "portrait (wrong)",
                r & 4 ? "mirrored" : "not mirrored", t_swap, t_kx < 0 ? "flipped" : "normal",
                t_ky < 0 ? "flipped" : "normal", t_kx, t_bx, t_ky, t_by);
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
  pinMode(pin::BACKLIGHT, OUTPUT);
  digitalWrite(pin::BACKLIGHT, HIGH);
  prefs.begin("buzztouch", false);
  game.set.answer_secs = prefs.getUChar("clock", game.set.answer_secs);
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
  tft.fillScreen(BG);
  // Splash.
  hexagon(W / 2, 130, 60, HONEY);
  tft.setFont(F_XL);
  tft.setTextDatum(middle_center);
  tft.setTextColor(TEXT);
  tft.drawString("BuzzAir Party", W / 2, 232);
  tft.setFont(F_S);
  tft.setTextColor(DIM);
  tft.drawString("BuzzTouch " BUZZTOUCH_FW, W / 2, 270);
  delay(900);
}

void ui_loop() {
  read_battery();
  touch_loop();
  if (setup_open || cal_on) return;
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
