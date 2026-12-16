/* AP-only UDP DNS relay with an optional domain blocklist.
 */
#include "sdkconfig.h"

#if CONFIG_ROUTER_UNIVERSAL
#include <errno.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <unistd.h>
#include "esp_log.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "dns_filter_core.h"

#define DNS_PENDING 16
#define DNS_TIMEOUT_MS 2000

static const char *TAG = "dns_filter";
static _Atomic uint32_t upstream_ip;
static _Atomic uint32_t blocked;

typedef struct {
    struct sockaddr_in client;
    TickType_t started;
    uint16_t id;   // unique among pending queries, independent of client IDs
    uint16_t end;  // zero marks a free slot
    uint8_t query[DNS_QUESTION_MAX + DNS_OPT_SIZE];
} pending_t;

// Owned by one task. All buffers are allocated once, only on startup.
typedef struct {
    int listener, resolver;
    uint32_t ap_ip;
    struct sockaddr_in server;
    pending_t pending[DNS_PENDING];
    uint8_t packet[DNS_UDP_MAX + 1]; // detect oversized/truncated UDP datagrams
    bool filter;
    char domains[];
} dns_relay_t;

bool dns_filter_validate(const char *domains)
{
    return dns_valid_list(domains);
}

void dns_filter_upstream(uint32_t ip)
{
    atomic_store(&upstream_ip, ip);
}

uint32_t dns_filter_blocked(void)
{
    return atomic_load(&blocked);
}

static void send_error(dns_relay_t *relay, const struct sockaddr_in *client,
                       uint8_t *packet, size_t end, uint8_t reason)
{
    size_t len = dns_error(packet, end, reason);
    sendto(relay->listener, packet, len, 0, (const struct sockaddr *)client, sizeof(*client));
}

static pending_t *find_query(dns_relay_t *relay, uint16_t id)
{
    for (unsigned i = 0; i < DNS_PENDING; ++i) {
        pending_t *q = &relay->pending[i];
        if (q->end && q->id == id) return q;
    }
    return NULL;
}

static void handle_query(dns_relay_t *relay)
{
    struct sockaddr_in client;
    socklen_t size = sizeof(client);
    uint8_t *packet = relay->packet;
    ssize_t len = recvfrom(relay->listener, packet, sizeof(relay->packet), MSG_DONTWAIT,
                           (struct sockaddr *)&client, &size);
    // The router always configures a /24 on its SoftAP.
    if (len <= 0 || !client.sin_port ||
        ((client.sin_addr.s_addr ^ relay->ap_ip) & htonl(0xffffff00))) return;

    char name[254];
    size_t end = dns_query(packet, len, name);
    if (!end) return;
    if (dns_blocked_name(name, relay->filter ? relay->domains : NULL)) {
        atomic_fetch_add(&blocked, 1);
        send_error(relay, &client, packet, end, DNS_NXDOMAIN);
        return;
    }

    pending_t *q = NULL;
    for (unsigned i = 0; i < DNS_PENDING; ++i) {
        if (!relay->pending[i].end) {
            q = &relay->pending[i];
            break;
        }
    }
    uint32_t ip = relay->server.sin_addr.s_addr;
    if (!q || !ip || ip == relay->ap_ip || ip == INADDR_BROADCAST) {
        send_error(relay, &client, packet, end, DNS_SERVFAIL);
        return;
    }

    // Retain the client ID, question and optional OPT header for a timeout
    // reply. Forward the full request, including EDNS options.
    memcpy(q->query, packet, end + (packet[11] ? DNS_OPT_SIZE : 0));
    q->id = esp_random();
    while (find_query(relay, q->id)) ++q->id;
    dns_write16(packet, q->id);
    if (sendto(relay->resolver, packet, len, 0, (struct sockaddr *)&relay->server,
               sizeof(relay->server)) != len) {
        send_error(relay, &client, q->query, end, DNS_SERVFAIL);
        return;
    }
    q->client = client;
    q->started = xTaskGetTickCount();
    q->end = end;
}

static void handle_reply(dns_relay_t *relay)
{
    struct sockaddr_in from;
    socklen_t size = sizeof(from);
    uint8_t *packet = relay->packet;
    ssize_t len = recvfrom(relay->resolver, packet, sizeof(relay->packet), MSG_DONTWAIT,
                           (struct sockaddr *)&from, &size);
    if (len < DNS_HEADER || from.sin_addr.s_addr != relay->server.sin_addr.s_addr ||
        from.sin_port != relay->server.sin_port) return;
    pending_t *q = find_query(relay, dns_read16(packet));
    if (!q || !dns_reply_matches(packet, len, q->id, q->query, q->end)) return;
    memcpy(packet, q->query, 2); // restore the original client ID
    sendto(relay->listener, packet, len, 0, (struct sockaddr *)&q->client, sizeof(q->client));
    q->end = 0;
}

static void dns_task(void *arg)
{
    dns_relay_t *relay = arg;
    int max_fd = relay->listener > relay->resolver ? relay->listener : relay->resolver;
    for (;;) {
        fd_set reads;
        FD_ZERO(&reads);
        FD_SET(relay->listener, &reads);
        FD_SET(relay->resolver, &reads);
        struct timeval timeout = { .tv_usec = 250000 };
        // Both descriptors belong to lwIP. Avoid ESP VFS's per-select allocations.
        int ready = lwip_select(max_fd + 1, &reads, NULL, NULL, &timeout);

        uint32_t ip = atomic_load(&upstream_ip);
        TickType_t now = xTaskGetTickCount();
        for (unsigned i = 0; i < DNS_PENDING; ++i) {
            pending_t *q = &relay->pending[i];
            if (q->end && (ip != relay->server.sin_addr.s_addr ||
                           now - q->started >= pdMS_TO_TICKS(DNS_TIMEOUT_MS))) {
                send_error(relay, &q->client, q->query, q->end, DNS_SERVFAIL);
                q->end = 0;
            }
        }
        relay->server.sin_addr.s_addr = ip;
        if (ready < 0) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (FD_ISSET(relay->resolver, &reads)) handle_reply(relay);
        if (FD_ISSET(relay->listener, &reads)) handle_query(relay);
    }
}

esp_err_t dns_filter_start(uint32_t ap_ip, const char *domains)
{
    if (!ap_ip || ap_ip == INADDR_BROADCAST || (domains && !dns_filter_validate(domains)))
        return ESP_ERR_INVALID_ARG;

    size_t bytes = domains ? strlen(domains) + 1 : 0;
    dns_relay_t *relay = calloc(1, sizeof(*relay) + bytes);
    if (!relay) return ESP_ERR_NO_MEM;
    relay->ap_ip = ap_ip;
    relay->filter = domains != NULL;
    if (bytes) memcpy(relay->domains, domains, bytes);

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(53),
        .sin_addr.s_addr = ap_ip
    };
    relay->server.sin_family = AF_INET;
    relay->server.sin_port = htons(53);
    relay->listener = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    relay->resolver = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    esp_err_t err = ESP_FAIL;
    if (relay->listener < 0 || relay->resolver < 0) {
        ESP_LOGE(TAG, "DNS socket creation failed (errno %d)", errno);
    } else if (bind(relay->listener, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "Cannot bind AP DNS on UDP port 53 (errno %d)", errno);
    } else if (xTaskCreate(dns_task, "dns_relay", 4096, relay, 5, NULL) == pdPASS) {
        return ESP_OK;
    } else {
        err = ESP_ERR_NO_MEM;
    }
    if (relay->listener >= 0) close(relay->listener);
    if (relay->resolver >= 0) close(relay->resolver);
    free(relay);
    return err;
}
#endif
