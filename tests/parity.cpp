// Host-only packet recorder used by parity.py.
#include "scope.hpp"
#include <cstdio>
struct Recorder : Link {
  bool exchange(const uint8_t *buf, int length, uint8_t *data,
                int count) override {
    for (int i = 0; i < length; i++)
      printf("%02x", buf[i]);
    putchar(' ');
    if (count == 1)
      *data = 6;
    return true;
  }
  void sleep(int) override {}
  bool changed() override { return false; }
  int64_t ms() override { return 0; }
};
int main() {
  Recorder r;
  Scope device{r, {}};
  if (!calibrate("4302534450012345678", device.cal))
    return 1;
  Frame f{};
  auto &s = f.settings;
  while (scanf("%d%d%d%d%d%d%d%d%d%d%d%u%u%d", &s.rate, &s.probe, &s.mv,
               &s.falling, &s.source, &s.position, &s.width, &s.family, &s.ac,
               &s.offset, &s.mode, &s.word, &s.mask, &s.output) == 14) {
    device.configured = false;
    device.loaded = Passive;
    device.slowBit = 0;
    device.triggerHigh = 1;
    if (device.capture(f) != OK || !device.set_bnc(false))
      return 2;
    putchar('\n');
  }
}
