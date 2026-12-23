#pragma once
#include "scope.hpp"
#include <cstring>

// Legacy desktop plugin and offline fixtures only. No firmware listener.
// MSO1 wire format. Integer fields and IEEE binary32 values are little endian.
struct LivePacket {
  uint8_t bytes[64 + 3072]{};
  void fill(const Frame &f, uint32_t sequence, bool simulated) {
    static_assert(sizeof(float) == 4 &&
                  __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__);
    const auto &s = f.settings;
    memcpy(bytes, "MSO1", 4);
    memcpy(bytes + 4, &sequence, 4);
    memcpy(bytes + 8, &f.scale, 4);
    memcpy(bytes + 12, &f.shift, 4);
    memcpy(bytes + 16, f.serial, 20);
    bytes[36] = s.rate;
    bytes[37] = s.probe;
    bytes[38] = f.forced | (simulated << 1);
    bytes[39] = s.source;
    auto put = [&](int i, int v) {
      bytes[i] = uint8_t(v);
      bytes[i + 1] = uint8_t(uint16_t(v) >> 8);
    };
    put(40, s.position);
    put(42, s.mv);
    put(44, s.offset);
    bytes[46] = s.falling;
    bytes[47] = s.automatic;
    bytes[48] = s.ac;
    bytes[49] = s.family;
    bytes[50] = s.width;
    bytes[51] = s.mode;
    memcpy(bytes + 52, &s.word, 4);
    memcpy(bytes + 56, &s.mask, 4);
    bytes[60] = s.output;
    memcpy(bytes + 64, f.raw, sizeof f.raw);
  }
};
