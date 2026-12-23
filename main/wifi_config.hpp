#pragma once
#include <cstdint>
#include <cstring>
// IPv4 addresses in host order. Compare the common prefix of both subnets.
inline bool overlapsAP(uint32_t address, uint32_t mask) {
  return ((address ^ 0xc0a80401U) & mask & 0xffffff00U) == 0;
}
struct WifiProfile {
  char ssid[33]{}, key[64]{};
  bool valid() const {
    if (!ssid[0] || ssid[32] || key[63] || strlen(key) < 8)
      return false;
    for (unsigned char c : key)
      if (c && (c < 32 || c > 126))
        return false;
    return true;
  }
};
// One SSID length byte, UTF-8 SSID and WPA passphrase. Zero alone forgets.
inline bool parseProfile(const char *data, size_t size, WifiProfile &out) {
  out = {};
  if (!size)
    return false;
  size_t n = (unsigned char)data[0];
  if (!n)
    return size == 1;
  if (n > 32 || size <= n + 1 || size - n - 1 > 63 ||
      memchr(data + 1, 0, size - 1))
    return false;
  memcpy(out.ssid, data + 1, n);
  memcpy(out.key, data + 1 + n, size - 1 - n);
  return out.valid();
}
