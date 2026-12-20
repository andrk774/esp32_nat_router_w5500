#pragma once
#include <stddef.h>
#include "rb_services.h"

/* Separate record so existing router_v1 profiles survive an OTA upgrade. */
typedef struct {
    uint32_t version, mobile_limit;
    int16_t reboot_minute;
    uint8_t smart, telegram;
    char token[121], chat[22];
    uint8_t reserved;
} rb_options_t;
_Static_assert(sizeof(rb_options_t) == 156, "rb_options layout");

void rb_online_start(const rb_options_t *options);
void rb_online_status(cJSON *root);
esp_err_t rb_check_updates(void);

bool rb_online_alerts_enabled(void);
void rb_online_wake(void);
// HTTPS worker only. A successful poll transfers ownership of *json to
// the caller (free). Oversize replies return a NULL body for resync.
bool rb_online_telegram_poll(int64_t offset, char **json, size_t *length);
bool rb_online_telegram_send(const char *json);
