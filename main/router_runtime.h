#pragma once
#include "router_logic.h"
#include "router_control.h"
#include "esp_netif.h"
#include "dns_filter.h"

// Stored as one versioned NVS blob, so a partial form cannot change the WAN.
typedef struct {
    uint32_t version;
    uint8_t mode, backup, watchdog, wifi_open, guest, adblock;
    uint16_t guest_minutes;
    char apn[64], wifi_ssid[33], wifi_password[64];
    char guest_ssid[33], guest_password[64], tz[64];
    char domains[DNS_FILTER_DOMAINS_MAX+1];
} router_profile_t;

extern router_profile_t router_profile;
extern esp_netif_t *wifiAP, *ethNetif;
extern bool router_services_ok;
void router_load(void);
void router_wifi_configure(void);
void router_start(esp_netif_t *primary);
void router_link_change(esp_netif_t *next, uint32_t ip, uint32_t dns);
void router_wan_status(cJSON *root, bool service);
esp_err_t router_request(bool restart_modem);
