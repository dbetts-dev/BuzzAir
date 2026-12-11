#pragma once

// The BuzzAir Console, served by the bridge. Same page and HTTP calls as
// tools/buzzair_console.py; the Hive is whatever talks on Serial.
void console_begin(const char *fw_version);
void console_loop();
