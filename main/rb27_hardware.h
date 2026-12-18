#pragma once
#include <stdbool.h>
#include "esp_err.h"
#include "rb27_hardware_pins.h"

bool rb27_modem_power_available(void);
esp_err_t rb27_modem_power(bool on);

#if CONFIG_ROUTER_UNIVERSAL
#include <stdint.h>
bool rb27_event_rgb(bool traffic, uint8_t color[3]);
#endif
