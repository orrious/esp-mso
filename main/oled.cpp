#include "driver/i2c_master.h"
#include "esp_log.h"
#include "peripherals.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>

static i2c_master_dev_handle_t panel;
static uint8_t buffer[1025] = {0x40};
static bool write_panel(const uint8_t *bytes, size_t len) {
  if (i2c_master_transmit(panel, bytes, len, 100) == ESP_OK)
    return true;
  ESP_LOGW("oled", "I2C failed, continuing headless");
  panel = nullptr;
  return false;
}
void display_init(i2c_master_bus_handle_t bus) {
  if (i2c_master_probe(bus, CONFIG_MSO_ADDR, 50) != ESP_OK) {
    ESP_LOGW("oled", "No SSD1306, continuing headless");
    return;
  }
  i2c_device_config_t dev = {};
  dev.device_address = CONFIG_MSO_ADDR;
  dev.scl_speed_hz = 400000;
  if (i2c_master_bus_add_device(bus, &dev, &panel) != ESP_OK)
    return;
  const uint8_t init[] = {0,    0xae, 0xd5, 0x80, 0xa8, 63,   0xd3, 0,
                          0x40, 0x8d, 0x14, 0x20, 0,    0xa1, 0xc8, 0xda,
                          0x12, 0x81, 0x80, 0xd9, 0xf1, 0xdb, 0x40, 0xa4,
                          0xa6, 0x21, 0,    127,  0x22, 0,    7,    0xaf};
  write_panel(init, sizeof init);
}
static void line(int row, const char *text) {
  static constexpr char chars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.-:% igrok";
  static constexpr uint8_t glyph[][5] = {{62, 65, 65, 65, 62},
                                         {0, 66, 127, 64, 0},
                                         {98, 81, 73, 73, 70},
                                         {34, 65, 73, 73, 54},
                                         {24, 20, 18, 127, 16},
                                         {39, 69, 69, 69, 57},
                                         {62, 73, 73, 73, 50},
                                         {1, 1, 113, 9, 7},
                                         {54, 73, 73, 73, 54},
                                         {38, 73, 73, 73, 62},
                                         {126, 9, 9, 9, 126},
                                         {127, 73, 73, 73, 54},
                                         {62, 65, 65, 65, 34},
                                         {127, 65, 65, 34, 28},
                                         {127, 73, 73, 73, 65},
                                         {127, 9, 9, 9, 1},
                                         {62, 65, 73, 73, 122},
                                         {127, 8, 8, 8, 127},
                                         {0, 65, 127, 65, 0},
                                         {32, 64, 65, 63, 1},
                                         {127, 8, 20, 34, 65},
                                         {127, 64, 64, 64, 64},
                                         {127, 2, 12, 2, 127},
                                         {127, 4, 8, 16, 127},
                                         {62, 65, 65, 65, 62},
                                         {127, 9, 9, 9, 6},
                                         {62, 65, 81, 33, 94},
                                         {127, 9, 25, 41, 70},
                                         {38, 73, 73, 73, 50},
                                         {1, 1, 127, 1, 1},
                                         {63, 64, 64, 64, 63},
                                         {31, 32, 64, 32, 31},
                                         {127, 32, 24, 32, 127},
                                         {99, 20, 8, 20, 99},
                                         {3, 4, 120, 4, 3},
                                         {97, 81, 73, 69, 67},
                                         {0, 96, 96, 0, 0},
                                         {8, 8, 8, 8, 8},
                                         {0, 54, 54, 0, 0},
                                         {99, 19, 8, 100, 99},
                                         {},
                                         {0, 68, 125, 64, 0},
                                         {8, 84, 84, 84, 60},
                                         {124, 8, 4, 4, 8},
                                         {56, 68, 68, 68, 56},
                                         {127, 16, 40, 68, 0}};
  static_assert(sizeof(chars) - 1 == sizeof glyph / 5);
  for (int i = 0; text[i] && i < 21; i++) {
    auto p = strchr(chars, text[i]);
    if (p)
      memcpy(buffer + 1 + row * 128 + 6 * i, glyph[p - chars], 5);
  }
}
void display(const char *state, const char *key, const Frame *f,
             Battery battery) {
  if (!panel)
    return;
  memset(buffer + 1, 0, 1024);
  char text[32];
  char reading[24];
  battery.format(reading);
  snprintf(text, sizeof text, "BAT %s", reading);
  line(6, text);
  snprintf(text, sizeof text, f ? "%-9s 192.168.4.1" : "MSO-19  %s", state);
  line(0, text);
  snprintf(text, sizeof text, "KEY %s", key);
  line(7, text);
  if (!f) {
    line(2, "WI-FI ESP-Sigrok");
    line(4, "HTTP 192.168.4.1");
  } else {
    int low = 512, high = -511;
    for (int i = 0; i < 1024; i++) {
      low = std::min(low, f->count(i));
      high = std::max(high, f->count(i));
    }
    int span = std::max(8, high - low);
    auto y = [=](int v) { return 31 - (2 * v - high - low) * 15 / span; };
    // Preserve narrow peaks when reducing eight samples to a column.
    for (int x = 0; x < 128; x++) {
      int a = 512, b = -511;
      for (int j = 0; j < 8; j++) {
        int v = f->count(8 * x + j);
        a = std::min(a, v);
        b = std::max(b, v);
      }

      for (int i = y(b); i <= y(a); i++)
        buffer[1 + (i / 8) * 128 + x] |= 1 << (i % 8);
      if (x % 4 == 0 && low <= 0 && high >= 0)
        buffer[1 + (y(0) / 8) * 128 + x] |= 1 << (y(0) % 8);
    }
    snprintf(text, sizeof text, "%.2fV %dX ESP-Sigrok", (high - low) * f->scale,
             f->settings.probe);
    line(1, text);
  }
  write_panel(buffer, sizeof buffer);
}
