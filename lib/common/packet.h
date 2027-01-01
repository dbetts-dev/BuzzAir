#pragma once
// BuzzAir — shared ESP-NOW packet formats. One place, all targets.
// Presses go unicast to BuzzAirHive (acknowledged, retried); everything
// else is broadcast on the ESP-NOW channel. Hive -> controller game
// state travels in the beacon (no separate command packets since 0.6.0).
// Keep packets small (< 250 bytes, ESP-NOW v1 limit).

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <esp_wifi_types.h>

inline constexpr uint8_t PKT_PRESS = 1;
inline constexpr uint8_t PKT_HELLO = 2;
// 3 was PKT_COMMAND (fw <= 0.5.0); state is in the beacon now.
inline constexpr uint8_t PKT_BEACON = 4;
inline constexpr uint8_t PKT_TEST = 5;
inline constexpr uint8_t PKT_PRESS_FIX = 6;  // fw 0.8.0, see PressFixPacket
inline constexpr uint8_t PKT_SHOW = 7;       // fw 0.11.0, see ShowPacket
inline constexpr uint8_t PKT_STRIP = 8;      // fw 0.16.0, see StripPacket
inline constexpr uint8_t PKT_STRIP_HELLO = 9;  // fw 0.16.0, see StripHelloPacket
// Controller firmware updates (fw 0.18.0): see OtaBeginPacket.
inline constexpr uint8_t PKT_OTA_BEGIN = 10;
inline constexpr uint8_t PKT_OTA_DATA = 11;
inline constexpr uint8_t PKT_OTA_STATUS = 12;
inline constexpr uint8_t PKT_OTA_ACTIVATE = 13;
inline constexpr uint8_t PKT_OTA_ABORT = 14;
// A wireless game host, e.g. BuzzTouch (fw 1.2.0): see HostLinePacket.
inline constexpr uint8_t PKT_HOST_HELLO = 15;
inline constexpr uint8_t PKT_HOST_LINE = 16;
inline constexpr uint8_t PKT_HOST_ROSTER = 17;
// Bench power tests (fw 1.5.0): see PowerPacket.
inline constexpr uint8_t PKT_POWER = 18;
inline constexpr uint8_t PKT_POWER_REPORT = 19;  // fw 1.5.1, see PowerReportPacket

// Game state carried in the beacon (BeaconPacket.cmd).
inline constexpr uint8_t CMD_ARM = 1;    // macs[] = eligible (0 = all)
inline constexpr uint8_t CMD_RESET = 2;  // IDLE
inline constexpr uint8_t CMD_LOCK = 3;   // macs[0] = winner (if any)
inline constexpr uint8_t STATE_MAX_MACS = 20;

// Controller -> Hive. Unicast to the Hive's MAC (learned from its
// beacon), so the radio acknowledges it and the controller retries
// until it is acknowledged (see controller pump_tx). Broadcast only
// until the first beacon is heard.
// ts_us is micros() captured in the button ISR, on the CONTROLLER's
// clock (time since that controller booted). Controller clocks are
// not synchronised, so the Hive must NOT compare ts_us across
// controllers. Instead the controller sends age_us = micros() at send
// - ts_us (how long ago the press happened, on its own clock), and
// the Hive computes press time = Hive micros() at receive - age_us,
// putting every press on the Hive's single clock. Airtime is
// sub-millisecond and near-constant, so it cancels out in ranking.
// age_us is re-stamped on every retry, so a retried press keeps its
// place; only the radio's own retries inside one attempt are unseen.
// seq is per boot (boot_id): the Hive drops repeats (seq already seen)
// and counts gaps (presses that never arrived).
// Packet layout v4 (fw 0.5.0): boot_id, attempt, flags, test_round
// appended. Hives reject shorter press packets — reflash all nodes
// together.
struct PressPacket {
  uint8_t type;       // PKT_PRESS
  uint8_t mac[6];
  uint32_t seq;       // increments per press on this controller
  uint32_t ts_us;     // micros() at the interrupt (controller clock)
  uint16_t round_id;
  uint32_t age_us;    // micros() at send - ts_us (controller clock)
  uint16_t boot_id;   // random per controller boot
  uint8_t attempt;    // 0 = first send, 1.. = retries
  uint8_t flags;      // PRESS_FLAG_*
  uint16_t test_round;  // test presses: test id (soak) or round (tie)
} __attribute__((packed));
inline constexpr uint8_t PRESS_FLAG_TEST = 0x01;  // synthetic, test mode

// Controller -> Hive, unicast, right after a press whose send took
// longer than usual (PRESS_FIX_MIN_US in config.h): the radio held it
// for extra_us after age_us was stamped, so the press really happened
// extra_us earlier than the Hive placed it. The Hive moves that press
// (boot_id + seq) earlier if its fairness window is still open.
// Older Hives ignore it; older controllers never send it.
struct PressFixPacket {
  uint8_t type;  // PKT_PRESS_FIX
  uint8_t mac[6];
  uint16_t boot_id;
  uint32_t seq;
  uint32_t extra_us;
} __attribute__((packed));

// Radio rest diagnostics (fw 1.9.7), carried at the end of a HELLO.
// The awake time since the last HELLO split by why the radio stayed on,
// in ms: listening for the grid beacon after a wake, the next beacon too
// close to sleep, rest not allowed (block_ms by REST_BLOCK_*), and the
// rest (a beacon just in, or no grid yet). wait_*: radio up -> grid
// beacon heard after a wake, us. Added Dec 25 to find why the S3s spend
// a few % more time awake for hours at a time.
inline constexpr uint8_t REST_BLOCK_OFF = 0,     // Hive rest off, no grid, no peer
                         REST_BLOCK_GAME = 1,    // armed, fast blink or solid LED
                         REST_BLOCK_BUSY = 2,    // show, soak, tie, OTA, power lab
                         REST_BLOCK_LINK = 3,    // Hive lost, HELLO or press in flight
                         REST_BLOCK_BUTTON = 4,  // button held
                         REST_BLOCK_USB = 5,     // a computer on USB
                         REST_BLOCK_QUIET = 6,   // REST_QUIET_MS after a change
                         REST_BLOCK_N = 7;
struct RestDiag {
  uint8_t ver;  // 1 (fw 1.9.7), 2 (1.9.8); 0 = not sent
  uint16_t listen_ms;
  uint16_t close_ms;
  uint16_t other_ms;
  uint16_t block_ms[REST_BLOCK_N];
  uint16_t sleeps;      // light sleeps (beacon and LED-edge wakes)
  uint16_t rest_wakes;  // radio restarts for a grid beacon
  uint16_t wait_avg_us;
  uint16_t wait_max_us;
  uint8_t misses;       // grid beacons not heard after a wake
  // ver 2 (fw 1.9.8): the measured beacon period minus 500 ms on our
  // clock, the mean error of heard grid beacons against the prediction
  // (late > 0), and grid jumps (an error over GRID_JUMP_US).
  int16_t period_adj_us;
  int16_t late_avg_us;
  uint8_t jumps;
} __attribute__((packed));

// Controller -> Hive, on boot and every HELLO_INTERVAL_MS (5 s).
// battery_mv: millivolts, or BATTERY_MV_NOT_PRESENT (-1) when the
// board has no battery telemetry (C3 USB prototype — never faked).
// Packet layout v3 (fw 0.5.0): boot_id and transmit counters appended.
struct HelloPacket {
  uint8_t type;  // PKT_HELLO
  uint8_t mac[6];
  uint16_t round_id;  // last round this controller saw (0 = none)
  uint32_t hello_seq;  // increments per HELLO (gaps = missed hellos)
  uint32_t uptime_ms;  // millis() on the controller
  uint32_t press_count;  // presses queued for sending (= last press seq)
  uint8_t channel;  // ESP-NOW channel the controller is actually on
  int16_t battery_mv;  // -1 = no battery telemetry on this board
  char fw_version[8];  // e.g. "0.5.0", NUL-terminated
  uint16_t boot_id;  // same as in PressPacket
  uint32_t press_retries;  // press sends that needed a retry
  uint32_t press_drops;    // presses given up after PRESS_MAX_ATTEMPTS
  uint32_t press_slow;     // acks slower than PRESS_SLOW_US (busy channel)
  // fw 0.9.0+. Older controllers send a shorter HELLO that ends before
  // these; BuzzAirHive accepts both (HELLO_V1_SIZE) and reports them
  // as null.
  int16_t temp_c10;      // chip temperature, 0.1 degC; TEMP_NOT_PRESENT = none
  uint8_t reset_reason;  // esp_reset_reason_t of this boot
  // fw 1.7.0+. HELLO_WAKE_*; older controllers end before this (0).
  uint8_t wake_flags;
  // fw 1.9.0+ (radio rest). Share of the time since the last HELLO spent
  // with the radio off, in %, and the longest radio restart in that
  // time, us. Older controllers end before these (reported as null).
  uint8_t rest_pct;
  uint16_t radio_up_us;
  // fw 1.9.1+: why it last deep-slept or restarted on its own
  // (SLEEP_WHY_*, kept through the sleep in RTC memory; 0 = none since
  // power-on), and in the boot before that: Hive-lost rescans and
  // radio-rest resyncs (missed grid beacons). Older ones end before.
  uint8_t last_sleep;
  uint16_t prev_rescans;
  uint16_t prev_resyncs;
  // fw 1.9.7+: where the awake time went since the last HELLO (see
  // RestDiag). Older ones end before this (ver 0 = not sent).
  RestDiag diag;
} __attribute__((packed));
inline constexpr uint8_t SLEEP_WHY_NONE = 0, SLEEP_WHY_NO_HIVE = 1, SLEEP_WHY_NAP = 2,
                         SLEEP_WHY_LOW_BATTERY = 3, SLEEP_WHY_BROWNOUT = 4,
                         SLEEP_WHY_DEAF = 5;  // restart: Hive hears us, we can't hear it
// HELLO up to and including wake_flags (fw 1.7.0-1.8.x).
inline constexpr size_t HELLO_V3_SIZE = offsetof(HelloPacket, rest_pct);
// This boot came out of deep sleep by a button press (sent for the first
// NAP_WAKE_GRACE_MS): the Hive ends a nap, so one press wakes the room.
inline constexpr uint8_t HELLO_WAKE_BUTTON = 0x01;
// Shortest HELLO BuzzAirHive accepts: controllers before fw 0.9.0.
inline constexpr size_t HELLO_V1_SIZE = offsetof(HelloPacket, temp_c10);
inline constexpr int16_t TEMP_NOT_PRESENT = INT16_MIN;
inline constexpr uint8_t RESET_REASON_NOT_PRESENT = 0xFF;

// Hive -> Controllers, broadcast every BEACON_INTERVAL_MS on the Hive's
// ESP-NOW channel, and at once (3x, 20 ms apart) whenever the game
// state changes. It carries:
// - the channel, so controllers find the Hive at boot / after a move;
// - the Hive's MAC (frame source), for unicast presses;
// - flags (BEACON_FLAG_FORWARD_ALL);
// - the current game state. state_seq changes on every state change;
//   a controller applies the state whenever state_seq differs from
//   the last one it applied. So a controller that missed the change,
//   or rebooted mid-round, corrects itself from the next beacon
//   (<= 500 ms). The Hive starts state_seq at a random value, so a
//   Hive reboot is also seen as a change.
// Packet layout v3 (fw 0.6.0): state appended; controllers reject
// shorter beacons — reflash all nodes together.
// v4 (fw 0.7.0): press_rate appended. Older controllers accept the
// longer beacon and ignore it; 0.7.0 controllers accept a v3 beacon
// (no press_rate = 1 Mbps).
// v5 (fw 0.12.0): host_us appended — the Hive's micros() when sent.
// Controllers run their blink patterns on it, so idle / locked-out /
// winner blinks are in step on every controller, whenever each was
// powered on. Older controllers ignore it.
// v6 (fw 1.9.14): strip_pct appended, for controllers with an LED strip.
// Older controllers and plain builds ignore it; a strip build that hears
// a v5 beacon uses 100.
struct BeaconPacket {
  uint8_t type;  // PKT_BEACON
  uint8_t channel;  // the channel this beacon was sent on
  uint16_t round_id;
  uint8_t flags;  // BEACON_FLAG_*
  uint16_t state_seq;
  uint8_t cmd;        // CMD_ARM / CMD_RESET / CMD_LOCK
  uint8_t mac_count;  // ARM: eligible (0 = all); LOCK: winner in macs[0]
  uint8_t macs[STATE_MAX_MACS][6];
  uint8_t press_rate;  // Mbps for unicast presses (0 = 1); see espnow_rate
  uint32_t host_us;    // v5: Hive micros() at send
  uint8_t strip_pct;   // v6: brightness of the controllers' LED strips, 0-100
} __attribute__((packed));
inline constexpr int BEACON_V3_LEN = (int)offsetof(BeaconPacket, press_rate);
inline constexpr int BEACON_V4_LEN = (int)offsetof(BeaconPacket, host_us);
inline constexpr int BEACON_V5_LEN = (int)offsetof(BeaconPacket, strip_pct);

// ESP-NOW PHY rate for presses. The default (1 Mbps, 802.11b) has the
// longest range but ~1 ms of airtime per press; with 14 controllers
// the channel saturated at ~700 presses / s (Dec 7). OFDM rates cut
// the airtime several times at some cost in range. Beacons and HELLOs
// stay at 1 Mbps, so every controller keeps hearing the Hive.
// Returns false for an unsupported value.
inline bool espnow_rate(uint8_t mbps, wifi_phy_mode_t &mode, wifi_phy_rate_t &rate) {
  mode = WIFI_PHY_MODE_11G;
  switch (mbps) {
    case 0:
    case 1:  mode = WIFI_PHY_MODE_11B; rate = WIFI_PHY_RATE_1M_L; return true;
    case 2:  mode = WIFI_PHY_MODE_11B; rate = WIFI_PHY_RATE_2M_S; return true;
    case 11: mode = WIFI_PHY_MODE_11B; rate = WIFI_PHY_RATE_11M_S; return true;
    case 6:  rate = WIFI_PHY_RATE_6M; return true;
    case 9:  rate = WIFI_PHY_RATE_9M; return true;
    case 12: rate = WIFI_PHY_RATE_12M; return true;
    case 18: rate = WIFI_PHY_RATE_18M; return true;
    case 24: rate = WIFI_PHY_RATE_24M; return true;
    case 36: rate = WIFI_PHY_RATE_36M; return true;
    case 48: rate = WIFI_PHY_RATE_48M; return true;
    case 54: rate = WIFI_PHY_RATE_54M; return true;
  }
  return false;
}

// Hive is a Buzz Pico replacement (BuzzAirHive): controllers send EVERY
// press, in any state. The Pi's judge decides early / locked / clock
// vote, exactly as with the wired Pico. The game state only drives
// the controller LEDs.
inline constexpr uint8_t BEACON_FLAG_FORWARD_ALL = 0x01;
// Hive fw 1.7.0+: "nap". Every idle controller that hears it goes to
// deep sleep and rechecks every NO_HIVE_RECHECK_MS while the flag stays
// set. Set from the console (Sleep all) or after the Hive's idle
// timeout; cleared from the console, by a game command, or by a
// controller woken with its button (HELLO_WAKE_BUTTON).
inline constexpr uint8_t BEACON_FLAG_NAP = 0x02;
// Hive fw 1.9.0+: "radio rest". Idle controllers may turn their radio
// off between beacons and wake for each one (light sleep). The Hive
// sets it only while nothing needs the controllers at once: the game
// reset, no round, no show, no test, no firmware update, rest enabled.
inline constexpr uint8_t BEACON_FLAG_REST = 0x04;
// Hive fw 1.9.0+: this beacon is one of the regular ones, sent on a
// fixed BEACON_INTERVAL_MS grid (not a state-change repeat), so a
// resting controller can tell when the next one comes.
inline constexpr uint8_t BEACON_FLAG_GRID = 0x08;

// Hive -> Controllers. Broadcast. Test mode: synthetic presses so the
// radio and the ranking can be measured without anyone pressing.
// SOAK: every listed controller (mac_count 0 = all) sends `count` test
//   presses, interval_ms apart on average (randomised so controllers
//   collide like real players). test_id tags them.
// TIE: controller k in macs[] fires a test press k * spacing_us after
//   it hears this packet (the same broadcast frame reaches every
//   controller at once). The Hive checks it ranks them in list order.
// STOP: cancel any test.
inline constexpr uint8_t TEST_STOP = 0;
inline constexpr uint8_t TEST_SOAK = 1;
inline constexpr uint8_t TEST_TIE = 2;
inline constexpr uint8_t TEST_MAX_MACS = 20;
struct TestPacket {
  uint8_t type;  // PKT_TEST
  uint8_t mode;  // TEST_*
  uint16_t test_round;  // SOAK: test id; TIE: round number
  uint16_t count;       // SOAK only
  uint16_t interval_ms; // SOAK only
  uint32_t spacing_us;  // TIE only
  uint8_t mac_count;
  uint8_t macs[TEST_MAX_MACS][6];
} __attribute__((packed));

// Hive -> Controllers. Broadcast. LED light show (demo / bench), only
// while the game is IDLE; never touches the press path.
// Controllers share no clock, so the packet carries the show time
// instead: elapsed_us = microseconds since the show started, on the
// Hive's clock, stamped just before sending. One broadcast frame
// reaches every controller at the same instant (the tie test relies
// on the same thing), so each controller sets
//   show start = its micros() at receive - elapsed_us
// and draws the effect from (show time, its position). The Hive
// resends every SHOW_RESEND_MS, so a controller that missed the start
// joins within that, and drift between crystals (~20 ppm) is trimmed.
// Position k = macs[k], in controller-number order; ids[k] is that
// controller's number (for SHOW_COUNT). A controller not in macs[]
// keeps its game LED.
// Stops: SHOW_STOP, any game state other than IDLE in the beacon, or
// SHOW_TIMEOUT_MS without a show packet (Hive gone).
// ripple_pos / ripple_us: the last real press during the show
// (position, show time); a white pulse spreads out from it.
// SHOW_SYNC: a white flash every period, and each controller sends a
// test press (PRESS_FLAG_TEST, test_round = flash number) the moment
// it lights, so the Hive can measure how far apart the flashes are.
// Older controllers ignore the packet type.
inline constexpr uint8_t SHOW_STOP = 0;
inline constexpr uint8_t SHOW_RAINBOW = 1;  // all the same color, cycling
inline constexpr uint8_t SHOW_WAVE = 2;     // rainbow moving along the row
inline constexpr uint8_t SHOW_CHASE = 3;    // one light with a tail, laps
inline constexpr uint8_t SHOW_BOUNCE = 4;   // scanner, end to end and back
inline constexpr uint8_t SHOW_BREATHE = 5;  // all fade in and out together
inline constexpr uint8_t SHOW_STROBE = 6;   // all flash together
inline constexpr uint8_t SHOW_SPARKLE = 7;  // random white twinkles
inline constexpr uint8_t SHOW_FIRE = 8;     // flickering flames
inline constexpr uint8_t SHOW_POLICE = 9;   // red / blue, alternate halves
inline constexpr uint8_t SHOW_FILL = 10;    // light up one by one, flash
inline constexpr uint8_t SHOW_COUNT = 11;   // blink own number (identify)
inline constexpr uint8_t SHOW_SYNC = 12;    // flash + measured sync
// Christmas shows (fw 1.8.0, drawn by lib/common/show_xmas.h). Older
// controllers and BuzzLights take an effect they don't know as a stop
// and stay dark for it.
inline constexpr uint8_t SHOW_CANDY = 13;     // red / white stripes rolling
inline constexpr uint8_t SHOW_BULBS = 14;     // colored C9 bulb string
inline constexpr uint8_t SHOW_TWINKLE = 15;   // warm-white fairy lights
inline constexpr uint8_t SHOW_REDGREEN = 16;  // red and green marching
inline constexpr uint8_t SHOW_SNOW = 17;      // white flakes drifting, icy blue
inline constexpr uint8_t SHOW_TREE = 18;      // green, ornaments, tinsel glints
inline constexpr uint8_t SHOW_EFFECTS = 19;
inline const char *const SHOW_NAMES[SHOW_EFFECTS] = {
    "stop",    "rainbow",   "wave",  "chase",   "bounce",  "breathe", "strobe",
    "sparkle", "fire",      "police", "fill",   "count",   "sync",    "candycane",
    "bulbs",   "twinkle",   "redgreen", "snow", "tree"};
inline constexpr uint8_t SHOW_MAX_MACS = 20;
inline constexpr uint8_t SHOW_NO_RIPPLE = 0xFF;
inline constexpr uint32_t SHOW_RESEND_MS = 250;
inline constexpr uint32_t SHOW_TIMEOUT_MS = 2000;
struct ShowPacket {
  uint8_t type;         // PKT_SHOW
  uint8_t effect;       // SHOW_*
  uint16_t show_id;     // new for every effect started
  uint32_t elapsed_us;  // show time when sent (Hive clock)
  uint16_t period_ms;   // one cycle of the effect; 0 = its default
  uint8_t rgb[3];       // 0,0,0 = the effect's own colors
  uint8_t brightness;   // S3 WS2812, 1-255 (the game uses 80)
  uint8_t ripple_pos;   // SHOW_NO_RIPPLE = none
  uint32_t ripple_us;   // show time of that press
  uint8_t count;        // positions in use
  uint8_t ids[SHOW_MAX_MACS];
  uint8_t macs[SHOW_MAX_MACS][6];
} __attribute__((packed));

// Hive -> LED strip (e.g. the Apollo MLED-1, src/strip). Broadcast.
// The Pi's LED lines for the Buzz Pico's perimeter strip
// (WINDOW_STATE, BUZZ_ACCEPTED, CORRECT, WRONG, STEAL, BUZZ_REJECTED,
// RESET, CLOCK_START / CLOCK_STOP, LED_EFFECT, LED_TEST, LED_PIXEL),
// flattened (payload merged in, judge-only fields dropped) and passed
// on as JSON text, so the strip runs the Pico's own handle_event().
// Sent only while a strip has said hello in the last STRIP_SEEN_MS, so
// a venue without one has no extra traffic. Each new line goes out
// STRIP_BURST times, STRIP_BURST_GAP_MS apart; on every strip hello
// the latest line goes out once more, so a strip that missed it, or
// booted mid-show, catches up within STRIP_HELLO_MS.
// hive_boot is random per Hive boot; seq counts lines. The strip
// applies a line once: a new hive_boot, or seq ahead of the last.
// elapsed_ms = how long ago the Hive got the line; the strip starts the
// effect that far in, so a late copy lands in the right place.
// json is not NUL-terminated: its length is the packet length minus
// STRIP_HEADER_LEN. Lines longer than STRIP_JSON_MAX are dropped.
// Older controllers ignore both packet types.
inline constexpr uint8_t STRIP_JSON_MAX = 236;
inline constexpr uint8_t STRIP_BURST = 3;
inline constexpr uint32_t STRIP_BURST_GAP_MS = 20;
inline constexpr uint32_t STRIP_HELLO_MS = 2000;
inline constexpr uint32_t STRIP_SEEN_MS = 10000;
struct StripPacket {
  uint8_t type;         // PKT_STRIP
  uint16_t hive_boot;   // random per Hive boot
  uint16_t seq;         // per line
  uint32_t elapsed_ms;  // since the Hive got this line
  uint8_t len;          // bytes of json
  char json[STRIP_JSON_MAX];
} __attribute__((packed));
inline constexpr int STRIP_HEADER_LEN = (int)offsetof(StripPacket, json);

// Strip -> Hive. Broadcast every STRIP_HELLO_MS once the strip hears
// the Hive's beacon. The strip's only transmission: it never presses,
// never gets a controller label, never touches the fairness window.
struct StripHelloPacket {
  uint8_t type;  // PKT_STRIP_HELLO
  uint16_t leds;
  char fw[12];
} __attribute__((packed));

inline void mac_to_str(const uint8_t mac[6], char *out, size_t out_len) {
  snprintf(out, out_len, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1],
           mac[2], mac[3], mac[4], mac[5]);
}

inline bool mac_equal(const uint8_t a[6], const uint8_t b[6]) {
  return memcmp(a, b, 6) == 0;
}

// --- A wireless game host (fw 1.2.0) -------------------------------------
// BuzzTouch (src/buzztouch) runs a game with no Pi, server or wire: it
// finds the Hive by its beacon, like a strip, and the two swap the same
// JSON lines the Pi and the Hive swap over USB. The Hive still ranks
// every press; the host only judges, like Brian's server.
// Host -> Hive: HostHello every HOST_HELLO_MS, unicast to the MAC the
// beacon came from. The Hive talks to a host only while it has said
// hello in the last HOST_SEEN_MS, so a show without one has no extra
// traffic.
// Both ways: HostLine, unicast (the radio acknowledges and retries).
// Hive -> host: its USB lines that fit (presses, CLOCK_EXPIRED, ...;
// never the big status line), plus {"w":[[id,delta_us],...]} after each
// fairness window, a compact copy of the window diagnostic; to a podium
// also the Pi's judge lines, shortened. Host -> Hive: any line the Pi
// could send (game lines only from a host in party mode). The host sends each line twice,
// HOST_REPEAT_MS apart; the receiver applies a (boot, seq) once.
// Hive -> host: HostRoster every HOST_ROSTER_MS: numbered controllers
// and their health, in place of the status line.
inline constexpr uint8_t HOST_JSON_MAX = 236;
inline constexpr uint32_t HOST_HELLO_MS = 1000;
inline constexpr uint32_t HOST_SEEN_MS = 5000;
inline constexpr uint32_t HOST_ROSTER_MS = 2000;
inline constexpr uint32_t HOST_REPEAT_MS = 25;
// What the host is doing (HostHello.mode, Hive fw 1.3.0). A Hive takes
// game lines (anything but {"buzzair":...}) only from a host in party
// mode, and sends a podium the judge lines it gets from the Pi or Bridge.
// A 1.2.0 host's hello has no mode byte: it counts as party.
inline constexpr uint8_t HOST_MODE_PARTY = 0;   // the host is the judge
inline constexpr uint8_t HOST_MODE_PODIUM = 1;  // live view of someone else's game
inline constexpr uint8_t HOST_MODE_REMOTE = 2;  // shows, identify, status
inline constexpr uint8_t HOST_MODE_IDLE = 3;    // home or setup screen
struct HostHelloPacket {
  uint8_t type;  // PKT_HOST_HELLO
  char fw[12];
  uint8_t mode;  // HOST_MODE_*; absent before 1.3.0
} __attribute__((packed));
inline constexpr int HOST_HELLO_V1_LEN = (int)offsetof(HostHelloPacket, mode);
struct HostLinePacket {
  uint8_t type;   // PKT_HOST_LINE
  uint16_t boot;  // random per boot of the sender
  uint16_t seq;   // per line
  uint8_t len;    // bytes of json, not NUL-terminated
  char json[HOST_JSON_MAX];
} __attribute__((packed));
inline constexpr int HOST_LINE_HEADER_LEN = (int)offsetof(HostLinePacket, json);
// health: 0 unknown, 1 alive, 2 stale, 3 offline (the status line's
// names). battery_mv 0: not reported.
struct HostRosterEntry {
  uint8_t id;
  uint8_t health;
  int8_t rssi;
  uint16_t battery_mv;
} __attribute__((packed));
struct HostRosterPacket {
  uint8_t type;  // PKT_HOST_ROSTER
  uint8_t channel;
  char fw[12];
  uint8_t count;
  HostRosterEntry c[20];
} __attribute__((packed));
inline constexpr int HOST_ROSTER_HEADER_LEN = (int)offsetof(HostRosterPacket, c);

// --- Controller firmware updates over ESP-NOW (fw 0.18.0) --------------
// The Hive holds the new image (staged in its spare app slot) and
// broadcasts it to every controller at once, numbered chunk by chunk
// (a "carousel"). Controllers keep what they get and say what is
// missing; the Hive sends just those again until every controller has
// the whole image. A controller checks the image (SHA-256, chip, board
// marker) and installs it only on OtaActivate, so all can switch
// together. Nothing here runs during a round: controllers ignore it
// unless idle, and the Hive stops sending when a round starts.
inline constexpr uint16_t OTA_CHUNK = 224;       // image bytes per OtaData
inline constexpr uint16_t OTA_MAX_CHUNKS = 5600; // 1.25 MB, the slot size
inline constexpr uint8_t OTA_MISSING_BITS = 128;  // OtaStatus bitmap window

// Controller states in OtaStatus.
enum : uint8_t {
  OTA_ST_IDLE = 0,       // nothing going on
  OTA_ST_RECEIVING = 1,  // taking chunks
  OTA_ST_READY = 2,      // whole image here and verified; waits for activate
  OTA_ST_FAILED = 3,     // see error
  OTA_ST_ACTIVATING = 4  // installing, restarting
};
// OtaStatus.error
enum : uint8_t {
  OTA_ERR_NONE = 0,
  OTA_ERR_BUSY = 1,       // not idle (round, show, test)
  OTA_ERR_BATTERY = 2,    // battery below the floor
  OTA_ERR_SIZE = 3,       // image does not fit the spare slot
  OTA_ERR_CHECKSUM = 4,   // SHA-256 does not match
  OTA_ERR_IMAGE = 5,      // not an ESP32 image, wrong chip or board
  OTA_ERR_FLASH = 6       // flash write or erase failed
};
// An update cut short by a brownout never boots the new slot; the old firmware
// keeps running, so the floor only has to cover the ~40 s download.
inline constexpr int16_t OTA_MIN_BATTERY_MV = 3500;

// Hive -> controllers, broadcast (3x). only_mac all zero = everyone.
struct OtaBeginPacket {
  uint8_t type;  // PKT_OTA_BEGIN
  uint16_t session;
  uint32_t size;
  uint16_t chunks;
  uint8_t sha256[32];
  uint8_t only_mac[6];
} __attribute__((packed));

// Hive -> controllers, broadcast. data[len]; every chunk but the last is
// OTA_CHUNK bytes.
struct OtaDataPacket {
  uint8_t type;  // PKT_OTA_DATA
  uint16_t session;
  uint16_t idx;
  uint8_t len;
  uint8_t data[OTA_CHUNK];
} __attribute__((packed));
inline constexpr int OTA_DATA_HEADER = 6;

// Controller -> Hive, broadcast about once a second while a session runs
// (staggered by MAC). missing_from = the first chunk it lacks (or chunks
// when it has all); missing bit i set = chunk missing_from + i missing,
// for OTA_MISSING_BITS chunks from there.
struct OtaStatusPacket {
  uint8_t type;  // PKT_OTA_STATUS
  uint8_t mac[6];
  uint16_t session;
  uint8_t state;  // OTA_ST_*
  uint8_t error;  // OTA_ERR_*
  uint16_t received;
  uint16_t missing_from;
  uint8_t missing[OTA_MISSING_BITS / 8];
} __attribute__((packed));

// Hive -> controllers, broadcast (3x, 20 ms apart).
struct OtaSessionPacket {
  uint8_t type;  // PKT_OTA_ACTIVATE or PKT_OTA_ABORT
  uint16_t session;
} __attribute__((packed));

// --- Power lab (fw 1.5.0, bench only) ----------------------------------
// Hive -> one controller, broadcast 3x 20 ms apart (the controller acts
// once per seq). Puts the controller in a test setting for hold_s
// seconds, then it goes back to normal by itself, so a setting that
// silences the radio still comes back. tools/power_matrix.py steps
// through settings while reading the AirMeter. hold_s 0 = back to
// normal now. Never on show day: the radio settings below can make a
// controller miss the game state.
//   radio POWER_RADIO_ON: listening all the time (normal).
//   POWER_RADIO_PS: ESP-NOW power save: the radio listens for
//     window_ms in every interval_ms and dozes in between.
//   POWER_RADIO_LIGHT: awake (radio on) window_ms, then light sleep
//     for the rest of interval_ms (CPU and radio off; a button wakes it).
//   POWER_RADIO_OFF: Wi-Fi stopped for hold_s; restarts after.
//   POWER_RADIO_DEEP: deep sleep for hold_s (timer or a button wakes;
//     the controller boots as from power-on).
// cpu_mhz 0, tx_qdbm 0 (quarter dBm, 8..84), hello_s 0: unchanged.
// led: POWER_LED_*. flags: POWER_FLAG_*.
inline constexpr uint8_t POWER_RADIO_ON = 0;
inline constexpr uint8_t POWER_RADIO_PS = 1;
inline constexpr uint8_t POWER_RADIO_LIGHT = 2;
inline constexpr uint8_t POWER_RADIO_OFF = 3;
inline constexpr uint8_t POWER_RADIO_DEEP = 4;
inline constexpr uint8_t POWER_LED_GAME = 0;   // normal game LED
inline constexpr uint8_t POWER_LED_OFF = 1;
inline constexpr uint8_t POWER_LED_WHITE = 2;  // full brightness white
inline constexpr uint8_t POWER_FLAG_NO_SENSORS = 1;  // no battery/temp reads
inline constexpr uint8_t POWER_FLAG_MARKER = 2;  // 200 ms white flash at the start
// Light sleep variants (fw 1.5.1), to find what keeps its floor up:
inline constexpr uint8_t POWER_FLAG_LIGHT_PS = 4;  // modem sleep on during the step
inline constexpr uint8_t POWER_FLAG_LIGHT_WIFI_OFF = 8;  // Wi-Fi stopped for each sleep
struct PowerPacket {
  uint8_t type;  // PKT_POWER
  uint16_t seq;
  uint8_t mac[6];  // the controller this is for
  uint16_t hold_s;
  uint8_t radio;   // POWER_RADIO_*
  uint16_t interval_ms;
  uint16_t window_ms;
  uint16_t cpu_mhz;
  uint8_t tx_qdbm;
  uint8_t led;     // POWER_LED_*
  uint8_t hello_s;
  uint8_t flags;   // POWER_FLAG_*
} __attribute__((packed));

// Controller -> Hive, broadcast once when a test setting ends (fw
// 1.5.1). USB serial goes dead after the S3's first light sleep, so the
// counts come back by radio. The Hive prints {"buzzair":"power_done",...}.
// early: sleeps that ended before 90 % of the time asked (a wake-up
// other than the timer).
struct PowerReportPacket {
  uint8_t type;  // PKT_POWER_REPORT
  uint16_t seq;  // the PowerPacket's
  uint8_t radio;
  uint32_t held_ms;
  uint32_t sleeps;
  uint32_t rejected;
  uint32_t early;
  uint32_t slept_ms;  // total time in light sleep
} __attribute__((packed));

