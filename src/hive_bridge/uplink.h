#pragma once

// The bridge's link to the game server (the Pi's old job): it dials out
// over WebSocket, sends every short Hive line as a message, and hands
// each message from the server to the Hive. Protocol: docs/hive-bridge.md.
#include <ArduinoJson.h>

// `to_hive` is called, from the uplink task, with each server message.
// `on_up` is called, from the same task, each time the link comes up.
void uplink_begin(void (*to_hive)(const char *line), void (*on_up)());
bool uplink_up();
// Queues a Hive line for the server. Dropped (and counted) if the link is
// down or full: a late press is worse than a missing one.
void uplink_send(const char *line);
// Settings: url is ws://host[:port]/path or wss://...; "off" clears it.
// verify=false skips the certificate check (bench only).
bool uplink_set(const char *url, const char *token, bool verify);
void uplink_report(JsonDocument &d);
