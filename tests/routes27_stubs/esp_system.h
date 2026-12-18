#pragma once
#define ESP_RST_SW 3
static inline int esp_reset_reason(void) { return ESP_RST_SW; }
