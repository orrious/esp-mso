#include "panel.hpp"
#include <cassert>
#include <cstdio>
#include <set>
#include <string>

int main(int argc, char **argv) {
  static uint16_t screen[800 * 480];
  Panel p;
  View v{};
  v.state = "DEMO";
  v.key = "DEMO";
  v.touch = true;
  auto tap = [&](int x, int y) { return p.input(v, x, y); };
  auto render = [&](const char *name) {
    p.draw(v, screen);
    if (argc < 2)
      return;
    auto file = fopen((std::string(argv[1]) + name + ".ppm").c_str(), "wb");
    assert(file);
    fprintf(file, "P6\n800 480\n255\n");
    for (auto px : screen) {
      fputc(px >> 11 << 3, file);
      fputc(((px >> 5) & 63) << 2, file);
      fputc((px & 31) << 3, file);
    }
    fclose(file);
  };
  tap(45, 24);
  assert(p.page == Panel::Network);
  render("settings");
  assert(tap(125, 90) == Panel::None);
  assert(tap(380, 90) == Panel::Scan);
  tap(45, 24);
  strcpy(v.ssid, "Workbench");
  assert(tap(380, 90) == Panel::UseClient);
  v.client = true;
  strcpy(v.wifi, "http://192.168.4.23");
  strcpy(v.login, "DEMO");
  render("client");
  assert(tap(42, 255) == Panel::ToggleBattery);
  v.batteryEnabled = false;
  render("disabled");
  assert(tap(202, 255) == Panel::ToggleBattery);
  strcpy(v.login, "example1");
  tap(390, 440);
  assert(p.editingLogin && !p.reveal && !strcmp(p.draft.key, v.login));
  render("login");
  assert(tap(750, 440) == Panel::None);
  tap(710, 80);
  assert(p.reveal);
  tap(60, 25);
  assert(p.page == Panel::Network && !p.reveal && !p.draft.key[0]);
  tap(390, 440);
  for (int i = 0; i < 7; i++)
    tap(40, 225);
  assert(strlen(p.draft.key) == 7 && tap(740, 445) == Panel::None);
  for (int i = 0; i < 40; i++)
    tap(40, 225);
  assert(strlen(p.draft.key) == 32 && tap(740, 445) == Panel::SaveLogin);
  tap(60, 25);
  assert(v.client && !strcmp(v.ssid, "Workbench"));
  assert(tap(380, 90) == Panel::None);
  assert(tap(125, 90) == Panel::UseAP);
  v.client = false;
  assert(tap(630, 440) == Panel::None && p.page == Panel::Setup);
  tap(400, 440);
  tap(45, 24);
  assert(tap(615, 90) == Panel::Scan);
  p.scan.busy = true;
  assert(tap(350, 440) == Panel::None);
  p.scan.busy = false;
  for (auto ssid : {"Workbench", "Workbench", "Studio 2G", "Lab instruments",
                    "Workshop", "Office", "Garage"})
    p.scan.add(ssid, -40 - 8 * p.scan.count, p.scan.count == 1);
  assert(p.scan.count == 6);
  render("networks");
  tap(200, 435);
  assert(p.first == 5);
  tap(50, 130);
  assert(!strcmp(p.draft.ssid, "Garage"));
  tap(60, 30);
  tap(60, 430);
  tap(300, 129);
  assert(p.page == Panel::Keyboard && !strcmp(p.draft.ssid, "Workbench"));
  tap(190, 440);
  tap(40, 225);
  tap(190, 440);
  tap(120, 225);
  tap(340, 440);
  tap(50, 440);
  tap(40, 155);
  tap(50, 440);
  for (int i = 0; i < 3; i++)
    tap(i * 80 + 40, 155);
  assert(tap(730, 440) == Panel::None);
  tap(280, 155);
  assert(!strcmp(p.draft.key, "Qw !1234"));
  assert(tap(750, 440) == Panel::Join && !p.reveal);
  render("keyboard");
  tap(700, 80);
  assert(p.reveal);
  tap(500, 440);
  assert(strlen(p.draft.key) == 7);
  tap(65, 30);
  assert(!p.reveal && !p.draft.key[0]);
  tap(510, 440);
  assert(p.naming);
  for (int i = 0; i < 35; i++)
    tap(40, 225);
  assert(strlen(p.draft.ssid) == 32);
  tap(720, 445);
  assert(!p.naming);
  for (int i = 0; i < 70; i++)
    tap(40, 225);
  assert(strlen(p.draft.key) == 63);
  assert(tap(730, 30) == Panel::Halt && !p.draft.key[0]);
  p.page = Panel::Networks;
  tap(730, 440);
  assert(tap(210, 310) == Panel::None && p.page == Panel::Networks);
  tap(730, 440);
  assert(tap(600, 310) == Panel::Forget);
  std::set<char> keys;
  for (int layer = 0; layer < 3; ++layer) {
    p.page = Panel::Keyboard;
    p.clearEntry();
    if (layer == 1)
      tap(180, 440);
    if (layer == 2)
      tap(50, 440);
    for (int i = 0; i < 40; i++)
      tap(40 + 80 * (i % 10), 155 + 70 * (i / 10));
    tap(360, 440);
    for (char c : std::string(p.draft.key))
      keys.insert(c);
  }
  for (int c = 32; c < 127; c++)
    assert(keys.count(c));
  puts("Touch Wi-Fi tests passed");
}
