#pragma once

// The buzzer judge: a port of Brian's judgeController.ts (game-show,
// server/src/shared/buzzer). One window at a time: WAITING -> ARMED ->
// LOCKED. Keep the two in step; tools/judge_relay/parity_test.mjs
// compares them. Safe to call from more than one task.
#include <ArduinoJson.h>

// `emit` gets every judge event as {type, payload}.
void judge_begin(void (*emit)(JsonDocument &event));
void judge_buzz(const char *controller_id);
// open-window, arm-window, close-window, reset, arm, simulate. False if
// the command isn't one of the judge's.
bool judge_command(const char *cmd, JsonVariantConst body);
bool judge_window_open();
void judge_state(JsonObject out);  // windowId, windowState
