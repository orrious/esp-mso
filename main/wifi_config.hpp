#pragma once
#include <cstdint>
#include <cstring>
inline bool validLogin(const char *value) {
  size_t n = strnlen(value, 33);
  if (n < 8 || n > 32)
    return false;
  for (size_t i = 0; i < n; i++)
    if (value[i] < 32 || value[i] > 126)
      return false;
  return true;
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

struct WifiScan {
  struct Entry {
    char ssid[33]{};
    int rssi{};
    bool wpa3{};
  };
  Entry rows[20]{};
  int count{};
  bool busy{}, failed{};
  void add(const char *ssid, int strength, bool wpa3) {
    if (!*ssid || count >= 20)
      return;
    for (int i = 0; i < count; ++i)
      if (!strcmp(rows[i].ssid, ssid))
        return;
    auto &row = rows[count++];
    memcpy(row.ssid, ssid, strnlen(ssid, 32));
    row.rssi = strength;
    row.wpa3 = wpa3;
  }
};
