#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { RB32_POINTS=16, RB32_RESERVE=12*1024 };
typedef struct { uint32_t sec,bytes; } rb32_point_t;
typedef struct { rb32_point_t points[RB32_POINTS]; unsigned n; } rb32_window_t;
typedef struct { unsigned rate; int eta; } rb32_estimate_t;

static inline void rb32_observe(rb32_window_t *w,unsigned sec,unsigned bytes)
{
    if (w->n && sec-w->points[w->n-1].sec>120) w->n=0;
    if (w->n==RB32_POINTS) {
        --w->n;
        memmove(w->points,w->points+1,w->n*sizeof(*w->points));
    }
    w->points[w->n++]=(rb32_point_t){sec,bytes};
}

// Both halves must trend in the same direction. A single cache fill, a
// sawtooth or a recent rebound should not produce a countdown or accusation.
static inline unsigned rb32_change(const rb32_window_t *w,int direction)
{
    const rb32_point_t *p=w->points;
    if (w->n<11) return 0;
    unsigned end=w->n-1, split=w->n/2;
    int64_t delta=((int64_t)p[end].bytes-p[0].bytes)*direction;
    if (p[end].sec-p[0].sec<600 || delta<1024 ||
        ((int64_t)p[split].bytes-p[0].bytes)*direction < delta/5 ||
        ((int64_t)p[end].bytes-p[split].bytes)*direction < delta/5) return 0;
    unsigned moving=0;
    int64_t total=0;
    for (unsigned i=1;i<=end;i++) {
        int64_t diff=((int64_t)p[i].bytes-p[i-1].bytes)*direction;
        if (diff>0) ++moving;
        total+=diff<0 ? -diff : diff;
    }
    return moving*2>=end && total<=2*delta ? (unsigned)delta : 0;
}

static inline unsigned rb32_growth(const rb32_window_t *w)
{
    return rb32_change(w,1);
}

static inline rb32_estimate_t rb32_forecast(const rb32_window_t *w)
{
    rb32_estimate_t estimate={.eta=-1};
    if (!w->n) return estimate;
    rb32_point_t end=w->points[w->n-1];
    if (end.bytes<=RB32_RESERVE) estimate.eta=0;
    unsigned loss=rb32_change(w,-1);
    if (!loss) return estimate;
    unsigned elapsed=end.sec-w->points[0].sec;
    estimate.rate=(uint64_t)loss*3600/elapsed;
    if (end.bytes>RB32_RESERVE) {
        uint64_t seconds=(uint64_t)(end.bytes-RB32_RESERVE)*elapsed/loss;
        if (seconds<=INT32_MAX) estimate.eta=seconds;
    }
    return estimate;
}

enum { RB32_IDLE,RB32_OK,RB32_SUSPECT,RB32_HUNG,RB32_BLOCKED,RB32_COOLDOWN,
       RB32_EXHAUSTED,RB32_RECOVERING };
typedef struct {
    unsigned session,sample;
    bool silent,up,verified;
} rb32_poll_t;
typedef struct {
    unsigned session,sample,first,failures,cycles,next,state;
    bool verified;
} rb32_usb_t;

// Worker-owned. Repeated status reads cannot advance a failure streak.
// The per-boot budget and cooldown survive USB re-enumeration and unplug.
static inline bool rb32_usb_observe(rb32_usb_t *s,unsigned now,rb32_poll_t p,
                                    bool enabled,bool allowed)
{
    if (!p.session || p.session!=s->session)
        *s=(rb32_usb_t){.session=p.session,.cycles=s->cycles,.next=s->next};
    if (!p.session || !p.sample || p.sample==s->sample) return false;
    s->sample=p.sample;
    if (!p.silent || p.up) {
        if (!p.silent) s->verified=p.verified;
        s->failures=0;
        s->state=p.silent ? RB32_SUSPECT : RB32_OK;
        return false;
    }
    if (!s->failures++) s->first=now;
    if (s->failures<3 || now-s->first<90) s->state=RB32_SUSPECT;
    else if (!s->verified || (enabled && !allowed)) s->state=RB32_BLOCKED;
    else if (!enabled) s->state=RB32_HUNG;
    else if (s->cycles>=2) s->state=RB32_EXHAUSTED;
    else if (s->next && (int32_t)(s->next-now)>0) s->state=RB32_COOLDOWN;
    else {
        s->state=RB32_RECOVERING;
        s->next=now+600;
        ++s->cycles;
        return true;
    }
    return false;
}

// A single DNS name. The scheme, port and path are fixed by the firmware.
static inline bool rb32_hostname(const char *host)
{
    if (!host || !*host || strlen(host)>96) return false;
    const char *label=host;
    for (const char *p=host;;p++) {
        if (!*p || *p=='.') {
            if (p==label || p-label>63 || *label=='-' || p[-1]=='-') return false;
            if (!*p) break;
            label=p+1;
        } else if (!strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-",*p))
            return false;
    }
    size_t n=strspn(label,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ");
    return label!=host && n>=2 && !label[n];
}
