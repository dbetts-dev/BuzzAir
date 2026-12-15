#pragma once
#include <ArduinoJson.h>
void hive_send(const char*); bool hive_heard(uint32_t within_ms=6000); bool hive_updating();
