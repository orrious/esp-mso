#pragma once
#include "battery.hpp"
#include "driver/i2c_master.h"
#include "scope.hpp"

void display_init(i2c_master_bus_handle_t bus);
void display(const char *status, const char *password, const Frame *, Battery);
void gauge_init(i2c_master_bus_handle_t bus);
Battery read_battery();
#ifdef CONFIG_MSO_WAVESHARE
bool battery_enabled();
bool set_battery_enabled(bool enabled);
#else
inline bool battery_enabled() { return true; }
#endif
