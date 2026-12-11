// IR signals as the database stores them, turned into the marks and spaces the LED sends.
// Portable: the PC simulator and tests build it too.
#pragma once
#include <stdint.h>

#include <string>
#include <vector>

namespace ir {

// One transmission: durations in microseconds, mark first (odd count: it ends with a mark).
struct Wave {
  std::vector<uint32_t> us;
  uint32_t carrier = 38000;  // Hz, 0: no carrier
  uint8_t duty = 33;         // percent
};

// A database signal: "P,<protocol>,<address hex>,<command hex>" or "R,<Hz>,<duty>,<µs>,...".
// toggle flips the toggle bit of RC5 / RC6 between presses. False if it cannot be sent.
bool encode(const std::string &signal, bool toggle, Wave &out);

// "NEC", "RC5", "raw" ...: what the signal is, for the screen.
std::string protocolName(const std::string &signal);

// How long a wave takes, in microseconds.
uint32_t duration(const Wave &w);

}  // namespace ir
