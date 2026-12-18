#pragma once
#include "rb29_health_core.h"
#include "rb27.h"
bool rb29_reopen_dns(void);
unsigned rb29_dns_restarts(void);
uint32_t rb29_endpoint(unsigned slot);
esp_err_t rb29_speed(unsigned slot);
void rb29_wan_status(cJSON *out);
