#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
typedef struct cJSON cJSON;

enum rb_state { RB_UNKNOWN, RB_OK, RB_LINK_DOWN, RB_INTERNET_DOWN, RB_DNS_DOWN };
void rb_monitor_init(void);
void rb_monitor_reset(void);
void rb_monitor_tick(int mode, int reason, uint64_t rx, uint64_t tx);
void rb_monitor_status(cJSON *root);
void rb_notice(const char *message);
bool rb_smart_enabled(void);
bool rb_internet_ready(void);
uint32_t rb_mobile_limit_mib(void);
int rb_reboot_minute(void); // -1 disabled, 0..1439
bool rb_trial_pending(void); // settings or OTA trial
esp_err_t rb_scan_request(void);
