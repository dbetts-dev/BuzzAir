// Over-the-air updates for the power meter (fw 2.1). Off unless turned on.
// See meter_ota.cpp and docs/power-meter.md, "Updates over Wi-Fi".
#pragma once
#include <Arduino.h>

void meter_ota_setup();            // after Serial is up; joins Wi-Fi if OTA is on
void meter_ota_loop();             // from loop()
bool meter_ota_command(int c);     // 'O', 'o', 'W': true if handled
String meter_ota_info();           // "wifi=...,ota=..." for the info line
bool meter_ota_busy();             // an update is being received
