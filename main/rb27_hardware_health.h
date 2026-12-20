#pragma once
#include <string.h>
#include "rb27_hardware_core.h"

enum { TACH_MS = 2000 };
typedef struct {
    int64_t stamp;
    int rpm;
    unsigned bad, good;
    bool valid, running, alarm;
} hw_tach_t;

// Use complete windows only. A missing counter sample cannot clear a stall.
// Reject implausibly high rates and readings delayed by task starvation.
static inline void hw_tach_sample(hw_tach_t *t, int64_t now, int pulses, int ppr, bool on)
{
    int64_t dt = now - t->stamp;
    t->valid = t->stamp && dt >= TACH_MS && dt < 2*TACH_MS &&
               pulses >= 0 && pulses <= 32767 && ppr >= 1 && ppr <= 4;
    if (t->valid) {
        t->rpm = (int)((pulses*60000LL + dt*ppr/2)/(dt*ppr));
        t->valid = t->rpm <= 30000;
    }
    if (!on) t->alarm = false;
    if (!on || !t->running || !t->valid) t->good = t->bad = 0;
    else if (t->rpm < 120) {
        t->good = 0;
        if (++t->bad >= 2) t->alarm = true;
    } else {
        t->bad = 0;
        if (++t->good >= 2) t->alarm = false;
    }
    t->running = on;
    t->stamp = now;
}

enum { HW_WINDOWS = 4 };
typedef struct {
    uint32_t mwh[HW_WINDOWS], drop;
    uint8_t points[HW_WINDOWS];
    uint16_t capacity_wh;
    uint8_t battery_id, shunt, ina219, version;
    uint16_t reserved;
} hw_history_t;

typedef struct {
    int64_t start, prev;
    uint64_t baseline;
    int initial, last;
} hw_discharge_t;

static inline bool hw_history_ok(const hw_history_t *h, const hw_config_t *c)
{
    if (h->version != 1 || h->reserved || h->capacity_wh != c->capacity_wh ||
        h->battery_id != c->battery_id || h->ina219 != c->ina219 || h->shunt != c->shunt_mohm ||
        !h->mwh[0] || h->drop < 20 || h->drop > 10000000) return false;
    uint32_t remaining = h->drop;
    for (int i=0; i < HW_WINDOWS; ++i) {
        uint32_t mwh = h->mwh[i];
        if (!mwh && !h->points[i] && !remaining) continue;
        if (mwh < 100u*c->capacity_wh || mwh > 1300u*c->capacity_wh ||
            h->points[i] < 20 || h->points[i] > 21 || h->points[i] > remaining) return false;
        remaining -= h->points[i];
    }
    return true;
}

// Average the latest comparable discharge windows. A reading above
// design capacity is possible, but estimated degradation never goes negative.
static inline int hw_health_pct(const hw_history_t *h, int wh)
{
    unsigned n = 0, sum = 0;
    while (n < HW_WINDOWS && h->mwh[n]) sum += h->mwh[n++];
    if (!n || wh <= 0) return -1;
    unsigned pct = (sum + n*wh*5)/(n*wh*10);
    return pct > 100 ? 100 : (int)pct;
}

// Accumulate 20 or more percentage points of continuous measured discharge.
// Call on every INA sample, with a fresh gauge, UPS and positive load required.
// A gap, a charging event or an abrupt gauge correction restarts the window.
static inline bool hw_discharge(hw_discharge_t *d, hw_history_t *h, int64_t now,
                                 bool valid, int pct, uint64_t energy, int wh)
{
    if (!valid || pct < 0 || pct > 100 || wh <= 0) {
        *d = (hw_discharge_t){0};
        return false;
    }
    bool recorded = false;
    if (d->start && now > d->prev && now - d->prev <= HW_INA_GAP &&
        energy >= d->baseline && pct <= d->last && d->last - pct <= 2) {
        unsigned delta = d->initial - pct;
        if (delta < 20) {
            d->prev = now;
            d->last = pct;
            return false;
        }
        // Convert mW ms to mWh before extrapolating to a full discharge.
        uint64_t mwh = (energy - d->baseline) / 3600000 * 100 / delta;
        if (now - d->start >= 600000 && mwh >= 100u*wh && mwh <= 1300u*wh &&
            h->drop <= 10000000 - delta) {
            memmove(h->mwh+1,h->mwh,(HW_WINDOWS-1)*sizeof(*h->mwh));
            memmove(h->points+1,h->points,HW_WINDOWS-1);
            h->mwh[0] = (uint32_t)mwh;
            h->points[0] = delta;
            h->drop += delta;
            recorded = true;
        }
    }
    *d = (hw_discharge_t){.start=now,.prev=now,.initial=pct,.last=pct,.baseline=energy};
    return recorded;
}
