#pragma once
#include "rb29_health_core.h"
#include "rb27.h"
bool rb29_reopen_dns(void);
unsigned rb29_dns_restarts(void);
uint32_t rb29_endpoint(unsigned slot);
esp_err_t rb29_speed(unsigned slot);
enum { RB30_DOWNLOAD, RB30_UPLOAD, RB30_MTU, RB30_PORTAL };
esp_err_t rb30_wan_test(unsigned slot,unsigned test);
unsigned rb30_failback_minutes(void);
void rb29_wan_status(cJSON *out, bool service);
