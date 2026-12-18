#pragma once
#include <stdbool.h>

#if CONFIG_ROUTER_UNIVERSAL
// Fixed board pin or configured accessory, sensor or OLED pin.
bool rb27_hardware_pin_reserved(int gpio);
bool rb27_oled_pins_busy(int sda, int scl);
#endif
