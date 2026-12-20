/* AP-only DNS relay with local filters and optional DNS-over-HTTPS.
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
#include "freertos/queue.h"
#include "lwip/sockets.h"
#include "dns_filter_core.h"
#include "rb27_network.h"
#include "rb27.h"
#include "rb31_diag.h"
#include "rb28_rules.h"
#include "rb27_family.h"
#include "router_control.h"
#include "vpn_config.h"

#define DNS_PENDING 16
#define DNS_TIMEOUT_MS 2000
#define DOH_PENDING 8
#define DOH_TIMEOUT_MS 5000

static const char *TAG = "dns_filter";
static _Atomic uint32_t upstream_ip, backup_ip;
static _Atomic uint32_t blocked, parental, answered, errors;

dns_network_stats_t dns_network_stats(void)
{
    return (dns_network_stats_t) {
        .parental = atomic_load(&parental), .answered = atomic_load(&answered),
        .errors = atomic_load(&errors)
    };
}

typedef struct {
    struct sockaddr_in client;
    TickType_t started;
    uint16_t id;   // unique among pending queries, independent of client IDs
    uint16_t end;  // zero marks a free slot
    uint8_t query[DNS_QUESTION_MAX + DNS_OPT_SIZE];
} pending_t;

// Only dns_task owns sockets and allocates slots (end != 0). A worker has
// exclusive access to a job's packet between dequeueing it and posting it back.
typedef struct {
    struct sockaddr_in client;
    TickType_t started;
    uint32_t upstream;
    uint16_t end, len;
    uint8_t packet[DNS_UDP_MAX];
} doh_job_t;

typedef struct {
    QueueHandle_t requests, results;
    unsigned used;
    doh_job_t jobs[DOH_PENDING];
} doh_pool_t;

typedef struct {
    int listener, resolver;
    uint32_t ap_ip;
    struct sockaddr_in server;
    // Allocate only the active transport's pool. Both are NULL when secure
    // resolution is configured but temporarily suspended in recovery mode.
    pending_t *pending;
    doh_pool_t *doh;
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
    atomic_store(&backup_ip,0);
    atomic_store(&upstream_ip,ip);
}

// The WAN worker probes only fixed public addresses, never a client name.
// Keep checking the primary. Do not send extra probes through a VPN or
// substitute an unencrypted server when DoH is selected.
static const char *const public_dns[]={"1.1.1.1","9.9.9.9","8.8.8.8"};

uint32_t rb28_dns_candidate(uint32_t primary,unsigned attempt)
{
    unsigned first=rb28_settings.fallback;
    if (!primary || !first || attempt>=3 || rb27_doh_enabled() || vpn_enabled ||
        atomic_load(&rb28_paused) || atomic_load(&upstream_ip)!=primary || !rb27_dns_allowed())
        return 0;
    return inet_addr(public_dns[(first-1+attempt)%3]);
}

bool rb28_rules_dns(uint32_t primary,uint32_t tested)
{
    if (atomic_load(&upstream_ip)!=primary) return false;
    bool allowed=false;
    if (tested && tested!=primary) {
        for (unsigned i=0;i<3 && !allowed;i++) allowed=rb28_dns_candidate(primary,i)==tested;
    }
    atomic_store(&backup_ip,allowed ? tested : 0);
    return allowed;
}

const char *rb28_dns_fallback(void)
{
    uint32_t ip=atomic_load(&backup_ip);
    if (rb27_doh_enabled() || vpn_enabled) return "";
    for (unsigned i=0;ip && i<3;i++) if (inet_addr(public_dns[i])==ip) return public_dns[i];
    return "";
}

uint32_t rb28_dns_effective(uint32_t primary)
{
    uint32_t ip=atomic_load(&backup_ip);
    return ip && primary==atomic_load(&upstream_ip) && !vpn_enabled && !rb27_doh_enabled()
        ? ip : primary;
}

static uint32_t relay_upstream(void)
{
    return rb28_dns_effective(atomic_load(&upstream_ip));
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

static bool current_job(const doh_job_t *job)
{
    return !atomic_load(&rb28_paused) && rb27_dns_allowed() && job->upstream && atomic_load(&upstream_ip) == job->upstream &&
           xTaskGetTickCount() - job->started < pdMS_TO_TICKS(DOH_TIMEOUT_MS);
}

static void doh_process(doh_job_t *job, uint8_t reply[DNS_UDP_MAX + 1])
{
    uint16_t id = dns_read16(job->packet);
    dns_write16(job->packet, 0); // one outstanding request per HTTP connection
    size_t n = current_job(job)
        ? rb27_doh_exchange(job->packet, job->len, reply, DNS_UDP_MAX + 1) : 0;
    if (dns_reply_matches(reply, n, 0, job->packet, job->end) && current_job(job)) {
        memcpy(job->packet, reply, n);
        job->len = n;
    } else {
        job->len = 0;
    }
    dns_write16(job->packet, id);
}

static void doh_worker(void *arg)
{
    doh_pool_t *pool = arg;
    uint8_t reply[DNS_UDP_MAX + 1];
    for (;;) {
        doh_job_t *job;
        if (xQueueReceive(pool->requests, &job, pdMS_TO_TICKS(15000)) != pdTRUE) {
            rb27_doh_close();
            continue;
        }
        doh_process(job, reply);
        xQueueSend(pool->results, &job, portMAX_DELAY);
    }
}

static void doh_submit(dns_relay_t *relay, const struct sockaddr_in *client,
                       size_t len, size_t end)
{
    doh_pool_t *pool = relay->doh;
    uint32_t ip = atomic_load(&upstream_ip);
    if (ip && pool && pool->requests) {
        for (unsigned i = 0; i < DOH_PENDING; ++i) {
            doh_job_t *job = &pool->jobs[i];
            if (job->end) continue;
            job->client = *client;
            job->started = xTaskGetTickCount();
            job->upstream = ip;
            job->end = end;
            job->len = len;
            memcpy(job->packet, relay->packet, len);
            if (xQueueSend(pool->requests, &job, 0) == pdTRUE) {
                ++pool->used;
                return;
            }
            job->end = 0;
            break;
        }
    }
    atomic_fetch_add(&errors, 1);
    send_error(relay, client, relay->packet, end, DNS_SERVFAIL);
}

static void doh_results(dns_relay_t *relay)
{
    doh_pool_t *pool = relay->doh;
    doh_job_t *job;
    while (pool->used && xQueueReceive(pool->results, &job, 0) == pdTRUE) {
        if (job->len && current_job(job)) {
            sendto(relay->listener, job->packet, job->len, 0,
                   (const struct sockaddr *)&job->client, sizeof(job->client));
            atomic_fetch_add(&answered, 1);
        } else {
            // Reconstruct the question if a completed response went stale in transit.
            if (job->len) {
                memset(job->packet + 6, 0, 6);
                job->packet[3] &= 0x10;
            }
            send_error(relay, &job->client, job->packet, job->end, DNS_SERVFAIL);
            atomic_fetch_add(&errors, 1);
        }
        job->end = 0;
        --pool->used;
    }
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
    int policy=rb29_family_dns(client.sin_addr.s_addr);
    size_t local=policy==RB29_CAPTIVE ?
        rb29_local_answer(packet,end,relay->ap_ip,((uint8_t *)&relay->ap_ip)[3],0) :
        rb28_local(&rb28_settings,name,relay->ap_ip,router_guest_active(),packet,end);
    if (local) {
        sendto(relay->listener,packet,local,0,(const struct sockaddr *)&client,sizeof(client));
        return;
    }
    if (policy<0) {
        send_error(relay,&client,packet,end,DNS_SERVFAIL);
        return;
    }
    bool restricted = dns_parental_blocked(name, rb27_dns_categories() | policy);
    if (restricted || dns_blocked_name(name, relay->filter ? relay->domains : NULL)) {
        if (restricted) atomic_fetch_add(&parental, 1);
        atomic_fetch_add(&blocked, 1);
        send_error(relay, &client, packet, end, DNS_NXDOMAIN);
        return;
    }

    if (atomic_load(&rb28_paused) || !rb27_dns_allowed()) {
        send_error(relay, &client, packet, end, DNS_SERVFAIL);
        return;
    }
    if (rb27_doh_enabled()) {
        doh_submit(relay, &client, len, end);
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

static atomic_uint relay_restarts;
static atomic_bool reopen;

static atomic_bool dns_live;
static atomic_uint last_pass;

bool rb29_reopen_dns(void)
{
    if (!dns_live || xTaskGetTickCount()-last_pass>pdMS_TO_TICKS(5000)) return false;
    reopen=true;
    return true;
}
unsigned rb29_dns_restarts(void) { return relay_restarts; }

// Only the relay task can replace its own descriptors. Keep DoH queues and
// the worker intact. Never fail over from encrypted to plain DNS.
static void rebuild_sockets(dns_relay_t *r,bool doh)
{
    if (r->listener>=0) close(r->listener);
    if (r->resolver>=0) close(r->resolver);
    if (r->pending) memset(r->pending,0,DNS_PENDING*sizeof(*r->pending));
    const struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(53),.sin_addr.s_addr=r->ap_ip};
    for (;;) {
        r->listener=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
        r->resolver=doh ? -1 : socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
        if (r->listener>=0 && (doh || r->resolver>=0) &&
            !bind(r->listener,(const struct sockaddr *)&addr,sizeof(addr))) break;
        if (r->listener>=0) close(r->listener);
        if (r->resolver>=0) close(r->resolver);
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
    relay_restarts++;
}

static void dns_task(void *arg)
{
    dns_relay_t *relay = arg;
    int max_fd = relay->listener > relay->resolver ? relay->listener : relay->resolver;
    bool doh = rb27_doh_enabled();
    if (relay->doh) {
        doh_pool_t *pool = relay->doh;
        pool->requests = xQueueCreate(DOH_PENDING, sizeof(doh_job_t *));
        pool->results = xQueueCreate(DOH_PENDING, sizeof(doh_job_t *));
        if (!pool->requests || !pool->results ||
            xTaskCreate(doh_worker, "dns_https", 14336, pool, 4, NULL) != pdPASS) {
            if (pool->requests) vQueueDelete(pool->requests);
            if (pool->results) vQueueDelete(pool->results);
            free(pool);
            relay->doh = NULL;
            ESP_LOGE(TAG, "DoH worker unavailable");
        }
    }
    unsigned consecutive_errors=0;
    for (;;) {
        last_pass=xTaskGetTickCount();
        dns_live=true;
        bool stale=rb31_heartbeat(RB31_DNS);
        if (atomic_exchange(&reopen,false) || consecutive_errors>=10 || stale) {
            dns_live=false;
            rebuild_sockets(relay,doh);
            if (stale) rb31_recovered(RB31_DNS);
            max_fd=relay->listener > relay->resolver ? relay->listener : relay->resolver;
            consecutive_errors=0;
        }
        fd_set reads;
        FD_ZERO(&reads);
        FD_SET(relay->listener, &reads);
        if (!doh) FD_SET(relay->resolver, &reads);
        struct timeval timeout = { .tv_usec = relay->doh && relay->doh->used ? 20000 : 250000 };
        // Both descriptors belong to lwIP. Avoid ESP VFS's per-select allocations.
        int ready = lwip_select(max_fd + 1, &reads, NULL, NULL, &timeout);

        if (relay->doh) doh_results(relay);
        if (ready < 0) {
            consecutive_errors++;
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        consecutive_errors=0;
        if (doh) {
            if (FD_ISSET(relay->listener, &reads)) handle_query(relay);
            continue;
        }

        uint32_t ip = relay_upstream();
        TickType_t now = xTaskGetTickCount();
        for (unsigned i = 0; i < DNS_PENDING; ++i) {
            pending_t *q = &relay->pending[i];
            if (q->end && (atomic_load(&rb28_paused) || ip != relay->server.sin_addr.s_addr ||
                           now - q->started >= pdMS_TO_TICKS(DNS_TIMEOUT_MS))) {
                send_error(relay, &q->client, q->query, q->end, DNS_SERVFAIL);
                q->end = 0;
            }
        }
        relay->server.sin_addr.s_addr = ip;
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
    if (rb27_doh_enabled()) {
        if (rb27_network_https_allowed()) {
            relay->doh = calloc(1, sizeof(*relay->doh));
            if (!relay->doh) {
                free(relay);
                return ESP_ERR_NO_MEM;
            }
        }
    } else {
        relay->pending = calloc(DNS_PENDING, sizeof(*relay->pending));
        if (!relay->pending) {
            free(relay);
            return ESP_ERR_NO_MEM;
        }
    }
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
    relay->resolver = rb27_doh_enabled() ? -1 : socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    esp_err_t err = ESP_FAIL;
    if (relay->listener < 0 || (!rb27_doh_enabled() && relay->resolver < 0)) {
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
    free(relay->pending);
    free(relay->doh);
    free(relay);
    return err;
}
#endif
