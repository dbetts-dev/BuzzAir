// The meter on Wi-Fi (fw 3.0): setup network + page, web console, OTA.
#pragma once
#include <Arduino.h>

void net_begin();               // starts the web task (after store_begin)
bool net_busy();                // a firmware update is coming in
bool net_command(int c);        // USB commands 'W', 'O', 'o', 'X'
String net_info();              // "wifi=...,..." for the info line
String meter_info_kv();         // main.cpp: the whole info line
