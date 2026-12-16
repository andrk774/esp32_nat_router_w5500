/* Shared console and web configuration persistence.
   Unless required by applicable law or agreed to in writing, this
   software is distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR
   CONDITIONS OF ANY KIND, either express or implied.
*/
#include "router_config.h"
#include "wifi_config.h"
#include "router_settings.h"
#if CONFIG_ROUTER_UNIVERSAL
#include "router_control.h"
#endif
#include "nvs.h"
#include <ctype.h>

/* Check if character is a valid hex digit */
static inline int is_hex_digit(char c)
{
    return (c >= '0' && c <= '9') ||
           (c >= 'A' && c <= 'F') ||
           (c >= 'a' && c <= 'f');
}

/* Convert hex digit to value (assumes valid hex digit) */
static inline uint8_t hex_digit_value(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    else
        return toupper((unsigned char)c) - 'A' + 10;
}

void preprocess_string(char* str)
{
    char *p, *q;

    for (p = q = str; *p != 0; p++)
    {
        if (*(p) == '%' && *(p + 1) != 0 && *(p + 2) != 0 &&
            is_hex_digit(*(p + 1)) && is_hex_digit(*(p + 2)))
        {
            // Valid percent-encoded hex sequence
            p++;
            uint8_t a = hex_digit_value(*p) << 4;
            p++;
            a += hex_digit_value(*p);
            *q++ = a;
        }
        else if (*(p) == '+') {
            *q++ = ' ';
        } else {
            *q++ = *p;
        }
    }
    *q = '\0';
}

// Both the web UI and console pass decoded strings. Never feed form values back
// through the console argument parser, especially when preserving a password.
esp_err_t save_ap_settings(const char *name, const char *password)
{
    size_t len = strlen(password);
    if (!name[0] || strlen(name) > 32 || (len && len < 8) || len > 63) {
        return ESP_ERR_INVALID_ARG;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open(PARAM_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_str(h, "ap_ssid", name);
    if (err == ESP_OK) err = nvs_set_str(h, "ap_passwd", password);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

#if !CONFIG_ETH_UPLINK
esp_err_t save_sta_settings(const router_sta_settings_t *s)
{
    if (strlen(s->ssid) > 32 || (!s->username[0] && strlen(s->password) > 63) ||
        s->method < 0 || s->method > 3 || s->phase2 < 0 || s->phase2 > 3 ||
        (s->cert_bundle != 0 && s->cert_bundle != 1) ||
        (s->no_time_check != 0 && s->no_time_check != 1)) return ESP_ERR_INVALID_ARG;

    nvs_handle_t h;
    esp_err_t err = nvs_open(PARAM_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_str(h, "ssid", s->ssid);
    if (err == ESP_OK) err = nvs_set_str(h, "passwd", s->password);
    if (err == ESP_OK) err = nvs_set_str(h, "ent_username", s->username);
    if (err == ESP_OK) err = nvs_set_str(h, "ent_identity", s->identity);
    if (err == ESP_OK) err = nvs_set_i32(h, "eap_method", s->method);
    if (err == ESP_OK) err = nvs_set_i32(h, "ttls_phase2", s->phase2);
    if (err == ESP_OK) err = nvs_set_i32(h, "cert_bundle", s->cert_bundle);
    if (err == ESP_OK) err = nvs_set_i32(h, "no_time_chk", s->no_time_check);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) {
        eap_method = s->method;
        ttls_phase2 = s->phase2;
        use_cert_bundle = s->cert_bundle;
        disable_time_check = s->no_time_check;
    }
    return err;
}
#endif

esp_err_t save_uplink_ipv4(const char *ip, const char *mask, const char *gateway)
{
    bool dhcp = !*ip && !*mask && !*gateway;
#if CONFIG_ROUTER_UNIVERSAL
    if (!dhcp && router_usb_primary()) return ESP_ERR_NOT_SUPPORTED;
#elif CONFIG_USB_MODEM_UPLINK
    if (!dhcp) return ESP_ERR_NOT_SUPPORTED;
#endif
    if (!dhcp && !valid_static_ipv4(ip, mask, gateway)) return ESP_ERR_INVALID_ARG;

    nvs_handle_t h;
    esp_err_t err = nvs_open(PARAM_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    const char *keys[] = {"static_ip", "subnet_mask", "gateway_addr"};
    const char *values[] = {ip, mask, gateway};
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        if (dhcp) {
            err = nvs_erase_key(h, keys[i]);
            if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
        } else {
            err = nvs_set_str(h, keys[i], values[i]);
        }
        if (err != ESP_OK) break;
    }
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}
