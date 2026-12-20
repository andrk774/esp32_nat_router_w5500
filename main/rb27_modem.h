#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

// Load before USB begins, including in Mini mode. Safe for packet hooks.
void rb27_modem_policy_init(void);
extern bool rb30_slot_apn; // immutable after radio initialization
bool rb27_roaming_blocked(void);
// The link may bootstrap SNTP while client traffic waits for a clock.
// Explicit billing, data quota and roaming denials still apply.
bool rb30_spend_denied(void);
bool rb30_mobile_link_blocked(void);
bool rb27_modem_poll_due(int64_t sec);
void rb27_modem_link(bool up, int internet, int dns);
bool rb27_modem_busy(void);
struct modem27_radio;
unsigned rb31_cycle_days(void);
uint32_t rb31_cycle_anchor(void);
bool rb31_radio_remaining(const struct modem27_radio *radio, int64_t requested,
                          unsigned *slot, bool *night, uint64_t *bytes);
const char *rb29_modem_diagnosis(const struct modem27_radio *radio);
// Reserve the existing private AT queue, including the SMS cooldown.
esp_err_t rb29_modem_start(void (*operation)(void), bool sms);

// WAN monitor, once per tick. Manual requests still observe safety interlocks.
bool rb27_modem_restart_due(int64_t sec, bool healthy, bool watchdog, bool manual);

// Admin-only Telegram callback. Only numeric RUB amounts leave the router.
// ESP_ERR_NOT_FINISHED means retry in 30s. Use a buffer of at least 32 bytes.
esp_err_t rb27_modem_balance(char *out, size_t size);
