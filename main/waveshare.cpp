#include "driver/gpio.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "fixture.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "network.hpp"
#include "panel.hpp"
#include "peripherals.hpp"
#include <cstring>

static_assert(CONFIG_MSO_SDA == 8 && CONFIG_MSO_SCL == 9);
// GPIO4 is GT911 INT. Never attach LEDC, including during Stop.
bool fixture_set(int value) { return value == 0; }
int fixture_code() { return 0; }
static esp_lcd_panel_handle_t lcd;
static i2c_master_dev_handle_t gt;
static uint16_t *buffers[2];
static Panel ui;
static i2c_master_dev_handle_t sd_port;
bool sd_select(bool enabled) {
  uint8_t value = enabled ? 0x0e : 0x1e;
  return sd_port && i2c_master_transmit(sd_port, &value, 1, 50) == ESP_OK;
}
static void pause_ms(int ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }
static bool read_gt(uint16_t reg, uint8_t *data, size_t len) {
  uint8_t addr[] = {uint8_t(reg >> 8), uint8_t(reg)};
  return i2c_master_transmit_receive(gt, addr, 2, data, len, 25) == ESP_OK;
}
void display_init(i2c_master_bus_handle_t bus) {
  auto add = [&](int address) {
    i2c_device_config_t d = {};
    d.device_address = address;
    d.scl_speed_hz = 100000;
    i2c_master_dev_handle_t h = nullptr;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &d, &h));
    return h;
  };
  auto mode = add(0x24), port = add(0x38);
  auto write = [](i2c_master_dev_handle_t h, uint8_t v) {
    return i2c_master_transmit(h, &v, 1, 50) == ESP_OK;
  };
  // CH422G: EXIO5 low routes native USB, EXIO4 high deselects SD.
  gpio_set_direction(GPIO_NUM_4, GPIO_MODE_OUTPUT);
  gpio_set_level(GPIO_NUM_4, 0);
  if (!write(mode, 1) || !write(port, 0x18)) {
    ESP_LOGE("MSO", "CH422G unavailable");
    gpio_set_direction(GPIO_NUM_4, GPIO_MODE_INPUT);
    return;
  }
  pause_ms(20);
  if (!write(port, 0x1a))
    ESP_LOGE("MSO", "Touch reset failed");
  pause_ms(60);
  gpio_set_direction(GPIO_NUM_4, GPIO_MODE_INPUT);
  pause_ms(60);
  for (int addr : {0x5d, 0x14}) {
    if (i2c_master_probe(bus, addr, 30) != ESP_OK)
      continue;
    gt = add(addr);
    uint8_t id[5] = {}, xy[4] = {};
    if (read_gt(0x8140, id, 4) && read_gt(0x8048, xy, 4)) {
      ESP_LOGI("MSO", "GT911 @ %02x ID %s range %dx%d", addr, (char *)id,
               xy[0] + 256 * xy[1], xy[2] + 256 * xy[3]);
      break;
    }
    i2c_master_bus_rm_device(gt);
    gt = nullptr;
  }
  if (!gt)
    ESP_LOGW("MSO", "GT911 not found");
  esp_lcd_rgb_panel_config_t c = {};
  c.clk_src = LCD_CLK_SRC_DEFAULT;
  c.timings.pclk_hz = 16000000;
  c.timings.h_res = 800;
  c.timings.v_res = 480;
  c.timings.hsync_pulse_width = c.timings.vsync_pulse_width = 4;
  c.timings.hsync_back_porch = c.timings.vsync_back_porch = 8;
  c.timings.hsync_front_porch = c.timings.vsync_front_porch = 8;
  c.timings.flags.pclk_active_neg = true;
  c.data_width = 16;
  c.num_fbs = 2;
  c.bounce_buffer_size_px = 800 * 10;
  c.flags.fb_in_psram = true;
  c.psram_trans_align = 64;
  c.hsync_gpio_num = 46;
  c.vsync_gpio_num = 3;
  c.de_gpio_num = 5;
  c.pclk_gpio_num = 7;
  c.disp_gpio_num = -1;
  const int pins[] = {14, 38, 18, 17, 10, 39, 0,  45,
                      48, 47, 21, 1,  2,  42, 41, 40};
  memcpy(c.data_gpio_nums, pins, sizeof pins);
  ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&c, &lcd));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(lcd));
  ESP_ERROR_CHECK(esp_lcd_panel_init(lcd));
  ESP_ERROR_CHECK(esp_lcd_rgb_panel_get_frame_buffer(
      lcd, 2, (void **)&buffers[0], (void **)&buffers[1]));
  if (!write(port, 0x1e))
    ESP_LOGE("MSO", "Backlight failed");
  sd_port = port;
  ESP_LOGI("MSO", "RGB 800x480 ready, USB selected");
}
bool panel_poll(View &v, Panel::Action &action) {
  static int64_t next;
  static int index = 1;
  static bool down = false;
  static unsigned seq = ~0u, rev = ~0u;
  static const char *state = nullptr, *stage = nullptr;
  if (!lcd)
    return false;
  v.touch = gt != nullptr;
  bool dirty = false;
  uint8_t p[6];
  bool ok = gt && read_gt(0x814e, p, sizeof p);
  static unsigned reads, fail;
  if (ok)
    reads++;
  else
    fail++;
  if (reads + fail == 100 || (reads + fail) % 1000 == 0)
    ESP_LOGI("MSO", "GT911 reads %u failures %u", reads, fail);
  if (ok && (p[0] & 128)) {
    uint8_t ack[] = {0x81, 0x4e, 0};
    if (i2c_master_transmit(gt, ack, 3, 25) != ESP_OK)
      return false;
    int x = p[2] + 256 * p[3], y = p[4] + 256 * p[5];
    if (!(p[0] & 15)) {
      down = false;
      ui.drag = 0;
    } else if ((p[0] & 15) == 1 && x < 800 && y < 480 && (!down || ui.drag)) {
      // Touch coordinates could reveal keyboard input.
      down = true;
      dirty = true;
      action = ui.input(v, x, y);
      if (action == Panel::ToggleBattery) {
        ui.saveError = !set_battery_enabled(!v.batteryEnabled);
        action = Panel::None;
      } else if (action == Panel::SaveLogin) {
        if (save_login(ui.draft.key)) {
          ui.clearEntry();
          ui.loginSaved = true;
          ui.page = Panel::Network;
        } else
          ui.saveError = true;
        action = Panel::None;
      } else if (action == Panel::Scan) {
        request_scan();
        read_scan(ui.scan);
        action = Panel::None;
      } else if (action == Panel::Join || action == Panel::Forget ||
                 action == Panel::UseAP || action == Panel::UseClient) {
        bool ok = action == Panel::UseAP || action == Panel::UseClient
                      ? select_client(action == Panel::UseClient)
                      : save_client(ui.draft);
        client_status(v.wifi, v.login, v.client, v.ssid);
        ui.clearEntry();
        ui.saveError = !ok;
        ui.page = ok ? Panel::Network : Panel::Networks;
        action = Panel::None;
      } else if (action != Panel::None)
        return true;
    }
  }
  auto now = esp_timer_get_time();
  static int64_t lastEntry;
  if (ui.page == Panel::Keyboard) {
    if (dirty)
      lastEntry = now;
    if (now - lastEntry >= 120000000) {
      ui.clearEntry();
      ui.page = Panel::Network;
      dirty = true;
    }
  }
  if (ui.page == Panel::Networks && ui.scan.busy) {
    read_scan(ui.scan);
    dirty |= !ui.scan.busy;
  }
  if (dirty || now >= next || seq != v.sequence || rev != v.revision ||
      state != v.state || stage != v.progress) {
    auto fb = buffers[index];
    ui.draw(v, fb);
    ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(lcd, 0, 0, 800, 480, fb));
    index ^= 1;
    next = now + 1000000;
    seq = v.sequence;
    rev = v.revision;
    state = v.state;
    stage = v.progress;
    // Allow a full scan before touching the other buffer.
    pause_ms(30);
  }
  return false;
}
