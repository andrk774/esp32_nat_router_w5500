#pragma once

#include "router_logic.h"

/* One entry per Internet check, including both targets when a retry is needed.
 * A separate one-second window keeps brief outages visible after a new lease. */
#define QUALITY_ROUNDS 12
#define QUALITY_SECONDS 60

// ICMP replies to the gateway are independent of TCP connectivity. Some
// gateways ignore echo requests, so this metric never drives failover.
typedef struct {
    bool missed[QUALITY_ROUNDS];
    unsigned next, count, lost;
} ping_window_t;

static inline void record_ping(ping_window_t *w, bool reply)
{
    w->lost -= w->missed[w->next];
    w->missed[w->next] = !reply;
    w->lost += !reply;
    w->next = (w->next + 1) % QUALITY_ROUNDS;
    if (w->count < QUALITY_ROUNDS) w->count++;
}

static inline int packet_loss(const ping_window_t *w)
{
    return w->count ? (int)((100 * w->lost + w->count / 2) / w->count) : -1;
}

typedef struct {
    int latency[QUALITY_ROUNDS];
    int8_t available[QUALITY_SECONDS];
    unsigned next, samples, second;
    health_t service;
} link_history_t;

typedef struct {
    int latency, loss, stability, packet_loss;
    unsigned samples;
    bool up;
    health_t service;
} link_quality_t;

static inline void quality_reconnect(link_history_t *h)
{
    h->samples = h->next = 0;
    h->service = (health_t){0};
}

static inline void quality_probe(link_history_t *h, int internet, int dns, int latency)
{
    if (internet < 0 || (internet && dns < 0)) h->service = (health_t){0};
    else record_probe(&h->service, internet && dns);
    if (internet < 0) return;
    h->latency[h->next] = internet ? latency : -1;
    h->next = (h->next + 1) % QUALITY_ROUNDS;
    if (h->samples < QUALITY_ROUNDS) h->samples++;
}

// A single spike must not warn. Compare the last three TCP measurements
// to the three before them. DNS-only outages count as service misses.
enum { QUALITY_DELAY=1, QUALITY_MISSES };
static inline int quality_warning(const link_history_t *h)
{
    if (h->service.failures==2) return QUALITY_MISSES;
    if (h->samples<6 || h->service.success<3) return 0;
    int baseline=0,lowest=INT32_MAX;
    for (unsigned i=0;i<6;i++) {
        int ms=h->latency[(h->next+QUALITY_ROUNDS-1-i)%QUALITY_ROUNDS];
        if (ms<0) return 0;
        if (i>=3) baseline+=ms;
        else if (ms<lowest) lowest=ms;
    }
    return 3*lowest>=baseline+150 && 2*lowest>=baseline ? QUALITY_DELAY : 0;
}

// Standby probes may select the next link but cannot verify its active
// route. Bind the most recent active TCP + DNS result to both generations.
typedef struct { unsigned epoch, lease; int64_t checked; } route_proof_t;
static inline void route_result(route_proof_t *p, unsigned epoch, unsigned lease,
                                int64_t now, bool success)
{
    *p=(route_proof_t){epoch,lease,success ? now : 0};
}
static inline bool route_fresh(const route_proof_t *p, unsigned epoch, unsigned lease, int64_t now)
{
    return p->checked>0 && p->epoch==epoch && p->lease==lease &&
           now>=p->checked && now-p->checked<=90000000;
}

// Only successful, fresh TCP + DNS observations count towards failback.
// The standby is normally probed every 15 s. A missed interval invalidates
// the streak, even when an older successful sample remains in the snapshot.
typedef struct { int64_t first,last; bool known; } stable_link_t;
static inline void stable_sample(stable_link_t *s, int64_t us, bool ok)
{
    if (!s->known || us-s->last>30000000) s->first=us;
    s->last=us;
    s->known=ok;
}

static inline unsigned stable_seconds(const stable_link_t *s, int64_t us)
{
    return s->known && us-s->last<=30000000 ? (s->last-s->first)/1000000 : 0;
}

// Ordinary failover uses TCP only. Never extend a failback delay through
// three DNS failures on the backup when the primary passes both tests.
static inline bool backup_service_failed(const link_quality_t q[2])
{
    return q[0].up && q[0].service.success && q[1].service.failures>=3;
}

static inline bool wait_for_main(const stable_link_t *s, int64_t us, unsigned minutes,
                                 int active, int proposed, bool forced)
{
    return active==1 && proposed==0 && !forced && stable_seconds(s,us)<minutes*60;
}

typedef struct { int64_t started; uint32_t ms; } failover_t;
// Start on the first observed main fault and stop on a successful test
// initiated on the active backup. Preserve the previous result on recovery.
static inline void failover_observe(failover_t *f,int64_t us,int active,
                                    bool failed,bool verified,bool manual)
{
    if (manual || (active==0 && verified)) f->started=0;
    else if (active==0 && failed && !f->started) f->started=us;
    else if (active==1 && verified && f->started) {
        int64_t ms=(us-f->started+999)/1000;
        f->ms=ms>UINT32_MAX ? UINT32_MAX : (uint32_t)ms;
        f->started=0;
    }
}

static inline void quality_observe(link_history_t *h, int available)
{
    /* Unknown seconds are excluded from the denominator. */
    h->available[h->second] = available < 0 ? 0 : available ? 1 : -1;
    h->second = (h->second + 1) % QUALITY_SECONDS;
}

static inline link_quality_t quality_read(const link_history_t *h, bool up)
{
    int total = 0, replies = 0, good = 0, known = 0;
    for (unsigned i = 0; i < h->samples; ++i) {
        if (h->latency[i] < 0) continue;
        total += h->latency[i];
        replies++;
    }
    for (unsigned i = 0; i < QUALITY_SECONDS; ++i) {
        if (h->available[i]) known++;
        if (h->available[i] > 0) good++;
    }
    int count = h->samples;
    return (link_quality_t){
        .packet_loss = -1,
        .latency = replies ? (total + replies / 2) / replies : -1,
        .loss = count ? ((count - replies) * 100 + count / 2) / count : -1,
        .stability = known ? (good * 100 + known / 2) / known : -1,
        .samples = h->samples, .up = up, .service = h->service
    };
}

static inline int quality_cost(link_quality_t q)
{
    /* Each percentage point of failed probes costs 5 ms in the comparison.
     * Include the time spent offline even when no probes were possible. */
    int downtime = q.stability < 0 ? 0 : 100 - q.stability;
    return q.latency + 5 * q.loss + 4 * downtime;
}

static inline int smart_link(int active, const link_quality_t q[2], int64_t since_switch)
{
    if (active < 0 || !q[0].up || !q[1].up)
        return preferred_link(active, q[0].up, q[1].up, q[0].service, q[1].service);
    int other = 1 - active;
    if (!q[other].service.success) return active;
    if (q[active].service.failures >= 3) return other;
    if (!q[active].service.success || q[other].service.success < 3 || since_switch < 60)
        return active;

    /* Only Ethernet can have a backup. Leave a margin between the threshold
     * for moving to mobile data and the threshold for returning to Ethernet. */
    int advantage = quality_cost(q[0]) - quality_cost(q[1]);
    if (advantage >= 80) return 1;
    if (advantage <= 30) return 0;
    return active;
}

/* Approximate 20 MHz overlap for the non-overlapping channels 1, 6 and 11.
 * Nearby, stronger signals receive more weight than distant transmitters. */
typedef struct { uint32_t cost[3]; } channel_load_t;

static inline void channel_observe(channel_load_t *load, int channel, int rssi)
{
    if (channel < 1 || channel > 14) return;
    int strength = rssi < -99 ? 1 : rssi > 0 ? 100 : rssi + 100;
    for (int i = 0; i < 3; ++i) {
        int offset = channel - (1 + 5 * i);
        if (offset < 0) offset = -offset;
        if (offset < 5) load->cost[i] += (5 - offset) * strength * strength;
    }
}

static inline int best_channel(const channel_load_t *load, int first, int count, int current)
{
    int best = 0;
    uint32_t cost = UINT32_MAX;
    for (int i = 0; i < 3; ++i) {
        int channel = 1 + 5 * i;
        if (channel < first || channel >= first + count) continue;
        if (load->cost[i] < cost || (load->cost[i] == cost && current == channel)) {
            best = channel;
            cost = load->cost[i];
        }
    }
    return best;
}

/* SSIDs are byte strings. Preserve well-formed UTF-8 in the status JSON. */
static inline void scan_ssid(char out[33], const uint8_t ssid[33])
{
    unsigned i = 0;
    while (i < 32 && ssid[i]) {
        uint8_t c = ssid[i];
        if (c < 0x80) {
            out[i++] = c >= 32 ? (char)c : '?';
            continue;
        }
        unsigned n = c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
        bool valid = c >= 0xc2 && c <= 0xf4 && i + n <= 32;
        for (unsigned j = 1; valid && j < n; ++j)
            valid = (ssid[i + j] & 0xc0) == 0x80;
        if (valid) {
            uint8_t b = ssid[i + 1];
            valid = !(c == 0xe0 && b < 0xa0) && !(c == 0xed && b >= 0xa0) &&
                    !(c == 0xf0 && b < 0x90) && !(c == 0xf4 && b >= 0x90);
        }
        if (!valid) out[i++] = '?';
        else {
            memcpy(out + i, ssid + i, n);
            i += n;
        }
    }
    out[i] = 0;
}
