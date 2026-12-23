// Record hardware commands without accessing a port. Stop continuous output
// after two captures.
#include "scope.hpp"
#include <cassert>
#include <cstdio>
struct TestLink : Link {
  int64_t now = 0;
  unsigned captures = 0;
  bool exchange(const uint8_t *p, int n, uint8_t *data, int len) override {
    for (int i = 0; i < n; i++)
      printf("%02x", p[i]);
    putchar(' ');
    if (len == 1)
      *data = 6;
    return true;
  }
  void sleep(int n) override { now += n; }
  int64_t ms() override { return now; }
  void pattern_frame() override { captures++; }
  bool changed() override { return captures >= 2; }
};
int main() {
  uint8_t b[1054];
  while (fread(b, 1, sizeof b, stdin) == sizeof b) {
    Stimulus p;
    p.length = b[25] + 256 * b[26];
    p.loops = b[27];
    p.mask = b[28];
    p.clock = b[29];
    p.manual = true;
    p.continuous = b[24] == 1;
    for (int i = 0; i < 1024; i++)
      p.words[i] = b[i + 30];
    TestLink l;
    Scope device{l, {}};
    Frame f{};
    f.settings.rate = b[0];
    f.settings.output = Pattern;
    assert(device.capture(f, &p) == OK);
    assert(l.captures == (p.continuous ? 2u : 0u));
    if (!p.continuous)
      assert(l.now >=
             int64_t(p.length) * p.loops * div_us_half(p.clock) / 200000);
    putchar('\n');
  }
}
