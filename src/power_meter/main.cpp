// BuzzAir power meter — bench tool, not part of the game.
//
// Board #17, a XIAO ESP32-C5 (env power_meter_c5), a spare S3 SuperMini
// (env power_meter_s3sm) or a XIAO C3
// (env power_meter_c3) reads an Adafruit 5832 INA228 breakout
// (15 mOhm shunt, I2C 0x40) placed in series with a controller's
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

static constexpr uint8_t INA_ADDR = 0x40;
static constexpr float SHUNT_OHMS = 0.015f;
// ADC range 1 (+/-40.96 mV) / 15 mOhm = 2.73 A full scale: plenty for
// one controller (TX bursts are a few hundred mA) and 4x the
// resolution of the default +/-163.84 mV range.
static constexpr float MAX_AMPS = 2.7f;
static constexpr uint32_t LINE_MS_STD = 100;
static constexpr uint32_t LINE_MS_FAST = 10;
static uint32_t line_period_ms = LINE_MS_STD;
static constexpr uint32_t WINDOW_MS = 10000;

static Adafruit_INA228 ina;
static bool ina_ok = false;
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

static Stats line_stats, window_stats;  // filled by the sampler task
static portMUX_TYPE stats_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t conv_count = 0;   // conversions read
static volatile uint32_t late_count = 0;   // read without the ready flag
volatile bool sampler_run = false;  // also paused by OTA
static float last_avg10 = NAN, last_peak10 = NAN;
static uint32_t t0_ms = 0, line_ms = 0, window_ms = 0;
static float charge0_c = 0;  // accumulator values at the last reset
static float energy0_j = 0;
static float last_die_c = NAN;       // for the info line, from the 10 s read
static uint32_t last_conv_s = 0, last_late = 0;

float meter_now_s() { return (millis() - t0_ms) / 1000.0f; }

// Every INA228 access holds this lock. A register read is two I2C
// transactions (set the pointer, then read), so without it the sampler
// task could cut in between and the loop would read the wrong register
// (fw 2.0.0 printed V=52428.8 and wild mAh/mWh about 1 line in 5).
static SemaphoreHandle_t ina_lock;
struct InaLock {
  InaLock() { xSemaphoreTake(ina_lock, portMAX_DELAY); }
  ~InaLock() { xSemaphoreGive(ina_lock); }
};

static bool ina_begin() {
  InaLock hold;
  if (!ina.begin(INA_ADDR, &Wire)) return false;
  ina.setShunt(SHUNT_OHMS, MAX_AMPS);
  ina.setADCRange(1);  // also rescales the shunt calibration
  // Shunt 280 us + bus 150 us, 4-sample average: a fresh reading
  // about every 1.7 ms, so peak_mA sees most radio bursts.
  ina.setCurrentConversionTime(INA228_TIME_280_us);
  ina.setVoltageConversionTime(INA228_TIME_150_us);
  ina.setAveragingCount(INA228_COUNT_4);
  ina.setMode(INA228_MODE_CONT_BUS_SHUNT);
  // Latch the flags so reading DIAG_ALRT clears conversion-ready: each
  // conversion then shows up exactly once.
  ina.setAlertLatch(INA2XX_ALERT_LATCH_ENABLED);
  ina.resetAccumulators();
  return true;
}

// Sampler task: wait for each conversion, read it, add it to the stats.
static void sampler_task(void *) {
  uint32_t last_us = micros();
  for (;;) {
    if (!sampler_run) {
      vTaskDelay(pdMS_TO_TICKS(50));
      last_us = micros();
      continue;
    }
    // A conversion takes ~1.7 ms: sleep one tick, then poll the flag.
    vTaskDelay(1);
    bool ready = false;
    for (;;) {
      {
        InaLock hold;
        ready = ina.conversionReady();
      }
      if (ready || micros() - last_us > 6000) break;  // no flag: read anyway
    }
    float ma;
    {
      InaLock hold;
      ma = ina.readCurrent();
    }
    last_us = micros();
    portENTER_CRITICAL(&stats_mux);
    line_stats.add(ma);
    window_stats.add(ma);
    portEXIT_CRITICAL(&stats_mux);
    conv_count = conv_count + 1;
    if (!ready) late_count = late_count + 1;
  }
}

static void reset_counters() {
  t0_ms = line_ms = window_ms = millis();
  portENTER_CRITICAL(&stats_mux);
  line_stats.clear();
  window_stats.clear();
  portEXIT_CRITICAL(&stats_mux);
  conv_count = 0;
  late_count = 0;
  last_avg10 = last_peak10 = NAN;
  if (ina_ok) {
    InaLock hold;
    charge0_c = ina.readCharge();
    energy0_j = ina.readEnergy();
  } else {
    charge0_c = energy0_j = 0;
  }
  store_clear();
  meter_note("reset: time, mAh and mWh back to 0");
}

static void print_header() {
  Serial.println("t_s,mA,peak_mA,V,avg10_mA,peak10_mA,mAh,min_mA,mW,mWh");
}

// key=value pairs for the "# info" line and the web page's status.
String meter_info_kv() {
  char buf[256];
  snprintf(buf, sizeof(buf),
           "fw=%s,chip=%s,ina=%d,addr=0x%02X,shunt_mohm=%.1f,full_scale_A=%.2f,"
           "line_ms=%lu,lines=%d,temp_C=%.1f,conv_s=%lu,late=%lu,history=%lu,psram_kb=%lu,",
           METER_FW, ESP.getChipModel(), ina_ok ? 1 : 0, INA_ADDR,
           SHUNT_OHMS * 1000.0f, MAX_AMPS, (unsigned long)line_period_ms,
           lines_on ? 1 : 0, last_die_c, (unsigned long)last_conv_s,
           (unsigned long)last_late, (unsigned long)store_capacity(),
           (unsigned long)(ESP.getPsramSize() / 1024));
  return String(buf) + net_info();
}

static void print_info() {
  if (ina_ok) {
    InaLock hold;
    last_die_c = ina.readDieTemp();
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
      line_stats.clear();
      portEXIT_CRITICAL(&stats_mux);
      print_info();
      break;
    case 'i': print_info(); break;
    default:
      if (net_command(c)) print_info();
      break;
  }
}

void setup() {
  Serial.begin(115200);
  delay(1500);  // let the USB serial port appear
  ina_lock = xSemaphoreCreateMutex();
  Wire.begin(METER_SDA, METER_SCL, 400000);
  Serial.printf("# BuzzAir power meter %s, INA228 at 0x%02X, SDA=%d SCL=%d\n",
                METER_FW, INA_ADDR, METER_SDA, METER_SCL);
  ina_ok = ina_begin();
  if (!ina_ok) {
    Serial.println("# ERROR: no INA228 found. Check the STEMMA QT cable, "
                   "SDA/SCL pins and address.");
  }
  store_begin();
  reset_counters();
  // Priority above loop() (1), so printing never delays a reading.
  xTaskCreate(sampler_task, "ina_sampler", 4096, nullptr, 5, nullptr);
  sampler_run = ina_ok;
  net_begin();  // its own task: Wi-Fi, setup page, web console, OTA
  print_info();
  print_header();
}

void loop() {
  while (Serial.available()) handle_cmd(Serial.read());
  char c;
  while (store_take_cmd(&c)) handle_cmd(c);
  if (net_busy()) {  // firmware update coming in: readings paused
    vTaskDelay(10);
    return;
  }

  if (!ina_ok) {
    static uint32_t retry_ms = 0;
    if (millis() - retry_ms > 2000) {
      retry_ms = millis();
      ina_ok = ina_begin();
      if (ina_ok) {
        meter_note("INA228 found");
        reset_counters();
        sampler_run = true;
        print_header();
      }
    }
    return;
  }

  uint32_t now = millis();
  if (now - window_ms >= WINDOW_MS) {
    window_ms += WINDOW_MS;
    portENTER_CRITICAL(&stats_mux);
    Stats w = window_stats;
    window_stats.clear();
    uint32_t conv = conv_count, late = late_count;
    conv_count = 0;
    late_count = 0;
    portEXIT_CRITICAL(&stats_mux);
    last_avg10 = w.avg();
    last_peak10 = w.peak;
    float charge, bus_v, die;
    {
      InaLock hold;
      charge = ina.readCharge();
      bus_v = ina.readBusVoltage();
      die = ina.readDieTemp();
    }
    float mah = (charge - charge0_c) / 3.6f;
    last_die_c = die;
    last_conv_s = conv / 10;
    last_late = late;
    meter_note("10s: avg %.2f mA, peak %.1f mA, min %.1f mA, %.3f mAh, "
               "%.3f V, die %.1f C, %lu conv/s, %lu late",
               last_avg10, last_peak10, w.low, mah, bus_v, die,
               (unsigned long)(conv / 10), (unsigned long)late);
  }
  if (now - line_ms >= line_period_ms) {
    line_ms += line_period_ms;
    // More than a line behind (e.g. after setup's start-up delay): skip
    // ahead instead of printing a burst of lines with the same time.
    if (now - line_ms >= line_period_ms) line_ms = now;
    portENTER_CRITICAL(&stats_mux);
    Stats ls = line_stats;
    line_stats.clear();
    portEXIT_CRITICAL(&stats_mux);
    if (ls.n) {
      float v, charge, energy;
      {
        InaLock hold;
        v = ina.readBusVoltage();
        charge = ina.readCharge();
        energy = ina.readEnergy();
      }
      float mah = (charge - charge0_c) / 3.6f;   // C -> mAh
      // The INA228 energy register is unsigned: while the cell charges
      // (negative mA) mWh still counts up.
      float mwh = (energy - energy0_j) / 3.6f;  // J -> mWh
      float line_ma = ls.avg();
      float t_s = (now - t0_ms) / 1000.0f;
      store_add({t_s, line_ma, ls.peak, ls.low, v, mah, mwh});
      if (lines_on) {
      Serial.printf("%.2f,%.2f,%.1f,%.3f,", (now - t0_ms) / 1000.0, line_ma,
                    ls.peak, v);
      if (isnan(last_avg10)) {
        Serial.print(",,");
      } else {
        Serial.printf("%.2f,%.1f,", last_avg10, last_peak10);
      }
      Serial.printf("%.4f,%.1f,%.1f,%.4f\n", mah, ls.low, line_ma * v, mwh);
      }
    }
  }
  vTaskDelay(1);
}
