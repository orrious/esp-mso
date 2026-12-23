#include "peripherals.hpp"

static i2c_master_dev_handle_t gauge;
static i2c_master_bus_handle_t bus;
static constexpr uint8_t address = 0x36;

void gauge_init(i2c_master_bus_handle_t shared) {
  bus = shared;
  i2c_device_config_t dev = {};
  dev.device_address = address;
  dev.scl_speed_hz = 400000;
  if (i2c_master_bus_add_device(bus, &dev, &gauge) != ESP_OK)
    gauge = nullptr;
}

Battery read_battery() {
  // An unpowered breakout cannot ACK. Probe quietly and retry next second.
  if (!gauge || i2c_master_probe(bus, address, 30) != ESP_OK)
    return {};
  auto read_word = [](uint8_t reg, uint8_t *data) {
    return i2c_master_transmit_receive(gauge, &reg, 1, data, 2, 30) == ESP_OK;
  };
  uint8_t voltage[2], soc[2];
  if (!read_word(0x02, voltage) || !read_word(0x04, soc))
    return {};
  return Battery::decode(voltage, soc);
}
