// g++ -std=c++17 -Wall -Ilib/common tests/line_in_test.cpp -o /tmp/line_in_test && /tmp/line_in_test
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "line_in.h"

static int fails = 0;
static void check(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  fails += !ok;
}

struct Wire {
  std::string data;
  bool endless = false;  // noise that never stops
  size_t taken = 0;
  int available() { return endless ? 4096 : (int)data.size(); }
  size_t readBytes(uint8_t *b, size_t n) {
    for (size_t i = 0; i < n; i++) b[i] = endless ? (uint8_t)rand() : (uint8_t)data[i];
    if (!endless) data.erase(0, n);
    taken += n;
    return n;
  }
};

using Lines = std::vector<std::string>;
static Lines run(LineIn<std::string> &l, Wire &w, int passes) {
  Lines out;
  while (passes--) l.read(w, [&](const std::string &s) { out.push_back(s); });
  return out;
}
static Lines all(const std::string &in) {
  LineIn<std::string> l;
  Wire w{in};
  return run(l, w, 100);
}

int main() {
  const std::string a = "{\"event\":\"RESET\"}", b = "{\"buzzair\":\"status\"}";
  check(all(a + "\n" + b + "\r\n\n") == Lines{a, b}, "lines, CRLF and empty lines");
  check(all(std::string(1, '\0') + a + "\n") == Lines{a}, "stray 0 before a line");
  check(all("ESP-ROM:esp32c3\n" + a + "\n") == Lines{a}, "boot text is skipped");
  check(all("{\"ev" + std::string("\x01\xff") + "x\n" + a + "\n") == Lines{a}, "a cut line is skipped");
  check(all("{\"t\":\"\xc3\xa9\"}\n") == Lines{"{\"t\":\"\xc3\xa9\"}"}, "UTF-8 text is kept");
  const std::string longest = "{" + std::string(LINE_IN_MAX - 1, 'x');
  check(all(longest + "\n") == Lines{longest}, "the longest line fits");
  check(all(longest + "x{\"event\":1}\n" + a + "\n") == Lines{a}, "a longer one is dropped whole");

  LineIn<std::string> l;
  Wire w{std::string(1400, 'x')};
  run(l, w, 1);
  check(w.taken == READ_BYTES_PER_PASS, "one pass stops at the limit");

  Wire noise;
  noise.endless = true;
  LineIn<std::string> n;
  run(n, noise, 2000);  // returns at all: the old reader never did
  check(noise.taken == 2000 * READ_BYTES_PER_PASS, "endless noise can't hold a pass");
  Wire after{"\n" + a + "\n"};
  Lines got = run(n, after, 1);
  check(!got.empty() && got.back() == a, "the first line after noise and a newline arrives");
  return fails ? 1 : 0;
}
