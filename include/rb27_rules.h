#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

// One HTTP task. Keep a bounded table to avoid flash writes on bad logins.
typedef struct { char ip[16]; int64_t since; unsigned failed; } login_slot_t;
typedef struct { login_slot_t entries[16]; } login_limits_t;

static inline login_slot_t *login_slot(login_limits_t *table, const char *ip, int64_t sec)
{
    login_slot_t *oldest = &table->entries[0];
    for (size_t i=0;i<16;i++) {
        login_slot_t *item=&table->entries[i];
        if (!strcmp(item->ip,ip)) {
            if (sec-item->since>=60) { item->failed=0; item->since=sec; }
            return item;
        }
        if (!item->failed || item->since<oldest->since) oldest=item;
    }
    *oldest=(login_slot_t){.since=sec};
    size_t n=strlen(ip);
    if (n>=sizeof(oldest->ip)) n=sizeof(oldest->ip)-1;
    memcpy(oldest->ip,ip,n);
    return oldest;
}

static inline unsigned boot_failures(unsigned previous, bool crash)
{
    return !crash ? 0 : previous >= 2 ? 3 : previous+1;
}

static inline bool limit_reached(bool stop, uint32_t mib, uint64_t used)
{
    return stop && mib && used >= (uint64_t)mib*1048576;
}

// An explicit preference never prevents failover. -1 means automatic.
static inline int select_route(int normal, int preferred, bool backup, bool wired,
                               bool primary, bool secondary, bool limited)
{
    if (limited && !wired) return -1;
    if (backup && limited) return primary ? 0 : -1;
    if (backup && ((preferred==1 && secondary) || (preferred==0 && primary))) return preferred;
    return normal;
}
