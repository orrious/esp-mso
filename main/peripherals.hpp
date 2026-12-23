#pragma once
#include "battery.hpp"
#include "driver/i2c_master.h"
#include "scope.hpp"

void display_init(i2c_master_bus_handle_t bus);
void display(const char *status, const char *password, const Frame *, Battery);
void gauge_init(i2c_master_bus_handle_t bus);
Battery read_battery();
