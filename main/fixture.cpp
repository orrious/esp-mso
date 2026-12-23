#include "fixture.hpp"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <mutex>

static std::mutex lock;
static int active;
static int64_t deadline;
static TaskHandle_t watchdog;
static void off() {
  if (active) {
    ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0);
    gpio_reset_pin(GPIO_NUM_4);
    gpio_set_pull_mode(GPIO_NUM_4, GPIO_FLOATING);
    active = 0;
  }
}
static void expire(void *) {
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(100));
    std::lock_guard guard(lock);
    if (active && esp_timer_get_time() >= deadline)
      off();
  }
}
int fixture_code() {
  std::lock_guard guard(lock);
  return active;
}
bool fixture_set(int code) {
  std::lock_guard guard(lock);
  if (!code) {
    off();
    return true;
  }
  if (CONFIG_MSO_SDA == 4 || CONFIG_MSO_SCL == 4 || code < 0 || code > 3074)
    return false;
  if (!watchdog &&
      xTaskCreate(expire, "pwm-off", 3072, nullptr, 3, &watchdog) != pdPASS)
    return false;
  // 3073 selects a 10 Hz charge/discharge cycle. 3074 holds zero duty. Code 0
  // releases the pin.
  bool rc = code == 3073;
  if (!active || (active == 3073) != rc) {
    off();
    ledc_timer_config_t t = {};
    t.speed_mode = LEDC_LOW_SPEED_MODE;
    t.timer_num = LEDC_TIMER_0;
    t.duty_resolution = rc ? LEDC_TIMER_14_BIT : LEDC_TIMER_12_BIT;
    t.freq_hz = rc ? 10 : 19531;
    t.clk_cfg = LEDC_USE_APB_CLK;
    if (ledc_timer_config(&t) != ESP_OK)
      return false;
    ledc_channel_config_t c = {};
    c.gpio_num = 4;
    c.speed_mode = t.speed_mode;
    c.channel = LEDC_CHANNEL_0;
    c.timer_sel = t.timer_num;
    if (ledc_channel_config(&c) != ESP_OK)
      return false;
  }
  active = code;
  if (ledc_set_duty_and_update(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0,
                               rc ? 8192 : (code == 3074 ? 0 : code),
                               0) != ESP_OK) {
    off();
    return false;
  }
  deadline = esp_timer_get_time() + 180000000;
  return true;
}
