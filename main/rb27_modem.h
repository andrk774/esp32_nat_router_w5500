#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

bool rb27_modem_busy(void);

// WAN monitor, once per tick. Manual requests still observe safety interlocks.
bool rb27_modem_restart_due(int64_t sec, bool healthy, bool watchdog, bool manual);

// Admin-only Telegram callback. Only numeric RUB amounts leave the router.
// ESP_ERR_NOT_FINISHED means retry in 30s. Use a buffer of at least 32 bytes.
esp_err_t rb27_modem_balance(char *out, size_t size);
