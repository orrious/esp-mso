#include "cell.hpp"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "nvs.h"
#include "peripherals.hpp"
#include <atomic>

namespace {
adc_oneshot_unit_handle_t unit;
adc_cali_handle_t calibration;
constexpr auto channel = ADC_CHANNEL_5; // GPIO6, J8 Sensor AD
constexpr auto attenuation = ADC_ATTEN_DB_6;
CellFilter filter;
std::atomic<bool> enabled{true};
esp_err_t setup() {
  adc_oneshot_unit_init_cfg_t init = {};
  init.unit_id = ADC_UNIT_1;
  auto err = adc_oneshot_new_unit(&init, &unit);
  if (err != ESP_OK)
    return err;
  adc_oneshot_chan_cfg_t config = {};
  config.atten = attenuation;
  config.bitwidth = ADC_BITWIDTH_DEFAULT;
  err = adc_oneshot_config_channel(unit, channel, &config);
  if (err != ESP_OK)
    return err;
  adc_cali_curve_fitting_config_t curve = {};
  curve.unit_id = ADC_UNIT_1;
  curve.chan = channel;
  curve.atten = attenuation;
  curve.bitwidth = ADC_BITWIDTH_DEFAULT;
  return adc_cali_create_scheme_curve_fitting(&curve, &calibration);
}
unsigned sample_mv() {
  int raw[32], mv;
  for (int &n : raw)
    if (adc_oneshot_read(unit, channel, &n) != ESP_OK)
      return 0;
  std::sort(raw, raw + 32);
  if (raw[27] - raw[4] > 150)
    return 0;
  int total = 0;
  for (int i = 4; i < 28; i++)
    total += raw[i];
  if (adc_cali_raw_to_voltage(calibration, (total + 12) / 24, &mv) != ESP_OK)
    return 0;
  // R18 200k over (R19 100k || external 1M) gives 3.2:1.
  return (mv * CONFIG_MSO_DIVIDER_MILLI + 500) / 1000;
}
} // namespace
bool battery_enabled() { return enabled.load(); }
bool set_battery_enabled(bool value) {
  nvs_handle_t store;
  if (nvs_open("panel", NVS_READWRITE, &store) != ESP_OK)
    return false;
  bool ok = nvs_set_u8(store, "battery", value) == ESP_OK &&
            nvs_commit(store) == ESP_OK;
  nvs_close(store);
  if (ok) {
    filter = {};
    enabled = value;
  }
  return ok;
}
void gauge_init(i2c_master_bus_handle_t) {
  nvs_handle_t store;
  if (nvs_open("panel", NVS_READONLY, &store) == ESP_OK) {
    uint8_t value = 1;
    if (nvs_get_u8(store, "battery", &value) == ESP_OK)
      enabled = value != 0;
    nvs_close(store);
  }
  ESP_LOGI("MSO", "Battery monitoring %s",
           battery_enabled() ? "enabled" : "disabled");
  auto err = setup();
  if (err != ESP_OK)
    ESP_LOGW("MSO", "Battery ADC unavailable: %s", esp_err_to_name(err));
  else
    ESP_LOGI("MSO", "Battery ADC ready on GPIO6");
}
Battery read_battery() {
  if (!battery_enabled() || !calibration)
    return {};
  auto b = filter.update(sample_mv());
  static unsigned ticks;
  if (++ticks == 3 || ticks % 60 == 0)
    ESP_LOGI("MSO", "Battery %u mV, estimate %u%% (0 mV = unavailable)", b.mv,
             b.percent);
  return b;
}
