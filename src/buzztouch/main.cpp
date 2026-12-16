// BuzzTouch: a touch screen for BuzzAir on board #21 (FireBeetle 2
// ESP32-C5 + DFR0669 3.5" touch). It finds the Hive over ESP-NOW (no
// wire). Party mode runs a buzz-in game with scores, no server; remote
// mode shows the controllers and runs LED shows; podium mode shows the
// real game (Brian's server) live.
// See docs/buzztouch.md.
//
// USB serial (115200), for bring-up from a laptop:
//   orient           show the screen and touch settings
//   screen rotate    turn the picture 90 degrees (portrait and back; kept)
//   screen turn      turn the picture 180 degrees (kept)
//   screen mirror    mirror the picture left-right, on/off (kept)
//   touch turn       turn the touch 180 degrees (kept)
//   touch mirror     mirror the touch left-right, on/off (kept)
//   touch swap       swap the touch's x and y, on/off (kept)
//   touch cal        calibrate the touch: press 4 targets (also: hold 3 s anywhere)
//   orient defaults  back to the built-in screen and touch settings
//   rot N            screen rotation 0-7 (kept)
//   touch S X Y      touch: swap axes, mirror x, mirror y, each 0/1 (kept)
//   sleep N          screen sleep after N idle seconds, 0 = never (kept)
//   setup            open the setup screen (also: after a calibration)
//   echo 0|1         copy the radio lines both ways to USB
//   {...}            any JSON line (236 bytes at most) goes to the Hive
// The screen and the touch are set separately: changing one doesn't move
// the other. The same buttons are on the setup screen.
#include <Arduino.h>

#include "../controller/ota.h"
#include "game.h"
#include "hive_link.h"
#include "podium.h"
#include "ui.h"

namespace {
void on_hive(JsonDocument &d, const char *) {
  if (ui_podium()) {
    podium_on_hive(d);  // the real game, shown; the party game stays as it was
    if (!strcmp(d["buzzair"] | "", "status")) game_on_hive(d);  // the roster
  } else {
    game_on_hive(d);
  }
  ui_on_hive(d);
}

void usb_command(String &line) {
  line.trim();
  if (line.startsWith("{")) {
    hive_send(line.c_str());
  } else if (ui_orient_command(line.c_str())) {
    ui_print_orientation();
  } else if (line.startsWith("rot ")) {
    ui_set_rotation(line.substring(4).toInt());
    Serial.printf("rotation %ld\n", line.substring(4).toInt() & 7);
  } else if (line.startsWith("touch ")) {
    int s = 0, x = 0, y = 0;
    if (sscanf(line.c_str() + 6, "%d %d %d", &s, &x, &y) == 3) {
      ui_set_touch(s, x, y);
      Serial.printf("touch swap=%d mx=%d my=%d\n", s, x, y);
    }
  } else if (line.startsWith("sleep ")) {
    ui_set_sleep(line.substring(6).toInt());
    Serial.printf("screen sleep after %ld s (0 = never)\n", line.substring(6).toInt());
  } else if (line == "setup") {
    ui_open_setup();
  } else if (line.startsWith("echo ")) {
    hive_set_echo(line.substring(5).toInt());
  } else if (line.length()) {
    Serial.println(
        "commands: orient | screen rotate|turn|mirror | touch cal | touch turn|mirror|swap | orient defaults |"
        " rot N | touch S X Y | setup | echo 0|1 | {json for the Hive}");
  }
}

void usb_loop() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') {
      usb_command(line);
      line = "";
    } else if (c != '\r' && line.length() < 600) {
      line += c;
    }
  }
}
}  // namespace

void setup() {
  ota_boot_check();  // first: counts crashes of a new image, rolls back
  Serial.begin(115200);
  ui_begin();
  hive_begin(on_hive);
  game_begin();
  Serial.println("BuzzTouch " BUZZTOUCH_FW " (party mode)");
}

void loop() {
  usb_loop();
  hive_loop(game.phase != Phase::ARMED && game.phase != Phase::LOCKED);
  game_loop();
  ui_loop();
  delay(2);
}
