/* Calendar, traffic and outage accounting shared by the WAN task and host tests. */
#pragma once

#include <time.h>
#include "router_logic.h"
#include "rb_services.h"

#define TRAFFIC_DAYS 31
#define OUTAGE_COUNT 12

typedef struct {
    int64_t epoch;
    uint32_t date, number, monday;
    int minute;
} telemetry_clock_t;

static inline telemetry_clock_t telemetry_clock(time_t now)
{
    struct tm local;
    // Match router_status clock readiness. A local day can span 23 or 25 hours.
    if (now < 1704067200 || !localtime_r(&now, &local) || local.tm_year > 8099)
        return (telemetry_clock_t){0};
    uint32_t year = local.tm_year + 1900;
    uint32_t y = year - 1;
    uint32_t number = 365*y + y/4 - y/100 + y/400 + local.tm_yday + 1;
    return (telemetry_clock_t){
        .epoch = now,
        .date = year * 10000 + (local.tm_mon + 1) * 100 + local.tm_mday,
        .number = number, .monday = number - (local.tm_wday + 6) % 7,
        .minute = local.tm_hour * 60 + local.tm_min
    };
}

typedef struct { uint64_t rx, tx, mobile; } usage_t;
typedef struct { uint64_t rx, tx; int mode; } traffic_meter_t;
typedef struct { usage_t usage; uint32_t date, number; } traffic_day_t;
typedef struct {
    traffic_day_t today;
    usage_t pending; // before clock synchronization, including across restarts
    uint32_t warned_limit, last_restart;
    uint8_t warning;
} traffic_live_t;
typedef struct {
    traffic_live_t live;
    traffic_day_t archive[TRAFFIC_DAYS];
} traffic_book_t;
typedef struct { usage_t day, week, month; } traffic_totals_t;

static inline usage_t traffic_sample(traffic_meter_t *meter, int mode, uint64_t rx, uint64_t tx)
{
    // The CLI can clear the cumulative counters. On a route change the
    // elapsed interval still belongs to the previously selected uplink.
    uint64_t down = rx >= meter->rx ? rx - meter->rx : rx;
    uint64_t up = tx >= meter->tx ? tx - meter->tx : tx;
    int route = meter->mode == WAN_NONE ? mode : meter->mode;
    bool mobile = route == WAN_PPP || route == WAN_RNDIS || route == WAN_ECM;
    *meter = (traffic_meter_t){rx, tx, mode};
    return (usage_t){down, up, mobile ? down + up : 0};
}

static inline void usage_add(usage_t *total, usage_t delta)
{
    total->rx += delta.rx;
    total->tx += delta.tx;
    total->mobile += delta.mobile;
}

static inline const traffic_day_t *traffic_day(const traffic_book_t *book, uint32_t number)
{
    if (book->live.today.number == number) return &book->live.today;
    const traffic_day_t *day = &book->archive[number % TRAFFIC_DAYS];
    return day->number == number ? day : NULL;
}

// Return true when the archive needs a checkpoint. An older calendar date
// can recur after a time zone change, so resume that day's saved totals.
static inline bool traffic_record(traffic_book_t *book, telemetry_clock_t now, usage_t delta)
{
    traffic_live_t *live = &book->live;
    if (!now.date) {
        usage_add(&live->pending, delta);
        return false;
    }
    bool rollover = live->today.number != now.number;
    if (rollover) {
        if (live->today.date / 100 != now.date / 100) live->warning = 0;
        if (live->today.number)
            book->archive[live->today.number % TRAFFIC_DAYS] = live->today;
        const traffic_day_t *saved = traffic_day(book, now.number);
        live->today = saved ? *saved : (traffic_day_t){.date = now.date, .number = now.number};
    }
    usage_add(&live->today.usage, live->pending);
    live->pending = (usage_t){0};
    usage_add(&live->today.usage, delta);
    return rollover;
}

static inline traffic_totals_t traffic_totals(const traffic_book_t *book, telemetry_clock_t now)
{
    if (!now.date) {
        usage_t pending = book->live.pending;
        return (traffic_totals_t){pending, pending, pending};
    }
    traffic_totals_t totals = {0};
    for (unsigned age = 0; age < TRAFFIC_DAYS; ++age) {
        const traffic_day_t *day = traffic_day(book, now.number - age);
        if (!day) continue;
        if (!age) totals.day = day->usage;
        if (day->number >= now.monday) usage_add(&totals.week, day->usage);
        if (day->date / 100 == now.date / 100) usage_add(&totals.month, day->usage);
    }
    return totals;
}

typedef struct {
    unsigned first, length, elapsed;
    uint64_t mobile;
} billing_t;

static inline unsigned month_length(unsigned year, unsigned month)
{
    static const unsigned char days[12]={31,28,31,30,31,30,31,31,30,31,30,31};
    if (month==2 && !(year%4) && (year%100 || !(year%400))) return 29;
    return days[month-1];
}

// Validate a civil date without normalizing invalid dates through mktime.
static inline uint32_t billing_anchor(uint32_t date)
{
    unsigned year=date/10000,month=date/100%100,day=date%100;
    if (year<2024 || year>2099 || !month || month>12 || !day || day>month_length(year,month)) return 0;
    unsigned y=year-1;
    uint32_t number=365*y+y/4-y/100+y/400+day;
    for (unsigned m=1;m<month;m++) number+=month_length(year,m);
    return number;
}

// 29–31 become the last calendar day in a shorter month. Use local day
// numbers so clock changes never add or remove an hour of allowance.
static inline billing_t billing_window(telemetry_clock_t now, unsigned day,
                                       unsigned fixed, uint32_t anchor)
{
    billing_t cycle={0};
    if (now.number && anchor && (fixed==28 || fixed==30)) {
        cycle.length=fixed;
        // A future anchor is also a valid renewal date.
        cycle.elapsed=1+(now.number%fixed+fixed-anchor%fixed)%fixed;
        cycle.first=now.number+1-cycle.elapsed;
        return cycle;
    }
    unsigned year=now.date/10000,month=now.date/100%100,d=now.date%100;
    if (!year || !month || month>12 || !d || d>31 || !now.number) return cycle;
    if (!day || day>31) day=1;
    unsigned span=month_length(year,month);
    unsigned start=day<span ? day : span;
    if (d>=start) {
        unsigned next=month_length(year+(month==12),month==12?1:month+1);
        cycle.elapsed=d-start+1;
        cycle.length=span-start+(day<next ? day : next);
    } else {
        unsigned prev=month_length(year-(month==1),month==1?12:month-1);
        unsigned prior=day<prev ? day : prev;
        cycle.elapsed=d+prev-prior+1;
        cycle.length=prev-prior+start;
    }
    cycle.first=now.number+1-cycle.elapsed;
    return cycle;
}

static inline billing_t billing_period(const traffic_book_t *book, telemetry_clock_t now,
                                       unsigned day, unsigned fixed, uint32_t anchor)
{
    bool pending=!now.date;
    if (pending) {
        now.date=book->live.today.date;
        now.number=book->live.today.number;
    }
    billing_t cycle=billing_window(now,day,fixed,anchor);
    if (pending) cycle.mobile=book->live.pending.mobile;
    for (unsigned age=0;age<cycle.elapsed && age<TRAFFIC_DAYS;age++) {
        const traffic_day_t *entry=traffic_day(book,now.number-age);
        if (entry) cycle.mobile+=entry->usage.mobile;
    }
    return cycle;
}

static inline billing_t billing_cycle(const traffic_book_t *book, telemetry_clock_t now, unsigned day)
{
    return billing_period(book,now,day,0,0);
}

static inline unsigned traffic_alert(traffic_live_t *live, uint32_t limit_mib, uint64_t used)
{
    uint64_t limit = (uint64_t)limit_mib << 20;
    unsigned level = !limit ? 0 : used >= limit ? 100 : used >= limit - limit / 5 ? 80 : 0;
    bool notify = level > live->warning || live->warned_limit != limit_mib;
    live->warned_limit = limit_mib;
    live->warning = level;
    return notify ? level : 0;
}

static inline bool restart_due(telemetry_clock_t now, int minute, bool trial, uint32_t last_restart)
{
    return !trial && now.date > last_restart && now.minute == minute;
}

enum { OUTAGE_SWITCH = RB_DNS_DOWN + 1 };
typedef struct { int64_t start; uint32_t seconds; uint8_t reason; } outage_t;
typedef struct {
    outage_t rows[OUTAGE_COUNT];
    int64_t began;
    int last_mode;
    bool active;
} outage_log_t;
typedef struct { bool started, ended, switched; uint32_t seconds; } outage_change_t;

static inline void outage_append(outage_log_t *log, int64_t epoch, int reason)
{
    // Keep an ongoing incident at the top during a failover.
    unsigned first = log->active ? 1 : 0;
    memmove(&log->rows[first + 1], &log->rows[first],
            (OUTAGE_COUNT - first - 1) * sizeof(outage_t));
    log->rows[first] = (outage_t){.start = epoch, .reason = reason};
}

static inline outage_change_t outages_update(outage_log_t *log, int mode, int reason,
                                             int64_t epoch, int64_t uptime)
{
    outage_change_t change = {0};
    if (mode != WAN_NONE) {
        if (log->last_mode && mode != log->last_mode) {
            outage_append(log, epoch, OUTAGE_SWITCH);
            change.switched = true;
        }
        log->last_mode = mode;
    }
    // Allow the initial link and DHCP lease to come up before reporting loss.
    if (!log->last_mode && uptime < 30) return change;
    if (log->active) {
        outage_t *row = &log->rows[0];
        int64_t elapsed = uptime - log->began;
        row->seconds = elapsed > UINT32_MAX ? UINT32_MAX : (uint32_t)elapsed;
        if (!row->start && epoch > elapsed) row->start = epoch - elapsed;
        if (reason == RB_OK) {
            log->active = false;
            change.ended = true;
            change.seconds = row->seconds;
        }
    } else if (reason == RB_LINK_DOWN || reason == RB_INTERNET_DOWN || reason == RB_DNS_DOWN) {
        outage_append(log, epoch, reason);
        log->active = true;
        log->began = uptime;
        change.started = true;
    }
    return change;
}
