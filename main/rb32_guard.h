#pragma once
#include <stdbool.h>
#include "esp_err.h"
#include "cJSON.h"
#include "rb31_watch.h"

void rb32_guard_init(void);
void rb32_guard_status(cJSON *health);
esp_err_t rb32_guard_save(const cJSON *in);
void rb32_guard_sample(unsigned sec,unsigned bytes); // WAN monitor, once a minute
void rb32_capture(rb31_snap_t s);     // independent observer
void rb32_usb_check(bool up);         // WAN I/O task, after a radio poll
bool rb32_power_enabled(void);
bool rb32_ap_failed(void);
void rb32_emergency(bool ap);         // stage and notify only, never wait for delivery
bool rb32_report_due(void);
void rb32_deliver(void);              // HTTPS worker only
