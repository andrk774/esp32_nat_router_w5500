#pragma once
#include <stdbool.h>
#include "esp_err.h"
#include "rb27_hardware_pins.h"

bool rb27_modem_power_available(void);
esp_err_t rb27_modem_power(bool on);
