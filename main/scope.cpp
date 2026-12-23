#include "scope.hpp"
#include <cmath>
#include <cstdlib>
#include <cstring>

// Half-microsecond units preserve the fastest 500 ns/div setting.
struct Rate {
  int half_us, hi, lo, offset;
};
// F9P check: slow mode uses the full microsecond divider from 20 ms/div.
static constexpr Rate rates[] = {
    {1, 2, 5, 6},           {2, 1, 5, 6},          {4, 0, 5, 8},
    {10, 3, 3, 1},          {20, 3, 8, 1},         {40, 3, 0x12, 1},
    {100, 3, 0x30, 1},      {200, 3, 0x62, 1},     {400, 3, 0xc6, 1},
    {1000, 7, 0xf2, 1},     {2000, 15, 0xe6, 1},   {4000, 31, 0xce, 1},
    {10000, 79, 0x86, 1},   {20000, 159, 14, 1},   {40000, 3, 0xc8, 1},
    {100000, 7, 0xf4, 1},   {200000, 15, 0xe8, 1}, {400000, 31, 0xd0, 1},
    {1000000, 79, 0x88, 1}, {2000000, 159, 16, 1}};
int div_us_half(int rate) { return rates[rate].half_us; }
bool calibrate(const char *sn, Calibration &c) {
  if (strlen(sn) != 19 || sn[0] != '4' || strspn(sn, "0123456789") != 19)
    return false;
  char gain[6] = {}, zero[4] = {};
  memcpy(gain, sn, 5);
  memcpy(zero, sn + 5, 3);
  char counts[4] = {};
  memcpy(counts, sn + 8, 3);
  c.counts = atoi(counts);
  memcpy(c.serial, sn, 20);
  c.step = atoi(gain) / 1e7f;
  c.zero = atoi(zero);
  if (!c.zero)
    c.zero = 343;
  return true;
}
int encode(Command cmd, uint8_t *out) {
  if (cmd.size() > 20)
    return 0;
  memcpy(out, "@LDS~", 5);
  int n = 5;
  auto symbol = [](int v) { return v < 32 ? v + 64 : v; };
  for (auto [reg, val] : cmd) {
    if (unsigned(reg) > 15 || unsigned(val) > 255)
      return 0;
    out[n++] = symbol(reg | ((val >> 6) << 4));
    out[n++] = symbol(val & 63);
  }
  out[n++] = '~';
  return n;
}
static int offset_code(const Settings &s, const Calibration &cal,
                       float &shift) {
  shift = 0;
  if (!s.offset)
    return cal.zero;
  if (!cal.counts)
    return -1;
  double step = 3.0 * s.probe / cal.counts;
  int delta = nearbyint(s.offset / (1000 * step));
  shift = delta * step;
  return cal.zero - delta;
}
int trigger(const Settings &s, Calibration c) {
  if (unsigned(s.rate) >= 20 || (s.probe != 1 && s.probe != 10) ||
      unsigned(s.automatic) > 1 || unsigned(s.falling) > 1 || s.mv < -26000 ||
      s.mv > 26000)
    return -1;
  if (unsigned(s.source) > SPI || s.position < -32750 || s.position > 1000 ||
      unsigned(s.family) > 5 || unsigned(s.ac) > 1 || unsigned(s.mode) > 3 ||
      unsigned(s.output) > Pattern || s.width < 4 || s.width > 255 ||
      s.offset < -26000 || s.offset > 26000 ||
      (s.source >= Logic &&
       (s.mask == UINT32_MAX || (s.source == Logic && (s.mask & 255) == 255))))
    return -1;
  float shift;
  if (unsigned(offset_code(s, c, shift)) > 4095)
    return -1;
  if (s.source >= Logic)
    return 512;
  int value =
      512 - int(nearbyint((s.mv / 1000.0 + shift) / (s.probe * c.step)));
  return unsigned(value) <= 1023 ? value : -1;
}
bool Scope::send(Command cmd, uint8_t *reply, int n) {
  uint8_t out[46];
  int len = encode(cmd, out);
  if (!len || !link.exchange(out, len, reply, n))
    return false;
  if (!n)
    link.sleep(3);
  return true;
}
int Scope::status() {
  uint8_t s;
  if (!send({{2, 0}}, &s, 1) || (s & 192))
    return -1;
  s &= 7;
  return s == 1 || (s >= 3 && s <= 6) ? s : -1;
}
bool Scope::reset() {
  bncActive = false;
  slowBit = 0;
  triggerHigh = 1;
  loaded = Passive;
  configured = false;
  if (status() < 0 || !send({{15, 0}, {14, 64}, {14, 0}}))
    return false;
  link.sleep(50);
  if (!send({{14, 17}}))
    return false;
  link.sleep(1200);
  return status() >= 0;
}

// Generator data and strobe pairs must be in one packet. Keep it off the task
// stack.
static uint8_t upload[4160];
bool Scope::set_bnc(bool enable) {
  if (enable == bncActive)
    return true;
  if (!enable) {
    if (!send({{15, slowBit | 1}, {8, 0}, {13, 0}, {9, 0}, {15, slowBit}}) ||
        !send({{4, triggerHigh}}))
      return false;
    loaded = Passive;
  } else {
    Settings out;
    out.output = Bnc;
    if (!generator(out, nullptr))
      return false;
  }
  bncActive = enable;
  return true;
}
bool Scope::generator(const Settings &s, const Stimulus *pattern) {
  const bool bnc = s.output == Bnc;
  const int bank = bnc ? slowBit : 0;
  if (s.output == Pattern && !pattern)
    return false;
  if (loaded != s.output || pattern) {
    loaded = Passive;
    if (!send({{15, bank | 1}, {8, 0}, {13, 0}, {9, 0}, {15, bank}}))
      return false;
    int n = encode({{15, bank | 1},
                    {2, 0},
                    {3, 3},
                    {4, 0},
                    {5, 0},
                    {6, 255},
                    {7, 3},
                    {12, 1},
                    {8, 14},
                    {13, 0},
                    {9, 1},
                    {9, 0}},
                   upload) -
            1;
    for (int i = 0; i < 1024; i++) {
      uint8_t pair[10];
      int v = pattern ? pattern->words[i] : ((i / 50) & 1) << (bnc ? 7 : 0);
      encode({{10, v}, {11, pattern && pattern->idleTail && i >= 160 ? 0 : 1}},
             pair);
      memcpy(upload + n, pair + 5, 4);
      n += 4;
    }
    uint8_t tail[10];
    encode({{8, 12}, {15, bank}}, tail);
    memcpy(upload + n, tail + 5, 5);
    if (!link.exchange(upload, n + 5, nullptr, 0))
      return false;
    link.sleep(60);
    loaded = s.output;
  }
  // Manual GO, repeated 100-word periods at 100 kHz. Only bit 7
  // routes to OUT. The digital harness stays masked throughout.
  if (bnc)
    return send({{4, triggerHigh | 16},
                 {15, bank | 1},
                 {2, rates[10].hi},
                 {3, rates[10].lo},
                 {4, 0},
                 {5, 0},
                 {6, 1000 & 255},
                 {7, 1000 >> 8},
                 {12, 1},
                 {8, 13},
                 {13, 0},
                 {9, 1},
                 {9, 0},
                 {15, bank}});
  if (link.changed())
    return false;
  int length = pattern ? pattern->length : 100;
  auto r = rates[pattern ? pattern->clock : 10];
  // Phosphor manual GO. Keep the generator running across scope arms.
  // Pattern acquisition is restricted to fast timebases, so bank bit 5 is 0.
  if (pattern && pattern->manual)
    return send({{15, 1},
                 {2, r.hi},
                 {3, r.lo},
                 {4, 0},
                 {5, 0},
                 {6, length & 255},
                 {7, length >> 8},
                 {12, pattern->continuous ? 1 : pattern->loops},
                 {8, pattern->continuous ? 13 : 12},
                 {13, pattern->mask},
                 {9, 1},
                 {9, 0},
                 {15, 0}});
  return send({{15, 1},
               {2, r.hi},
               {3, r.lo},
               {4, 0},
               {5, 0},
               {6, length & 255},
               {7, length >> 8},
               {12, pattern ? pattern->loops : 24},
               {8, 4},
               {13, pattern ? pattern->mask : 1},
               {15, 0}});
}
bool Scope::disable(int high) {
  if (high < 0)
    return send({{15, 1}, {8, 0}, {13, 0}, {9, 0}, {15, 0}});
  return send({{15, 1}, {8, 0}, {13, 0}, {9, 0}, {15, 0}, {4, high}});
}
Result Scope::capture(Frame &f, const Stimulus *pattern) {
  const auto &s = f.settings;
  int v = trigger(s, cal);
  if (v < 0 ||
      (s.output == Pattern && (!pattern || unsigned(pattern->clock) >= 20)))
    return RANGE;
  auto r = rates[s.rate];
  memcpy(f.serial, cal.serial, sizeof f.serial);
  int code = offset_code(s, cal, f.shift);
  int pos = (abs(s.position) + r.offset) | (s.position < 0 ? 0x8000 : 0);
  int slow = r.half_us >= 40000 ? 32 : 0;
  constexpr int sourceBits[] = {0, 0x40, 0x20, 0xe0, 0xa0, 0x80};
  int high = (v >> 8) | sourceBits[s.source];
  if (s.source <= PulseLT)
    high |= s.falling << 2;
  if (s.source == Logic)
    high |= (!s.falling) << 2;
  if (!set_bnc(s.output == Bnc))
    return IO_ERROR;
  if (!configured || s != previous) {
    configured = false;
    constexpr int families[] = {0x8600, 0x8770, 0x88ff, 0x8c70, 0x8eff, 0x8fff};
    int family = families[s.family];
    if (!send({{15, slow}, {9, r.hi}, {10, r.lo}}) ||
        !send({{12, code >> 8}, {13, code & 255}, {14, 48}}) ||
        !send({{12, family >> 8}, {13, family & 255}, {14, 48}}))
      return IO_ERROR;
    if (s.source == Logic &&
        !send({{5, int(s.word & 255)}, {6, int(s.mask & 255)}}))
      return IO_ERROR;
    if (s.source >= I2C) {
      auto byte = [](uint32_t w, int i) {
        return int((w >> (24 - 8 * i)) & 255);
      };
      if (!send({{15, slow | 2},
                 {0, byte(s.word, 0)},
                 {1, byte(s.word, 1)},
                 {2, byte(s.word, 2)},
                 {3, byte(s.word, 3)},
                 {4, byte(s.mask, 0)},
                 {5, byte(s.mask, 1)},
                 {6, byte(s.mask, 2)},
                 {7, byte(s.mask, 3)},
                 {8, s.source == SPI ? s.mode : 0},
                 {15, slow}}))
        return IO_ERROR;
    }
    int width = s.source == PulseGE || s.source == PulseLT ? s.width : 3;
    if (!send({{3, v & 255},
               {4, high | (bncActive ? 16 : 0)},
               {11, width},
               {7, pos & 255},
               {8, pos >> 8},
               {15, slow}}))
      return IO_ERROR;
    triggerHigh = high;
    slowBit = slow;
    link.sleep(500);
    configured = true;
    previous = s;
  }
  if (link.changed())
    return CANCEL;
  if (!s.output || s.output == Bnc)
    return acquire(f);
  Result result = IO_ERROR;
  if (generator(s, pattern)) {
    auto started = link.ms();
    do {
      result = acquire(f);
      if (result != OK || !pattern || !pattern->manual)
        break;
      if (!pattern->continuous) {
        // Short records can finish before a long burst. Never cut it short.
        int64_t duration = (int64_t(pattern->length) * pattern->loops *
                                div_us_half(pattern->clock) +
                            199999) /
                           200000;
        while (link.ms() - started < duration && !link.changed())
          link.sleep(2);
        if (link.changed())
          result = CANCEL;
        break;
      }
      if (!link.changed())
        link.pattern_frame();
    } while (!link.changed());
  } else if (link.changed())
    result = CANCEL;
  if (result != OK || f.forced)
    loaded = Passive;
  if (!disable(-1))
    return IO_ERROR;
  return result;
}
Result Scope::acquire(Frame &f) {
  const auto &s = f.settings;
  auto r = rates[s.rate];
  int base = s.ac ? 0x10 : 0x90;
  if (link.changed())
    return CANCEL;
  if (!send({{14, base | 1}, {14, base | 2}, {14, base}}))
    return IO_ERROR;
  auto start = link.ms();
  f.scale = cal.step * s.probe;
  f.forced = false;
  int prior = 0;
  while (!link.changed()) {
    int state = status();
    if (state < 0)
      return IO_ERROR;
    if (state != prior) {
      link.progress(state);
      prior = state;
    }
    if (state == 6)
      return send({{1, 0}}, f.raw, sizeof f.raw) ? OK : IO_ERROR;
    auto elapsed = link.ms() - start;
    if (s.automatic && !f.forced && state == 4 &&
        elapsed > 150 + r.half_us * 5 / 2000) {
      if (!send({{14, base | 8}, {14, base}}))
        return IO_ERROR;
      f.forced = true;
    }
    if (elapsed >
        3000 + r.half_us * 12 / 2000 +
            (s.position < 0 ? -int64_t(s.position) * r.half_us / 200000 : 0)) {
      return send({{14, base | 1}}) ? TIMEOUT : IO_ERROR;
    }
    link.sleep(10);
  }
  return send({{14, base | 1}}) ? CANCEL : IO_ERROR;
}
void demo(Frame &f) {
  f.scale = .0043f * f.settings.probe;
  f.forced = false;
  for (int i = 0; i < 1024; i++) {
    int adc = 512 - lround(sin((i - 500) * div_us_half(f.settings.rate) *
                               300.0 * 6.283185307 / 2e8) /
                           f.scale);
    int d = i / 16;
    f.raw[3 * i] = adc & 63;
    f.raw[3 * i + 1] = (adc >> 6) | ((d & 3) << 4);
    f.raw[3 * i + 2] = d >> 2;
  }
}
