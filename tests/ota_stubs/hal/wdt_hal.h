#pragma once
#include <stdbool.h>
#include <stdint.h>
#define RWDT_HAL_CONTEXT_DEFAULT() { 0 }
#define WDT_STAGE0 0
#define WDT_STAGE_ACTION_RESET_RTC 4
typedef struct { bool unlocked; } wdt_hal_context_t;
void wdt_hal_write_protect_disable(wdt_hal_context_t *wdt);
void wdt_hal_write_protect_enable(wdt_hal_context_t *wdt);
void wdt_hal_config_stage(wdt_hal_context_t *wdt, int stage, uint32_t ticks, int action);
void wdt_hal_enable(wdt_hal_context_t *wdt);
void wdt_hal_disable(wdt_hal_context_t *wdt);
