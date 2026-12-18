/* WireGuard VPN management.
 *
 * Handles VPN connection/disconnection, SNTP time sync (required for
 * WireGuard timestamps), and VPN subnet helpers for the kill switch.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "esp_log.h"
#include "esp_wireguard.h"
#include "esp_sntp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/ip_addr.h"
#include "esp_netif.h"
#include "vpn_config.h"
#include "wifi_config.h"
#include "router_config.h"
#include "portmap.h"
#if CONFIG_ROUTER_UNIVERSAL
#include <stdatomic.h>
#include "rb27_routes.h"
#endif

static const char *TAG = "vpn_mgr";

// Cached VPN subnet for kill switch (network byte order)
static uint32_t vpn_subnet_ip = 0;
static uint32_t vpn_subnet_mask = 0;

// WireGuard context (module-private)
static wireguard_config_t wg_config = ESP_WIREGUARD_CONFIG_DEFAULT();
static wireguard_ctx_t wg_ctx = {0};
static bool wg_initialized = false;

// AmneziaWG parameters; the I1-I5 strings live as long as the firmware runs
static wg_awg_config_t awg_config;

#if CONFIG_ETH_UPLINK
extern esp_netif_t* ethNetif;
#endif

static uint16_t awg_get_u16(const char *key)
{
    int value = 0;
    get_config_param_int((char *)key, &value);
    return (value < 0 || value > 65535) ? 65535 : (uint16_t)value;
}

/* Fails rather than falling back to plain WireGuard: an unmasked handshake is
 * what the user is trying to avoid. */
static esp_err_t awg_load(void)
{
    static bool loaded = false;
    char key[8];

    if (!loaded) {
        wg_awg_config_init(&awg_config);
        awg_config.jc = awg_get_u16("awg_jc");
        awg_config.jmin = awg_get_u16("awg_jmin");
        awg_config.jmax = awg_get_u16("awg_jmax");
        awg_config.s1 = awg_get_u16("awg_s1");
        awg_config.s2 = awg_get_u16("awg_s2");
        awg_config.s3 = awg_get_u16("awg_s3");
        awg_config.s4 = awg_get_u16("awg_s4");
        for (int n = 0; n < 4; n++) {
            char *text = NULL;
            snprintf(key, sizeof(key), "awg_h%d", n + 1);
            if (get_config_param_str(key, &text) == ESP_OK && text != NULL) {
                if (!wg_awg_parse_range(text, &awg_config.h[n])) {
                    ESP_LOGE(TAG, "AmneziaWG: invalid %s: %s", key, text);
                    free(text);
                    return ESP_ERR_INVALID_ARG;
                }
                free(text);
            }
        }
        for (int n = 0; n < WG_AWG_SIGNATURE_PACKETS; n++) {
            char *text = NULL;
            snprintf(key, sizeof(key), "awg_i%d", n + 1);
            if (get_config_param_str(key, &text) == ESP_OK && text != NULL) {
                awg_config.i[n] = text;
            }
        }
        loaded = true;
    }
    const char *reason = wg_awg_validate(&awg_config);
    if (reason != NULL) {
        ESP_LOGE(TAG, "AmneziaWG: %s", reason);
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

void vpn_set_subnet(uint32_t ip, uint32_t mask) {
    vpn_subnet_ip = ip;
    vpn_subnet_mask = mask;
}

IRAM_ATTR bool vpn_in_subnet(uint32_t ip) {
    if (vpn_subnet_mask == 0) return false;
    return (ip & vpn_subnet_mask) == vpn_subnet_ip;
}

#if CONFIG_ROUTER_UNIVERSAL
// The netif itself is static, but its driver data only exists while connected.
static _Atomic(struct netif *) active_vpn;
static _Atomic(esp_netif_t *) requested_wan;
static atomic_uint wan_generation;
static atomic_bool vpn_connect_pending;
struct netif *rb27_vpn_netif(void)
{
    return atomic_load(&active_vpn);
}
#endif

static esp_err_t activate_tunnel(void *arg);

static esp_err_t connect_attempt(unsigned generation)
{
#if CONFIG_ROUTER_UNIVERSAL
    esp_netif_t *wan = atomic_load(&requested_wan);
    if (!wan || rb27_vpn_paused() || atomic_load(&active_vpn)) return ESP_ERR_INVALID_STATE;
#endif
    if (!vpn_enabled) {
        ESP_LOGI(TAG, "VPN not enabled");
        return ESP_ERR_INVALID_STATE;
    }
    if (vpn_private_key == NULL || strlen(vpn_private_key) == 0 ||
        vpn_public_key == NULL || strlen(vpn_public_key) == 0 ||
        vpn_endpoint == NULL || strlen(vpn_endpoint) == 0 ||
        vpn_address == NULL || strlen(vpn_address) == 0) {
        ESP_LOGE(TAG, "VPN missing required config (privkey, pubkey, endpoint, address)");
        return ESP_ERR_INVALID_ARG;
    }

    wg_config.private_key = vpn_private_key;
    wg_config.public_key = vpn_public_key;
    wg_config.preshared_key = (vpn_preshared_key && strlen(vpn_preshared_key) > 0) ? vpn_preshared_key : NULL;
    wg_config.allowed_ip = vpn_address;
    wg_config.allowed_ip_mask = (vpn_netmask && strlen(vpn_netmask) > 0) ? vpn_netmask : "255.255.255.0";
    wg_config.endpoint = vpn_endpoint;
    wg_config.port = vpn_port;
    wg_config.persistent_keepalive = vpn_keepalive;
#if CONFIG_ROUTER_UNIVERSAL
    wg_config.netif_key = esp_netif_get_ifkey(wan);
#elif CONFIG_ETH_UPLINK
    // Works for every wired uplink: W5500/LAN8720 ("ETH_DEF") and the USB modem netifs
    wg_config.netif_key = ethNetif ? esp_netif_get_ifkey(ethNetif) : "ETH_DEF";
#endif
    wg_config.awg = NULL;
#if CONFIG_ROUTER_UNIVERSAL
    wg_config.awg = rb27_routes_awg();
#endif
    if (vpn_proto == 1 && !wg_config.awg) {
        esp_err_t awg_err = awg_load();
        if (awg_err != ESP_OK) {
            return awg_err;
        }
        wg_config.awg = &awg_config;
        ESP_LOGI(TAG, "Protocol: AmneziaWG (Jc=%u S1=%u S2=%u S3=%u S4=%u)", awg_config.jc,
                 awg_config.s1, awg_config.s2, awg_config.s3, awg_config.s4);
    }

#if CONFIG_ROUTER_UNIVERSAL
    // The sole connector owns the inactive context throughout DNS. A link
    // loss can invalidate this request without waiting for DNS to return.
    esp_err_t err = esp_wireguard_init(&wg_config, &wg_ctx);
    if (err != ESP_OK) return err;
    // DNS can lag DHCP. Retry resolution after two and five seconds on the
    // same link, and abandon the wait promptly when the WAN changes.
    for (unsigned attempt = 0; ; ++attempt) {
        if (generation != atomic_load(&wan_generation)) return ESP_ERR_INVALID_STATE;
        err = esp_wireguard_prepare_peer(&wg_ctx);
        if (err == ESP_OK) break;
        if (err != ESP_FAIL || attempt >= 2) return err;
        unsigned ticks = attempt ? 20 : 8;
        while (ticks-- && generation == atomic_load(&wan_generation))
            vTaskDelay(pdMS_TO_TICKS(250));
    }
    return esp_netif_tcpip_exec(activate_tunnel, &generation);
#else
    if (!wg_initialized) {
        esp_err_t err = esp_wireguard_init(&wg_config, &wg_ctx);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "WireGuard init failed: %s", esp_err_to_name(err));
            return err;
        }
        wg_initialized = true;
    }

    return activate_tunnel(NULL);
#endif
}

esp_err_t vpn_connect(void)
{
#if CONFIG_ROUTER_UNIVERSAL
    return connect_attempt(atomic_load(&wan_generation));
#else
    return connect_attempt(0);
#endif
}

static esp_err_t activate_tunnel(void *arg)
{
#if CONFIG_ROUTER_UNIVERSAL
    unsigned generation = *(unsigned *)arg;
    if (generation != atomic_load(&wan_generation)) return ESP_ERR_INVALID_STATE;
    esp_err_t err = esp_wireguard_connect_prepared(&wg_ctx);
    if (generation != atomic_load(&wan_generation)) err = ESP_ERR_INVALID_STATE;
    wg_initialized = err == ESP_OK;
#else
    esp_err_t err = esp_wireguard_connect(&wg_ctx);
#endif
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "WireGuard connect failed: %s", esp_err_to_name(err));
        /* Tear down whatever connect already set up (netif, UDP pcb, timer).
         * Without this, the next attempt calls netif_add() on the same static
         * netif again and trips lwIP's "netif already added" assert. */
        if (wg_ctx.netif) {
            esp_wireguard_disconnect(&wg_ctx);
        }
        // Reset so next attempt does a clean init
        wg_initialized = false;
        memset(&wg_ctx, 0, sizeof(wg_ctx));
        return err;
    }

    if (vpn_route_all) {
        err = esp_wireguard_set_default(&wg_ctx);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "WireGuard set_default failed: %s", esp_err_to_name(err));
        }
    }

    /* Match the tunnel netif MTU to the configured value so lwIP fragments
     * non-DF inner packets (plain UDP) before encryption; the outer WG packet
     * is then at most vpn_mtu + 60 (IPv4) and fits a reduced uplink path MTU.
     * PMTU/MSS cover DF and TCP traffic from AP clients. */
    // S4 is added to every outer packet, so it comes out of the inner MTU
    int32_t inner_mtu = vpn_mtu - (wg_config.awg ? wg_config.awg->s4 : 0);
    if (wg_ctx.netif) {
        wg_ctx.netif->mtu = (u16_t)inner_mtu;
    }
    ap_mss_clamp = (uint16_t)(inner_mtu - 40);
    ap_pmtu = (uint16_t)inner_mtu;
    vpn_connected = true;
#if CONFIG_ROUTER_UNIVERSAL
    atomic_store(&active_vpn, wg_ctx.netif);
#endif

    /* Cache VPN tunnel IP and activate VPN-bound port mappings */
    if (wg_ctx.netif) {
        vpn_tunnel_ip = ip_2_ip4(&wg_ctx.netif->ip_addr)->addr;
    }
    delete_portmap_tab();
    apply_portmap_tab();

    ESP_LOGI(TAG, "WireGuard VPN connected%s, MTU=%u MSS=%u PMTU=%u",
             vpn_route_all ? "" : " (split tunnel)",
             (unsigned)vpn_mtu, ap_mss_clamp, ap_pmtu);
    return ESP_OK;
}

static esp_err_t reassert_route(void *arg)
{
    /* ESP-IDF's esp_netif owns lwIP's netif_default and recomputes it from
     * route_prio on every uplink GOT_IP (initial association AND periodic DHCP
     * renewals) and on interface up/down events. esp_wireguard_set_default()
     * uses raw netif_set_default(), which esp_netif does not track, so the WG
     * tunnel silently loses the default route to the uplink and route-all
     * traffic leaks straight out the uplink. Re-assert the tunnel as default
     * whenever one of those events fires while the VPN is up in route-all mode.
     *
     * Safe to call from event-handler context: WireGuard's own encrypted
     * packets are sent via udp_sendto_if(underlying_netif) and never use the
     * default route, so this only redirects the forwarded inner traffic. */
    if (vpn_enabled && vpn_route_all && wg_initialized && wg_ctx.netif && vpn_connected) {
        esp_wireguard_set_default(&wg_ctx);
    }
    return ESP_OK;
}

void vpn_reassert_default_route(void)
{
#if CONFIG_ROUTER_UNIVERSAL
    esp_netif_tcpip_exec(reassert_route, NULL);
#else
    reassert_route(NULL);
#endif
}

static esp_err_t disconnect_tunnel(void *arg)
{
#if CONFIG_ROUTER_UNIVERSAL
    // During peer preparation the connector owns wg_ctx and has no netif.
    if (!wg_initialized) return ESP_OK;
#endif
    // Set vpn_connected false FIRST to prevent race with vpn_is_connected()
    // (called from netif hooks and HTTP handlers in other tasks)
    vpn_connected = false;
#if CONFIG_ROUTER_UNIVERSAL
    atomic_store(&active_vpn, NULL);
#endif
    vpn_tunnel_ip = 0;
    ap_mss_clamp = 0;
    ap_pmtu = 0;

    /* Deactivate VPN portmaps, keep STA ones */
    delete_portmap_tab();
    apply_portmap_tab();

    if (wg_initialized) {
        esp_wireguard_disconnect(&wg_ctx);
        wg_initialized = false;
    }
    ESP_LOGI(TAG, "WireGuard VPN disconnected, MSS/PMTU disabled");
    return ESP_OK;
}

void vpn_disconnect(void)
{
#if CONFIG_ROUTER_UNIVERSAL
    atomic_store(&requested_wan, NULL);
    atomic_fetch_add(&wan_generation, 1);
    esp_netif_tcpip_exec(disconnect_tunnel, NULL);
#else
    disconnect_tunnel(NULL);
#endif
}

IRAM_ATTR bool vpn_is_connected(void)
{
#if CONFIG_ROUTER_UNIVERSAL
    // The netif is static. Its link flag tracks live session keys, so status
    // readers never follow netif->state while the TCP/IP core frees it.
    struct netif *n = atomic_load(&active_vpn);
    return n && netif_is_up(n) && netif_is_link_up(n);
#else
    if (!wg_initialized || !vpn_connected || !wg_ctx.netif) {
        return false;
    }
    return esp_wireguardif_peer_is_up(&wg_ctx) == ESP_OK;
#endif
}

static void init_sntp(void)
{
    ESP_LOGI(TAG, "Initializing SNTP");
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_setservername(1, "time.nist.gov");
    esp_sntp_setservername(2, "time.google.com");
    esp_sntp_init();
}

/* Guards against a second connect task while one is still waiting for SNTP:
 * every uplink GOT_IP would otherwise spawn another 4 KB task that sits for up
 * to 30 s and then races the others inside vpn_connect() over wg_ctx. */
#if !CONFIG_ROUTER_UNIVERSAL
static volatile bool vpn_connect_pending = false;
#endif

bool vpn_connect_task_start(void)
{
#if CONFIG_ROUTER_UNIVERSAL
    if (rb27_vpn_paused() || !ethNetif) return false;
    atomic_store(&requested_wan, ethNetif);
    atomic_fetch_add(&wan_generation, 1);
    if (atomic_exchange(&vpn_connect_pending, true)) return false;
#else
    if (vpn_connect_pending) {
        ESP_LOGI(TAG, "VPN connect already pending, skipping");
        return false;
    }
    vpn_connect_pending = true;
#endif
    if (xTaskCreate(vpn_connect_task, "vpn_connect", 4096, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create VPN connect task");
        vpn_connect_pending = false;
        return false;
    }
    return true;
}

void vpn_connect_task(void *pvParameters)
{
    // Wait for SNTP time sync before connecting VPN
    // WireGuard uses TAI64N timestamps - needs valid wall clock after reboot
    int retry = 0;
    const int max_retry = 60;  // 30 seconds max
    time_t now = 0;
    while (retry < max_retry) {
        time(&now);
        // Consider time valid if after 2020-01-01
        if (now > 1577836800) {
            break;
        }
        if (retry % 4 == 0) {
            ESP_LOGI(TAG, "Waiting for SNTP time sync... (%d/%ds)", retry / 2, max_retry / 2);
        }
        vTaskDelay(pdMS_TO_TICKS(500));
        retry++;
    }
    if (now > 1577836800) {
        struct tm timeinfo;
        localtime_r(&now, &timeinfo);
        ESP_LOGI(TAG, "Time synchronized: %04d-%02d-%02d %02d:%02d:%02d",
                 timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday,
                 timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
    } else {
        ESP_LOGW(TAG, "SNTP sync timeout after %ds, proceeding with VPN anyway", max_retry / 2);
    }
#if CONFIG_ROUTER_UNIVERSAL
    // Release ownership before checking for more work. Either this task
    // reclaims the new generation or a new task has already taken it.
    for (;;) {
        unsigned generation = atomic_load(&wan_generation);
        connect_attempt(generation);
        atomic_store(&vpn_connect_pending, false);
        if (generation == atomic_load(&wan_generation) || !atomic_load(&requested_wan) ||
            atomic_exchange(&vpn_connect_pending, true)) break;
    }
#else
    vpn_connect();
    vpn_connect_pending = false;
#endif
    vTaskDelete(NULL);
}

void init_sntp_if_needed(void)
{
    if (!esp_sntp_enabled()) {
        init_sntp();
    }
}
