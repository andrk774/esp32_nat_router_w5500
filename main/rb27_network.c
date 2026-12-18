#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL
#include <stdatomic.h>
#include <stdio.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
#include "mbedtls/platform_util.h"
#include "web_password.h"
#include "router_control.h"
#include "rb27.h"
#include "rb27_network.h"
#include "dns_filter_core.h"

#define KEY "x27_network"
#define MIME_DNS "application/dns-message"

static network_settings_t config;
static atomic_bool synced;
static bool https_allowed;
enum { DDNS_OFF, DDNS_WAIT, DDNS_BUSY, DDNS_OK, DDNS_ERROR };
static atomic_int ddns_state;

static bool valid_settings(const network_settings_t *s)
{
    if (s->version != 1 || s->provider >= DOH_COUNT || s->categories > DNS_CATEGORIES ||
        s->duckdns > 1 || !memchr(s->label, 0, sizeof(s->label)) ||
        !memchr(s->token, 0, sizeof(s->token))) return false;
    return s->duckdns ? duckdns_valid(s->label, s->token) : !s->label[0] && !s->token[0];
}

uint8_t rb27_dns_categories(void) { return config.categories; }
bool rb27_doh_enabled(void) { return config.provider != DOH_OFF; }
bool rb27_network_https_allowed(void) { return https_allowed; }

static void time_synced(struct timeval *tv)
{
    atomic_store(&synced, true);
}

bool rb29_time_synced(void)
{
    return atomic_load(&synced) && time(NULL)>=1704067200;
}

static bool tls_ready(void)
{
    return https_allowed && rb27_outbound_allowed() && rb29_time_synced();
}

// Use an explicit IP for bootstrap. SNI, the certificate name check and the
// HTTP Host header all use the trusted endpoint name. No arbitrary URLs.
static const struct { const char *ip, *name; } resolvers[DOH_COUNT] = {
    [DOH_CLOUDFLARE] = {"1.1.1.1", "cloudflare-dns.com"},
    [DOH_GOOGLE] = {"8.8.8.8", "dns.google"},
    [DOH_QUAD9] = {"9.9.9.9", "dns.quad9.net"},
    [DOH_FAMILY] = {"1.1.1.3", "family.cloudflare-dns.com"}
};

// One reusable connection owned solely by dns_https. Never redirect requests.
static esp_http_client_handle_t doh;
static bool dns_media;

static esp_err_t header(esp_http_client_event_t *e)
{
    if (e->event_id == HTTP_EVENT_ON_HEADER && e->header_key &&
        !strcasecmp(e->header_key, "Content-Type"))
        dns_media = e->header_value && !strcasecmp(e->header_value, MIME_DNS);
    return ESP_OK;
}

void rb27_doh_close(void)
{
    if (doh) esp_http_client_cleanup(doh);
    doh = NULL;
}

static bool doh_connect(void)
{
    const char *name = resolvers[config.provider].name;
    esp_http_client_config_t options = {
        .host = resolvers[config.provider].ip, .path = "/dns-query", .common_name = name,
        .transport_type = HTTP_TRANSPORT_OVER_SSL, .crt_bundle_attach = esp_crt_bundle_attach,
        .method = HTTP_METHOD_POST, .disable_auto_redirect = true, .timeout_ms = 3000,
        .event_handler = header, .user_agent = "RouterBox-S3"
    };
    doh = esp_http_client_init(&options);
    return doh && esp_http_client_set_header(doh, "Host", name) == ESP_OK &&
        esp_http_client_set_header(doh, "Content-Type", MIME_DNS) == ESP_OK &&
        esp_http_client_set_header(doh, "Accept", MIME_DNS) == ESP_OK;
}

// Bound both fixed-length and chunked replies. Caller reserves one extra
// byte, so an oversized message is never accepted as a truncated response.
static size_t read_body(esp_http_client_handle_t client, uint8_t *data, size_t capacity)
{
    int64_t length = esp_http_client_fetch_headers(client);
    if (length < 0 || (uint64_t)length >= capacity ||
        esp_http_client_get_status_code(client) != 200) return 0;
    int n = esp_http_client_read_response(client, (char *)data, capacity);
    if (n <= 0 || (size_t)n >= capacity || (length && n != length) ||
        !esp_http_client_is_complete_data_received(client)) return 0;
    return n;
}

size_t rb27_doh_exchange(const uint8_t *query, size_t len, uint8_t *reply, size_t capacity)
{
    if (!rb27_doh_enabled() || !tls_ready()) return 0;
    dns_media = false;
    if ((doh || doh_connect()) && esp_http_client_open(doh, len) == ESP_OK &&
        esp_http_client_write(doh, (const char *)query, len) == (int)len) {
        size_t n = read_body(doh, reply, capacity);
        if (n && dns_media) return n;
    }
    rb27_doh_close();
    return 0;
}

static bool duckdns_update(void)
{
    // Only a validated label and UUID. Never print the token, URL or response.
    char query[144];
    snprintf(query, sizeof(query), "domains=%s&token=%s&ip=", config.label, config.token);
    esp_http_client_config_t options = {
        .host = "www.duckdns.org", .path = "/update", .query = query,
        .method = HTTP_METHOD_GET, .timeout_ms = 7000, .disable_auto_redirect = true,
        .transport_type = HTTP_TRANSPORT_OVER_SSL, .crt_bundle_attach = esp_crt_bundle_attach,
        .addr_type = HTTP_ADDR_TYPE_INET
    };
    esp_http_client_handle_t client = esp_http_client_init(&options);
    mbedtls_platform_zeroize(query, sizeof(query));
    if (!client) return false;
    uint8_t reply[16];
    size_t n = esp_http_client_open(client, 0) == ESP_OK ?
        read_body(client, reply, sizeof(reply)) : 0;
    esp_http_client_cleanup(client);
    return duckdns_ok(reply, n);
}

static void ddns_worker(void *arg)
{
    for (;;) {
        if (tls_ready() && !router_guest_active() && rb_internet_ready() &&
            !rb_trial_pending() && is_web_password_set()) {
            atomic_store(&ddns_state, DDNS_BUSY);
            atomic_store(&ddns_state, duckdns_update() ? DDNS_OK : DDNS_ERROR);
            vTaskDelay(pdMS_TO_TICKS(300000));
        } else {
            atomic_store(&ddns_state, DDNS_WAIT);
            vTaskDelay(pdMS_TO_TICKS(5000));
        }
    }
}

void rb27_network_init(void)
{
    // The maintenance scheduler also requires an SNTP notification after
    // each boot, even on devices without DNS-over-HTTPS or dynamic DNS.
    esp_sntp_set_time_sync_notification_cb(time_synced);
    if (!rb27_load_record(KEY, &config, sizeof(config)) || !valid_settings(&config)) {
        config = (network_settings_t){ .version = 1 };
        return;
    }
    https_allowed = !rb27_safe_mode() && is_web_password_set();
    if (!https_allowed) return;
    // Mini preserves the configured DNS transport and suspends DDNS.
    bool update = config.duckdns && !rb27_mini();
    if (update) {
        atomic_store(&ddns_state, DDNS_WAIT);
        if (xTaskCreate(ddns_worker, "duckdns", 12288, NULL, 3, NULL) != pdPASS)
            atomic_store(&ddns_state, DDNS_ERROR);
    }
}

void rb27_network_status(cJSON *out)
{
    static const char *const states[] = { "off", "waiting", "updating", "ok", "failed" };
    dns_network_stats_t stats = dns_network_stats();
    cJSON_AddNumberToObject(out, "provider", config.provider);
    cJSON_AddNumberToObject(out, "categories", config.categories);
    cJSON_AddBoolToObject(out, "duckdns", config.duckdns);
    cJSON_AddStringToObject(out, "label", config.label);
    cJSON_AddStringToObject(out, "ddnsState", states[atomic_load(&ddns_state)]);
    cJSON_AddBoolToObject(out, "tlsReady", tls_ready());
    cJSON_AddNumberToObject(out, "parental", stats.parental);
    cJSON_AddNumberToObject(out, "answered", stats.answered);
    cJSON_AddNumberToObject(out, "errors", stats.errors);
}

static esp_err_t wake(const char *mac)
{
    uint8_t packet[WOL_PACKET_SIZE];
    if (!wol_build(mac, packet)) return ESP_ERR_INVALID_ARG;
    esp_netif_t *ap = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    esp_netif_ip_info_t info;
    struct ifreq iface = {0};
    if (!ap || !esp_netif_is_netif_up(ap) || esp_netif_get_ip_info(ap, &info) != ESP_OK ||
        !info.ip.addr || info.netmask.addr != htonl(0xffffff00u) ||
        esp_netif_get_netif_impl_name(ap, iface.ifr_name) != ESP_OK)
        return ESP_ERR_INVALID_STATE;

    static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
    static int64_t next;
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    bool allowed = now >= next;
    if (allowed) next = now + 2000000;
    portEXIT_CRITICAL(&lock);
    if (!allowed) return ESP_ERR_INVALID_STATE;

    struct sockaddr_in dst = {
        .sin_family = AF_INET, .sin_port = htons(9),
        .sin_addr.s_addr = info.ip.addr | ~info.netmask.addr
    };
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) return ESP_FAIL;
    int yes = 1;
    bool sent = setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, &iface, sizeof(iface)) == 0 &&
        setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes)) == 0 &&
        sendto(fd, packet, sizeof(packet), MSG_DONTWAIT,
               (const struct sockaddr *)&dst, sizeof(dst)) == sizeof(packet);
    close(fd);
    return sent ? ESP_OK : ESP_FAIL;
}

static bool read_byte(const cJSON *in, const char *key, unsigned max, uint8_t *dest)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(in, key);
    if (!cJSON_IsNumber(v) || v->valuedouble != v->valueint ||
        v->valueint < 0 || (unsigned)v->valueint > max) return false;
    *dest = v->valueint;
    return true;
}

esp_err_t rb27_network_action(const char *op, const cJSON *in, cJSON *out)
{
    if (!strcmp(op, "wake"))
        return wake(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in, "mac")));
    if (strcmp(op, "save")) return ESP_ERR_INVALID_ARG;
    network_settings_t next = { .version = 1 };
    const cJSON *enabled = cJSON_GetObjectItemCaseSensitive(in, "duckdns");
    if (!read_byte(in, "provider", DOH_COUNT-1, &next.provider) ||
        !read_byte(in, "categories", DNS_CATEGORIES, &next.categories) ||
        !cJSON_IsBool(enabled)) return ESP_ERR_INVALID_ARG;
    next.duckdns = cJSON_IsTrue(enabled);
    if (next.duckdns) {
        const char *label = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in, "label"));
        const char *token = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in, "token"));
        if (!label || !token) return ESP_ERR_INVALID_ARG;
        if (!*token && config.duckdns && !strcmp(config.label, label)) token = config.token;
        if (!duckdns_valid(label, token)) return ESP_ERR_INVALID_ARG;
        memcpy(next.label, label, strlen(label)+1);
        memcpy(next.token, token, strlen(token)+1);
    }
    esp_err_t result = rb27_save_record(KEY, &next, sizeof(next));
    mbedtls_platform_zeroize(&next, sizeof(next));
    return result;
}
#endif
