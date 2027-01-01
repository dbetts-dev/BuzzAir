// The Bridge's judge on stdin/stdout, for parity_test.mjs. One command per
// line, {"cmd", "body"}; answers with its events, then {"state"}.
#include <ArduinoJson.h>

#include <iostream>

#include "judge.h"

static void line(JsonDocument &d) {
  serializeJson(d, std::cout);
  std::cout << std::endl;
}

int main() {
  judge_begin(line);
  for (std::string text; std::getline(std::cin, text);) {
    JsonDocument in, out;
    deserializeJson(in, text);
    judge_command(in["cmd"] | "", in["body"]);
    judge_state(out["state"].to<JsonObject>());
    line(out);
  }
}
