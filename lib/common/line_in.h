#pragma once
// BuzzAirHive — JSON lines arriving on a wire: USB, or the UART from a
// Hive Bridge (fw 1.9.23). Host test: tests/line_in_test.cpp.
//
// At most READ_BYTES_PER_PASS per call, then the radio gets its turn.
// Reading until the wire was empty let one that never goes quiet hold up
// the beacons, and controllers restart after DEAF_RESTART_MS without one.
// Seen Jan 1: a flash read of the Bridge over USB also comes out on its
// wire to the Hive, as a steady stream. What is left
// stays in the 4 KB receive buffer for the next pass.
//
// Every real line is one JSON object with no control bytes. Anything
// else is counted in `junk` and ignored up to the next newline.

#include <stddef.h>
#include <stdint.h>

inline constexpr size_t READ_BYTES_PER_PASS = 512;
inline constexpr size_t LINE_IN_MAX = 2048;

template <typename Str>
struct LineIn {
  Str line;
  bool skip = false;
  uint32_t junk = 0;

  template <typename OnLine>
  void feed(char c, OnLine on_line) {
    const uint8_t u = (uint8_t)c;
    if (c == '\n') {
      if (line.length() > 0) on_line(line);
      line = "";
      skip = false;
    } else if (c == '\r') {
      // part of a CRLF
    } else if (skip) {
      junk++;
    } else if (line.length() == 0 && u <= ' ') {
      junk++;  // a board that restarts can send a stray 0 before a line
    } else if ((line.length() == 0 && c != '{') || (u < ' ' && c != '\t') ||
               line.length() >= LINE_IN_MAX) {
      junk += line.length() + 1;
      line = "";
      skip = true;
    } else {
      line += c;
    }
  }

  // Input: available() and readBytes(uint8_t *, size_t), as Arduino's Stream.
  template <typename Input, typename OnLine>
  void read(Input &in, OnLine on_line) {
    uint8_t buf[128];
    size_t left = READ_BYTES_PER_PASS;
    while (left) {
      const int waiting = in.available();
      if (waiting <= 0) return;
      size_t n = left < sizeof(buf) ? left : sizeof(buf);
      if ((size_t)waiting < n) n = (size_t)waiting;
      n = in.readBytes(buf, n);
      if (!n) return;
      left -= n;
      for (size_t i = 0; i < n; i++) feed((char)buf[i], on_line);
    }
  }
};
