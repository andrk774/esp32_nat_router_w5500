#include <stdatomic.h>
#include <string.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include "dhcpserver/dhcpserver.h"
#include "lwip/inet.h"
#include "lwip/netif.h"
#include "router_hooks.h"
#include "router.h"
#include "rules.h"

#define TAG "RouterBox"
#define PROFILE_PARTITION "profile"

static esp_netif_t *ap;
static esp_netif_t *uplink;
static esp_netif_ip_info_t lease;
static bool ap_ready;
static atomic_bool serving;
static uint32_t last_lan;
static uint32_t last_dns;

int router_ip4_input(struct pbuf *packet, struct netif *incoming)
{
    uint32_t local = ntohl(ip4_addr_get_u32(netif_ip4_addr(incoming)));
    if (ipv4_allowed(packet->payload, packet->len, local, incoming->napt, serving)) {
        return 0;
    }
    pbuf_free(packet);
    return 1;
}

static bool load_profile(router_profile_t *p, bool wifi_wan)
{
    const char *model = wifi_wan ? "mini" : "pro";
    nvs_handle_t handle;
    if (nvs_flash_init_partition(PROFILE_PARTITION) != ESP_OK ||
        nvs_open_from_partition(PROFILE_PARTITION, model, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }
    size_t ssid = sizeof(p->ap_ssid), key = sizeof(p->ap_key);
    size_t wan = sizeof(p->wan_ssid), pass = sizeof(p->wan_key);
    bool ok = nvs_get_str(handle, "ap_ssid", p->ap_ssid, &ssid) == ESP_OK &&
              nvs_get_str(handle, "ap_key", p->ap_key, &key) == ESP_OK;
    if (ok && wifi_wan) {
        ok = nvs_get_str(handle, "wan_ssid", p->wan_ssid, &wan) == ESP_OK &&
             nvs_get_str(handle, "wan_key", p->wan_key, &pass) == ESP_OK;
    }
    nvs_close(handle);
    return ok && profile_valid(p, wifi_wan);
}

// All link and lease transitions run on the default event loop. Keep NAPT on
// the AP even during WAN outages so forwarding never falls back to plain IP.
void router_link_down(void)
{
    lease = (esp_netif_ip_info_t){0};
    if (serving) {
        serving = false;
        ESP_ERROR_CHECK(esp_netif_dhcps_stop(ap));
        ESP_LOGW(TAG, "WAN down, DHCP paused");
    }
}

static void update_lan(void)
{
    if (!ap_ready || !lease.ip.addr) {
        return;
    }
    uint32_t gateway = lan_gateway(ntohl(lease.ip.addr), ntohl(lease.netmask.addr));
    esp_netif_dns_info_t dns;
    if (!gateway || !lease.gw.addr ||
        esp_netif_get_dns_info(uplink, ESP_NETIF_DNS_MAIN, &dns) != ESP_OK ||
        dns.ip.type != ESP_IPADDR_TYPE_V4 || !dns.ip.u_addr.ip4.addr) {
        ESP_LOGE(TAG, "WAN needs an IPv4 subnet, gateway and DNS server");
        router_link_down();
        return;
    }
    esp_netif_ip_info_t lan = {
        .ip.addr = htonl(gateway),
        .gw.addr = htonl(gateway),
        .netmask.addr = htonl(0xffffff00u),
    };
    bool changed = last_lan != lan.ip.addr || last_dns != dns.ip.u_addr.ip4.addr;
    if (serving && !changed) {
        return;
    }
    if (serving) {
        serving = false;
        ESP_ERROR_CHECK(esp_netif_dhcps_stop(ap));
    }
    ESP_ERROR_CHECK(esp_netif_set_default_netif(uplink));
    ESP_ERROR_CHECK(esp_netif_set_ip_info(ap, &lan));
    uint8_t offer = OFFER_DNS;
    ESP_ERROR_CHECK(esp_netif_dhcps_option(ap, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER,
                                          &offer, sizeof(offer)));
    ESP_ERROR_CHECK(esp_netif_set_dns_info(ap, ESP_NETIF_DNS_MAIN, &dns));
    ESP_ERROR_CHECK(esp_netif_dhcps_start(ap));
    serving = true;
    if (last_lan && changed) {
        // Have clients renew their DHCP configuration after an upstream change.
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_deauth_sta(0));
    }
    last_lan = lan.ip.addr;
    last_dns = dns.ip.u_addr.ip4.addr;
    ESP_LOGI(TAG, "LAN " IPSTR "/24, DHCP and IPv4 NAPT ready", IP2STR(&lan.ip));
}

static void on_ap_start(void *ctx, esp_event_base_t base, int32_t id, void *data)
{
    ESP_ERROR_CHECK(esp_netif_napt_enable(ap));
    ap_ready = true;
    update_lan();
}

static void on_lease(void *ctx, esp_event_base_t base, int32_t id, void *data)
{
    const ip_event_got_ip_t *event = data;
    if (event->esp_netif == uplink && esp_netif_is_netif_up(uplink)) {
        lease = event->ip_info;
        update_lan();
    }
}

static void on_lost_ip(void *ctx, esp_event_base_t base, int32_t id, void *data)
{
    router_link_down();
}

bool router_prepare(bool wifi_wan)
{
    router_profile_t profile = {0};
    if (!load_profile(&profile, wifi_wan)) {
        ESP_LOGE(TAG, "Missing or invalid %s NVS profile, router disabled", wifi_wan ? "mini" : "pro");
        return false;
    }
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(wifi_wan ? WIFI_MODE_APSTA : WIFI_MODE_AP));

    ap = esp_netif_create_default_wifi_ap();
    ESP_ERROR_CHECK(ap ? ESP_OK : ESP_ERR_NO_MEM);
    // Do not issue leases with a temporary address or DNS before WAN DHCP.
    ESP_ERROR_CHECK(esp_netif_dhcps_stop(ap));
    wifi_config_t config = {
        .ap = {
            .ssid_len = strlen(profile.ap_ssid),
            .channel = 1,
            .max_connection = CONFIG_LWIP_DHCPS_MAX_STATION_NUM,
            .authmode = WIFI_AUTH_WPA2_PSK,
            .pairwise_cipher = WIFI_CIPHER_TYPE_CCMP,
        },
    };
    memcpy(config.ap.ssid, profile.ap_ssid, config.ap.ssid_len);
    memcpy(config.ap.password, profile.ap_key, strlen(profile.ap_key));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &config));
    if (wifi_wan) {
        config = (wifi_config_t){.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK};
        memcpy(config.sta.ssid, profile.wan_ssid, strlen(profile.wan_ssid));
        memcpy(config.sta.password, profile.wan_key, strlen(profile.wan_key));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &config));
    }
    return true;
}

void router_start(esp_netif_t *wan, ip_event_t got_ip, ip_event_t lost_ip)
{
    ESP_ERROR_CHECK(wan ? ESP_OK : ESP_ERR_NO_MEM);
    uplink = wan;
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_AP_START, on_ap_start, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, got_ip, on_lease, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, lost_ip, on_lost_ip, NULL));
    ESP_ERROR_CHECK(esp_wifi_start());
}
