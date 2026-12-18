// BuzzAir power meter — bench tool, not part of the game.
//
// Board #17, a XIAO ESP32-C5 (env power_meter_c5), a spare S3 SuperMini
// (env power_meter_s3sm) or a XIAO C3
// (env power_meter_c3) reads an Adafruit 5832 INA228 breakout
// (15 mOhm shunt, I2C 0x40; a second one at 0x41 = channel B) placed in series with a controller's
// battery, and prints CSV over USB. Wiring and use: docs/power-meter.md.
//
// Output, one line every 100 ms (or 10 ms in fast mode):
//   t_s,mA,peak_mA,V,avg10_mA,peak10_mA,mAh,min_mA,mW,mWh
//     mA        average current over the last line period
//     peak_mA   highest single reading in that period
//     V         cell voltage (VBUS; needs the VBUS jumper closed)
//     avg10_mA  average over the last full 10 s window
//     peak10_mA highest reading in that window
//     mAh       charge used since start / reset, from the INA228's own
//               accumulator (it integrates every conversion, so short
//               radio bursts between our reads are still counted)
//     min_mA    lowest single reading in the line period (fw 2.0+)
//     mW        mA x V for the line period
//     mWh       energy used since start / reset (INA228 accumulator)
// The first seven columns are unchanged from fw 1.x, so old readers
// keep working; tools/power_console.py reads columns by header name.
// Lines starting with '#' are comments (start banner, 10 s summaries,
// "# info,key=value,..." status lines).
//
// Serial commands: 'r' resets the time, mAh and mWh; 'q' stops / 'g'
// resumes the lines (10 s summaries keep coming); 'f' fast lines
// (10 ms), 's' standard lines (100 ms); 'i' prints an info line.
//
// Timing (fw 2.0): a high-priority FreeRTOS task does nothing but take
// readings. It polls the INA228's conversion-ready flag and reads each
// new conversion exactly once, so every reading stands for the same
// ~1.7 ms of hardware time and the averages stay true even when the
// USB printing is slow. The 10 s summary reports conversions per second
// (about 580 expected); a lower number means readings were missed. The
// mAh and mWh columns come from the chip's own accumulators, so they
// are exact whatever the read timing.
//
// Fw 3.1: a second INA228 with its address jumper A0 closed (0x41),
// daisy-chained on the same STEMMA QT bus, is channel B: two cells
// metered at once (say an S3 next to a XIAO). It is found at start-up
// or when plugged in later; while it is there, every line carries ten
// more columns with the same names prefixed "B_" (B_mA, B_peak_mA, B_V,
// ...). Without it the output is exactly as before. Channel A (0x40)
// must be there for any lines at all.
//
// Fw 3.0: the meter also runs on its own, like the Hive Bridge
// (meter_net.cpp): its own setup network and Wi-Fi setup page, the
// Power Console served from the board, CSV download and firmware
// updates over Wi-Fi. The C5 keeps Wi-Fi on 5 GHz by default, away
// from the Hive's 2.4 GHz ESP-NOW channel. 'o' turns Wi-Fi off (USB
// only), 'O' back on; both are remembered.

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_INA228.h>

#include "meter_net.h"
#include "meter_store.h"

#ifndef METER_SDA
#define METER_SDA 8
#endif
#ifndef METER_SCL
#define METER_SCL 9
#endif

static constexpr float SHUNT_OHMS = 0.015f;
// ADC range 1 (+/-40.96 mV) / 15 mOhm = 2.73 A full scale: plenty for
// one controller (TX bursts are a few hundred mA) and 4x the
// resolution of the default +/-163.84 mV range.
static constexpr float MAX_AMPS = 2.7f;
static constexpr uint32_t LINE_MS_STD = 100;
static constexpr uint32_t LINE_MS_FAST = 10;
static uint32_t line_period_ms = LINE_MS_STD;
static constexpr uint32_t WINDOW_MS = 10000;

static bool lines_on = true;

struct Stats {
  double sum = 0;
  uint32_t n = 0;
  float peak = -1e9f;
  float low = 1e9f;
  void add(float v) {
    sum += v;
    n++;
    if (v > peak) peak = v;
    if (v < low) low = v;
  }
  float avg() const { return n ? (float)(sum / n) : 0.0f; }
  void clear() { *this = Stats(); }
};

// One INA228. Channel A (0x40) is the meter as it always was; channel B
// (0x41, A0 jumper closed) is optional.
struct Channel {
  const char *name;
  uint8_t addr;
  Adafruit_INA228 ina;
  volatile bool ok = false;
  Stats line, window;               // filled by the sampler task
  volatile uint32_t conv = 0;       // conversions read
  volatile uint32_t late = 0;       // read without the ready flag
  uint32_t last_us = 0;             // sampler: last read
  float charge0 = 0, energy0 = 0;   // accumulators at the last reset
  float avg10 = NAN, peak10 = NAN;  // last full 10 s window
  float die_c = NAN;
  uint32_t conv_s = 0, late10 = 0;  // last 10 s window
  Channel(const char *n, uint8_t a) : name(n), addr(a) {}
};

static Channel chans[2] = {Channel("A", 0x40), Channel("B", 0x41)};
static Channel &A = chans[0];
static Channel &B = chans[1];

static portMUX_TYPE stats_mux = portMUX_INITIALIZER_UNLOCKED;
volatile bool sampler_run = false;  // also paused by OTA
static uint32_t t0_ms = 0, line_ms = 0, window_ms = 0;
static bool header_has_b = false;   // what the last header line said

float meter_now_s() { return (millis() - t0_ms) / 1000.0f; }

// Every INA228 access holds this lock. A register read is two I2C
// transactions (set the pointer, then read), so without it the sampler
// task could cut in between and the loop would read the wrong register
// (fw 2.0.0 printed V=52428.8 and wild mAh/mWh about 1 line in 5).
// Both INA228s share the bus, so one lock covers both.
static SemaphoreHandle_t ina_lock;
struct InaLock {
  InaLock() { xSemaphoreTake(ina_lock, portMAX_DELAY); }
  ~InaLock() { xSemaphoreGive(ina_lock); }
};

// Does anything answer at addr? A bare address probe, so a missing
// channel B costs one NACK and no library state.
static bool present(uint8_t addr) {
  InaLock hold;
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

static bool ina_begin(Channel &c) {
  if (!present(c.addr)) return false;
  InaLock hold;
  if (!c.ina.begin(c.addr, &Wire)) return false;
  c.ina.setShunt(SHUNT_OHMS, MAX_AMPS);
  c.ina.setADCRange(1);  // also rescales the shunt calibration
  // Shunt 280 us + bus 150 us, 4-sample average: a fresh reading
  // about every 1.7 ms, so peak_mA sees most radio bursts.
  c.ina.setCurrentConversionTime(INA228_TIME_280_us);
  c.ina.setVoltageConversionTime(INA228_TIME_150_us);
  c.ina.setAveragingCount(INA228_COUNT_4);
  c.ina.setMode(INA228_MODE_CONT_BUS_SHUNT);
  // Latch the flags so reading DIAG_ALRT clears conversion-ready: each
  // conversion then shows up exactly once.
  c.ina.setAlertLatch(INA2XX_ALERT_LATCH_ENABLED);
  c.ina.resetAccumulators();
  c.charge0 = c.energy0 = 0;
  c.last_us = micros();
  return true;
}

// Sampler task: read each new conversion of each channel once.
static void sampler_task(void *) {
  for (;;) {
    if (!sampler_run) {
      vTaskDelay(pdMS_TO_TICKS(50));
      for (Channel &c : chans) c.last_us = micros();
      continue;
    }
    // A conversion takes ~1.7 ms; checking every tick (1 ms) reads
    // each one before the next replaces it.
    vTaskDelay(1);
    for (Channel &c : chans) {
      if (!c.ok) continue;
      bool ready;
      {
        InaLock hold;
        ready = c.ina.conversionReady();
      }
      if (!ready && micros() - c.last_us <= 6000) continue;  // no flag: read anyway
      float ma;
      {
        InaLock hold;
        ma = c.ina.readCurrent();
      }
      c.last_us = micros();
      portENTER_CRITICAL(&stats_mux);
      c.line.add(ma);
      c.window.add(ma);
      portEXIT_CRITICAL(&stats_mux);
      c.conv = c.conv + 1;
      if (!ready) c.late = c.late + 1;
    }
  }
}

static void zero_channel(Channel &c) {
  portENTER_CRITICAL(&stats_mux);
  c.line.clear();
  c.window.clear();
  portEXIT_CRITICAL(&stats_mux);
  c.conv = c.late = 0;
  c.avg10 = c.peak10 = NAN;
  if (c.ok) {
    InaLock hold;
    c.charge0 = c.ina.readCharge();
    c.energy0 = c.ina.readEnergy();
  } else {
    c.charge0 = c.energy0 = 0;
  }
}

static void reset_counters() {
  t0_ms = line_ms = window_ms = millis();
  for (Channel &c : chans) zero_channel(c);
  store_clear(B.ok);
  meter_note("reset: time, mAh and mWh back to 0");
}

static const char *COLS = "mA,peak_mA,V,avg10_mA,peak10_mA,mAh,min_mA,mW,mWh";

static void print_header() {
  header_has_b = B.ok;
  Serial.printf("t_s,%s", COLS);
  if (header_has_b) {
    // Same columns again, each prefixed "B_".
    String b = String(",") + COLS;
    b.replace(",", ",B_");
    Serial.print(b);
  }
  Serial.println();
}

// key=value pairs for the "# info" line and the web page's status.
String meter_info_kv() {
  char buf[320];
  snprintf(buf, sizeof(buf),
           "fw=%s,chip=%s,ina=%d,addr=0x%02X,ina_b=%d,addr_b=0x%02X,shunt_mohm=%.1f,"
           "full_scale_A=%.2f,line_ms=%lu,lines=%d,temp_C=%.1f,conv_s=%lu,late=%lu,"
           "conv_s_b=%lu,late_b=%lu,history=%lu,psram_kb=%lu,",
           METER_FW, ESP.getChipModel(), A.ok ? 1 : 0, A.addr, B.ok ? 1 : 0, B.addr,
           SHUNT_OHMS * 1000.0f, MAX_AMPS, (unsigned long)line_period_ms,
           lines_on ? 1 : 0, A.die_c, (unsigned long)A.conv_s, (unsigned long)A.late10,
           (unsigned long)B.conv_s, (unsigned long)B.late10,
           (unsigned long)store_capacity(), (unsigned long)(ESP.getPsramSize() / 1024));
  return String(buf) + net_info();
}

static void print_info() {
  if (A.ok) {
    InaLock hold;
    A.die_c = A.ina.readDieTemp();
  }
  Serial.printf("# info,%s\n", meter_info_kv().c_str());
}

// One command, from USB or from the web page.
static void handle_cmd(int c) {
  switch (c) {
    case 'r': reset_counters(); print_header(); break;
    case 'q': lines_on = false; meter_note("lines paused"); break;
    case 'g': lines_on = true; print_header(); break;
    case 'f':
    case 's':
      line_period_ms = (c == 'f') ? LINE_MS_FAST : LINE_MS_STD;
      line_ms = millis();
      portENTER_CRITICAL(&stats_mux);
      for (Channel &ch : chans) ch.line.clear();
      portEXIT_CRITICAL(&stats_mux);
      print_info();
      break;
    case 'i': print_info(); break;
    default:
      if (net_command(c)) print_info();
      break;
  }
}

// Find channels that were plugged in, drop ones that went away.
static void check_channels() {
  for (Channel &c : chans) {
    if (c.ok) {
      if (!present(c.addr)) {
        c.ok = false;
        meter_note("channel %s: INA228 at 0x%02X lost", c.name, c.addr);
        if (&c == &A) sampler_run = false;
      }
      continue;
    }
    if (ina_begin(c)) {
      zero_channel(c);  // its mAh start from when it was found
      c.ok = true;
      meter_note("channel %s: INA228 found at 0x%02X", c.name, c.addr);
      if (&c == &A) {
        reset_counters();
        sampler_run = true;
      } else {
        store_note_b();
      }
    }
  }
  if (A.ok && B.ok != header_has_b) print_header();
}

void setup() {
  Serial.begin(115200);
  delay(1500);  // let the USB serial port appear
  ina_lock = xSemaphoreCreateMutex();
  Wire.begin(METER_SDA, METER_SCL, 400000);
  Serial.printf("# BuzzAir power meter %s, INA228 A at 0x%02X, B at 0x%02X, SDA=%d SCL=%d\n",
                METER_FW, A.addr, B.addr, METER_SDA, METER_SCL);
  for (Channel &c : chans) c.ok = ina_begin(c);
  if (!A.ok) {
    Serial.println("# ERROR: no INA228 found at 0x40. Check the STEMMA QT cable, "
                   "SDA/SCL pins and address.");
  }
  if (B.ok) Serial.println("# channel B: INA228 found at 0x41");
  store_begin();
  reset_counters();
  // Priority above loop() (1), so printing never delays a reading.
  xTaskCreate(sampler_task, "ina_sampler", 4096, nullptr, 5, nullptr);
  sampler_run = A.ok;
  net_begin();  // its own task: Wi-Fi, setup page, web console, OTA
  print_info();
  print_header();
}

// Line values for one channel. False if it had no readings.
struct LineVals {
  float ma, peak, low, v, mah, mwh;
};
static bool take_line(Channel &c, LineVals *o) {
  portENTER_CRITICAL(&stats_mux);
  Stats ls = c.line;
  c.line.clear();
  portEXIT_CRITICAL(&stats_mux);
  if (!c.ok || !ls.n) return false;
  float charge, energy;
  {
    InaLock hold;
    o->v = c.ina.readBusVoltage();
    charge = c.ina.readCharge();
    energy = c.ina.readEnergy();
  }
  o->mah = (charge - c.charge0) / 3.6f;   // C -> mAh
  // The INA228 energy register is unsigned: while the cell charges
  // (negative mA) mWh still counts up.
  o->mwh = (energy - c.energy0) / 3.6f;  // J -> mWh
  o->ma = ls.avg();
  o->peak = ls.peak;
  o->low = ls.low;
  return true;
}

static void print_cols(Channel &c, bool have, const LineVals &l) {
  if (!have) {
    Serial.print(",,,,,,,,");  // nine empty columns
    return;
  }
  Serial.printf("%.2f,%.1f,%.3f,", l.ma, l.peak, l.v);
  if (isnan(c.avg10)) Serial.print(",,");
  else Serial.printf("%.2f,%.1f,", c.avg10, c.peak10);
  Serial.printf("%.4f,%.1f,%.1f,%.4f", l.mah, l.low, l.ma * l.v, l.mwh);
}

void loop() {
  while (Serial.available()) handle_cmd(Serial.read());
  char cmd;
  while (store_take_cmd(&cmd)) handle_cmd(cmd);
  if (net_busy()) {  // firmware update coming in: readings paused
    vTaskDelay(10);
    return;
  }

  static uint32_t probe_ms = 0;
  if (millis() - probe_ms > (A.ok ? 5000u : 2000u)) {
    probe_ms = millis();
    check_channels();
  }
  if (!A.ok) {
    vTaskDelay(10);
    return;
  }

  uint32_t now = millis();
  if (now - window_ms >= WINDOW_MS) {
    window_ms += WINDOW_MS;
    char part[2][170];
    for (int i = 0; i < 2; i++) {
      Channel &c = chans[i];
      part[i][0] = 0;
      portENTER_CRITICAL(&stats_mux);
      Stats w = c.window;
      c.window.clear();
      uint32_t conv = c.conv, late = c.late;
      c.conv = 0;
      c.late = 0;
      portEXIT_CRITICAL(&stats_mux);
      if (!c.ok) continue;
      c.avg10 = w.n ? w.avg() : NAN;
      c.peak10 = w.n ? w.peak : NAN;
      float charge, bus_v, die;
      {
        InaLock hold;
        charge = c.ina.readCharge();
        bus_v = c.ina.readBusVoltage();
        die = c.ina.readDieTemp();
      }
      c.die_c = die;
      c.conv_s = conv / 10;
      c.late10 = late;
      snprintf(part[i], sizeof(part[i]),
               "%savg %.2f mA, peak %.1f mA, min %.1f mA, %.3f mAh, %.3f V, die %.1f C, "
               "%lu conv/s, %lu late",
               i ? " | B: " : "", w.avg(), w.peak, w.low, (charge - c.charge0) / 3.6f, bus_v,
               die, (unsigned long)(conv / 10), (unsigned long)late);
    }
    meter_note("10s: %s%s", part[0], part[1]);
  }
  if (now - line_ms >= line_period_ms) {
    line_ms += line_period_ms;
    // More than a line behind (e.g. after setup's start-up delay): skip
    // ahead instead of printing a burst of lines with the same time.
    if (now - line_ms >= line_period_ms) line_ms = now;
    LineVals la, lb;
    bool ha = take_line(A, &la);
    bool hb = take_line(B, &lb);
    if (ha) {
      float t_s = (now - t0_ms) / 1000.0f;
      MeterRec r = {t_s, la.ma, la.peak, la.low, la.v, la.mah, la.mwh,
                    NAN, NAN, NAN, NAN, NAN, NAN};
      if (hb) {
        r.ma2 = lb.ma;
        r.peak2 = lb.peak;
        r.mn2 = lb.low;
        r.v2 = lb.v;
        r.mah2 = lb.mah;
        r.mwh2 = lb.mwh;
      }
      store_add(r);
      if (lines_on) {
        Serial.printf("%.2f,", (now - t0_ms) / 1000.0);
        print_cols(A, true, la);
        if (header_has_b) {
          Serial.print(',');
          print_cols(B, hb, lb);
        }
        Serial.println();
      }
    }
  }
  vTaskDelay(1);
}
