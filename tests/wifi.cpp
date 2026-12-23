#include "wifi_config.hpp"
#include <cassert>
#include <string>
int main() {
  assert(validLogin("12345678") && validLogin(std::string(32, '!').c_str()));
  assert(!validLogin("1234567") && !validLogin("1234567\n") &&
         !validLogin(std::string(33, 'x').c_str()));
  WifiProfile p;
  auto check = [&](std::string ssid, std::string pass) {
    auto data = char(ssid.size()) + ssid + pass;
    return parseProfile(data.data(), data.size(), p);
  };
  assert(check("Café", "demo only") && !strcmp(p.ssid, "Café"));
  assert(check(std::string(32, 'x'), std::string(63, ' ')));
  assert(!check(std::string(33, 'x'), "12345678"));
  assert(!check("lab", std::string(64, 'x')));
  assert(!check("lab", "1234567"));
  assert(!check("lab", "1234567\n"));
  assert(!check(std::string("a\0b", 3), "12345678"));
  assert(!check("", "12345678"));
  assert(!parseProfile("", 0, p));
  assert(parseProfile("", 1, p) && !p.ssid[0] && !p.key[0]);
}
