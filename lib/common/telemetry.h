#pragma once
// AirBuzz — shared heartbeat / still-alive telemetry helpers.
// One place, all host targets (host_a, host_b, host_single).
// Controllers send HELLO every HELLO_INTERVAL_MS (5 s). A controller
// is alive if seen within STALE_AFTER_MS (15 s), stale up to
// OFFLINE_AFTER_MS (30 s), offline after that. Status is always
// computed from last_seen_ms — never a sticky "seen" flag.

#include <stdint.h>
#include "config.h"

enum class LinkStatus : uint8_t { ALIVE = 0, STALE = 1, OFFLINE = 2 };

inline const char *link_status_name(LinkStatus s) {
  switch (s) {
    case LinkStatus::ALIVE: return "alive";
    case LinkStatus::STALE: return "stale";
    default: return "offline";
  }
}

// Age in ms since last_seen_ms, with millis() wrap handled by
// unsigned arithmetic (both are uint32_t millis values).
inline uint32_t link_age_ms(uint32_t last_seen_ms, uint32_t now_ms) {
  return now_ms - last_seen_ms;
}

inline LinkStatus link_status_for_age_ms(uint32_t age_ms) {
  if (age_ms <= STALE_AFTER_MS) return LinkStatus::ALIVE;
  if (age_ms <= OFFLINE_AFTER_MS) return LinkStatus::STALE;
  return LinkStatus::OFFLINE;
}

inline LinkStatus link_status(uint32_t last_seen_ms, uint32_t now_ms) {
  return link_status_for_age_ms(link_age_ms(last_seen_ms, now_ms));
}
