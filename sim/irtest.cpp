// Encodes every signal of the database and reports what cannot be sent; prints a few waves.
#include <stdio.h>

#include <map>
#include <string>

#include "ir.h"

int main(int argc, char **argv) {
  // A known NEC frame: address 0x04, command 0x08 (LG TV power).
  ir::Wave w;
  ir::encode("P,NEC,4,8", false, w);
  printf("NEC 04/08: %zu durations, %u Hz, %u us:", w.us.size(), (unsigned)w.carrier, (unsigned)ir::duration(w));
  for (size_t i = 0; i < 8; i++) printf(" %u", (unsigned)w.us[i]);
  printf(" ...\n");
  // bits: 0x04 = 00100000 LSB first -> spaces 560 560 1690 560...
  if (argc < 2) return 0;  // irtest <pult folder>/remotes.dat
  const char *db = argv[1];
  FILE *f = fopen(db, "r");
  if (!f) return 1;
  static char line[65536];
  std::map<std::string, int> ok, bad;
  size_t longest = 0;
  uint32_t longestUs = 0;
  while (fgets(line, sizeof line, f)) {
    if (line[0] == '@' || line[0] == '\n') continue;
    std::string l(line);
    while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
    size_t t = l.rfind('\t');
    if (t == std::string::npos) continue;
    std::string sig = l.substr(t + 1);
    std::string p = ir::protocolName(sig);
    if (ir::encode(sig, false, w)) {
      ok[p]++;
      longest = std::max(longest, w.us.size());
      longestUs = std::max(longestUs, ir::duration(w));
    } else {
      bad[p]++;
    }
  }
  fclose(f);
  for (auto &kv : ok) printf("ok  %-10s %d\n", kv.first.c_str(), kv.second);
  for (auto &kv : bad) printf("BAD %-10s %d\n", kv.first.c_str(), kv.second);
  printf("longest wave: %zu durations, longest time %u us\n", longest, (unsigned)longestUs);
  return 0;
}
