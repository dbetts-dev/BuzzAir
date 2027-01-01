#pragma once
// Just enough Arduino for src/hive_bridge/judge.cpp to run on a computer.
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>

using String = std::string;
using SemaphoreHandle_t = int;
constexpr int portMAX_DELAY = 0;
inline SemaphoreHandle_t xSemaphoreCreateMutex() { return 0; }
inline void xSemaphoreTake(SemaphoreHandle_t, int) {}
inline void xSemaphoreGive(SemaphoreHandle_t) {}
inline uint32_t millis() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
