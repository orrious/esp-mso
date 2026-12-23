#include "scope.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
struct Fake : Link {
  int64_t now = 0;
  int state = 6;
  bool cancel = false, shortRead = false;
  std::vector<std::string> log;
  int64_t ms() override { return now; }
  bool changed() override { return cancel; }
  void sleep(int n) override { now += n; }
  bool exchange(const uint8_t *buf, int len, uint8_t *reply, int n) override {
    log.emplace_back((const char *)buf, len);
    if (n == 1) {
      assert(log.back() == "@LDS~B@~");
      *reply = state;
    } else if (n) {
      assert(n == 3072 && log.back() == "@LDS~A@~");
      memset(reply, 0, n);
      return !shortRead;
    }
    if (log.back() == "@LDS~.X.P~")
      state = 6;
    return true;
  }
};
int main() {
  Calibration c;
  assert(calibrate("4300000012345678901", c) && c.zero == 343 &&
         fabs(c.step - .0043) < 1e-8);
  assert(!calibrate("430000001234567890x", c));
  assert(calibrate("4312334512345678901", c) && c.zero == 345);
  Frame f{};
  for (int adc = 0; adc < 1024; adc++)
    for (int d = 0; d < 256; d++) {
      f.raw[0] = 64 | (adc & 63);
      f.raw[1] = 64 | (adc >> 6) | ((d & 3) << 4);
      f.raw[2] = 64 | (d >> 2);
      assert(f.count(0) == 512 - adc && f.logic(0) == d);
    }
  {
    Fake transport;
    Scope unit{transport, c};
    Frame record{};
    auto &cfg = record.settings;
    cfg.output = Bnc;
    cfg.mv = 1500;
    cfg.automatic = 0;
    assert(unit.capture(record) == OK && unit.bncActive && !record.forced);
    transport.log.clear();
    cfg.falling = 1;
    cfg.rate = 15;
    transport.state = 4;
    assert(unit.capture(record) == TIMEOUT && unit.bncActive);
    assert(unit.slowBit == 32);
    transport.state = 6;
    cfg.mv = 1200;
    assert(unit.capture(record) == OK && !record.forced);
    for (auto &packet : transport.log)
      assert(packet.size() < 100);
    transport.cancel = true;
    assert(unit.capture(record) == CANCEL && unit.bncActive);
    assert(unit.set_bnc(false) && !unit.bncActive);
    uint8_t off[46];
    auto length = encode({{15, 33}, {8, 0}, {13, 0}, {9, 0}, {15, 32}}, off);
    assert(transport.log[transport.log.size() - 2] ==
           std::string((char *)off, length));
  }
  Fake l;
  Scope scope{l, c};
  assert(scope.reset() && l.now >= 1250);
  for (int i = 0; i < 20; i++) {
    f.settings.rate = i;
    assert(scope.capture(f) == OK && !f.forced);
    assert(l.log[l.log.size() - 3] == "@LDS~.Q.R.P~");
  }
  f.settings.rate = 10;
  l.state = 4;
  assert(scope.capture(f) == OK && f.forced);
  l.state = 4;
  f.settings.automatic = 0;
  assert(scope.capture(f) == TIMEOUT);
  l.state = 6;
  l.shortRead = true;
  assert(scope.capture(f) == IO_ERROR);
  l.cancel = true;
  assert(scope.capture(f) == CANCEL);
  l.cancel = false;
  l.state = 0xc6;
  assert(scope.status() == -1);
  f.settings.mv = 25000;
  assert(scope.capture(f) == RANGE);
  f.settings = {};
  demo(f);
  assert(f.count(500) == 0 && f.logic(32) == 2);
  puts("MSO protocol tests passed");
}
