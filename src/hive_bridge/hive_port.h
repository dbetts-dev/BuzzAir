#pragma once

// Where the Hive is. Normally the board's own USB serial, with
// tools/hive_relay.py standing in for the cable; in the USB-host build
// (HIVE_BRIDGE_USB_HOST) the Hive is plugged into the board itself.
#include <Arduino.h>

Stream &hive_port();
void hive_port_begin();
