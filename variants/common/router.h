#pragma once
#include "esp_netif.h"

// A missing or invalid profile leaves Wi-Fi and Ethernet stopped.
bool router_prepare(bool wifi_wan);
void router_start(esp_netif_t *wan, ip_event_t got_ip, ip_event_t lost_ip);
void router_link_down(void);
