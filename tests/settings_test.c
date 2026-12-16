#include <assert.h>
#include <stddef.h>
#include <string.h>
#include "nvs.h"
#include "wifi_config.h"

static int opens, erases, commits, closes;
static const char *fail_key;
static char saved_name[33], saved_password[64];
int32_t eap_method, ttls_phase2, use_cert_bundle, disable_time_check;

esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *h)
{
    assert(!strcmp(ns, "esp32_nat") && mode == NVS_READWRITE);
    *h = ++opens;
    return ESP_OK;
}

esp_err_t nvs_set_str(nvs_handle_t h, const char *key, const char *value)
{
    assert(h == opens);
    if (fail_key && !strcmp(key, fail_key)) return ESP_FAIL;
    if (!strcmp(key, "ap_ssid") || !strcmp(key, "ssid")) strcpy(saved_name, value);
    if (!strcmp(key, "ap_passwd") || !strcmp(key, "passwd")) strcpy(saved_password, value);
    return ESP_OK;
}

esp_err_t nvs_set_i32(nvs_handle_t h, const char *key, int32_t value)
{
    assert(h == opens && value >= 0 && value <= 3);
    return fail_key && !strcmp(key, fail_key) ? ESP_FAIL : ESP_OK;
}

esp_err_t nvs_erase_key(nvs_handle_t h, const char *key)
{
    assert(h == opens);
    erases++;
    return fail_key && !strcmp(key, fail_key) ? ESP_FAIL : ESP_ERR_NVS_NOT_FOUND;
}

esp_err_t nvs_commit(nvs_handle_t h)
{
    assert(h == opens);
    commits++;
    return ESP_OK;
}

void nvs_close(nvs_handle_t h)
{
    assert(h == opens);
    closes++;
}

int main(void)
{
    assert(save_ap_settings("", "") == ESP_ERR_INVALID_ARG);
    assert(save_ap_settings("test", "short") == ESP_ERR_INVALID_ARG);
    assert(save_ap_settings("0123456789abcdef0123456789abcdefX", "") == ESP_ERR_INVALID_ARG);
    assert(opens == 0);

    char name[] = "WiFi%2B+%2520";
    char password[] = "Example%2B%252B";
    preprocess_string(name);
    preprocess_string(password);
    assert(save_ap_settings(name, password) == ESP_OK);
    assert(!strcmp(saved_name, "WiFi+ %20") && !strcmp(saved_password, "Example+%2B"));
    assert(save_ap_settings("AP", "") == ESP_OK && !saved_password[0]);
    assert(save_uplink_ipv4("", "", "") == ESP_OK && erases == 3);
    int before = commits;
    fail_key = "subnet_mask";
    assert(save_uplink_ipv4("", "", "") == ESP_FAIL && commits == before);
    fail_key = NULL;
#if CONFIG_USB_MODEM_UPLINK
    assert(save_uplink_ipv4("10.0.0.2", "255.255.255.0", "10.0.0.1") == ESP_ERR_NOT_SUPPORTED);
    assert(commits == before);
#else
    assert(save_uplink_ipv4("10.0.0.2", "", "") == ESP_ERR_INVALID_ARG);
    assert(commits == before);
    assert(save_uplink_ipv4("10.0.0.2", "255.255.255.0", "10.0.0.1") == ESP_OK);
#endif
#if !CONFIG_ETH_UPLINK
    router_sta_settings_t sta = {
        .ssid = "-WiFi+", .password = password, .username = "", .identity = "", .method = 2
    };
    before = commits;
    fail_key = "ttls_phase2";
    assert(save_sta_settings(&sta) == ESP_FAIL && commits == before && eap_method == 0);
    fail_key = NULL;
    assert(save_sta_settings(&sta) == ESP_OK && eap_method == 2);
    assert(!strcmp(saved_name, "-WiFi+") && !strcmp(saved_password, "Example+%2B"));
#endif
    assert(closes == opens);
    return 0;
}
