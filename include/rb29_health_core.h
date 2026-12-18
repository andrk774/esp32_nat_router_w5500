#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "router_settings.h"

static inline bool rb29_overlap(uint32_t a,uint32_t ma,uint32_t b,uint32_t mb)
{
    return a && b && ma && mb && !((a^b)&ma&mb);
}
static inline bool rb29_cgnat(uint32_t addr)
{
    return (ntohl(addr)&0xffc00000u)==0x64400000u;
}
// Only the active WAN feeds the mobile allowance counters.
static inline bool rb29_test_allowed(bool metered,bool selected,bool blocked)
{
    return !metered || (selected && !blocked);
}
static inline bool rb29_target(const char *s)
{
    uint32_t a;
    if (!parse_ipv4(s,&a)) return false;
    unsigned top=a>>24;
    return top && top!=10 && top!=127 && top<224 && (a>>16)!=0xc0a8 && (a>>20)!=0xac1 &&
           (a>>16)!=0xa9fe && (a>>22)!=0x191 && (a>>17)!=0x6309 && (a>>8)!=0xc00000;
}
static inline uint32_t rb29_migrate(uint32_t addr,uint32_t prev,uint32_t next)
{
    if (!addr) return 0; // a block entry
    uint32_t mask=htonl(0xffffff00u);
    uint32_t host=addr&~mask;
    if (((addr^prev)&mask) || !host || host==~mask || host==(next&~mask)) return UINT32_MAX;
    return (next&mask)|host;
}

typedef struct { int64_t start,until; unsigned count; } rb29_guard_t;
static inline bool rb29_hold(rb29_guard_t *g,int64_t now,bool switch_link,bool current_ok,bool explicit)
{
    if (!switch_link) return false;
    if (now<g->until && current_ok && !explicit) return true;
    if (!g->count || now-g->start>120) {g->count=0;g->start=now;}
    if (++g->count>=4) {g->until=now+300;g->count=0;}
    return false;
}
typedef struct { int32_t values[12]; unsigned n; } rb29_window_t;
static inline void rb29_observe(rb29_window_t *w,int32_t v)
{
    if (w->n<12) w->n++;
    else memmove(w->values,w->values+1,11*sizeof(*w->values));
    w->values[w->n-1]=v;
}
static inline int rb29_jitter(const rb29_window_t *w)
{
    if (w->n<2) return -1;
    int64_t sum=0;
    for (unsigned i=1;i<w->n;i++) {
        int64_t d=(int64_t)w->values[i]-w->values[i-1];
        sum+=d<0?-d:d;
    }
    return sum/(w->n-1);
}
static inline bool rb29_leak(const rb29_window_t *w)
{
    if (w->n<12 || w->values[0]-w->values[11]<8192) return false;
    unsigned declines=0;
    for (unsigned i=1;i<12;i++) declines+=w->values[i]<w->values[i-1];
    return declines>=9 && w->values[11]<=w->values[10];
}
