#include "ir.h"

#include <stdlib.h>
#include <string.h>

namespace ir {
namespace {

std::vector<std::string> split(const std::string &s, char sep) {
  std::vector<std::string> out;
  size_t a = 0;
  for (;;) {
    size_t b = s.find(sep, a);
    out.push_back(s.substr(a, b == std::string::npos ? std::string::npos : b - a));
    if (b == std::string::npos) break;
    a = b + 1;
  }
  return out;
}

// Protocol layouts and timings follow the Flipper Zero firmware (lib/infrared/encoder_decoder),
// as ported by Ultimate Remote (github.com/geo-tp/Ultimate-Remote, MIT).
bool parsed(const std::string &protocol, uint64_t address, uint64_t function, bool toggle, Wave &w) {
  auto &p = w.us;
  p.clear();
  w.carrier = 38000;
  w.duty = 33;
  if (protocol == "NEC" || protocol == "NECext" || protocol == "NEC42" || protocol == "NEC42ext" || protocol == "Samsung32") {
    const bool samsung = protocol == "Samsung32";
    const uint32_t mark = samsung ? 550 : 560;
    uint64_t bits = 0;
    unsigned count = 32;
    if (protocol == "NEC" || samsung)
      bits = (address & 255) | (((samsung ? address : ~address) & 255) << 8) | ((function & 255) << 16) | ((~function & 255) << 24);
    else if (protocol == "NECext")
      bits = (address & 0xFFFF) | ((function & 0xFFFF) << 16);
    else if (protocol == "NEC42") {
      count = 42;
      bits = (address & 8191) | ((~address & 8191) << 13) | ((function & 255) << 26) | ((~function & 255) << 34);
    } else {
      count = 42;
      bits = (address & 0x3FFFFFF) | (function << 26);
    }
    p = {samsung ? 4500u : 9000u, 4500u};
    for (unsigned b = 0; b < count; ++b) {
      p.push_back(mark);
      p.push_back((bits >> b) & 1 ? (samsung ? 1650u : 1690u) : mark);
    }
    p.push_back(mark);
  } else if (protocol == "SIRC" || protocol == "SIRC15" || protocol == "SIRC20") {
    w.carrier = 40000;
    const unsigned count = protocol == "SIRC" ? 12 : protocol == "SIRC15" ? 15 : 20;
    const uint64_t bits = (function & 127) | (address << 7);
    std::vector<uint32_t> frame{2400, 600};
    uint32_t len = 3000;
    for (unsigned b = 0; b < count; ++b) {
      uint32_t m = (bits >> b) & 1 ? 1200 : 600;
      frame.push_back(m);
      len += m;
      if (b + 1 < count) {
        frame.push_back(600);
        len += 600;
      }
    }
    // Sony devices want the frame three times, 45 ms apart.
    for (int r = 0; r < 3; ++r) {
      if (r) p.push_back(45000 - len);
      p.insert(p.end(), frame.begin(), frame.end());
    }
  } else if (protocol == "Kaseikyo") {
    // address packs id[25:24], vendor[23:8], genre1[7:4], genre2[3:0]; 48 bits, LSB first.
    const uint16_t vendor = (uint16_t)((address >> 8) & 0xFFFF);
    const uint8_t x = (uint8_t)(vendor ^ (vendor >> 8));
    const uint8_t vendorParity = (x ^ (x >> 4)) & 0xF;
    const uint8_t b2 = (uint8_t)((address & 0xF0) | vendorParity);
    const uint8_t b3 = (uint8_t)((address & 0x0F) | ((function & 0xF) << 4));
    const uint8_t b4 = (uint8_t)(((function >> 4) & 0x3F) | ((address >> 18) & 0xC0));
    const uint8_t bytes[6] = {(uint8_t)vendor, (uint8_t)(vendor >> 8), b2, b3, b4, (uint8_t)(b2 ^ b3 ^ b4)};
    p = {3456, 1728};
    for (uint8_t v : bytes)
      for (unsigned b = 0; b < 8; ++b) {
        p.push_back(432);
        p.push_back((v >> b) & 1 ? 1296 : 432);
      }
    p.push_back(432);
  } else if (protocol == "RCA") {
    w.carrier = 56000;  // RCA receivers are tuned to 56 kHz
    const uint32_t frame = (address & 0xF) | ((function & 0xFF) << 4) | ((~address & 0xF) << 12) | ((~function & 0xFF) << 16);
    p = {4000, 4000};
    for (unsigned b = 0; b < 24; ++b) {
      p.push_back(500);
      p.push_back((frame >> b) & 1 ? 2000 : 1000);  // LSB first, as Flipper decodes it
    }
    p.push_back(500);
  } else if (protocol == "RC5" || protocol == "RC5X" || protocol == "RC6") {
    w.carrier = 36000;
    const bool rc6 = protocol == "RC6";
    const uint32_t unit = rc6 ? 444 : 889;
    auto level = [&](bool mark, uint32_t d) {
      if (p.empty() && !mark) return;
      if (!p.empty() && (p.size() % 2 == 1) == mark)
        p.back() += d;
      else
        p.push_back(d);
    };
    auto bit = [&](bool v, unsigned len = 1) {
      level(rc6 ? v : !v, unit * len);
      level(rc6 ? !v : v, unit * len);
    };
    if (rc6) {
      level(true, 2666);
      level(false, 889);
      bit(true);
      bit(false);
      bit(false);
      bit(false);
      bit(toggle, 2);
    } else {
      bit(true);
      bit((function & 0x40) == 0);  // RC5X: the inverted 7th command bit
      bit(toggle);
    }
    for (int i = rc6 ? 7 : 4; i >= 0; --i) bit((address >> i) & 1);
    for (int i = rc6 ? 7 : 5; i >= 0; --i) bit((function >> i) & 1);
  } else {
    return false;
  }
  if (!p.empty() && p.size() % 2 == 0) p.pop_back();
  return !p.empty();
}

}  // namespace

bool encode(const std::string &signal, bool toggle, Wave &out) {
  out = Wave();
  if (signal.size() < 3) return false;
  if (signal[0] == 'P') {
    auto f = split(signal, ',');
    if (f.size() != 4) return false;
    return parsed(f[1], strtoull(f[2].c_str(), nullptr, 16), strtoull(f[3].c_str(), nullptr, 16), toggle, out);
  }
  if (signal[0] == 'R') {
    const char *s = signal.c_str() + 2;
    char *e;
    out.carrier = strtoul(s, &e, 10);
    if (*e != ',') return false;
    out.duty = (uint8_t)strtoul(e + 1, &e, 10);
    while (*e == ',') {
      uint32_t v = strtoul(e + 1, &e, 10);
      if (!v) return false;
      out.us.push_back(v);
    }
    if (out.us.size() % 2 == 0 && !out.us.empty()) out.us.pop_back();
    if (out.duty < 10 || out.duty > 60) out.duty = 33;
    return !out.us.empty() && (out.carrier == 0 || (out.carrier >= 10000 && out.carrier <= 120000));
  }
  return false;
}

std::string protocolName(const std::string &signal) {
  if (signal.compare(0, 2, "R,") == 0) return "raw";
  auto f = split(signal, ',');
  return f.size() > 1 ? f[1] : "?";
}

uint32_t duration(const Wave &w) {
  uint32_t t = 0;
  for (uint32_t v : w.us) t += v;
  return t;
}

}  // namespace ir
