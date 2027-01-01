// BuzzAir controller — C3 SuperMini HW-466AB (prototype) or
// S3 SuperMini HW-747 (production). Role: wait for ARM, timestamp
// the BOOT-button press in the ISR, send the press over ESP-NOW to
// BuzzAirHive (unicast, acknowledged, retried — see pump_tx). Nothing
// else decides anything here.
//
// Button: onboard BOOT, active-low. Press AFTER boot only.
//   C3: GPIO9. S3: GPIO0. Production customer button: GPIO4 + GND.
//   Both are read, OR-ed: either one pressed is a press (fw 1.2.0).
// LED: C3 (bench only): blue, GPIO8, active-low, PWM — brightness only.
//   S3: WS2812 RGB, GPIO48 — placeholder color mapping (see below);
//   per-state colors are game-configured in production.
//   slow blink = IDLE, solid = ARMED, fast blink = winner/LOCKED,
//   off = locked-out (someone else won).
//
// All controllers flash the SAME binary. Identity is the MAC address;
// BuzzAirHive maps MAC -> controller number ("1".."20") in its NVS.
//
// Test mode (PKT_TEST from BuzzAirHive): synthetic presses through the
// same send path, flagged PRESS_FLAG_TEST, so delivery and ranking can
// be measured without pressing buttons. See packet.h TestPacket.
//
// LED shows (PKT_SHOW from BuzzAirHive, fw 0.11.0): while the game is
// IDLE, every controller draws the same effect from a shared show
// time and its position in the row. See packet.h ShowPacket.
//
// Power lab (PKT_POWER, fw 1.5.0, bench only): a test setting (radio
// power save, light sleep, radio off, CPU clock, TX power, LED) for a
// hold time, then back to normal. See power_lab.h.

#include <Arduino.h>
#include <WiFi.h>
#include <driver/temperature_sensor.h>
#include <esp_system.h>
#include <esp_now.h>
#include <esp_mac.h>
#include <esp_wifi.h>
#include <esp_sleep.h>
#include <driver/rtc_io.h>
#include <driver/gpio.h>

#ifdef BUZZAIR_S3
#include <Adafruit_NeoPixel.h>
#endif

#include "config.h"
#include "packet.h"
#include "show_xmas.h"
#include "ota.h"
#include "led_strip.h"
#include "power_lab.h"
#include "button_debounce.h"
#include <hal/gpio_ll.h>

// --- State shared with the ISR -------------------------------------------
// ISR does the minimum: capture micros(), set a flag. No Serial, no
// Wi-Fi, no allocation in the ISR — that is what keeps the timestamp fair.
static volatile uint32_t isr_ts_us = 0;
static volatile bool isr_press_pending = false;
static ButtonDebounce button;  // BOOT and the game button together
static DRAM_ATTR const DebounceTimes BUTTON_TIMES = {DEBOUNCE_US, PRESS_REPEAT_US, PRESS_GAP_US,
                                                     PRESS_HOLD_US};

#ifdef BUZZAIR_BUTTON_TRACE
// Bench only: every edge of the buttons, printed once they have been quiet
// for a while, with the debounce's own view of each.
static constexpr uint8_t TRACE_N = 128;
enum : uint8_t { TR_UP = 1, TR_BOOT_UP = 2, TR_WAS_UP = 4, TR_COUNTED = 8, TR_SETTLED = 16 };
static volatile uint32_t trace_us[TRACE_N];
static volatile uint8_t trace_f[TRACE_N];
static volatile uint8_t trace_n = 0;
static uint32_t trace_pass_max_us = 0;  // longest loop() pass

static void IRAM_ATTR trace_add(uint32_t t, uint8_t f) {
  const uint8_t n = trace_n;
  if (n >= TRACE_N) return;
  trace_us[n] = t;
  trace_f[n] = f;
  trace_n = n + 1;
}
#endif

static void IRAM_ATTR on_button_isr() {
  const uint32_t now = micros();
  const bool game_up = gpio_ll_get_level(&GPIO, (gpio_num_t)CUSTOMER_BUTTON_PIN);
  const bool boot_up = gpio_ll_get_level(&GPIO, (gpio_num_t)BUTTON_PIN);
#ifdef BUZZAIR_BUTTON_TRACE
  const bool was_up = button.up;
#endif
  const bool press = button.edge(now, game_up && boot_up, BUTTON_TIMES);
#ifdef BUZZAIR_BUTTON_TRACE
  trace_add(now, (game_up ? TR_UP : 0) | (boot_up ? TR_BOOT_UP : 0) |
                     (was_up ? TR_WAS_UP : 0) | (press ? TR_COUNTED : 0));
#endif
  if (!press) return;
  isr_ts_us = now;
  isr_press_pending = true;
}

// True while either button (BOOT or the GPIO4 game button) is held.
// Both are active-low with the internal pull-up.
static bool button_down() {
  return digitalRead(BUTTON_PIN) == LOW ||
         digitalRead(CUSTOMER_BUTTON_PIN) == LOW;
}

// --- Local state ----------------------------------------------------------
static GameState game_state = GameState::IDLE;
static bool armed_for_this_round = false;
static uint16_t current_round = 0;
static uint32_t press_seq = 0;
static uint32_t hello_seq = 0;
static bool button_was_down_at_arm = false;
static uint8_t my_mac[6] = {0};
static LedPattern led_pattern = LedPattern::SLOW_BLINK;
static bool led_on = false;
// Pattern last drawn; NO_PATTERN forces a redraw.
static constexpr uint8_t NO_PATTERN = 0xFF;
static uint8_t led_drawn = NO_PATTERN;
// ESP-NOW channel actually in use. Default 6; at boot the controller
// scans for the Hive's beacon and follows the channel it is on, so
// no manual channel config is needed.
static uint8_t espnow_channel = ESPNOW_CHANNEL;
static volatile uint8_t beacon_channel_seen = 0;
static volatile bool beacon_seen = false;
static volatile uint32_t last_beacon_ms = 0;
// Last beacon actually heard (last_beacon_ms is also moved on by each
// re-scan): drives the no-Hive sleep below.
static volatile uint32_t last_hive_heard_ms = 0;
// ms until the no-Hive sleep, or -1 when it won't happen (USB, C3/C5).
static int32_t ms_to_sleep = -1;
// Set from the Hive beacon (BEACON_FLAG_FORWARD_ALL): send every press
// in any state — the Hive is a Buzz Pico replacement and the Pi's
// judge decides. The game state then only drives the LED.
static volatile bool forward_all = false;
// Nap flag from the last beacon (BEACON_FLAG_NAP, Hive fw 1.7.0).
static volatile bool hive_nap = false;
// This boot was a button wake from deep sleep: ignore the nap flag and
// say so in HELLOs for NAP_WAKE_GRACE_MS.
static bool button_wake = false;
// Radio rest (fw 1.9.0, see rest_tick). From the beacons: the Hive allows
// it (BEACON_FLAG_REST), and when the last grid beacon arrived.
static volatile bool hive_rest = false;
static volatile bool grid_ok = false;
static volatile uint32_t grid_rx_us = 0;
static volatile uint32_t last_beacon_rx_us = 0;  // any beacon (fw 1.9.7 diag)
// The beacon period on our clock (fw 1.9.8, see on_espnow_recv).
static volatile uint32_t grid_period_us = BEACON_INTERVAL_MS * 1000UL;
// fw 1.9.11: the last GRID_LEARN_N errors that may teach the period.
static int32_t learn_d[GRID_LEARN_N];
static volatile uint8_t learn_n = 0;  // how many of learn_d are filled
static uint8_t learn_i = 0;           // next slot
static volatile int32_t diag_d_sum = 0;  // grid beacon error vs the prediction, us
static volatile uint16_t diag_d_n = 0, diag_jumps = 0;
static volatile uint32_t beacons_rx = 0;
static uint32_t rest_quiet_from_ms = 0;  // press / state change / boot
static uint16_t rescans = 0;   // Hive-lost rescans this boot
static uint16_t resyncs = 0;   // radio-rest resyncs this boot
static volatile uint32_t hello_ack_ms = 0;  // last HELLO the Hive acknowledged
// Milliseconds since a time stamp that the Wi-Fi task writes (fw 1.9.3).
// Read the stamp BEFORE the clock: the other way round, a beacon landing
// between the two reads made the stamp newer than "now", and the
// unsigned difference wrapped to ~49 days. That sent #14 (XIAO C3,
// single core, so the Wi-Fi task preempts loop() anywhere) into its
// no-Hive sleep at once, three times on Dec 22, and caused spurious
// re-scans. Never negative.
static uint32_t ms_since(const volatile uint32_t &stamp) {
  const uint32_t t = stamp;
  const int32_t d = (int32_t)(millis() - t);
  return d > 0 ? (uint32_t)d : 0;
}
// Why it last slept or restarted by itself, and that boot's counts,
// reported in HELLOs after (fw 1.9.1). Recheck sleeps don't overwrite.
// Set before a deaf restart, cleared once a beacon is heard again, so a
// restart for silence happens only once per outage (fw 1.9.3).
RTC_DATA_ATTR static bool rtc_lost_restart = false;
// Asleep for low battery or a brownout, with the charger recheck timer
// (fw 1.9.5).
RTC_DATA_ATTR static bool rtc_low_batt_sleep = false;
// fw 1.9.9: set once setup() has started Wi-Fi and ESP-NOW. The sleeps
// taken early in setup() (brownout on battery, the low-battery
// recheck) come before that, and esp_now_deinit() on a never-started
// ESP-NOW panics (NULL load, found on #38 Dec 25): #32's recheck
// crashed and booted normally on its flat cell instead of sleeping.
static bool radio_started = false;
static bool rgb_started = false;
#ifdef BUZZAIR_TEST_RECHECK
// Bench only (env controller_s3_testrecheck): walk the low-battery
// sleep's recheck path on a board on USB, 20 s per sleep, and leave a
// breadcrumb in memory that survives a panic, printed at the next boot.
RTC_DATA_ATTR static uint8_t rtc_test_n = 0;
RTC_NOINIT_ATTR static uint32_t test_mark;
#define TEST_MARK(n) (test_mark = 0xB0A70000u | (n))
#else
#define TEST_MARK(n) ((void)0)
#endif
RTC_DATA_ATTR static uint8_t rtc_last_sleep = SLEEP_WHY_NONE;
RTC_DATA_ATTR static uint16_t rtc_prev_rescans = 0;
RTC_DATA_ATTR static uint16_t rtc_prev_resyncs = 0;
static void note_sleep(uint8_t why) {
  rtc_last_sleep = why;
  rtc_prev_rescans = rescans;
  rtc_prev_resyncs = resyncs;
}
// Last game state applied from a beacon (see BeaconPacket.state_seq).
static bool state_applied = false;
static uint16_t applied_state_seq = 0;

// Random per boot, sent in every press and HELLO, so the Hive can tell
// a reboot (seq restarts at 1) from repeats or lost presses.
static uint16_t boot_id = 0;

// Hive MAC, learned from its beacon. Presses go unicast to it so the
// radio acknowledges them. Written in the receive callback, applied
// (peer added) in loop.
static uint8_t host_mac[6] = {0};
static bool host_peer_added = false;
static volatile uint8_t host_mac_rx[6] = {0};
// Press PHY rate from the beacon (Mbps), and the rate now set on the
// Hive peer (0xFF = not set; a re-added peer starts at the default).
static volatile uint8_t beacon_press_rate = 1;
static uint8_t peer_rate_applied = 0xFF;
static volatile bool host_mac_changed = false;

// --- Press transmit queue ---------------------------------------------
// One press in flight at a time, oldest first. Each attempt re-stamps
// age_us. The send callback reports whether the Hive acknowledged.
struct PendingPress {
  bool used;
  uint32_t seq;
  uint32_t ts_us;
  uint16_t round_id;
  uint8_t flags;
  uint16_t test_round;
  uint8_t attempts;      // sends so far
  uint32_t next_try_us;  // backoff before the next attempt
};
static PendingPress pend[PRESS_QUEUE_LEN];
static volatile int8_t in_flight = -1;  // index into pend, -1 = none
static uint32_t in_flight_ms = 0;
static uint32_t in_flight_us = 0;
static volatile bool send_done = false;
// A unicast HELLO is waiting for its send callback; no press is sent
// meanwhile, so that callback is not taken as the press result.
static volatile bool hello_cb_pending = false;
static volatile bool hello_cb_is_hello = false;   // false: a PressFixPacket
static volatile bool hello_copy_due = false;      // last HELLO not acknowledged
static volatile bool hello_copy_pending = false;  // its broadcast copy is in the air
static HelloPacket hello_last;
// Results of unicast HELLOs: acked by the Hive or not (shown with the
// [power] line while a computer is attached).
static volatile uint32_t hello_acked = 0, hello_unacked = 0;
static uint32_t hello_sent_ms = 0;
static volatile bool send_ok = false;
// Filled by the send callback, for the "[slow]" log (see pump_tx).
static volatile uint32_t send_cb_us = 0;
static volatile uint8_t send_cb_rate = 0;
static uint32_t in_flight_age_us = 0;
// This controller's usual send->ack time (running average of normal
// sends), the baseline for a PressFixPacket.
static uint32_t ack_base_us = ACK_BASE_INIT_US;
static uint32_t press_retries = 0;
static uint32_t press_drops = 0;
static uint32_t press_slow = 0;

// --- Test mode ----------------------------------------------------------
static volatile bool test_rx = false;
static TestPacket test_pkt_rx;
static volatile uint32_t test_rx_us = 0;
static bool soak_active = false;
static uint16_t soak_id = 0;
static uint16_t soak_left = 0;
static uint16_t soak_interval_ms = 0;
static uint32_t soak_next_ms = 0;
static uint16_t last_soak_id = 0xFFFF;
static bool tie_pending = false;
static uint32_t tie_fire_us = 0;
static uint16_t tie_round = 0;

// --- LED show (see packet.h ShowPacket) -----------------------------------
static volatile bool show_rx = false;
static ShowPacket show_pkt_rx;
static volatile uint32_t show_rx_us = 0;
static bool show_on = false;
static ShowPacket show;           // the show being drawn
static uint8_t show_pos = 0;      // this controller's position in it
static uint32_t show_anchor_us = 0;  // micros() at show time 0
static uint32_t show_last_rx_ms = 0;
static uint32_t show_last_rgb = 0xFFFFFFFF;  // last color written
static uint32_t show_last_write_ms = 0;
static uint32_t sync_last_flash = 0xFFFFFFFF;

#ifdef BUZZAIR_S3
// S3 WS2812 on GPIO48, GRB pixel order (the usual WS2812 order):
// checked byte by byte on a DWEII S3 SuperMini, Dec 5, 2026 (byte 1
// lit green, byte 2 red, byte 3 blue).
// Placeholder color mapping (per-state / team colors from the game
// are an open item; this mapping is only so the bench test has
// something visible): idle = blue, armed = white, winner = green,
// locked-out = off. Brightness 80/255 keeps it visible without
// blinding anyone or wasting battery.
static Adafruit_NeoPixel rgb_led(1, LED_PIN, NEO_GRB + NEO_KHZ800);

// 40/255 (was 80 before fw 1.4.0): armed is solid white, all three
// colors lit, so this halves the LED's share of the draw.
static constexpr uint8_t LED_GAME_BRIGHTNESS = 40;

// Strip builds (the S3 image in releases): the onboard LED is as bright as
// the C3 + BFF's one pixel, so both kinds look alike through the same light
// pipe. That is the console's strip brightness (100 % by default) for armed,
// winner and shows, and LED_STRIP_IDLE_LEVEL of it for idle and Hive lost.
// Dave, Dec 31, 2026. Builds without a strip keep LED_GAME_BRIGHTNESS.
static void led_write_rgb(uint8_t r, uint8_t g, uint8_t b, bool dim = false) {
#ifdef BUZZAIR_LED_STRIP
  const uint32_t full = dim ? LED_STRIP_IDLE_LEVEL : 255;
  rgb_led.setBrightness(255);
  const uint32_t k = full * led_strip_level_pct();  // 255 * 100 at most
  r = r * k / 25500;
  g = g * k / 25500;
  b = b * k / 25500;
#else
  (void)dim;
  rgb_led.setBrightness(LED_GAME_BRIGHTNESS);  // a show may have changed it
#endif
  rgb_led.setPixelColor(0, rgb_led.Color(r, g, b));
  rgb_led.show();
}

static void led_write(bool on) {
  if (!on) {
    led_write_rgb(0, 0, 0);
    return;
  }
  switch (led_pattern) {
    case LedPattern::SOLID:  // armed
      led_write_rgb(255, 255, 255);
      break;
    case LedPattern::SLOW_BLINK:  // idle
      led_write_rgb(0, 0, 255, true);
      break;
    case LedPattern::FAST_BLINK:  // winner
      led_write_rgb(0, 255, 0);
      break;
    case LedPattern::OFF:
    default:
      led_write_rgb(0, 0, 0);
      break;
  }
}
#else
// Driven by PWM (analogWrite), so a show can dim it. Active-low:
// 0 = full on, 255 = off. (digitalWrite would no longer work on the
// pin once PWM is attached, so everything goes through here.)
static void led_level(uint8_t level) { analogWrite(LED_PIN, 255 - level); }

static void led_write(bool on) { led_level(on ? 255 : 0); }
#endif

// Blink patterns run on BuzzAirHive's clock (beacon host_us, fw
// 0.12.0), so every controller blinks in step, whenever each was
// powered on. host_offset_us = this board's micros() - the Hive's,
// set in the receive callback (see on_espnow_recv). Without a Hive
// clock (no beacon for BEACON_LOST_MS, or a Hive before 0.12.0) the
// board blinks on its own clock. The Hive's micros() wraps every
// ~71 min: every controller then jumps phase at the same moment.
static volatile bool host_clock_ok = false;
static volatile uint32_t host_offset_us = 0;
// Each beacon gives the offset again, late by however long it waited
// in the radio — never early. Keep the earliest; move later by at most
// this per beacon (2 / s = 50 us/s, above the crystals' ~40 ppm).
static constexpr int32_t HOST_CLOCK_CREEP_US = 25;

static uint32_t blink_ms() {
  if (host_clock_ok && ms_since(last_beacon_ms) < BEACON_LOST_MS) {
    return (micros() - host_offset_us) / 1000;
  }
  return millis();
}

static void led_update() {
  const uint32_t t = blink_ms();
  bool on = false;
  switch (led_pattern) {
    case LedPattern::OFF: on = false; break;
    case LedPattern::SOLID: on = true; break;
    case LedPattern::SLOW_BLINK: on = (t % 1000) < 500; break;
    case LedPattern::FAST_BLINK: on = (t % 200) < 100; break;
  }
  // Write only on a change (the S3's WS2812 needs a ~100 us transfer).
#if defined(BUZZAIR_S3) && defined(BUZZAIR_LED_STRIP)
  static uint8_t drawn_pct = 0xFF;  // the console may change it mid-round
  const uint8_t pct = led_strip_level_pct();
  if (pct != drawn_pct) led_drawn = NO_PATTERN;
  drawn_pct = pct;
#endif
  if (on == led_on && (uint8_t)led_pattern == led_drawn) return;
  led_on = on;
  led_drawn = (uint8_t)led_pattern;
  led_write(on);
}

// Battery (config.h). S3: from the 5V-rail divider on GPIO3. -1 on USB,
// on a board without the divider, and on the C3.
#ifdef BUZZAIR_S3
static int read_rail_mv() {
  uint32_t sum = 0;
  for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(RAIL_SENSE_PIN);
  return (int)(sum / 16) * 2;
}

static int16_t read_battery_mv() {
  int rail = read_rail_mv();
  if (rail >= RAIL_USB_MIN_MV) return BATTERY_MV_NOT_PRESENT;
  int cell = rail + BATTERY_DIODE_DROP_MV;
  return cell >= BATTERY_MIN_MV ? (int16_t)cell : BATTERY_MV_NOT_PRESENT;
}
#elif defined(BUZZAIR_C5)
static int16_t read_battery_mv() {
  // The divider stays switched on while awake (~20 uA through 200k):
  // switching it on just for the read gave nothing on #16 (1.6.0), as
  // the filter cap behind the 100k divider needs milliseconds to settle.
  // GPIO26 is released in deep sleep, which switches it off.
  static bool on = false;
  if (!on) {
    pinMode(BAT_SENSE_EN_PIN, OUTPUT);
    digitalWrite(BAT_SENSE_EN_PIN, HIGH);
    on = true;
    delay(20);
  }
  uint32_t sum = 0;
  for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(BAT_SENSE_PIN);
  const int cell = (int)(sum / 16) * 2;
  return cell >= BATTERY_MIN_MV ? (int16_t)cell : BATTERY_MV_NOT_PRESENT;
}
#else
// XIAO C3 (fw 1.9.2): the board has no battery sense of its own. An
// added divider (2 x 220k or 2 x 200k, BAT+ to D1 to BAT-) gives half
// the cell on D1 = GPIO3 (A1); see hardware/xiao-esp32c3/README.md.
// A board without it (or a C3 SuperMini) leaves GPIO3 floating, which
// can read anything, so the first read checks for the divider: with
// the internal pull-down on, a floating pin falls to ~0 V while the
// divider (110k source, plus any filter cap) holds well above it.
static int16_t read_battery_mv() {
  static int8_t fitted = -1;  // -1 not checked yet, 0 no, 1 yes
  if (fitted < 0) {
    pinMode(BAT_SENSE_PIN, INPUT_PULLDOWN);
    delay(5);
    const uint32_t pulled = analogReadMilliVolts(BAT_SENSE_PIN);
    pinMode(BAT_SENSE_PIN, INPUT);
    fitted = pulled >= BAT_SENSE_FITTED_MIN_MV ? 1 : 0;
    delay(50);  // let a filter cap recover from the pull-down
    Serial.printf("[batt] C3 divider on GPIO%u: %s (%u mV pulled down)\n",
                  BAT_SENSE_PIN, fitted ? "fitted" : "none",
                  (unsigned)pulled);
  }
  if (!fitted) return BATTERY_MV_NOT_PRESENT;
  uint32_t sum = 0;
  for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(BAT_SENSE_PIN);
  const int cell = (int)(sum / 16) * 2;
  return cell >= BATTERY_MIN_MV ? (int16_t)cell : BATTERY_MV_NOT_PRESENT;
}
#endif

// On a charger? For the low-battery sleep's recheck (fw 1.9.5). S3:
// USB raises the 5V rail. XIAO C3/C5: the charger pulls the cell up.
static bool on_charger() {
#ifdef BUZZAIR_TEST_RECHECK
  if (rtc_test_n && rtc_test_n < 3) {  // twice "no charger", then the real check
    rtc_test_n++;
    return false;
  }
#endif
#ifdef BUZZAIR_S3
  pinMode(RAIL_SENSE_PIN, INPUT);
  if (read_rail_mv() >= RAIL_USB_MIN_MV) return true;
#endif
  const int16_t mv = read_battery_mv();
  return mv != BATTERY_MV_NOT_PRESENT && mv >= LOW_BATTERY_RESUME_MV;
}

// Chip temperature (S3 and C3 built-in sensor). It reads the die, not
// the room, so it runs well above ambient; useful to spot a board
// hotter than the rest. Range 20-100 degC: the core's temperatureRead()
// uses 10-50, and a busy board on USB runs above that.
static temperature_sensor_handle_t temp_sensor = nullptr;
static bool temp_ok = false;

static void temp_begin() {
  temperature_sensor_config_t cfg = TEMPERATURE_SENSOR_CONFIG_DEFAULT(20, 100);
  if (temperature_sensor_install(&cfg, &temp_sensor) != ESP_OK) return;
  temp_ok = temperature_sensor_enable(temp_sensor) == ESP_OK;
}

static int16_t read_temp_c10() {
  float c = 0;
  if (!temp_ok || temperature_sensor_get_celsius(temp_sensor, &c) != ESP_OK) {
    return TEMP_NOT_PRESENT;
  }
  return (int16_t)lroundf(c * 10);
}

static void rest_hello_stats(uint8_t &pct, uint16_t &up_us);  // radio rest, below
static void rest_hello_diag(RestDiag &d);

static void send_hello() {
  HelloPacket &pkt = hello_last;
  pkt = HelloPacket{};
  pkt.type = PKT_HELLO;
  memcpy(pkt.mac, my_mac, 6);
  pkt.round_id = current_round;
  pkt.hello_seq = ++hello_seq;
  pkt.uptime_ms = millis();
  pkt.press_count = press_seq;
  pkt.channel = espnow_channel;
  pkt.battery_mv = read_battery_mv();
  strncpy(pkt.fw_version, BUZZAIR_FW_VERSION, sizeof(pkt.fw_version) - 1);
  pkt.boot_id = boot_id;
  pkt.press_retries = press_retries;
  pkt.press_drops = press_drops;
  pkt.press_slow = press_slow;
  pkt.temp_c10 = read_temp_c10();
  pkt.reset_reason = (uint8_t)esp_reset_reason();
  if (button_wake && millis() < NAP_WAKE_GRACE_MS) pkt.wake_flags |= HELLO_WAKE_BUTTON;
  {
    uint8_t pct;
    uint16_t up;
    rest_hello_stats(pct, up);
    pkt.rest_pct = pct;
    pkt.radio_up_us = up;
  }
  rest_hello_diag(pkt.diag);
  pkt.last_sleep = rtc_last_sleep;
  pkt.prev_rescans = rtc_prev_rescans;
  pkt.prev_resyncs = rtc_prev_resyncs;
  static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  // Unicast to a known Hive: the radio retries until it is acked, like
  // a press. Broadcast HELLOs get no retries; Dec 7, ten S3s packed on
  // a USB hub lost 15-28 % of them, so the Hive kept marking healthy
  // controllers stale. Broadcast only until the Hive is known.
  // Sent only with no press in flight (see loop), so the send callback
  // can tell the two apart.
  // After a press the peer is on the Hive's press rate, and a HELLO has no
  // later try at 1 Mbps as a press does, so on a weak link every HELLO after
  // the first press was lost (#52, Dec 30: offline on the Hive while its
  // presses still came in). fw 1.9.21: an unacknowledged HELLO is sent once
  // more as a broadcast (send_hello_copy). Do not switch the peer to 1 Mbps
  // here: 1.9.20 did, the presses then stayed at 1 Mbps, and #52 lost 2 of 3
  // presses in the soak test.
  hello_copy_due = false;
  if (host_peer_added) {
    hello_cb_is_hello = true;
    hello_cb_pending = true;
    hello_sent_ms = millis();
    if (esp_now_send(host_mac, reinterpret_cast<const uint8_t *>(&pkt),
                     sizeof(pkt)) != ESP_OK) {
      hello_cb_pending = false;
    }
  } else {
    esp_now_send(bcast, reinterpret_cast<const uint8_t *>(&pkt), sizeof(pkt));
  }
}

// The last HELLO again, as a broadcast: always at 1 Mbps, and it leaves the
// Hive peer's rate alone. Same hello_seq, so the Hive counts it once.
static void send_hello_copy() {
  static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  hello_copy_due = false;
  hello_copy_pending = true;
  hello_sent_ms = millis();
  if (esp_now_send(bcast, reinterpret_cast<const uint8_t *>(&hello_last),
                   sizeof(hello_last)) != ESP_OK) {
    hello_copy_pending = false;
  }
}

// Queue a press for sending. ts_us is the press time on this board's
// clock (ISR, or the scheduled time of a test press).
static void send_press(uint32_t ts_us, uint8_t flags = 0,
                       uint16_t test_round = 0) {
  int8_t slot = -1;
  for (int8_t i = 0; i < PRESS_QUEUE_LEN; i++) {
    if (!pend[i].used) { slot = i; break; }
  }
  const uint32_t seq = ++press_seq;
  if (slot < 0) {
    // Queue full (Hive gone, radio jammed): drop the newest. The Hive
    // sees the gap in seq.
    press_drops++;
    if (!(flags & PRESS_FLAG_TEST)) {
      Serial.printf("[press] seq=%lu dropped, queue full\n", (unsigned long)seq);
    }
    return;
  }
  pend[slot] = {true, seq, ts_us, current_round, flags, test_round, 0, 0};
  if (!(flags & PRESS_FLAG_TEST)) {
    Serial.printf("[press] seq=%lu ts_us=%lu round=%u queued\n",
                  (unsigned long)seq, (unsigned long)ts_us, current_round);
  }
}

// Set the PHY rate for unicast presses to the Hive (only on change).
static void set_peer_rate(uint8_t mbps) {
  if (!host_peer_added || mbps == peer_rate_applied) return;
  esp_now_rate_config_t cfg{};
  if (!espnow_rate(mbps, cfg.phymode, cfg.rate)) return;
  const esp_err_t err = esp_now_set_peer_rate_config(host_mac, &cfg);
  if (err == ESP_OK) {
    peer_rate_applied = mbps;
    return;
  }
  static esp_err_t logged = ESP_OK;  // not once per press
  if (err != logged) {
    logged = err;
    Serial.printf("[press] rate %u Mbps refused: %s\n", mbps, esp_err_to_name(err));
  }
}

// After a slow send: tell the Hive how much later than usual the
// press went out (PressFixPacket). Uses the HELLO's callback slot, so
// no press is sent until its callback is in.
static void send_fix(uint32_t seq, uint32_t extra_us) {
  if (!host_peer_added || hello_cb_pending || hello_copy_pending) return;
  PressFixPacket f{};
  f.type = PKT_PRESS_FIX;
  memcpy(f.mac, my_mac, 6);
  f.boot_id = boot_id;
  f.seq = seq;
  f.extra_us = extra_us > PRESS_FIX_MAX_US ? PRESS_FIX_MAX_US : extra_us;
  hello_cb_is_hello = false;
  hello_cb_pending = true;
  hello_sent_ms = millis();
  if (esp_now_send(host_mac, reinterpret_cast<const uint8_t *>(&f), sizeof(f)) != ESP_OK) {
    hello_cb_pending = false;
  }
}

// Handle the result of the press in flight, then send the oldest
// queued press. Called every loop.
static void pump_tx() {
  static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  if (in_flight >= 0) {
    bool done = send_done;
    bool ok = send_ok;
    if (!done && millis() - in_flight_ms > PRESS_SEND_TIMEOUT_MS) {
      done = true;  // no callback: treat as not acknowledged
      ok = false;
      Serial.printf("[press] seq=%lu no send callback, t=%lu\n",
                    (unsigned long)pend[in_flight].seq, (unsigned long)millis());
    }
    if (!done) return;
    // A slow acknowledgement means a busy channel: the radio retried
    // on its own, and that time is NOT in age_us (fairness error).
    if (micros() - in_flight_us > PRESS_SLOW_US) press_slow++;
    PendingPress &p = pend[in_flight];
    // Send -> acknowledgement time. Over PRESS_LOG_SLOW_US means the
    // radio waited for the air or retried on its own, time that age_us
    // does not include. Log it, with the tie round, to match against
    // the Hive's {"buzzair":"tie_round","result":"wrong"} lines.
    uint32_t ack_us = send_done ? send_cb_us - in_flight_us : micros() - in_flight_us;
    if (ack_us > PRESS_LOG_SLOW_US || !ok) {
      Serial.printf("[slow] seq=%lu test_round=%u attempt=%u age_us=%lu ack_us=%lu ok=%d rate=%u\n",
                    (unsigned long)p.seq, p.test_round, p.attempts,
                    (unsigned long)in_flight_age_us, (unsigned long)ack_us, (int)ok,
                    send_cb_rate);
    }
    if (ok && send_done && ack_us < PRESS_FIX_MIN_US) {
      ack_base_us += ((int32_t)ack_us - (int32_t)ack_base_us) / 16;
    }
    const bool fix = ok && send_done && ack_us > PRESS_FIX_MIN_US;
    const uint32_t fix_seq = p.seq;
    if (ok) {
      p.used = false;
    } else if (p.attempts >= PRESS_MAX_ATTEMPTS) {
      p.used = false;
      press_drops++;
      Serial.printf("[press] seq=%lu dropped after %u attempts\n",
                    (unsigned long)p.seq, p.attempts);
    } else {
      p.next_try_us = micros() + 1000 + (esp_random() % 4000);  // 1-5 ms
    }
    in_flight = -1;
    if (fix) send_fix(fix_seq, ack_us - ack_base_us);
  }
  // A unicast HELLO is still in the air (same timeout as a press).
  if ((hello_cb_pending || hello_copy_pending) &&
      millis() - hello_sent_ms > PRESS_SEND_TIMEOUT_MS) {
    hello_cb_pending = false;
    hello_copy_pending = false;
  }
  if (hello_cb_pending || hello_copy_pending) return;
  // Oldest first, so presses arrive in order.
  int8_t next = -1;
  for (int8_t i = 0; i < PRESS_QUEUE_LEN; i++) {
    if (pend[i].used &&
        (next < 0 || (int32_t)(pend[i].seq - pend[next].seq) < 0)) {
      next = i;
    }
  }
  if (next < 0) return;
  PendingPress &p = pend[next];
  if (p.attempts > 0 && (int32_t)(micros() - p.next_try_us) < 0) return;
  // The Hive's press rate, or 1 Mbps once a press needs a later retry.
  set_peer_rate(p.attempts >= PRESS_FALLBACK_ATTEMPT ? 1 : beacon_press_rate);

  PressPacket pkt{};
  pkt.type = PKT_PRESS;
  memcpy(pkt.mac, my_mac, 6);
  pkt.seq = p.seq;
  pkt.ts_us = p.ts_us;
  pkt.round_id = p.round_id;
  pkt.boot_id = boot_id;
  pkt.attempt = p.attempts;
  pkt.flags = p.flags;
  pkt.test_round = p.test_round;
  if (p.attempts > 0) press_retries++;
  p.attempts++;
  send_done = false;
  send_ok = false;
  in_flight_ms = millis();
  in_flight = next;
  // Stamp the age last, right before sending, so it covers all the
  // loop / queueing / retry delay since the press (see PressPacket).
  pkt.age_us = micros() - p.ts_us;
  in_flight_age_us = pkt.age_us;
  in_flight_us = micros();
  esp_err_t err = esp_now_send(host_peer_added ? host_mac : bcast,
                               reinterpret_cast<const uint8_t *>(&pkt),
                               sizeof(pkt));
  if (err != ESP_OK) {
    send_ok = false;
    send_done = true;
  }
}

// Apply a new Hive MAC from the beacon: (re)add it as a unicast peer.
static void update_host_peer() {
  if (!host_mac_changed) return;
  host_mac_changed = false;
  uint8_t mac[6];
  for (int i = 0; i < 6; i++) mac[i] = host_mac_rx[i];
  if (host_peer_added && mac_equal(mac, host_mac)) return;
  if (host_peer_added) esp_now_del_peer(host_mac);
  memcpy(host_mac, mac, 6);
  esp_now_peer_info_t peer{};
  memcpy(peer.peer_addr, host_mac, 6);
  peer.channel = 0;  // follow the radio's current channel
  peer.encrypt = false;
  host_peer_added = (esp_now_add_peer(&peer) == ESP_OK);
  peer_rate_applied = 0xFF;
  char m[18];
  mac_to_str(host_mac, m, sizeof(m));
  Serial.printf("[buzzair] Hive %s, presses unicast=%d\n", m,
                (int)host_peer_added);
}

// Start / stop tests from a received PKT_TEST (copied in the callback).
static void handle_test_packet() {
  if (!test_rx) return;
  TestPacket t;
  memcpy(&t, &test_pkt_rx, sizeof(t));
  const uint32_t rx_us = test_rx_us;
  test_rx = false;

  // Am I in the list? (SOAK: mac_count 0 = everyone.)
  int8_t my_idx = -1;
  for (uint8_t i = 0; i < t.mac_count && i < TEST_MAX_MACS; i++) {
    if (mac_equal(t.macs[i], my_mac)) { my_idx = i; break; }
  }
  switch (t.mode) {
    case TEST_STOP:
      soak_active = false;
      tie_pending = false;
      Serial.println("[test] stop");
      break;
    case TEST_SOAK:
      // Sent a few times for reliability: start once per test id.
      if (t.test_round == last_soak_id) break;
      if (t.mac_count > 0 && my_idx < 0) break;
      last_soak_id = t.test_round;
      soak_active = true;
      soak_id = t.test_round;
      soak_left = t.count;
      soak_interval_ms = t.interval_ms ? t.interval_ms : 1;
      soak_next_ms = millis() + (esp_random() % soak_interval_ms);
      Serial.printf("[test] soak id=%u count=%u interval_ms=%u\n", soak_id,
                    soak_left, soak_interval_ms);
      break;
    case TEST_TIE:
      if (my_idx < 0) break;
      tie_round = t.test_round;
      tie_fire_us = rx_us + (uint32_t)my_idx * t.spacing_us;
      tie_pending = true;
      break;
    default:
      break;
  }
}

static void run_tests() {
  if (soak_active && soak_left > 0 &&
      (int32_t)(millis() - soak_next_ms) >= 0) {
    send_press(micros(), PRESS_FLAG_TEST, soak_id);
    soak_left--;
    led_on = !led_on;
    led_write(led_on);
    // Mean interval_ms, randomised 50-150 % so controllers collide.
    soak_next_ms = millis() + soak_interval_ms / 2 +
                   (esp_random() % (soak_interval_ms + 1));
    if (soak_left == 0) {
      soak_active = false;
      Serial.printf("[test] soak id=%u done, retries=%lu drops=%lu\n",
                    soak_id, (unsigned long)press_retries,
                    (unsigned long)press_drops);
    }
  }
  // The press time is the scheduled time, exactly; age_us covers how
  // late the loop actually sends it.
  if (tie_pending && (int32_t)(micros() - tie_fire_us) >= 0) {
    tie_pending = false;
    send_press(tie_fire_us, PRESS_FLAG_TEST, tie_round);
  }
}

// --- LED show drawing (see packet.h ShowPacket) -----------------------
struct Rgb {
  uint8_t r, g, b;
};

static Rgb rgb_scale(Rgb c, float v) {
  if (v <= 0) return {0, 0, 0};
  if (v > 1) v = 1;
  return {(uint8_t)(c.r * v), (uint8_t)(c.g * v), (uint8_t)(c.b * v)};
}

// Full saturation. h in turns (any value; only the fraction counts).
static Rgb hue(float h) {
  h -= floorf(h);
  const float x = h * 6;
  const int i = (int)x;
  const float f = x - i;
  const uint8_t up = (uint8_t)(255 * f), down = (uint8_t)(255 * (1 - f));
  switch (i) {
    case 0: return {255, up, 0};
    case 1: return {down, 255, 0};
    case 2: return {0, 255, up};
    case 3: return {0, down, 255};
    case 4: return {up, 0, 255};
    default: return {255, 0, down};
  }
}

// Same value on every controller for the same inputs (random-looking
// but repeatable), 0..1.
static float rand01(uint32_t a, uint32_t b, uint32_t c) {
  uint32_t h = a * 0x9E3779B1u ^ b * 0x85EBCA77u ^ c * 0xC2B2AE3Du;
  h ^= h >> 15;
  h *= 0x2C1B3C6Du;
  h ^= h >> 12;
  return (h & 0xFFFF) / 65535.0f;
}

static uint16_t show_default_period(uint8_t effect) {
  switch (effect) {
    case SHOW_RAINBOW: return 4000;
    case SHOW_WAVE: return 3000;
    case SHOW_CHASE: return 1500;  // one lap
    case SHOW_BOUNCE: return 2000;  // there and back
    case SHOW_BREATHE: return 3000;
    case SHOW_POLICE: return 1000;
    case SHOW_FILL: return 4000;
    default: return 1000;  // strobe, sync
  }
}

// The color at show time t_ms for position k of n: this controller's place
// in the row, or one pixel of its own LED strip. id seeds the random looks.
static Rgb show_color(uint32_t t_ms, int k, int n, uint32_t id) {
  const uint32_t P = show.period_ms ? show.period_ms : show_default_period(show.effect);
  const float ph = (float)(t_ms % P) / P;  // phase in the cycle, 0..1
  const uint32_t cycle = t_ms / P;
  const bool custom = show.rgb[0] || show.rgb[1] || show.rgb[2];
  const Rgb c = {show.rgb[0], show.rgb[1], show.rgb[2]};
  const Rgb white = {255, 255, 255};

  if (show_is_xmas(show.effect)) {
    const XmasRgb x = xmas_color(show.effect, id, show.period_ms,
                                 {c.r, c.g, c.b}, custom, t_ms, k, n);
    return {x.r, x.g, x.b};
  }
  switch (show.effect) {
    case SHOW_RAINBOW:
      return hue((float)t_ms / P);
    case SHOW_WAVE:  // controller 1 leads, the colors roll down the row
      return hue((float)t_ms / P - (float)k / n);
    case SHOW_CHASE: {
      // d = how far the head has passed this position; tail of 3.
      float d = ph * n - k;
      if (d < 0) d += n;
      float v = d < 3 ? 1 - d / 3 : 0;
      return rgb_scale(custom ? c : hue(cycle * 0.13f), v * v);
    }
    case SHOW_BOUNCE: {
      float p = (ph < 0.5f ? ph * 2 : 2 - ph * 2) * (n - 1);
      float d = fabsf(p - k);
      float v = d < 1.5f ? 1 - d / 1.5f : 0;
      return rgb_scale(custom ? c : Rgb{255, 0, 0}, v * v);
    }
    case SHOW_BREATHE: {
      float v = (1 - cosf(2 * PI * ph)) / 2;
      return rgb_scale(custom ? c : hue(cycle * 0.17f), v * v);
    }
    case SHOW_STROBE:
      return (t_ms % P) < 40 ? (custom ? c : white) : Rgb{0, 0, 0};
    case SHOW_SYNC:
      return (t_ms % P) < 50 ? white : Rgb{0, 0, 0};
    case SHOW_SPARKLE: {
      // Dim background; each 60 ms slot a controller may twinkle,
      // fading over 3 slots.
      const uint32_t slot = t_ms / 60;
      float v = 0;
      for (uint32_t j = 0; j < 3 && j <= slot; j++) {
        if (rand01(id, k, slot - j) < 0.07f) {
          float f = 1 - (float)(t_ms - (slot - j) * 60) / 180;
          if (f > v) v = f;
        }
      }
      Rgb bg = rgb_scale(custom ? c : Rgb{0, 40, 255}, 0.15f);
      Rgb sp = rgb_scale(white, v);
      return {max(bg.r, sp.r), max(bg.g, sp.g), max(bg.b, sp.b)};
    }
    case SHOW_FIRE: {
      // Smoothed random flicker, its own on every controller.
      const uint32_t slot = t_ms / 80;
      const float a = rand01(id, k, slot);
      const float b = rand01(id, k, slot + 1);
      float v = a + (b - a) * (t_ms % 80) / 80.0f;
      v = 0.3f + 0.7f * v;
      return {(uint8_t)(255 * v), (uint8_t)(255 * v * v * 0.45f), 0};
    }
    case SHOW_POLICE: {
      // Even positions flash red twice, then odd ones blue twice.
      const bool first_half = ph < 0.5f;
      const float in = (first_half ? ph : ph - 0.5f) * 2;
      const bool flash = in < 0.15f || (in > 0.25f && in < 0.4f);
      const bool even = (k % 2) == 0;
      if (!flash || even != first_half) return {0, 0, 0};
      return even ? Rgb{255, 0, 0} : Rgb{0, 0, 255};
    }
    case SHOW_FILL: {
      // Light up one by one, then all flash, then dark.
      const float step = ph * (n + 3);
      const Rgb col = custom ? c : hue(cycle * 0.21f);
      if (step < n) {
        if (k < (int)step) return col;
        if (k == (int)step) return rgb_scale(col, step - k);
        return {0, 0, 0};
      }
      if (step < n + 2) return ((int)((step - n) * 6) % 2) ? col : white;
      return {0, 0, 0};
    }
    case SHOW_COUNT: {
      // Blink this controller's number: a long white blink per ten,
      // a short green blink per one, then a pause. Not in step with
      // the others on purpose — it is for finding a controller.
      const uint8_t number = show.ids[show_pos];
      const uint32_t tens = number / 10, ones = number % 10;
      const uint32_t L = tens * 900 + ones * 500 + 1500;
      uint32_t t = t_ms % L;
      if (t < tens * 900) return (t % 900) < 600 ? white : Rgb{0, 0, 0};
      t -= tens * 900;
      if (t < ones * 500) return (t % 500) < 200 ? Rgb{0, 255, 0} : Rgb{0, 0, 0};
      return {0, 0, 0};
    }
  }
  return {0, 0, 0};
}

// A real press during the show: a white pulse spreading out from that
// controller, 70 ms per position. Its strength on this one now, 0..255.
static uint8_t show_ripple(uint32_t t_ms) {
  if (show.ripple_pos == SHOW_NO_RIPPLE) return 0;
  const int dist = abs((int)show_pos - (int)show.ripple_pos);
  const int32_t rt = (int32_t)(t_ms - show.ripple_us / 1000) - dist * 70;
  return rt >= 0 && rt < 300 ? (uint8_t)(255 * (1 - rt / 300.0f)) : 0;
}

static void show_end(const char *why) {
  show_on = false;
  show_last_rgb = 0xFFFFFFFF;
  led_drawn = NO_PATTERN;  // game LED pattern redraws at once
  Serial.printf("[show] end (%s)\n", why);
}

static void show_draw() {
  const uint32_t t_ms = (micros() - show_anchor_us) / 1000;
  Rgb c = show_color(t_ms, show_pos, show.count ? show.count : 1, show.show_id);
  const uint8_t w = show_ripple(t_ms);
  c = {max(c.r, w), max(c.g, w), max(c.b, w)};

  const uint32_t key = (uint32_t)c.r << 16 | (uint32_t)c.g << 8 | c.b;
  const uint32_t draw_us = micros();
  if (key != show_last_rgb || millis() - show_last_write_ms > 200) {
    show_last_rgb = key;
    show_last_write_ms = millis();
#ifdef BUZZAIR_S3
#ifdef BUZZAIR_LED_STRIP
    led_write_rgb(c.r, c.g, c.b);  // like the C3 + BFF: not the show's brightness
#else
    rgb_led.setBrightness(show.brightness ? show.brightness : LED_GAME_BRIGHTNESS);
    rgb_led.setPixelColor(0, rgb_led.Color(c.r, c.g, c.b));
    rgb_led.show();
#endif
#else
    led_level(max(c.r, max(c.g, c.b)));  // one blue LED: brightness only
#endif
  }

  // SYNC: report the moment this flash lit, as a test press; the Hive
  // compares the controllers' flashes on its own clock.
  // Only forward: a small anchor correction must not repeat a flash.
  if (show.effect == SHOW_SYNC) {
    const uint32_t P = show.period_ms ? show.period_ms : show_default_period(SHOW_SYNC);
    const uint32_t flash = t_ms / P;
    if ((t_ms % P) < 50 &&
        (sync_last_flash == 0xFFFFFFFF || flash > sync_last_flash)) {
      sync_last_flash = flash;
      const uint32_t lit_us = micros();
      send_press(lit_us, PRESS_FLAG_TEST, (uint16_t)flash);
      // How late after the flash's exact time it lit, and how long
      // the LED write took.
      Serial.printf("[show] sync flash %lu late_us=%ld write_us=%lu\n",
                    (unsigned long)flash,
                    (long)(int32_t)(lit_us - show_anchor_us - flash * P * 1000),
                    (unsigned long)(lit_us - draw_us));
    }
  }
}

// STROBE / SYNC: loop() runs about once a millisecond, so a flash
// drawn from loop would start up to ~1 ms late, differently on every
// board. When a flash is due within SHOW_EDGE_US, wait for it here and
// draw it on the microsecond.
static constexpr uint32_t SHOW_EDGE_US = 1500;
static constexpr int32_t SHOW_CREEP_US = 10;

static void show_edge_wait() {
  if (!show_on || game_state != GameState::IDLE) return;
  if (show.effect != SHOW_STROBE && show.effect != SHOW_SYNC) return;
  const uint32_t P_us =
      (uint32_t)(show.period_ms ? show.period_ms : show_default_period(show.effect)) * 1000;
  const uint32_t t_us = micros() - show_anchor_us;
  const uint32_t edge_in = P_us - t_us % P_us;  // to the next flash
  if (edge_in > SHOW_EDGE_US) return;
  const uint32_t edge = micros() + edge_in;
  while ((int32_t)(micros() - edge) < 0) {
  }
  show_draw();
}

// Start / follow / stop a show from a received PKT_SHOW.
static void handle_show_packet() {
  if (!show_rx) return;
  ShowPacket p;
  memcpy(&p, &show_pkt_rx, sizeof(p));
  const uint32_t rx_us = show_rx_us;
  show_rx = false;

  if (p.effect == SHOW_STOP || p.effect >= SHOW_EFFECTS) {
    if (show_on) show_end("stop");
    return;
  }
  int pos = -1;
  for (uint8_t i = 0; i < p.count && i < SHOW_MAX_MACS; i++) {
    if (mac_equal(p.macs[i], my_mac)) { pos = i; break; }
  }
  if (pos < 0) {
    if (show_on) show_end("not in this show");
    return;
  }
  const uint32_t anchor = rx_us - p.elapsed_us;
  const bool fresh = !show_on || p.show_id != show.show_id;
  if (fresh) {
    show_anchor_us = anchor;
    sync_last_flash = 0xFFFFFFFF;
    Serial.printf("[show] %s id=%u position %d of %u\n", SHOW_NAMES[p.effect],
                  p.show_id, pos + 1, p.count);
  } else {
    // Each resend gives the start again, but late by however long the
    // packet waited (Hive send queue, radio, Wi-Fi task) — never early.
    // So the earliest start seen is the best: take any earlier one at
    // once, and move later only by SHOW_CREEP_US per packet (40 us/s,
    // twice the crystals' worst drift). A big jump means a new start.
    const int32_t d = (int32_t)(anchor - show_anchor_us);
    if (d > 20000 || d < -20000) {
      show_anchor_us = anchor;
    } else if (d < 0) {
      show_anchor_us = anchor;
    } else {
      show_anchor_us += d < SHOW_CREEP_US ? d : SHOW_CREEP_US;
    }
  }
  memcpy(&show, &p, sizeof(show));
  show_pos = (uint8_t)pos;
  show_on = true;
  show_last_rx_ms = millis();
}

// Apply the game state from a beacon. Runs in the Wi-Fi task.
static void apply_state(const BeaconPacket *b) {
  rest_quiet_from_ms = millis();  // stay awake a moment after any change
  current_round = b->round_id;
  const uint8_t n = b->mac_count > STATE_MAX_MACS ? STATE_MAX_MACS : b->mac_count;
  switch (b->cmd) {
    case CMD_ARM: {
      game_state = GameState::ARMED;
      show_on = false;  // the game always wins over a show
      // Individual arming: mac_count == 0 means all.
      armed_for_this_round = (n == 0);
      for (uint8_t i = 0; i < n; i++) {
        if (mac_equal(b->macs[i], my_mac)) armed_for_this_round = true;
      }
      // Held-at-arm: if the button is already down when ARM arrives,
      // this controller must not count that hold as a press.
      button_was_down_at_arm = button_down();
      led_pattern = armed_for_this_round ? LedPattern::SOLID
                                         : LedPattern::SLOW_BLINK;
      Serial.printf("[state] ARM round=%u armed=%d held_at_arm=%d\n",
                    current_round, (int)armed_for_this_round,
                    (int)button_was_down_at_arm);
      break;
    }
    case CMD_LOCK:
      game_state = GameState::LOCKED;
      show_on = false;
      // Winner blinks fast, everyone else goes dark.
      if (n > 0 && mac_equal(b->macs[0], my_mac)) {
        led_pattern = LedPattern::FAST_BLINK;
        Serial.println("[state] LOCK, I won");
      } else {
        led_pattern = LedPattern::OFF;
        Serial.println("[state] LOCK, locked out");
      }
      break;
    case CMD_RESET:
    default:
      game_state = GameState::IDLE;
      armed_for_this_round = false;
      button_was_down_at_arm = false;
      led_pattern = LedPattern::SLOW_BLINK;
      Serial.println("[state] IDLE");
      break;
  }
}

// ESP-NOW receive: Hive beacons (channel, MAC, game state) and test
// packets. Runs in the Wi-Fi task, not the ISR.
static void on_espnow_recv(const esp_now_recv_info_t *info,
                           const uint8_t *data, int len) {
  const uint32_t rx_us = micros();  // first: the blink clock is set from it
  if (len < 1) return;
  if (data[0] == PKT_BEACON && len >= BEACON_V3_LEN) {
    const auto *b = reinterpret_cast<const BeaconPacket *>(data);
    // Before beacon_seen: quick_hive_check reads both.
    hive_nap = (b->flags & BEACON_FLAG_NAP) != 0;
    hive_rest = (b->flags & BEACON_FLAG_REST) != 0;
    if (b->flags & BEACON_FLAG_GRID) {
      // Keep the grid on its EARLY edge (fw 1.9.3). A beacon that comes
      // late (Hive loop busy, a resend) used to move the whole grid
      // later, so the next on-time beacon came before our radio was up:
      // misses, and on #14 about 75 resyncs an hour. Now an earlier
      // beacon is taken at once, a later one only creeps the grid by
      // GRID_CREEP_US.
      // fw 1.9.8: the beacon period is measured too, on our clock. Light
      // sleep keeps micros() from the RTC slow clock, and on the S3 that
      // can run off by more than the creep follows (Dec 25: #34 heard
      // beacons ~20 ms later each period, then missed three and
      // resynced, for hours at a time: the S3s' high-current stretches).
      // grid_period_us follows the average error, so the creep only has
      // to cover jitter.
      const uint32_t period = grid_period_us;
      const uint32_t since = rx_us - grid_rx_us;
      const uint32_t k = (since + period / 2) / period;
      const uint32_t predicted = grid_rx_us + k * period;
      const int32_t d = (int32_t)(rx_us - predicted);
      const bool jump = !grid_ok || k == 0 || k > 20 || d < -(int32_t)GRID_JUMP_US ||
                        d > (int32_t)GRID_JUMP_US;
      // Period: a small step toward the error, learned only from a
      // beacon one period after the last one and near where it was
      // expected (fw 1.9.10). 1.9.8 also learned from far-off and
      // multi-period beacons, ratcheted up past what a rest wake can
      // see (an early beacon comes before the radio is up), and #34
      // then missed every beacon for hours (Dec 25, period +25 ms).
      // fw 1.9.11: from the earliest of GRID_LEARN_N of them (config.h).
      if (grid_ok && !jump && k == 1 && d >= -(int32_t)GRID_LEARN_MAX_US &&
          d <= (int32_t)GRID_LEARN_MAX_US) {
        learn_d[learn_i] = d;
        learn_i = (learn_i + 1) % GRID_LEARN_N;
        if (learn_n < GRID_LEARN_N) learn_n++;
        int32_t e = learn_d[0];
        for (uint8_t i = 1; i < learn_n; i++)
          if (learn_d[i] < e) e = learn_d[i];
        int32_t step = e / GRID_PERIOD_GAIN;
        if (step > (int32_t)GRID_PERIOD_STEP_US) step = GRID_PERIOD_STEP_US;
        if (step < -(int32_t)GRID_PERIOD_STEP_US) step = -(int32_t)GRID_PERIOD_STEP_US;
        int32_t adj = (int32_t)grid_period_us + step - (int32_t)(BEACON_INTERVAL_MS * 1000UL);
        if (adj > (int32_t)GRID_PERIOD_MAX_ADJ_US) adj = GRID_PERIOD_MAX_ADJ_US;
        if (adj < -(int32_t)GRID_PERIOD_MAX_ADJ_US) adj = -(int32_t)GRID_PERIOD_MAX_ADJ_US;
        grid_period_us = BEACON_INTERVAL_MS * 1000UL + adj;
      }
      if (jump) {
        learn_n = 0;
        learn_i = 0;
        grid_rx_us = rx_us;
        if (grid_ok && k >= 1 && k <= 20) diag_jumps++;
      } else {
        grid_rx_us = d < 0 ? rx_us : predicted + (d < (int32_t)GRID_CREEP_US ? d : GRID_CREEP_US);
        diag_d_sum += d;
        diag_d_n++;
      }
      grid_ok = true;
    }
    last_beacon_rx_us = rx_us;
    beacons_rx++;
    // v3 beacon (Hive < 0.7.0): no press_rate field, stay at 1 Mbps.
    beacon_press_rate = len >= BEACON_V4_LEN + 1 ? b->press_rate : 1;
    // v5 (Hive 0.12.0+): the Hive's clock, for the blink patterns.
    if (len >= BEACON_V5_LEN) {
      const uint32_t cand = rx_us - b->host_us;
      const int32_t d = (int32_t)(cand - host_offset_us);
      if (!host_clock_ok || d < 0 || d > 20000) {
        host_offset_us = cand;  // earlier, first, or a new Hive clock
      } else {
        host_offset_us += d < HOST_CLOCK_CREEP_US ? d : HOST_CLOCK_CREEP_US;
      }
      host_clock_ok = true;
    }
    // v6 (Hive 1.9.14+): brightness of an LED strip.
    if (len > BEACON_V5_LEN) led_strip_level(b->strip_pct);
    if (b->channel >= 1 && b->channel <= 13) {
      beacon_channel_seen = b->channel;
      beacon_seen = true;
      last_beacon_ms = millis();
      last_hive_heard_ms = last_beacon_ms;
      rtc_lost_restart = false;  // heard again: the next outage may restart
    }
    // Hive MAC for unicast presses.
    bool same = true;
    for (int i = 0; i < 6; i++) same = same && host_mac_rx[i] == info->src_addr[i];
    if (!same || !host_peer_added) {
      for (int i = 0; i < 6; i++) host_mac_rx[i] = info->src_addr[i];
      host_mac_changed = true;
    }
    const bool fwd = (b->flags & BEACON_FLAG_FORWARD_ALL) != 0;
    if (fwd != forward_all) {
      forward_all = fwd;
      Serial.printf("[beacon] forward_all=%d\n", (int)fwd);
    }
    if (!state_applied || b->state_seq != applied_state_seq) {
      state_applied = true;
      applied_state_seq = b->state_seq;
      apply_state(b);
    }
    return;
  }
  if (data[0] == PKT_TEST && len >= (int)sizeof(TestPacket)) {
    // Time first: TIE presses are scheduled from this instant.
    test_rx_us = micros();
    memcpy(&test_pkt_rx, data, sizeof(TestPacket));
    test_rx = true;
    return;
  }
  if (data[0] >= PKT_OTA_BEGIN && data[0] <= PKT_OTA_ABORT && data[0] != PKT_OTA_STATUS) {
    ota_on_recv(data, len);
    return;
  }
  if (data[0] == PKT_POWER) {  // bench power tests (power_lab.h)
    power_lab_on_recv(data, len, my_mac);
    return;
  }
  if (data[0] == PKT_SHOW && len >= (int)sizeof(ShowPacket)) {
    // Time first: the show clock is set from this instant. Drop the
    // packet if loop has not taken the last one yet (another comes
    // within SHOW_RESEND_MS).
    if (show_rx) return;
    show_rx_us = micros();
    memcpy(&show_pkt_rx, data, sizeof(ShowPacket));
    show_rx = true;
    return;
  }
}

// Runs in the Wi-Fi task. For a unicast send, SUCCESS means the Hive's
// radio acknowledged it. (Broadcasts always report SUCCESS; HELLOs are
// broadcast too, so only take the result for the press in flight.)
static void on_espnow_sent(const wifi_tx_info_t *info,
                           esp_now_send_status_t status) {
  if (hello_cb_pending && host_peer_added && mac_equal(info->des_addr, host_mac)) {
    // The HELLO's result, not a press's.
    if (status == ESP_NOW_SEND_SUCCESS) {
      hello_acked++;
      hello_ack_ms = millis();
    } else {
      hello_unacked++;
      if (hello_cb_is_hello) hello_copy_due = true;
    }
    hello_cb_pending = false;  // last: rest_block() must see copy_due first
    return;
  }
  if (hello_copy_pending && (info->des_addr[0] & 1)) {
    hello_copy_pending = false;  // broadcast: sent, never acknowledged
    return;
  }
  if (in_flight < 0 || send_done) return;
  if (host_peer_added && !mac_equal(info->des_addr, host_mac)) return;
  send_cb_us = micros();
  send_cb_rate = (uint8_t)info->rate;
  send_ok = (status == ESP_NOW_SEND_SUCCESS);
  send_done = true;
}

// Find the Hive: listen on each channel for its beacon (every
// BEACON_INTERVAL_MS) for one interval + margin, so a beacon cannot
// fall between listens. 1, 6, 11 first (the usual 2.4 GHz channels),
// then the rest. If none is heard, stay on the last channel; loop()
// scans again while beacons are missing. Peers use channel 0 (= the
// radio's current channel), so nothing needs re-adding after a move.
// Hive lost (fw 1.4.2; Dave: "the blank then flashing blue says
// nothing"). Overrides the game LED while no beacon is heard, and keeps
// running during the blocking channel scan:
//   searching: amber double blink every 2 s;
//   last minute before the no-Hive sleep: red blink every second;
//   going to sleep: three quick red flashes, then dark.
// C3/C5 (one LED): the same rhythms, brightness only.
static bool hive_lost_drawn = false;

static bool hive_lost() {
  return ms_since(last_hive_heard_ms) > BEACON_LOST_MS;
}

// Hive lost and going to sleep, on the strip: red or amber, dim.
static void strip_status(bool on, bool red) {
#ifdef BUZZAIR_LED_STRIP
  constexpr uint8_t L = LED_STRIP_IDLE_LEVEL;
  led_strip_show(!on   ? StripPx{0, 0, 0}
                 : red ? StripPx{L, 0, 0}
                       : StripPx{L, (uint8_t)(L * 90 / 255), 0});
#else
  (void)on;
  (void)red;
#endif
}

static void hive_lost_led_write(bool on, bool red) {
#ifdef BUZZAIR_S3
  if (!on) led_write_rgb(0, 0, 0);
  else if (red) led_write_rgb(255, 0, 0, true);
  else led_write_rgb(255, 90, 0, true);  // amber
#else
  led_level(on ? 255 : 0);
#endif
  strip_status(on, red);
}

static void draw_hive_lost_led() {
  static uint8_t last = 0xFF;
  if (!hive_lost_drawn) last = 0xFF;  // coming from the game LED
  hive_lost_drawn = true;
  led_drawn = NO_PATTERN;  // the game LED redraws when the Hive is back
  const uint32_t t = millis();
  const bool warn = ms_to_sleep >= 0 && ms_to_sleep < (int32_t)SLEEP_WARN_MS;
  bool on;
  if (warn) {
    on = (t % 1000) < 150;
  } else {
    const uint32_t ph = t % 2000;
    on = ph < 120 || (ph >= 300 && ph < 420);
  }
  const uint8_t key = (uint8_t)((warn ? 2 : 0) | (on ? 1 : 0));
  if (key == last) return;
  last = key;
  hive_lost_led_write(on, warn);
}

static void scan_for_host() {
  static const uint8_t scan_channels[] = {1, 6, 11, 2, 3, 4,
                                          5, 7, 8, 9, 10, 12, 13};
  beacon_seen = false;
  for (uint8_t ch : scan_channels) {
    esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
    uint32_t scan_start = millis();
    while (millis() - scan_start < BEACON_INTERVAL_MS + 100 && !beacon_seen) {
      draw_hive_lost_led();  // keep the "searching" blink going
      delay(10);
    }
    if (beacon_seen) break;
  }
  // None heard: stay on the channel the Hive was last on (it most
  // likely comes back there, e.g. after a reboot); ESPNOW_CHANNEL at boot.
  if (beacon_seen) espnow_channel = beacon_channel_seen;
  esp_wifi_set_channel(espnow_channel, WIFI_SECOND_CHAN_NONE);
  if (beacon_seen) {
    Serial.printf("[buzzair] Hive beacon on ch=%u\n", espnow_channel);
  } else {
    Serial.printf("[buzzair] no Hive beacon, staying on ch %u\n", espnow_channel);
  }
}

// Deep sleep until a game button (or RST) wakes it; boots as from
// power-on. flashes = red blinks first ("going to sleep"); 0 after a
// brownout, where lighting the LED could brown it out again.
// recheck = also wake every NO_HIVE_RECHECK_MS to listen for the Hive.
RTC_DATA_ATTR static uint8_t rtc_channel = 0;      // Hive's last channel
RTC_DATA_ATTR static uint16_t rtc_rechecks = 0;    // timer wakes so far
static void enter_deep_sleep(const char *why, uint8_t flashes,
                             bool recheck = false) {
  TEST_MARK(10);
  Serial.printf("[power] %s: deep sleep, press the button to wake\n", why);
  if (strncmp(why, "recheck", 7) != 0) {
    note_sleep(strstr(why, "nap") ? SLEEP_WHY_NAP
               : strstr(why, "low battery") ? SLEEP_WHY_LOW_BATTERY
               : strstr(why, "brownout") ? SLEEP_WHY_BROWNOUT
                                           : SLEEP_WHY_NO_HIVE);
  }
  strip_status(false, false);
  rtc_channel = espnow_channel;
  if (recheck) esp_sleep_enable_timer_wakeup((uint64_t)NO_HIVE_RECHECK_MS * 1000ULL);
  Serial.flush();
  for (uint8_t i = 0; i < flashes; i++) {
    strip_status(true, true);
#ifdef BUZZAIR_S3
    led_write_rgb(255, 0, 0, true);
    delay(120);
    led_write_rgb(0, 0, 0);
#else
    led_level(255);
    delay(120);
    led_level(0);
#endif
    strip_status(false, false);
    delay(120);
  }
  TEST_MARK(11);
  if (radio_started) {
    esp_now_deinit();
    TEST_MARK(12);
    esp_wifi_stop();
  }
  TEST_MARK(13);
#ifdef BUZZAIR_S3
  if (rgb_started) {  // early in setup() the pin is still held low: leave it
    rgb_led.clear();
    rgb_led.show();
  }
  TEST_MARK(14);
  // The board's red LED hangs on the WS2812 data line (GPIO48). Left
  // alone in deep sleep the pin floats and the red LED glows the whole
  // time (seen on #31, fw 1.4.0). Drive it low and hold it there.
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  gpio_hold_en((gpio_num_t)LED_PIN);
  gpio_deep_sleep_hold_en();
  const uint64_t mask = (1ULL << BUTTON_PIN) | (1ULL << CUSTOMER_BUTTON_PIN);
  esp_sleep_enable_ext1_wakeup(mask, ESP_EXT1_WAKEUP_ANY_LOW);
  // The internal pull-ups only hold in deep sleep if the RTC peripheral
  // domain stays powered (it is off by default). BOOT has a pull-up on
  // the board; GPIO4 has none and would float, so a press might never
  // read low (fw 1.4.1). Costs a few uA.
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
  for (uint8_t pin : {BUTTON_PIN, CUSTOMER_BUTTON_PIN}) {
    rtc_gpio_init((gpio_num_t)pin);
    rtc_gpio_set_direction((gpio_num_t)pin, RTC_GPIO_MODE_INPUT_ONLY);
    rtc_gpio_pullup_en((gpio_num_t)pin);
    rtc_gpio_pulldown_dis((gpio_num_t)pin);
  }
#else
  led_write(false);
  // C3/C5: BOOT (GPIO9/28) can't wake deep sleep; the external button
  // on GPIO4 can, and RST always does.
#if SOC_GPIO_SUPPORT_HP_PERIPH_PD_SLEEP_WAKEUP  // IDF 6 name
  esp_sleep_enable_gpio_wakeup_on_hp_periph_powerdown(
      1ULL << CUSTOMER_BUTTON_PIN, ESP_GPIO_WAKEUP_GPIO_LOW);
#elif SOC_GPIO_SUPPORT_DEEPSLEEP_WAKEUP
  esp_deep_sleep_enable_gpio_wakeup(1ULL << CUSTOMER_BUTTON_PIN,
                                    ESP_GPIO_WAKEUP_GPIO_LOW);
#endif
#endif
  TEST_MARK(15);
  esp_deep_sleep_start();
}

// Low battery (fw 1.6.0; XIAO C3 with its added divider from 1.9.2):
// the cell has no other cut-off than its own protection board, which lets it run down to ~2.5 V (or lower on an
// unprotected cell). Once the reported cell stays under
// LOW_BATTERY_MV for LOW_BATTERY_HOLD_MS while idle, sleep instead.
static void low_battery_check(int16_t battery_mv) {
  static uint32_t low_since = 0;
  if (battery_mv == BATTERY_MV_NOT_PRESENT || battery_mv >= LOW_BATTERY_MV) {
    low_since = 0;
    return;
  }
  if (!low_since) low_since = millis() | 1;
  if (millis() - low_since < LOW_BATTERY_HOLD_MS) return;
  if (game_state != GameState::IDLE || soak_active || ota_busy()) return;
  if (button_down()) return;
  char why[48];
  snprintf(why, sizeof(why), "low battery (%d mV)", battery_mv);
  rtc_low_batt_sleep = true;
  esp_sleep_enable_timer_wakeup((uint64_t)LOW_BATTERY_RECHECK_MS * 1000ULL);
  enter_deep_sleep(why, 3);
}

// No Hive for NO_HIVE_SLEEP_MS: deep sleep (fw 1.6.0: any power source,
// so a controller left on a charger or with the Hive off stops too;
// before, S3 on battery only). A computer on the USB data lines keeps it
// awake for bench work and flashing; a charger or power bank does not.
// It then wakes every NO_HIVE_RECHECK_MS to listen briefly for the
// Hive (quick_hive_check), so it rejoins on its own when the Hive is
// back; a button press wakes it at once.
static void no_hive_sleep_check() {
  static uint32_t awake_since_ms = 0;
  if (Serial.isPlugged()) {  // USB SOFs: a computer, not a charger
    awake_since_ms = millis();
    ms_to_sleep = -1;
    return;
  }
  // Count from whichever came last: the last beacon, or the computer.
  const uint32_t heard = last_hive_heard_ms;  // once, before the clock
  const uint32_t since = (int32_t)(heard - awake_since_ms) > 0 ? heard : awake_since_ms;
  const uint32_t idle = ms_since(since);
  ms_to_sleep = (int32_t)NO_HIVE_SLEEP_MS - (int32_t)idle;
  if (ms_to_sleep < 0) ms_to_sleep = 0;
  if (idle < NO_HIVE_SLEEP_MS || soak_active || ota_busy()) return;
  if (button_down()) return;  // a held button would wake it at once

  char why[40];
  snprintf(why, sizeof(why), "no Hive for %u min",
           (unsigned)(NO_HIVE_SLEEP_MS / 60000));
  rtc_rechecks = 0;
  enter_deep_sleep(why, 3, true);
}

// The Hive says nap (BEACON_FLAG_NAP): sleep like no-Hive sleep, one
// red flash, recheck every NO_HIVE_RECHECK_MS. Only while idle, never
// with a computer on USB (bench work, flashing), during a soak or OTA,
// with the button held, or just after a button wake.
static void nap_check() {
  if (!hive_nap || game_state != GameState::IDLE) return;
  if (Serial.isPlugged() || soak_active || ota_busy() || button_down()) return;
  if (button_wake && millis() < NAP_WAKE_GRACE_MS) return;
  rtc_rechecks = 0;
  enter_deep_sleep("Hive says nap", 1, true);
}


// --- Radio rest between rounds (fw 1.9.0) -------------------------------
// Listening costs most of an idle controller's current (Dec 17 lab: S3
// ~95 mA listening, 33 mA radio off awake, ~13 mA light sleep with the
// radio off and a 10 % listen). While the Hive allows it
// (BEACON_FLAG_REST) and nothing is going on, turn the radio off and
// light-sleep until just before the next grid beacon, listen for it,
// and sleep again. The beacon carries the game state, so ARM is heard
// within one beacon interval (<= 0.5 s, agreed Dec 17). A press wakes
// the board at once (GPIO wake-up); it is stamped at the wake and sent
// as soon as the radio is up, with its age, as usual. The slow blink
// keeps running: the board also wakes, radio still off, for each LED
// edge. HELLOs go out in the listening windows.
static uint32_t rest_slept_us = 0;       // radio off, since the last HELLO
static uint32_t rest_stats_from_us = 0;
static uint32_t radio_up_max_us = 0;     // longest radio restart since then
static uint32_t radio_up_est_us = 3000;  // running estimate, for the wake time
static bool rest_waiting = false;        // woke for a beacon, not heard yet
static uint32_t rest_listen_until_us = 0;
static uint32_t rest_beacons_at_wake = 0;
static uint8_t rest_misses = 0;

// fw 1.9.7: where the awake time goes (RestDiag in the HELLO). Each pass
// of rest_tick charges the time since the last pass to the state the
// last pass found; light sleep is not charged.
enum : uint8_t { DS_LISTEN = REST_BLOCK_N, DS_CLOSE, DS_OTHER, DS_N };
static uint32_t diag_us[DS_N];
static uint8_t diag_state = DS_OTHER;
static uint32_t diag_t_us = 0;
static uint16_t diag_sleeps = 0, diag_rest_wakes = 0;
static uint32_t diag_wait_sum_us = 0, diag_wait_max_us = 0;
static uint16_t diag_wait_n = 0;
static uint8_t diag_misses = 0;
static uint32_t rest_radio_ready_us = 0;

static void diag_charge(uint8_t next) {
  const uint32_t t = micros();
  diag_us[diag_state] += t - diag_t_us;
  diag_t_us = t;
  diag_state = next;
}

static void rest_hello_diag(RestDiag &d) {
  diag_charge(diag_state);
  d.ver = 2;
  auto ms = [](uint32_t us) { return (uint16_t)min<uint32_t>(us / 1000, 65535); };
  for (uint8_t i = 0; i < REST_BLOCK_N; i++) d.block_ms[i] = ms(diag_us[i]);
  d.listen_ms = ms(diag_us[DS_LISTEN]);
  d.close_ms = ms(diag_us[DS_CLOSE]);
  d.other_ms = ms(diag_us[DS_OTHER]);
  d.sleeps = diag_sleeps;
  d.rest_wakes = diag_rest_wakes;
  d.wait_avg_us = (uint16_t)min<uint32_t>(diag_wait_n ? diag_wait_sum_us / diag_wait_n : 0, 65535);
  d.wait_max_us = (uint16_t)min<uint32_t>(diag_wait_max_us, 65535);
  d.misses = diag_misses;
  {
    const int32_t adj = (int32_t)grid_period_us - (int32_t)(BEACON_INTERVAL_MS * 1000UL);
    d.period_adj_us = (int16_t)max<int32_t>(-32768, min<int32_t>(32767, adj));
    const int32_t avg = diag_d_n ? diag_d_sum / (int32_t)diag_d_n : 0;
    d.late_avg_us = (int16_t)max<int32_t>(-32768, min<int32_t>(32767, avg));
    d.jumps = (uint8_t)min<uint32_t>((uint32_t)diag_jumps, 255);
    diag_d_sum = 0;
    diag_d_n = diag_jumps = 0;
  }
  memset(diag_us, 0, sizeof(diag_us));
  diag_sleeps = diag_rest_wakes = diag_wait_n = 0;
  diag_wait_sum_us = diag_wait_max_us = 0;
  diag_misses = 0;
}

static void rest_hello_stats(uint8_t &pct, uint16_t &up_us) {
  const uint32_t now = micros();
  const uint32_t span = now - rest_stats_from_us;
  pct = span ? (uint8_t)min<uint64_t>(100, (uint64_t)rest_slept_us * 100 / span) : 0;
  up_us = (uint16_t)min<uint32_t>(radio_up_max_us, 65535);
  rest_slept_us = 0;
  radio_up_max_us = 0;
  rest_stats_from_us = now;
}

static bool presses_pending() {
  if (in_flight >= 0) return true;
  for (int8_t i = 0; i < PRESS_QUEUE_LEN; i++) {
    if (pend[i].used) return true;
  }
  return false;
}

#if defined(BUZZAIR_LED_STRIP) && defined(BUZZAIR_S3)
// A computer was on USB this boot and USB power is still there. The rail
// is read only once a second: this runs every loop pass. USB power with
// no computer seen yet also holds for the first 30 s, as the laptop may
// take a while to enumerate the board.
static bool usb_host_seen() {
  static bool seen = false, rail = true;
  static uint32_t read_ms = 0;
  if (Serial.isPlugged()) seen = true;
  if (!read_ms || millis() - read_ms > 1000) {
    read_ms = millis() | 1;
    rail = read_rail_mv() >= RAIL_USB_MIN_MV;
    if (!rail) seen = false;
  }
  return rail && (seen || millis() < 30000);
}
#endif

// REST_BLOCK_* why rest is not allowed now, or REST_BLOCK_N if it is.
static uint8_t rest_block() {
  // A computer on USB: bench work, and the USB serial does not come
  // back after a light sleep. isPlugged() can miss for a moment, and one
  // sleep in that moment ended the USB output for good (fw 1.9.16; C3 #52,
  // Dec 28), so it must have been out for USB_GONE_MS.
  static uint32_t plugged_ms = 0;
  static bool plugged = false;
  if (Serial.isPlugged()) {
    plugged = true;
    plugged_ms = millis();
  } else if (plugged && millis() - plugged_ms >= USB_GONE_MS) {
    plugged = false;
  }
  if (!hive_rest || !grid_ok || !host_peer_added) return REST_BLOCK_OFF;
  if (game_state == GameState::ARMED) return REST_BLOCK_GAME;  // a round: full speed
  if (led_pattern == LedPattern::FAST_BLINK || led_pattern == LedPattern::SOLID) return REST_BLOCK_GAME;
  if (led_strip_testing()) return REST_BLOCK_BUSY;
  if (show_on || soak_active || tie_pending || ota_busy() || power_lab_active()) return REST_BLOCK_BUSY;
  if (hive_lost() || hello_cb_pending || hello_copy_due || hello_copy_pending || presses_pending() || isr_press_pending) return REST_BLOCK_LINK;
  if (button_down() || button_was_down_at_arm) return REST_BLOCK_BUTTON;
  // After a restart the computer can take a while to find the board.
  if (plugged || millis() < USB_BOOT_MS) return REST_BLOCK_USB;
#if defined(BUZZAIR_LED_STRIP) && defined(BUZZAIR_S3)
  // Bench builds: isPlugged() can miss for a moment, and a single light
  // sleep then takes the S3's USB away until a reset (#38, Dec 28, went
  // silent ~5 s after a power cycle on a laptop). Once a computer has been
  // seen, stay awake until the 5V rail says the cable is out.
  if (usb_host_seen()) return REST_BLOCK_USB;
#endif
  if (millis() - rest_quiet_from_ms < REST_QUIET_MS) return REST_BLOCK_QUIET;
  return REST_BLOCK_N;
}

// Light sleep until `until_us` (micros), radio already off. Returns true
// if a button woke it.
static bool rest_sleep_until(uint32_t until_us) {
  const int32_t left = (int32_t)(until_us - micros());
  if (left < 1000) return false;
  const gpio_num_t pins[] = {(gpio_num_t)BUTTON_PIN, (gpio_num_t)CUSTOMER_BUTTON_PIN};
  for (gpio_num_t g : pins) {
    gpio_intr_disable(g);
    gpio_wakeup_enable(g, GPIO_INTR_LOW_LEVEL);
  }
  esp_sleep_enable_gpio_wakeup();
  esp_sleep_enable_timer_wakeup((uint64_t)left);
#ifndef BUZZAIR_S3
  // fw 1.9.9: the C5's LED runs on PWM, which stops in light sleep, so
  // it went dark while resting and only flashed at each blink edge
  // (#16, Dec 25). Rest only runs with the LED fully on or off (a show
  // keeps it awake), so latching the pin's level holds it.
  gpio_hold_en((gpio_num_t)LED_PIN);
#endif
  led_strip_hold(true);  // the pixels keep their color without data
  const uint32_t t0 = micros();
  const bool slept = esp_light_sleep_start() == ESP_OK;
  const uint32_t woke = micros();
  led_strip_hold(false);
#ifndef BUZZAIR_S3
  gpio_hold_dis((gpio_num_t)LED_PIN);
#endif
  if (slept) {
    rest_slept_us += woke - t0;
    diag_sleeps++;
  }
  const bool by_button = slept && esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO;
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
  for (gpio_num_t g : pins) {
    gpio_wakeup_disable(g);
    gpio_set_intr_type(g, GPIO_INTR_ANYEDGE);
    gpio_intr_enable(g);
  }
  if (by_button && !isr_press_pending && woke - button.edge_us >= DEBOUNCE_US) {
    // The falling edge came while asleep, so the ISR never saw it: this
    // is the press. Stamped at the wake (well under a millisecond late).
    button.pressed(woke);
    isr_ts_us = woke;
    isr_press_pending = true;
  }
  return by_button;
}

static void strip_follow();

static void rest_tick() {
  if (rest_waiting) {
    if (beacons_rx != rest_beacons_at_wake) {
      rest_waiting = false;
      rest_misses = 0;
      const uint32_t w = last_beacon_rx_us - rest_radio_ready_us;
      if ((int32_t)w >= 0) {
        diag_wait_sum_us += w;
        diag_wait_n++;
        if (w > diag_wait_max_us) diag_wait_max_us = w;
      }
    } else if ((int32_t)(micros() - rest_listen_until_us) > 0) {
      rest_waiting = false;
      diag_misses++;
      // fw 1.9.11: each miss in a row also wakes the next one
      // REST_GUARD_US earlier (rest_misses in the lead below).
      // Missed it (Hive busy, interference, a moved grid): after a few,
      // listen until the next grid beacon puts the clock right.
      if (++rest_misses >= REST_MISS_MAX) {
        grid_ok = false;
        if (resyncs < 0xFFFF) resyncs++;
        rest_misses = 0;
        // Start the period over (fw 1.9.10): a wrong one can't be
        // corrected from beacons it makes us miss. Worst case is then
        // 1.9.5's behaviour, never a lock-out.
        grid_period_us = BEACON_INTERVAL_MS * 1000UL;
        learn_n = 0;
        learn_i = 0;
      }
    } else {
      diag_charge(DS_LISTEN);
      return;  // still listening
    }
  }
  const uint8_t why = rest_block();
  if (why != REST_BLOCK_N) {
    diag_charge(why);
    return;
  }

  const uint32_t period = grid_period_us;
  // The stamp before the clock (see ms_since): a beacon arriving between
  // the two reads made `since` wrap, which dropped the grid (a resync).
  const uint32_t grid = grid_rx_us;
  const uint32_t now = micros();
  if ((int32_t)(now - grid) < 0) {  // a beacon just came in
    diag_charge(DS_OTHER);
    return;
  }
  const uint32_t since = now - grid;
  if (since > 20UL * period) {  // grid too old to trust
    grid_ok = false;
    diag_charge(DS_OTHER);
    return;
  }
  const uint32_t next = grid + (since / period + 1) * period;
  const uint32_t lead = REST_GUARD_US * (1 + rest_misses) + radio_up_est_us;
  const uint32_t wake_at = next - lead;
  if ((int32_t)(wake_at - now) < (int32_t)REST_MIN_SLEEP_US) {  // too close: just listen
    diag_charge(DS_CLOSE);
    return;
  }
  diag_charge(DS_OTHER);  // up to here; the sleep below is not charged

  uint8_t ch = 0;
  wifi_second_chan_t ch2;
  esp_wifi_get_channel(&ch, &ch2);
  esp_wifi_stop();
  for (;;) {
    uint32_t seg = wake_at;
    // Slow blink: wake for each LED edge on the Hive clock, radio off.
    if (led_pattern == LedPattern::SLOW_BLINK) {
      const uint32_t t = micros();
      const uint32_t host_ms = (t - host_offset_us) / 1000;
      const uint32_t edge = t + (500 - host_ms % 500) * 1000UL + 300;
#ifdef BUZZAIR_LED_STRIP
      constexpr int32_t EDGE_ROOM_US = 5000;  // switching the strip on takes ~3 ms
#else
      constexpr int32_t EDGE_ROOM_US = 2000;
#endif
      if ((int32_t)(seg - edge) > EDGE_ROOM_US) seg = edge;
    }
    if (rest_sleep_until(seg)) break;  // a press: radio up now
    led_update();
    if ((int32_t)(micros() - wake_at) >= -1000) break;
    strip_follow();  // not at the last wake: the radio must be up in time
  }
  // fw 1.9.11: a press that began just as a timer wake started was
  // reported as the timer, and its falling edge came while the edge
  // interrupt was off, so it was lost. Rest never starts with a button
  // held, so a button down now is a new press.
  if (!isr_press_pending && button_down()) {
    const uint32_t t = micros();
    if (t - button.edge_us >= DEBOUNCE_US) {
      button.pressed(t);
      isr_ts_us = t;
      isr_press_pending = true;
    }
  }
  const uint32_t t_up = micros();
  esp_wifi_start();
  if (ch) esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
  const uint32_t up = micros() - t_up;
  if (up > radio_up_max_us) radio_up_max_us = up;
  radio_up_est_us = (radio_up_est_us * 7 + up) / 8;
  rest_radio_ready_us = micros();
  diag_rest_wakes++;
  diag_t_us = rest_radio_ready_us;  // the sleep is not awake time
  diag_state = DS_LISTEN;
  rest_waiting = true;
  rest_beacons_at_wake = beacons_rx;
  rest_listen_until_us = next + REST_LISTEN_US;
}

// After a recheck timer wake, LED dark: listen on the Hive's last
// channel, then on one more channel from a rotating list, each for just
// over one beacon interval. Heard: carry on as a normal boot. Not heard:
// straight back to sleep, until NO_HIVE_RECHECK_MAX wakes; after that
// only a button press wakes it.
// The second channel matters (Dec 18): a unit powered up while the Hive
// was off never learned its channel and slept on the default (6) while
// the Hive came back on 11, so it never heard it. The Hive's auto
// channel can also move at a Hive reboot. Rotating finds it within
// three rechecks on 1/6/11, 13 at most.
RTC_DATA_ATTR static uint8_t rtc_scan_idx = 0;
static bool recheck_listen(uint8_t ch) {
  esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
  const uint32_t t0 = millis();
  while (millis() - t0 < NO_HIVE_RECHECK_LISTEN_MS && !beacon_seen) delay(10);
  return beacon_seen;
}

static void quick_hive_check() {
  static const uint8_t chans[] = {1, 6, 11, 2, 3, 4, 5, 7, 8, 9, 10, 12, 13};
  const uint8_t n = sizeof(chans);
  if (rtc_channel) espnow_channel = rtc_channel;
  uint8_t other = chans[rtc_scan_idx++ % n];
  if (other == espnow_channel) other = chans[rtc_scan_idx++ % n];
  beacon_seen = false;
  if (!recheck_listen(espnow_channel)) recheck_listen(other);
  if (beacon_seen && hive_nap) {
    // The Hive is there and still says nap: keep napping. Recheck with
    // no limit while it is heard (the 4 h cap is for a Hive that's gone).
    rtc_rechecks = 0;
    rtc_scan_idx = 0;
    espnow_channel = beacon_channel_seen;  // kept for the next recheck
    enter_deep_sleep("recheck: Hive says nap", 0, true);
  }
  if (beacon_seen) {
    rtc_rechecks = 0;
    rtc_scan_idx = 0;
    espnow_channel = beacon_channel_seen;
    esp_wifi_set_channel(espnow_channel, WIFI_SECOND_CHAN_NONE);
    Serial.printf("[power] recheck: Hive back on ch=%u\n", espnow_channel);
    return;
  }
  rtc_rechecks++;
  esp_wifi_set_channel(espnow_channel, WIFI_SECOND_CHAN_NONE);  // stays the "last" one
  enter_deep_sleep("recheck: no Hive", 0, rtc_rechecks < NO_HIVE_RECHECK_MAX);
}

// --- Power lab hooks (power_lab.h) ------------------------------------
static void lab_led_white(bool on) {
#ifdef BUZZAIR_S3
  rgb_led.setBrightness(255);
  rgb_led.setPixelColor(0, on ? rgb_led.Color(255, 255, 255) : 0);
  rgb_led.show();
#else
  led_level(on ? 255 : 0);
#endif
  led_drawn = NO_PATTERN;  // the game LED redraws after
}

static void lab_prepare_deep_sleep() {
#ifdef BUZZAIR_S3
  rgb_led.clear();
  rgb_led.show();
  // As in no_hive_sleep_check: hold the WS2812 data line low, or the
  // board's red LED on it glows through the sleep.
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  gpio_hold_en((gpio_num_t)LED_PIN);
  gpio_deep_sleep_hold_en();
#else
  led_write(false);
#endif
}

static const PowerLabHooks lab_hooks = {lab_led_white, lab_prepare_deep_sleep};

// The power lab's LED setting, drawn once per change. True while it
// overrides the game LED.
static bool draw_lab_led() {
  static uint8_t drawn = POWER_LED_GAME;
  const uint8_t want = power_lab_led();
  if (want == POWER_LED_GAME) {
    if (drawn != POWER_LED_GAME) led_drawn = NO_PATTERN;  // game LED again
    drawn = want;
    return false;
  }
  if (want != drawn) {
    drawn = want;
    lab_led_white(want == POWER_LED_WHITE);
  }
  return true;
}

// Copies what the onboard LED shows onto the whole strip. Hive lost is
// drawn by hive_lost_led_write, which also runs during the channel scan.
static void strip_follow() {
#ifdef BUZZAIR_LED_STRIP
  StripPx c{0, 0, 0};
  bool blinking = false;  // keep the strip powered between fast changes
  if (power_lab_active() || soak_active || ota_busy()) {
    // dark: keep bench numbers and updates free of it
  } else if (hive_lost()) {
    return;
  } else if (show_on && game_state == GameState::IDLE) {
    // Each pixel is one position of the row, as on BuzzLight, so waves
    // and chases run around the strip. At the strip's own brightness: the
    // show's "brightness" is for the onboard LEDs and BuzzLight.
    static uint32_t drawn_ms = 0;
    if (millis() - drawn_ms < LED_STRIP_FRAME_MS) return;
    drawn_ms = millis();
    const uint32_t t_ms = (micros() - show_anchor_us) / 1000;
    const uint8_t w = show_ripple(t_ms);
    StripPx px[LED_STRIP_COUNT];
    for (int i = 0; i < LED_STRIP_COUNT; i++) {
      Rgb p;
      if (LED_STRIP_COUNT == 1) {  // C3 + BFF: a lone pixel is one place in the row, like an onboard LED
        p = show_color(t_ms, show_pos, show.count ? show.count : 1, show.show_id);
      } else if (show.effect == SHOW_RAINBOW) {  // one color per controller: here a turning wheel
        const uint32_t P = show.period_ms ? show.period_ms : show_default_period(SHOW_RAINBOW);
        p = hue((float)(t_ms % P) / P + (float)i / LED_STRIP_COUNT);
      } else {
        p = show_color(t_ms, i, LED_STRIP_COUNT, show.show_id + show_pos);
      }
      px[i] = {max(p.r, w), max(p.g, w), max(p.b, w)};
    }
    led_strip_show_px(px);
    return;
  } else {
    blinking = led_pattern == LedPattern::FAST_BLINK;
    if (led_on) {
      switch (led_pattern) {
        case LedPattern::SOLID: c = {255, 255, 255}; break;
        case LedPattern::FAST_BLINK: c = {0, 255, 0}; break;
        case LedPattern::SLOW_BLINK: c = {0, 0, LED_STRIP_IDLE_LEVEL}; break;
        case LedPattern::OFF: break;
      }
    }
  }
  led_strip_show(c, blinking);
#endif
}

static void strip_update() {
  // Writing the strip takes ~0.4 ms: presses go first.
  if (isr_press_pending || presses_pending()) return;
  if (led_strip_serial_test(game_state == GameState::IDLE && !show_on && !soak_active &&
                            !ota_busy() && !power_lab_active())) return;
  strip_follow();
}

void setup() {
  ota_boot_check();
#ifdef BUZZAIR_TEST_CRASH
  // Bench only: an image that crashes at every start, to prove the
  // rollback (build with -DBUZZAIR_TEST_CRASH).
  delay(1500);
  abort();
#endif
  Serial.begin(115200);
  // fw 1.9.11: never wait on a USB host that isn't reading (as the Hive
  // does). Prints from the radio callback could stall it.
  Serial.setTxTimeoutMs(0);
  // 80 MHz, not the default 240: the loop does little, and the CPU is
  // the second-biggest draw after the radio (fw 1.4.0). 80 is the
  // lowest speed Wi-Fi/ESP-NOW runs at. Press timestamps use micros(),
  // which does not depend on the CPU clock.
  setCpuFrequencyMhz(CONTROLLER_CPU_MHZ);
  delay(500);
  Serial.println("\n[buzzair] controller starting"
#ifdef BUZZAIR_S3
                   " — S3 SuperMini HW-747"
#else
                   " — C3 SuperMini HW-466AB"
#endif
  );
  // Why did we boot? POWERON/EXT(RST button) vs PANIC/BROWNOUT/WDT —
  // on native USB the ROM's own reset banner is usually lost.
  // (The C3's RST button pulls CHIP_EN, so it reports POWERON.)
  esp_reset_reason_t rr = esp_reset_reason();
  Serial.printf("[buzzair] reset reason=%d (%s)\n", (int)rr,
                rr == ESP_RST_POWERON    ? "POWERON/RST button"
                : rr == ESP_RST_SW       ? "SW"
                : rr == ESP_RST_PANIC    ? "PANIC"
                : rr == ESP_RST_INT_WDT  ? "INT_WDT"
                : rr == ESP_RST_TASK_WDT ? "TASK_WDT"
                : rr == ESP_RST_WDT      ? "WDT"
                : rr == ESP_RST_BROWNOUT ? "BROWNOUT"
                : rr == ESP_RST_USB      ? "USB"
                                         : "other");

  // Brownout on battery (fw 1.6.0): the cell is too low to run the
  // radio. Restarting would brown out again, over and over, draining the
  // cell past its protection cut-off (every S3 in the Dec 17 overnight
  // run did this). Sleep until a button press instead. The S3 checks it
  // is on battery first; the C3/C5 can't tell, and a brownout on USB is
  // rare, so they always sleep.
  const esp_sleep_wakeup_cause_t boot_wake = esp_sleep_get_wakeup_cause();
#ifdef BUZZAIR_TEST_RECHECK
  delay(2500);  // let the USB serial come back before printing
  Serial.printf("[test] recheck n=%u wake=%d reset=%d last mark=%08lx\n", rtc_test_n,
                (int)boot_wake, (int)rr, (unsigned long)test_mark);
  TEST_MARK(1);
  if (boot_wake != ESP_SLEEP_WAKEUP_TIMER && rtc_test_n == 0) {
    rtc_test_n = 1;
    rtc_low_batt_sleep = true;
    esp_sleep_enable_timer_wakeup(20ULL * 1000000ULL);
    enter_deep_sleep("test: low battery", 0);
  }
#endif
  // fw 1.9.11: a crash on a flat cell also sleeps, if the cell can be
  // read and is under LOW_BATTERY_MV (gap 1 in the power review: a
  // panic used to boot normally on a flat cell and drain it).
  bool flat_crash = false;
  if (rr == ESP_RST_PANIC || rr == ESP_RST_INT_WDT || rr == ESP_RST_TASK_WDT ||
      rr == ESP_RST_WDT) {
#ifdef BUZZAIR_S3
    pinMode(RAIL_SENSE_PIN, INPUT);
#endif
    const int16_t mv = read_battery_mv();
    flat_crash = mv != BATTERY_MV_NOT_PRESENT && mv < (int16_t)LOW_BATTERY_MV;
    if (flat_crash) Serial.printf("[power] crash on a flat cell (%d mV)\n", mv);
  }
  if (rr == ESP_RST_BROWNOUT || flat_crash) {
#ifdef BUZZAIR_S3
    pinMode(RAIL_SENSE_PIN, INPUT);
    const bool on_battery = read_battery_mv() != BATTERY_MV_NOT_PRESENT;
    const bool can_sense = true;
#else
    const bool on_battery = true;
    const bool can_sense = read_battery_mv() != BATTERY_MV_NOT_PRESENT;
#endif
    if (on_battery) {
      // With a way to see the charger, also wake to check for it.
      if (can_sense) {
        rtc_low_batt_sleep = true;
        esp_sleep_enable_timer_wakeup((uint64_t)LOW_BATTERY_RECHECK_MS * 1000ULL);
      }
      enter_deep_sleep("brownout on battery", 0);
    }
  }
  // Charger recheck (fw 1.9.5): asleep for a flat cell, woken by the
  // timer. Boot only once a charger is on; else straight back to sleep.
  bool charger_wake = false;
  if (rtc_low_batt_sleep && boot_wake == ESP_SLEEP_WAKEUP_TIMER) {
    TEST_MARK(2);
    const bool charger = on_charger();
    TEST_MARK(3);
    if (!charger) {
#ifdef BUZZAIR_TEST_RECHECK
      esp_sleep_enable_timer_wakeup(20ULL * 1000000ULL);
#else
      esp_sleep_enable_timer_wakeup((uint64_t)LOW_BATTERY_RECHECK_MS * 1000ULL);
#endif
      enter_deep_sleep("recheck: low battery, no charger", 0);
    }
    charger_wake = true;
    Serial.println("[power] charger seen: waking from low-battery sleep");
  }
  rtc_low_batt_sleep = false;
  TEST_MARK(4);

#ifdef BUZZAIR_S3
  gpio_hold_dis((gpio_num_t)LED_PIN);  // held low through deep sleep
  rgb_led.begin();
  rgb_started = true;
  rgb_led.setBrightness(LED_GAME_BRIGHTNESS);
  rgb_led.show();
#else
  led_write(false);
#endif
  led_strip_demo_check();
  led_strip_begin();
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(CUSTOMER_BUTTON_PIN, INPUT_PULLUP);

  // ESP-NOW needs Wi-Fi in STA mode, but no AP association.
  WiFi.mode(WIFI_STA);
  // disconnect() only — NOT disconnect(true): on Arduino-ESP32 3.x/4.x
  // wifioff=true calls STA.end(), which shuts Wi-Fi down again. ESP-NOW
  // then can't send, the channel scan hears nothing, and the MAC is 0.
  WiFi.disconnect();
  // Modem sleep OFF (Arduino default is on for C3/S3): a dozing radio
  // delays sends and misses beacons/commands. Costs some current.
  WiFi.setSleep(false);
  temp_begin();
  // Read the station MAC from eFuse, not WiFi.macAddress(): that one
  // returns 00:00:00:00:00:00 until the STA interface is up (still
  // the case here on the S3), and BuzzAirHive keys labels by MAC.
  esp_read_mac(my_mac, ESP_MAC_WIFI_STA);
  boot_id = (uint16_t)esp_random();
  char mac_str[18];
  mac_to_str(my_mac, mac_str, sizeof(mac_str));
  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);

  if (esp_now_init() != ESP_OK) {
    Serial.println("[buzzair] FATAL: esp_now_init failed");
    led_pattern = LedPattern::FAST_BLINK;
    return;
  }
  radio_started = true;
  esp_now_register_recv_cb(on_espnow_recv);
  esp_now_register_send_cb(on_espnow_sent);
  static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  esp_now_peer_info_t peer{};
  memcpy(peer.peer_addr, bcast, 6);
  peer.channel = 0;  // follow the radio's current channel
  peer.encrypt = false;
  if (esp_now_add_peer(&peer) != ESP_OK) {
    Serial.println("[buzzair] FATAL: broadcast peer add failed");
  }

  const esp_sleep_wakeup_cause_t wake = esp_sleep_get_wakeup_cause();
  button_wake = wake == ESP_SLEEP_WAKEUP_EXT1 || wake == ESP_SLEEP_WAKEUP_EXT0 ||
                wake == ESP_SLEEP_WAKEUP_GPIO;
  if (wake == ESP_SLEEP_WAKEUP_TIMER && !charger_wake) {
    quick_hive_check();  // returns only if the Hive is back
  } else {
    scan_for_host();
  }
  Serial.printf("[buzzair] MAC=%s channel=%u boot_id=%u\n", mac_str,
                espnow_channel, boot_id);
  update_host_peer();  // Hive heard during the scan

  // BOOT and the GPIO4 game button share one ISR, so one debounce
  // window covers both: pressing both at once is still one press.
  button.up = !button_down();  // held at power-on: letting go is no press
  attachInterrupt(digitalPinToInterrupt(BUTTON_PIN), on_button_isr, CHANGE);
  attachInterrupt(digitalPinToInterrupt(CUSTOMER_BUTTON_PIN), on_button_isr, CHANGE);
  send_hello();
  rest_quiet_from_ms = millis();
  rest_stats_from_us = micros();
  Serial.println("[buzzair] controller ready — waiting for ARM");
}

#ifdef BUZZAIR_BUTTON_TRACE
static void trace_print() {
  static uint32_t pass_us = 0;
  const uint32_t t = micros();
  if (pass_us && t - pass_us > trace_pass_max_us) trace_pass_max_us = t - pass_us;
  pass_us = t;
  const uint8_t n = trace_n;
  if (!n || button_down() || t - trace_us[n - 1] < 400000UL) return;
  // D/U = level after the edge, b = BOOT read low, (u)/(d) = what the
  // debounce thought before it, ! = counted, S = settle() changed it.
  Serial.printf("[trace] %u, longest pass %u us:", n, (unsigned)trace_pass_max_us);
  for (uint8_t i = 0; i < n; i++) {
    const uint8_t f = trace_f[i];
    Serial.printf(" %s%s%u%s%s%s", (f & TR_SETTLED) ? "S" : "", (f & TR_UP) ? "U" : "D",
                  (unsigned)(trace_us[i] - trace_us[0]), (f & TR_BOOT_UP) ? "" : "b",
                  (f & TR_WAS_UP) ? "(u)" : "(d)", (f & TR_COUNTED) ? "!" : "");
  }
  Serial.println(n == TRACE_N ? " (full)" : "");
  trace_n = 0;
  trace_pass_max_us = 0;
  pass_us = micros();
}
#endif

void loop() {
  noInterrupts();
#ifdef BUZZAIR_BUTTON_TRACE
  const bool up_before = button.up;
#endif
  button.settle(micros(), !button_down(), BUTTON_TIMES);
#ifdef BUZZAIR_BUTTON_TRACE
  if (button.up != up_before)
    trace_add(micros(), TR_SETTLED | TR_BOOT_UP | (button.up ? TR_UP : 0) | (up_before ? TR_WAS_UP : 0));
#endif
  interrupts();
#ifdef BUZZAIR_BUTTON_TRACE
  trace_print();
#endif
  if (show_on && millis() - show_last_rx_ms > SHOW_TIMEOUT_MS) {
    show_end("Hive silent");
  }
  if (draw_lab_led()) {
    // power lab test: LED fixed off or white
  } else if (hive_lost() && !soak_active && !power_lab_radio_quiet()) {
    draw_hive_lost_led();
  } else if (show_on && game_state == GameState::IDLE) {
    hive_lost_drawn = false;
    show_draw();
  } else if (!soak_active) {
    hive_lost_drawn = false;
    led_update();
  }
  strip_update();

  // Held-at-arm release: this must be polled every loop, NOT only
  // when a press interrupt fires: letting go of a held button is not
  // a press, so polling here is what clears the held flag. Until then
  // the hold is still ignored; after release a fresh press counts,
  // in the same round, with no reset / re-arm needed.
  if (button_was_down_at_arm && !button_down()) {
    button_was_down_at_arm = false;
    Serial.println("[press] held button released — fresh press counts");
  }

  // The ISR only set a flag. Do the ESP-NOW send here, in loop context.
  if (isr_press_pending) {
    isr_press_pending = false;
    rest_quiet_from_ms = millis();  // players press in bursts: stay awake
    uint32_t ts = isr_ts_us;
    if (forward_all) {
      send_press(ts);
    } else if (game_state == GameState::ARMED && armed_for_this_round) {
      if (button_was_down_at_arm) {
        // Held-at-arm: ignore until the button is released and
        // pressed again. Clear the flag once the button is up.
        if (!button_down()) button_was_down_at_arm = false;
        Serial.println("[press] ignored — held at ARM");
      } else {
        send_press(ts);
      }
    } else {
      Serial.println("[press] ignored — not armed");
    }
  }

  {
    static uint8_t me[6];
    static int16_t batt = BATTERY_MV_NOT_PRESENT;
    static uint32_t batt_ms = 0;
    if (!me[0] && !me[1] && !me[5]) esp_read_mac(me, ESP_MAC_WIFI_STA);
    if (millis() - batt_ms > 2000 && !power_lab_sensors_off()) {
      batt_ms = millis();  // the ADC read is not for every pass
      batt = read_battery_mv();
      led_strip_battery(batt);
      if (!power_lab_active()) {
        no_hive_sleep_check();
        nap_check();
        low_battery_check(batt);
      }
    }
    ota_tick(game_state == GameState::IDLE && !soak_active, batt, me);
  }
  handle_test_packet();
  handle_show_packet();
  power_lab_tick(lab_hooks);
  run_tests();
  update_host_peer();
  pump_tx();

  // Hive moved channel (set_channel) or went away: beacons stop. Scan
  // again — the Hive may now be on another channel. Blocks up to
  // ~8 s, but with no Hive no press could be delivered anyway; a press
  // during the scan is still timestamped by the ISR and sent after.
  // Also follow a beacon that says the Hive is on another channel.
  if (beacon_seen && beacon_channel_seen != espnow_channel) {
    espnow_channel = beacon_channel_seen;
    esp_wifi_set_channel(espnow_channel, WIFI_SECOND_CHAN_NONE);
  }
  if (ms_since(last_beacon_ms) > BEACON_LOST_MS && !soak_active &&
      !power_lab_radio_quiet()) {
    Serial.println("[buzzair] Hive beacon lost, re-scanning");
    if (rescans < 0xFFFF) rescans++;
    // Deaf: the Hive still acknowledges our HELLOs (so it is there, on
    // this channel), yet no beacon for DEAF_RESTART_MS. Restart the board
    // rather than wait for the no-Hive sleep (fw 1.9.1).
    // fw 1.9.3: also restart ONCE per outage when nothing at all is heard
    // (#14 went silent three times on Dec 22 and slept on the 10-min
    // timer instead): the restart brings the radio back from scratch. If
    // the Hive really is gone, the unit carries on to the no-Hive sleep.
    const bool lost_long = last_hive_heard_ms &&
                           ms_since(last_hive_heard_ms) > DEAF_RESTART_MS &&
                           game_state != GameState::ARMED;
    const bool acked = hello_ack_ms && ms_since(hello_ack_ms) < 15000;
    if (lost_long && (acked || !rtc_lost_restart)) {
      rtc_lost_restart = true;
      note_sleep(SLEEP_WHY_DEAF);
      Serial.println("[buzzair] Hive hears us but we can't hear it: restarting");
      Serial.flush();
      esp_restart();
    }
    scan_for_host();
    last_beacon_ms = millis();  // next re-scan at most every BEACON_LOST_MS
  }

  // Re-announce every HELLO_INTERVAL_MS so the Hive can learn /
  // re-learn MACs (and, later, track liveness).
#ifdef BUZZAIR_S3
  // For checking the divider against a meter, only with a computer
  // attached.
  static uint32_t last_rail_ms = 0;
  if (Serial && millis() - last_rail_ms > 5000) {
    last_rail_ms = millis();
    Serial.printf("[power] rail=%d mV battery_mv=%d hello acked=%u unacked=%u\n",
                  read_rail_mv(), read_battery_mv(), (unsigned)hello_acked,
                  (unsigned)hello_unacked);
  }
#endif

  static uint32_t last_hello_ms = 0;
  if (millis() - last_hello_ms > power_lab_hello_ms(HELLO_INTERVAL_MS) &&
      in_flight < 0 && !hello_copy_pending) {
    last_hello_ms = millis();
    send_hello();
  } else if (hello_copy_due && in_flight < 0 && !presses_pending()) {
    send_hello_copy();
  }
  show_edge_wait();
  rest_tick();
  delay(1);
}
