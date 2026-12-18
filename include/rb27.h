#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
#include "cJSON.h"
#include "rb_services.h"

#define RB27_MODULES(M) M(system) M(modem) M(telegram) M(network) M(routes) M(hardware) M(update)
#define RB27_DECLARE(m) void rb27_##m##_init(void); \
    void rb27_##m##_status(cJSON *out); \
    esp_err_t rb27_##m##_action(const char *op, const cJSON *in, cJSON *out);
RB27_MODULES(RB27_DECLARE)
#undef RB27_DECLARE

void rb27_boot(void);
void rb27_init(void);
void rb27_request_reboot(void);
void rb27_reboot(void);
void rb27_reboot_after_update(void);
void rb27_toggle_wan(void);
bool rb27_safe_mode(void);
bool rb27_restart_pending(void);
bool rb27_mobile_blocked(void);
void rb27_mobile_override(bool enabled);
void rb27_traffic(int month, uint64_t bytes);
void rb27_tick(int rssi);
bool rb27_load_record(const char *key, void *data, size_t size);
esp_err_t rb27_save_record(const char *key, const void *data, size_t size);
cJSON *rb27_status(void);
esp_err_t rb27_action(const cJSON *in, cJSON *out, bool *reboot);
void rb27_client_event(const uint8_t mac[6], bool joined);
bool rb27_mobile_only(void);
bool rb27_outbound_allowed(void);
bool rb27_dns_allowed(void);
int rb27_preference(void);
void rb27_clear_preference(void);
bool rb27_priority_enabled(void);
uint32_t rb27_background_rate(const uint8_t mac[6], bool *priority);
bool rb27_mini(void);
bool rb27_industrial(void);
bool rb27_travel(void);
