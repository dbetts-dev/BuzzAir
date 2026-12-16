// BuzzAir power meter — bench tool, not part of the game.
//
// Board #17, a XIAO ESP32-C5 (env power_meter_c5), a spare S3 SuperMini
// (env power_meter_s3sm) or a XIAO C3
// (env power_meter_c3) reads an Adafruit 5832 INA228 breakout
// (15 mOhm shunt, I2C 0x40) placed in series with a controller's
// battery, and prints CSV over USB. Wiring and use: docs/power-meter.md.
//
// Output, one line every 100 ms:
//   t_s,mA,peak_mA,V,avg10_mA,peak10_mA,mAh
//     mA        average current over the last 100 ms
//     peak_mA   highest single reading in the last 100 ms
//     V         cell voltage (VBUS; needs the VBUS jumper closed)
//     avg10_mA  average over the last full 10 s window
//     peak10_mA highest reading in that window
//     mAh       charge used since start / reset, from the INA228's own
//               accumulator (it integrates every conversion, so short
//               radio bursts between our reads are still counted)
// Lines starting with '#' are comments (start banner, 10 s summaries).
//
// Serial commands: 'r' resets the time and mAh, 'q' stops / 'g'
// resumes the 100 ms lines (10 s summaries keep coming).

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_INA228.h>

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
static constexpr uint32_t LINE_MS = 100;
static constexpr uint32_t WINDOW_MS = 10000;

static Adafruit_INA228 ina;
static bool ina_ok = false;
static bool lines_on = true;

struct Stats {
  double sum = 0;
  uint32_t n = 0;
  float peak = -1e9f;
  void add(float v) {
    sum += v;
    n++;
    if (v > peak) peak = v;
  }
  float avg() const { return n ? (float)(sum / n) : 0.0f; }
  void clear() { *this = Stats(); }
};

static Stats line_stats, window_stats;
static float last_avg10 = NAN, last_peak10 = NAN;
static uint32_t t0_ms = 0, line_ms = 0, window_ms = 0;
static float charge0_c = 0;  // accumulator value at the last reset

static bool ina_begin() {
  if (!ina.begin(INA_ADDR, &Wire)) return false;
  ina.setShunt(SHUNT_OHMS, MAX_AMPS);
  ina.setADCRange(1);  // also rescales the shunt calibration
  // Shunt 280 us + bus 150 us, 4-sample average: a fresh reading
  // about every 1.7 ms, so peak_mA sees most radio bursts.
  ina.setCurrentConversionTime(INA228_TIME_280_us);
  ina.setVoltageConversionTime(INA228_TIME_150_us);
  ina.setAveragingCount(INA228_COUNT_4);
  ina.setMode(INA228_MODE_CONT_BUS_SHUNT);
  ina.resetAccumulators();
  return true;
}

static void reset_counters() {
  t0_ms = line_ms = window_ms = millis();
  line_stats.clear();
  window_stats.clear();
  last_avg10 = last_peak10 = NAN;
  charge0_c = ina_ok ? ina.readCharge() : 0;
  Serial.println("# reset: time and mAh back to 0");
}

static void print_header() {
  Serial.println("t_s,mA,peak_mA,V,avg10_mA,peak10_mA,mAh");
}

void setup() {
  Serial.begin(115200);
  delay(1500);  // let the USB serial port appear
  Wire.begin(METER_SDA, METER_SCL, 400000);
  Serial.printf("# BuzzAir power meter, INA228 at 0x%02X, SDA=%d SCL=%d\n",
                INA_ADDR, METER_SDA, METER_SCL);
  ina_ok = ina_begin();
  if (!ina_ok) {
    Serial.println("# ERROR: no INA228 found. Check the STEMMA QT cable, "
                   "SDA/SCL pins and address.");
  }
  reset_counters();
  print_header();
}

void loop() {
  while (Serial.available()) {
    switch (Serial.read()) {
      case 'r': reset_counters(); print_header(); break;
      case 'q': lines_on = false; Serial.println("# lines paused"); break;
      case 'g': lines_on = true; print_header(); break;
    }
  }

  if (!ina_ok) {
    static uint32_t retry_ms = 0;
    if (millis() - retry_ms > 2000) {
      retry_ms = millis();
      ina_ok = ina_begin();
      if (ina_ok) {
        Serial.println("# INA228 found");
        reset_counters();
        print_header();
      }
    }
    return;
  }

  // Read about every millisecond (each read is ~0.1 ms of I2C). The
  // INA228 has a new value every ~1.7 ms; repeats only weight the
  // average evenly in time, which is what we want.
  float ma = ina.readCurrent();
  line_stats.add(ma);
  window_stats.add(ma);

  uint32_t now = millis();
  if (now - window_ms >= WINDOW_MS) {
    window_ms += WINDOW_MS;
    last_avg10 = window_stats.avg();
    last_peak10 = window_stats.peak;
    window_stats.clear();
    float mah = (ina.readCharge() - charge0_c) / 3.6f;
    Serial.printf("# 10s: avg %.2f mA, peak %.1f mA, %.3f mAh, %.3f V\n",
                  last_avg10, last_peak10, mah, ina.readBusVoltage());
  }
  if (now - line_ms >= LINE_MS) {
    line_ms += LINE_MS;
    if (lines_on) {
      float v = ina.readBusVoltage();
      float mah = (ina.readCharge() - charge0_c) / 3.6f;  // C -> mAh
      Serial.printf("%.1f,%.2f,%.1f,%.3f,", (now - t0_ms) / 1000.0f,
                    line_stats.avg(), line_stats.peak, v);
      if (isnan(last_avg10)) {
        Serial.print(",,");
      } else {
        Serial.printf("%.2f,%.1f,", last_avg10, last_peak10);
      }
      Serial.printf("%.4f\n", mah);
    }
    line_stats.clear();
  }
  delayMicroseconds(800);
}
