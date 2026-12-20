#pragma once
#include "esp_wifi.h"
#include "wireguard_awg.h"
const wg_awg_config_t *rb27_routes_awg(void);

// Load the VPN selection before caching the subnet, and before starting lwIP.
void rb27_routes_load(void);
bool rb27_routes_travel(void);
void rb27_routes_reconnect(wifi_ap_record_t *connected);
void rb30_pin_original(wifi_config_t *cfg);
bool rb27_vpn_paused(void);
esp_err_t rb27_toggle_vpn(void);

struct netif;
struct netif *rb27_vpn_netif(void);
