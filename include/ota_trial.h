#pragma once

#include <stdbool.h>

// Call once at the start of app_main, before NVS or any driver setup.
void ota_trial_begin(void);

// Call after local services start. On a trial boot only, allow 15 seconds
// for startup faults before checking the AP and accepting the image.
void ota_trial_ready(bool healthy);

// Suspend the optional WAN reconnect watchdog while validating a new app.
bool ota_trial_pending(void);

// Check before opening an OTA writer. Never overwrite a trial's fallback.
bool ota_trial_update_allowed(void);

// Static strings, safe for the console and web server to read during startup.
const char *ota_trial_status(void);

#if CONFIG_ROUTER_UNIVERSAL
#include "esp_err.h"
struct httpd_req;
// The HTTP caller must first check password, authentication, CSRF and reboot timer.
esp_err_t rb27_update_upload(struct httpd_req *req);
bool rb27_update_busy(void);
void rb27_update_forget_key(void); // Physical factory reset only.
#endif
