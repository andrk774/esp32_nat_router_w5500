#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

enum { RB31_DEPTH=8, RB31_PEERS=16, RB31_MAGIC=0x52333142 };
typedef struct {uint32_t sec,heap,largest,stalled,tx_errors;} rb31_snap_t;
typedef struct {
    uint32_t magic,count,next,check;
    rb31_snap_t data[RB31_DEPTH];
} rb31_ring_t;

// Detect uninitialized RTC RAM or a reset during sampling. No user data.
static inline uint32_t rb31_check(const rb31_ring_t *r)
{
    uint32_t sum=r->count*19u+r->next;
    const unsigned char *p=(const unsigned char *)r->data;
    for (unsigned i=0;i<sizeof(r->data);i++) sum=33u*sum+p[i];
    return sum;
}
static inline bool rb31_valid(const rb31_ring_t *r)
{
    return r->magic==RB31_MAGIC && r->count && r->count<=RB31_DEPTH &&
        r->next<RB31_DEPTH && r->check==rb31_check(r);
}
static inline void rb31_append(rb31_ring_t *r,rb31_snap_t s)
{
    if (!rb31_valid(r)) *r=(rb31_ring_t){.magic=RB31_MAGIC};
    r->data[r->next]=s;
    r->next=(r->next+1)%RB31_DEPTH;
    if (r->count<RB31_DEPTH) r->count++;
    r->check=rb31_check(r);
}
static inline rb31_snap_t rb31_recent(const rb31_ring_t *r,unsigned i)
{
    return r->data[(r->next+RB31_DEPTH-1-i)%RB31_DEPTH];
}

static inline bool rb31_stalled(uint32_t now,uint32_t last,unsigned limit)
{
    return last && (int32_t)(now-last)>(int32_t)limit;
}
typedef struct {uint8_t mac[6];unsigned count,first;} rb31_peer_t;
static inline bool rb31_drop(rb31_peer_t *p,const uint8_t mac[6],unsigned now)
{
    unsigned slot=0;
    for (unsigned i=0;i<RB31_PEERS;i++) {
        if (p[i].count && !memcmp(p[i].mac,mac,6)) {slot=i;break;}
        if (!p[i].count || now-p[i].first>now-p[slot].first) slot=i;
    }
    rb31_peer_t *v=p+slot;
    if (!v->count || memcmp(v->mac,mac,6) || now-v->first>=600) {
        memcpy(v->mac,mac,6);
        v->first=now;
        v->count=0;
    }
    return ++v->count==3;
}

typedef struct {uint32_t stamp,n,sum[3];} rb31_hour_t;
typedef struct {rb31_hour_t hour[24];} rb31_hist_t;
static inline void rb31_scan_add(rb31_hist_t *h,unsigned hour,const uint32_t *costs)
{
    if (hour<473352) return; // clock not synchronized
    rb31_hour_t *v=&h->hour[hour%24];
    if (v->stamp!=hour) *v=(rb31_hour_t){.stamp=hour};
    if (v->n<65535) {
        for (unsigned i=0;i<3;i++) v->sum[i]+=costs[i]>65535 ? 65535 : costs[i];
        v->n++;
    }
}
