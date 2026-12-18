/* Platform-independent parts of the SoftAP client policy engine. */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define POLICY_MAX_RATE 1000000u
#define POLICY_MIB (1ULL << 20)
#define POLICY_HEADER_LEN 34u  /* Ethernet and the fixed IPv4 header */

typedef struct {
    uint32_t down, up;
    uint32_t daily, monthly;
    uint16_t start, end;
    uint8_t days, blocked;
    uint8_t mac[6];
} policy_rule_t;

/* Versioned NVS record. Keep monotonic times and token balances in RAM. */
typedef struct {
    policy_rule_t rule;
    uint32_t date;             /* local YYYYMMDD, 0 before time is available */
    uint64_t day_bytes, month_bytes;
    uint64_t undated_bytes;    /* included above, pending clock synchronization */
} policy_record_t;

typedef struct {
    uint32_t date;
    uint16_t minute;
    uint8_t weekday;           /* Monday = 0 */
} policy_time_t;

typedef struct {
    uint64_t last_us, credit;
} policy_bucket_t;

typedef struct {
    policy_record_t record;
    policy_bucket_t down, up;
    bool dirty, urgent;
} policy_slot_t;

static inline bool policy_valid_mac(const uint8_t *mac)
{
    return !(mac[0] & 1) && memcmp(mac, (const uint8_t[6]){0}, 6) != 0;
}

static inline int policy_hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static inline bool policy_parse_mac(const char *str, uint8_t *mac)
{
    if (!str || strlen(str) != 17) return false;
    for (int i = 0; i < 6; ++i) {
        int hi = policy_hex(str[3*i]), lo = policy_hex(str[3*i+1]);
        if (hi < 0 || lo < 0 || (i && str[3*i-1] != ':')) return false;
        mac[i] = (uint8_t)((hi << 4) | lo);
    }
    return policy_valid_mac(mac);
}

/* The AP uses a /24. Leave LAN access, DHCP, ARP, multicast and router
 * administration alone. ap_ip is in network byte order. */
static inline const uint8_t *policy_frame_mac(const uint8_t *frame, bool download,
                                               uint32_t ap_ip)
{
    if (frame[12] != 0x08 || frame[13] != 0 || (frame[14] >> 4) != 4) return NULL;
    const uint8_t *remote_ip = frame + (download ? 26 : 30);
    if (remote_ip[0] >= 224 || !memcmp(remote_ip, &ap_ip, 3)) return NULL;
    return frame + (download ? 0 : 6);
}

static inline bool policy_in_window(const policy_rule_t *r, policy_time_t now)
{
    if (!r->days) return true;
    if (!now.date) return false;
    bool today = (r->days & (1u << now.weekday)) != 0;
    if (r->start == r->end) return today;
    if (r->start < r->end)
        return today && now.minute >= r->start && now.minute < r->end;
    bool yesterday = (r->days & (1u << ((now.weekday + 6) % 7))) != 0;
    return (today && now.minute >= r->start) || (yesterday && now.minute < r->end);
}

/* Before synchronization enforce the last saved limits. If the clock reveals
 * that a new day or month began, carry pre-sync traffic into that period. */
static inline void policy_rollover(policy_slot_t *slot, uint32_t date)
{
    policy_record_t *p = &slot->record;
    if (!date || (date <= p->date && !p->undated_bytes)) return;
    if (date > p->date) {
        p->day_bytes = p->undated_bytes;
        if (date / 100 != p->date / 100) p->month_bytes = p->undated_bytes;
        p->date = date;
    }
    p->undated_bytes = 0;
    slot->dirty = slot->urgent = true;
}

/* Use millibits so that 1 kbit/s supplies exactly one unit per microsecond.
 * Allow 100 ms of burst or one full-size Ethernet frame for low rates.
 * Cap the refill interval to avoid overflow after a long idle period. */
static inline bool policy_take(policy_bucket_t *b, uint32_t rate, uint16_t bytes,
                               uint64_t now_us)
{
    if (!rate) return true;
    const uint64_t frame = 1536u * 8000u;
    uint64_t capacity = (uint64_t)rate * 100000u;
    if (capacity < frame) capacity = frame;
    if (!b->last_us) {
        b->credit = capacity;
        b->last_us = now_us ? now_us : 1;
    } else if (now_us > b->last_us) {
        uint64_t elapsed = now_us - b->last_us;
        b->last_us = now_us;
        b->credit += (elapsed > frame ? frame : elapsed) * rate;
        if (b->credit > capacity) b->credit = capacity;
    }
    uint32_t cost = bytes * 8000u;
    if (b->credit < cost) return false;
    b->credit -= cost;
    return true;
}

static inline bool policy_over_quota(const policy_record_t *p, uint16_t bytes)
{
    return (p->rule.daily && p->day_bytes > p->rule.daily * POLICY_MIB - bytes) ||
           (p->rule.monthly && p->month_bytes > p->rule.monthly * POLICY_MIB - bytes);
}

static inline bool policy_accept(policy_slot_t *slot, policy_time_t now, bool download,
                                 uint16_t bytes, uint64_t now_us)
{
    policy_record_t *p = &slot->record;
    const policy_rule_t *r = &p->rule;
    if (r->blocked || !policy_in_window(r, now)) return false;
    if (policy_over_quota(p, bytes)) {
        slot->urgent = slot->dirty;
        return false;
    }
    if (!policy_take(download ? &slot->down : &slot->up, download ? r->down : r->up,
                     bytes, now_us)) return false;
    p->day_bytes += bytes;
    p->month_bytes += bytes;
    if (!now.date) p->undated_bytes += bytes;
    slot->dirty = true;
    if (policy_over_quota(p, 1)) slot->urgent = true;
    return true;
}

typedef struct {
    policy_bucket_t background[2];
    uint64_t last_us;
} policy_priority_t;

// Shape background traffic in each direction for two seconds after an
// admitted priority frame. A rejected packet should spend neither quota
// nor shared bandwidth. Retain checkpoint requests on a quota denial.
static inline bool policy_admit(policy_slot_t *slot, policy_time_t now, bool download,
                                uint16_t bytes, uint64_t now_us, policy_priority_t *p,
                                uint32_t rate, bool priority)
{
    if (!rate) return !slot || policy_accept(slot,now,download,bytes,now_us);
    policy_slot_t next;
    if (slot) {
        next = *slot;
        if (!policy_accept(&next,now,download,bytes,now_us)) {
            *slot = next;
            return false;
        }
    }
    if (priority) p->last_us = now_us;
    else if (p->last_us && now_us - p->last_us <= 2000000 &&
             !policy_take(&p->background[download],rate,bytes,now_us)) return false;
    if (slot) *slot = next;
    return true;
}
