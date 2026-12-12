#pragma once

// Where the Hive is. On a XIAO C3 (HIVE_BRIDGE_UART) it is wired to the
// UART. On the S3 Feather it is the board's own USB serial, with
// tools/hive_relay.py standing in for the cable; in the USB-host build
// (HIVE_BRIDGE_USB_HOST) the Hive is plugged into the board itself.
#include <Arduino.h>

// True when the Hive is on this board's USB serial. On a UART build that is
// a setting; otherwise it follows the build.
bool hive_link_usb();
Stream &hive_port();
void hive_port_begin();
