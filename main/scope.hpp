#pragma once
#include <cstddef>
#include <cstdint>
#include <initializer_list>

enum Source { Edge, PulseGE, PulseLT, Logic, I2C, SPI };
enum Output { Passive, Bnc, D0, Pattern };
struct Settings {
  int rate = 10, probe = 10, mv = 0, falling = 0, automatic = 1;
  int source = Edge, position = 500, width = 50, family = 5, ac = 0, offset = 0,
      mode = 0;
  uint32_t word = 1, mask = 0xfffffffe;
  int output = Passive;
  bool operator==(const Settings &) const = default;
};
struct Calibration {
  float step = .0043f;
  int zero = 343, counts = 0;
  char serial[20] = {};
};
struct Frame {
  Settings settings;
  float scale = 0, shift = 0;
  char serial[20] = {};
  bool forced;
  uint8_t raw[3072];
  int count(int i) const {
    auto p = raw + i * 3;
    return 512 - ((p[0] & 63) | ((p[1] & 15) << 6));
  }
  int logic(int i) const {
    auto p = raw + i * 3;
    return ((p[1] >> 4) & 3) | ((p[2] & 63) << 2);
  }
};
struct Stimulus {
  int length = 100, loops = 24, mask = 0, clock = 10;
  bool idleTail = false, manual = false, continuous = false;
  uint8_t words[1024] = {};
};
struct Register {
  int reg, value;
};
using Command = std::initializer_list<Register>;
bool calibrate(const char *, Calibration &);
int encode(Command, uint8_t *);
int trigger(const Settings &, Calibration);
int div_us_half(int rate);
void demo(Frame &);
enum Result { OK, IO_ERROR, TIMEOUT, RANGE, CANCEL };
struct Link {
  virtual bool exchange(const uint8_t *, int, uint8_t *, int) = 0;
  virtual int64_t ms() = 0;
  virtual void sleep(int) = 0;
  virtual void progress(int) {}
  virtual void pattern_frame() {}
  virtual bool changed() = 0;
};
struct Scope {
  Link &link;
  Calibration cal;
  Settings previous{};
  bool configured = false;
  bool send(Command, uint8_t *reply = nullptr, int n = 0);
  int status();
  bool reset();
  Result capture(Frame &, const Stimulus *pattern = nullptr);
  Result acquire(Frame &);
  bool generator(const Settings &, const Stimulus *);
  bool disable(int high);
  // The USB owner changes the generator only on explicit OUT transitions.
  bool set_bnc(bool enable);
  bool bncActive = false;
  int slowBit = 0, triggerHigh = 1;
  int loaded = Passive;
};
void usb_start();
bool connect_scope(Calibration &);
void disconnect_scope();
Link &transport();
bool settings_changed();
