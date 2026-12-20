#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "cJSON.h"
#include "esp_err.h"
#include "rb31_watch.h"

enum { RB31_WAN, RB31_IO, RB31_DNS, RB31_HTTPS, RB31_WORKERS };
void rb31_init(void);
rb31_snap_t rb31_previous(void);
bool rb31_heartbeat(unsigned task);
void rb31_recovered(unsigned task);
void rb31_ethernet(void *driver);
void rb31_track_mac(void *mac);
void rb31_scan(const uint32_t costs[3]);
void rb31_disconnect(const uint8_t mac[6]);
void rb31_diagnostics(cJSON *health);
esp_err_t rb31_configure(const cJSON *in);
void rb31_checks(void);
esp_err_t rb31_reopen(const cJSON *in);
int rb31_dns_time(uint32_t server);
