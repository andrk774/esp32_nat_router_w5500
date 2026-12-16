#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct { bool up; } esp_netif_t;
typedef struct { struct { uint32_t addr; } ip; } esp_netif_ip_info_t;
typedef enum { ESP_NETIF_DHCP_STOPPED, ESP_NETIF_DHCP_STARTED } esp_netif_dhcp_status_t;
esp_netif_t *esp_netif_get_handle_from_ifkey(const char *key);
bool esp_netif_is_netif_up(esp_netif_t *ap);
esp_err_t esp_netif_get_ip_info(esp_netif_t *ap, esp_netif_ip_info_t *info);
esp_err_t esp_netif_dhcps_get_status(esp_netif_t *ap, esp_netif_dhcp_status_t *status);
