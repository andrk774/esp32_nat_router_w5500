#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
#include "cJSON.h"
#include "rb_services.h"

#define RB27_MODULES(M) M(system) M(modem) M(telegram) M(network) M(routes) M(hardware) M(update) M(access) M(rules) M(maintenance) M(health) M(radio) M(family) M(sensors)
#define RB27_DECLARE(m) void rb27_##m##_init(void); \
    void rb27_##m##_status(cJSON *out); \
    esp_err_t rb27_##m##_action(const char *op, const cJSON *in, cJSON *out);
RB27_MODULES(RB27_DECLARE)
#undef RB27_DECLARE

void rb_access_flush_notice(void);
void rb31_health_status(cJSON *out, bool service);
void rb30_resources_tick(void);
void rb30_resources_status(cJSON *root);
bool rb30_light(void);
void rb30_power_init(void);
bool rb30_ota_power_ok(void);
bool rb30_spend_blocked(void);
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
bool rb28_record_absent(const char *key);
bool rb27_load_record(const char *key, void *data, size_t size);
esp_err_t rb27_save_record(const char *key, const void *data, size_t size);
cJSON *rb27_status(bool service);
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

bool rb27_car(void);
bool rb27_dacha(void);
void rb27_dashboard(cJSON *root);
void rb27_temperature(float celsius, bool valid);
void rb27_history_checkpoint(void);
void rb29_radio_tick(uint64_t mobile_bytes, bool offline);
void rb29_radio_checkpoint(void);
void rb29_radio_reset(void);
void rb29_health_tick(void);
void rb29_health_reset(void);
void rb27_history_reset(void);
void rb27_record_notice(const char *message);
unsigned rb28_billing_day(void);
void rb28_maintenance_tick(void);
bool rb28_testing(void);
bool rb28_temporary_wifi(void);
void rb28_reset_plan(void);
void rb28_set_server(void *handle);
bool rb28_image_allowed(const uint8_t *data,size_t length);
bool rb28_update_permitted(bool plain);
bool rb28_mutation_paused(void);
bool rb28_signed_only(void);
