#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "rb27_hardware_core.h"

enum { GNSS_RX = 15, RS_TX = 38, RS_RX = 47, RS_DE = 48, CASE_PIN = 42, LEAK_PIN = 39 };
#define SENSOR_RTU (HW_PIN(RS_RX)|HW_PIN(RS_TX)|HW_PIN(RS_DE))
#define SENSOR_GPS HW_PIN(GNSS_RX)
#define SENSOR_CASE HW_PIN(CASE_PIN)
#define SENSOR_LEAK HW_PIN(LEAK_PIN)

static inline bool sensor_fresh(int64_t stamp, int64_t now, int timeout)
{
    return stamp > 0 && now >= stamp && now - stamp <= timeout;
}

// Configured pins remain reserved even if a particular driver failed.
uint64_t rb29_sensor_pins(void);
bool rb29_accessory_busy(uint64_t mask);
