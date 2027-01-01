#pragma once
#include <ArduinoJson.h>
void hive_send(const char*); bool hive_heard(uint32_t within_ms=6000); bool hive_updating();
constexpr unsigned char HOST_MODE_PARTY = 0, HOST_MODE_PODIUM = 1, HOST_MODE_REMOTE = 2, HOST_MODE_IDLE = 3;
inline void hive_set_mode(unsigned char) {}
