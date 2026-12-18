// Power lab (fw 1.5.0, bench only): test settings on command from the
// Hive (PKT_POWER, see packet.h PowerPacket), each for a hold time,
// then back to normal by itself. tools/power_matrix.py drives it and
// reads the AirMeter. Nothing here runs unless a PowerPacket for this
// controller's MAC arrives.
#pragma once
#include <stdint.h>

struct PowerLabHooks {
  void (*led_white)(bool on);        // full-brightness white, or dark
  void (*prepare_deep_sleep)();      // LED dark and held, before deep sleep
};

// From the ESP-NOW receive callback (Wi-Fi task): copies the packet.
void power_lab_on_recv(const uint8_t *data, int len, const uint8_t *my_mac);
// Every loop pass: applies a new setting, runs light-sleep cycles,
// reverts when the hold time is up.
void power_lab_tick(const PowerLabHooks &hooks);
// A test setting is on.
bool power_lab_active();
// The radio is off or mostly asleep on purpose: don't re-scan for the
// Hive and don't count it as lost.
bool power_lab_radio_quiet();
// POWER_LED_* while active, POWER_LED_GAME otherwise.
uint8_t power_lab_led();
// HELLO interval to use (the test's, or normal_ms).
uint32_t power_lab_hello_ms(uint32_t normal_ms);
// Skip the periodic battery and temperature reads.
bool power_lab_sensors_off();
