#include "battery.hpp"
#include "cell.hpp"
#include <cassert>
#include <cstring>

int main() {
  // Big-endian VCELL = 50560 * 78.125 uV = 3.950 V.
  uint8_t cell[] = {0xc5, 0x80}, soc[] = {81, 128};
  char text[24];
  Battery::decode(cell, soc).format(text);
  assert(!strcmp(text, "3.950 V  82%"));
  uint8_t zero[] = {0, 0}, full[] = {101, 0}, bad[] = {255, 255};
  assert(Battery::decode(cell, zero).percent == 0);
  assert(Battery::decode(cell, full).percent == 100);
  assert(!Battery::decode(cell, bad).mv);
  assert(!Battery::decode(bad, full).mv);
  Battery::decode(zero, soc).format(text);
  assert(!strcmp(text, "--.--- V  --%"));
  CellFilter filter;
  assert(!filter.update(3850).mv);
  assert(!filter.update(3850).mv);
  assert(filter.update(3850).percent == 50);
  assert(filter.update(3950).mv == 3875);
  assert(!filter.update(0).mv);
  assert(!filter.update(4000).mv);
  assert(!estimate_cell(4351).mv);
  assert(estimate_cell(4200).percent == 100);
  for (unsigned i = 2501; i <= 4350; i++)
    assert(estimate_cell(i).percent >= estimate_cell(i - 1).percent);
  puts("Battery tests passed");
}
