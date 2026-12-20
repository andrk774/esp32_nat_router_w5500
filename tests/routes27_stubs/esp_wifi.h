#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#define WIFI_IF_STA 1
#define WIFI_AUTH_WPA2_PSK 3
#define ESP_ERR_INVALID_STATE 4
#define ESP_ERR_NO_MEM 5
typedef struct { uint8_t ssid[33],bssid[6]; } wifi_ap_record_t;
typedef struct {
    struct {
        uint8_t ssid[32], password[64], bssid[6];
        bool bssid_set;
        struct { int authmode; } threshold;
        struct { bool capable; } pmf_cfg;
    } sta;
} wifi_config_t;
esp_err_t esp_wifi_connect(void);
esp_err_t esp_wifi_disconnect(void);
esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *record);
esp_err_t esp_wifi_set_config(int id, wifi_config_t *cfg);
