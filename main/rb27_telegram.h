#pragma once
#include <stdbool.h>

// These are called only by the existing HTTPS worker.
bool rb27_telegram_active(void);
bool rb27_telegram_poll(void);
