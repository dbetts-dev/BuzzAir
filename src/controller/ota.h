#pragma once

#include <stddef.h>
#include <stdint.h>

// Controller firmware updates over ESP-NOW (packet.h, "Controller
// firmware updates"). The image arrives as numbered chunks broadcast by
// the Hive, goes into the spare app slot, is checked as a whole
// (SHA-256, chip, board marker) and installed only when the Hive says
// activate. A new image is on trial for its first minute: three crashes
// in that minute and the controller goes back to the old one.
void ota_boot_check();  // first thing in setup()

// From the ESP-NOW receive callback: copies OtaBegin / OtaData /
// OtaActivate / OtaAbort packets aside (cheap; no flash here).
void ota_on_recv(const uint8_t *data, int len);

// From loop(): does the work. idle = nothing is going on (no round, test
// or soak); battery_mv < 0 = no battery reading. my_mac = this board.
void ota_tick(bool idle, int16_t battery_mv, const uint8_t my_mac[6]);

bool ota_busy();  // a session is running: skip other heavy work
