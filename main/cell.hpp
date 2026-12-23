#pragma once
#include "battery.hpp"

// Approximate resting voltage curve for a conventional 4.2 V Li-ion cell.
// Terminal voltage under load or during charging is not a fuel counter.
inline Battery estimate_cell(unsigned mv) {
  if (mv < 2500 || mv > 4350)
    return {};
  constexpr Battery points[] = {{2500, 0},  {3200, 0},  {3500, 5},  {3600, 10},
                                {3700, 20}, {3750, 30}, {3800, 40}, {3850, 50},
                                {3900, 60}, {3950, 70}, {4020, 80}, {4100, 90},
                                {4200, 100}};
  auto lo = points[0];
  for (auto hi : points) {
    if (hi.mv > mv) {
      unsigned span = hi.mv - lo.mv;
      return {mv,
              lo.percent +
                  ((mv - lo.mv) * (hi.percent - lo.percent) + span / 2) / span};
    }
    lo = hi;
  }
  return {mv, 100};
}

struct CellFilter {
  unsigned filtered = 0, good = 0;
  Battery update(unsigned mv) {
    if (!estimate_cell(mv).mv) {
      filtered = good = 0;
      return {};
    }
    filtered = good ? (filtered * 3 + mv + 2) / 4 : mv;
    if (good < 3)
      ++good;
    return good == 3 ? estimate_cell(filtered) : Battery{};
  }
};
