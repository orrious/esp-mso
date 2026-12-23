#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>

struct Battery {
  unsigned mv = 0, percent = 0;

  // MAX17048 VCELL is 78.125 uV per count. SOC is unsigned Q8.8 percent.
  static Battery decode(const uint8_t voltage[2], const uint8_t soc[2]) {
    unsigned cell = (voltage[0] << 8) | voltage[1];
    unsigned charge = (soc[0] << 8) | soc[1];
    if (!cell || cell == 0xffff || charge == 0xffff)
      return {};
    return {(cell * 5 + 32) / 64, std::min(100u, (charge + 128) / 256)};
  }

  void format(char (&out)[24]) const {
    if (mv)
      snprintf(out, sizeof out, "%u.%03u V  %u%%", mv / 1000, mv % 1000,
               percent);
    else
      snprintf(out, sizeof out, "--.--- V  --%%");
  }
};
