#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../main/telemetry_core.h"

static telemetry_clock_t local_date(int year, int month, int day, int hour, int minute)
{
    struct tm local = {
        .tm_year = year - 1900, .tm_mon = month - 1, .tm_mday = day,
        .tm_hour = hour, .tm_min = minute, .tm_isdst = -1
    };
    time_t epoch = mktime(&local);
    assert(epoch != (time_t)-1);
    return telemetry_clock(epoch);
}

static void traffic_samples(void)
{
    traffic_book_t sampleBook={0};
    telemetry_clock_t feb=local_date(2024,2,29,12,0);
    traffic_record(&sampleBook,feb,(usage_t){.mobile=45});
    telemetry_clock_t march=local_date(2024,3,30,12,0);
    traffic_record(&sampleBook,march,(usage_t){.mobile=4});
    billing_t cycle=billing_cycle(&sampleBook,march,31);
    assert(cycle.length==31 && cycle.elapsed==31 && cycle.mobile==49);
    assert(billing_cycle(&sampleBook,(telemetry_clock_t){0},31).mobile==49);
    assert(!billing_cycle(&sampleBook,local_date(2024,3,31,0,0),31).mobile);
    assert(billing_cycle(&sampleBook,local_date(2025,1,1,0,0),31).elapsed==2);
    for (unsigned i=1;i<=31;i++) {
        for (unsigned n=1;n<=12;n++) {
            cycle=billing_cycle(&sampleBook,local_date(2024,n,1,0,0),i);
            assert(cycle.elapsed>=1 && cycle.elapsed<=cycle.length && cycle.length<=31 && cycle.length>=28);
        }
    }
    traffic_book_t book={0};
    const telemetry_clock_t before=local_date(2025,10,31,23,50), unsynced={0};
    traffic_record(&book,before,(usage_t){.mobile=123});
    traffic_record(&book,unsynced,(usage_t){.mobile=20});
    assert(billing_cycle(&book,unsynced,1).mobile==143);
    const telemetry_clock_t after=local_date(2025,11,1,0,5);
    traffic_record(&book,after,(usage_t){.mobile=10});
    assert(billing_cycle(&book,after,1).mobile==30);
    traffic_meter_t meter = {0};
    usage_t sample = traffic_sample(&meter, WAN_PPP, 125, 150);
    assert(sample.rx == 125 && sample.tx == 150 && sample.mobile == 275);
    sample = traffic_sample(&meter, WAN_ETH, 150, 175);
    assert(sample.mobile == 50); // the interval before failover used PPP
    sample = traffic_sample(&meter, WAN_WIFI, 180, 190);
    assert(sample.rx == 30 && sample.tx == 15 && !sample.mobile);
    sample = traffic_sample(&meter, WAN_RNDIS, 200, 300);
    assert(!sample.mobile);
    sample = traffic_sample(&meter, WAN_ECM, 0, 0); // CLI counters reset
    assert(!sample.rx && !sample.tx && !sample.mobile);
    sample = traffic_sample(&meter, WAN_RNDIS, 8, 9);
    assert(sample.mobile == 17);
    sample = traffic_sample(&meter, WAN_NONE, 9, 10);
    assert(sample.mobile == 2);
    sample = traffic_sample(&meter, WAN_PPP, 11, 12);
    assert(sample.mobile == 4);
    sample = traffic_sample(&meter, WAN_PPP, (1ULL << 32) + 99, 12);
    assert(sample.mobile == (1ULL << 32) + 88);
}

static void calendar(void)
{
    traffic_book_t book = {0};
    telemetry_clock_t unsynced = telemetry_clock(0);
    telemetry_clock_t sun = local_date(2024, 12, 29, 23, 59);
    telemetry_clock_t mon = local_date(2024, 12, 30, 0, 0);
    telemetry_clock_t wed = local_date(2025, 1, 1, 8, 0);
    assert(!unsynced.date && mon.date == 20241230 && sun.minute == 1439);
    assert(sun.number + 1 == mon.number && mon.number == wed.monday);
    assert(traffic_record(&book, sun, (usage_t){10, 20, 0}));
    assert(traffic_record(&book, mon, (usage_t){30, 40, 70}));
    traffic_totals_t totals = traffic_totals(&book, mon);
    assert(totals.day.rx == 30 && totals.week.rx == 30 && totals.month.rx == 40);
    assert(totals.month.tx == 60 && totals.month.mobile == 70);
    assert(!traffic_record(&book, unsynced, (usage_t){50, 60, 110}));
    assert(traffic_totals(&book, unsynced).day.tx == 60);
    assert(traffic_record(&book, wed, (usage_t){70, 80, 0}));
    assert(!traffic_record(&book, wed, (usage_t){0}));
    totals = traffic_totals(&book, wed);
    assert(totals.day.rx == 120 && totals.week.rx == 150 && totals.month.rx == 120);
    assert(totals.month.tx == 140 && totals.month.mobile == 110);
    // Clock corrected backwards, then forwards. Each day appears just once.
    assert(traffic_record(&book, mon, (usage_t){9, 0, 0}));
    assert(traffic_totals(&book, mon).month.rx == 49);
    assert(traffic_record(&book, wed, (usage_t){0}));
    assert(traffic_totals(&book, wed).week.rx == 159);
    // An interrupted checkpoint may include today's record in the archive.
    book.archive[wed.number % TRAFFIC_DAYS] = book.live.today;
    traffic_record(&book, wed, (usage_t){1, 0, 0});
    assert(traffic_totals(&book, wed).week.rx == 160);

    for (int d = 1; d <= 31; ++d) {
        telemetry_clock_t now = local_date(2025, 3, d, 0, 0);
        traffic_record(&book, now, (usage_t){d, 100, 100});
        assert(traffic_totals(&book, now).month.tx == (uint64_t)d * 100);
    }
    telemetry_clock_t april = local_date(2025, 4, 1, 0, 0);
    traffic_record(&book, april, (usage_t){1, 2, 3});
    totals = traffic_totals(&book, april);
    assert(totals.week.rx == 32 && totals.month.rx == 1 && totals.month.mobile == 3);
    assert(traffic_day(&book, april.number - 30)->date == 20250302);
    assert(!traffic_day(&book, wed.number));

    telemetry_clock_t leap = local_date(2024, 2, 29, 0, 0);
    assert(leap.number + 1 == local_date(2024, 3, 1, 0, 0).number);
    telemetry_clock_t dst = local_date(2025, 3, 9, 0, 0);
    telemetry_clock_t next = local_date(2025, 3, 10, 0, 0);
    assert(next.epoch - dst.epoch == 23 * 3600 && next.number == dst.number + 1);
}

static void fixed_periods(void)
{
    traffic_book_t book={0};
    telemetry_clock_t anchor=local_date(2024,2,29,12,0);
    assert(billing_anchor(20240229)==anchor.number && !billing_anchor(20230229));
    assert(!billing_anchor(20240015) && !billing_anchor(20241320));
    traffic_record(&book,anchor,(usage_t){.mobile=125});
    telemetry_clock_t end=local_date(2024,3,27,23,59); // spans a 23-hour day
    traffic_record(&book,end,(usage_t){.mobile=5});
    billing_t cycle=billing_period(&book,end,31,28,anchor.number);
    assert(cycle.elapsed==28 && cycle.first==anchor.number && cycle.mobile==130);
    assert(!billing_period(&book,local_date(2024,3,28,0,0),31,28,anchor.number).mobile);
    assert(billing_period(&book,local_date(2024,3,28,0,0),31,30,anchor.number).mobile==130);
    assert(billing_period(&book,local_date(2024,2,28,0,0),1,30,anchor.number).elapsed==30);
    traffic_record(&book,(telemetry_clock_t){0},(usage_t){.mobile=4});
    assert(billing_period(&book,(telemetry_clock_t){0},1,28,anchor.number).mobile==134);
}

static void alerts_and_restart(void)
{
    traffic_book_t book = {0};
    telemetry_clock_t now = local_date(2025, 1, 31, 23, 30);
    const uint64_t mib = 1ULL << 20;
    traffic_record(&book, now, (usage_t){0});
    assert(!traffic_alert(&book.live, 0, 10 * mib));
    assert(!traffic_alert(&book.live, 10, 8 * mib - 1));
    assert(traffic_alert(&book.live, 10, 8 * mib) == 80);
    assert(!traffic_alert(&book.live, 10, 9 * mib));
    assert(traffic_alert(&book.live, 10, 10 * mib) == 100);
    assert(!traffic_alert(&book.live, 10, 12 * mib));
    assert(!traffic_alert(&book.live, 20, 12 * mib) && !book.live.warning);
    assert(traffic_alert(&book.live, 20, 18 * mib) == 80);
    assert(!traffic_alert(&book.live, UINT32_MAX, 18 * mib));
    assert(traffic_alert(&book.live, 20, 20 * mib) == 100);
    traffic_record(&book, local_date(2025, 2, 1, 0, 0), (usage_t){0});
    assert(!book.live.warning);

    assert(!restart_due(telemetry_clock(0), 0, false, 0));
    assert(!restart_due(now, -1, false, 0));
    assert(!restart_due(now, 1409, false, 0));
    assert(!restart_due(now, 1410, true, 0));
    assert(restart_due(now, 1410, false, 20250130));
    assert(!restart_due(now, 1410, false, 20250131));
    assert(!restart_due(now, 1410, false, 20250201));
    assert(restart_due(local_date(2025, 2, 1, 0, 0), 0, false, 20250131));
}

static void outages(void)
{
    outage_log_t log = {0};
    outage_change_t change = outages_update(&log, WAN_NONE, RB_LINK_DOWN, 0, 1);
    assert(!change.started && !log.active); // give DHCP a chance on boot
    change = outages_update(&log, WAN_NONE, RB_LINK_DOWN, 0, 31);
    assert(change.started && log.active && !log.rows[0].start);
    change = outages_update(&log, WAN_ETH, RB_UNKNOWN, 0, 45);
    assert(!change.ended && log.active && log.rows[0].seconds == 14);
    change = outages_update(&log, WAN_ETH, RB_OK, 1800000000, 50);
    assert(change.ended && !change.switched && !log.active);
    assert(log.rows[0].start == 1799999981 && change.seconds == 19);
    change = outages_update(&log, WAN_ETH, RB_INTERNET_DOWN, 1800000010, 60);
    assert(change.started && log.rows[0].reason == RB_INTERNET_DOWN);
    change = outages_update(&log, WAN_NONE, RB_LINK_DOWN, 1800000020, 70);
    assert(!change.started && !change.switched);
    change = outages_update(&log, WAN_PPP, RB_UNKNOWN, 1800010020, 80);
    assert(change.switched && log.active && log.rows[1].reason == OUTAGE_SWITCH);
    change = outages_update(&log, WAN_PPP, RB_OK, 1800010030, 90);
    assert(change.ended && change.seconds == 30 && !change.switched);
    assert(!outages_update(&log, WAN_PPP, RB_OK, 0, 91).ended);
    for (int i = 0; i < 20; i++) {
        change = outages_update(&log, WAN_PPP, RB_DNS_DOWN, 0, 100 + 10 * i);
        assert(change.started);
        change = outages_update(&log, WAN_PPP, RB_OK, 0, 105 + 10 * i);
        assert(change.ended && change.seconds == 5);
    }
    assert(log.rows[OUTAGE_COUNT - 1].reason == RB_DNS_DOWN);
}

int main(void)
{
    assert(!setenv("TZ", "EST5EDT,M3.2.0/2,M11.1.0/2", 1));
    tzset();
    traffic_samples();
    calendar();
    fixed_periods();
    alerts_and_restart();
    outages();
    puts("Telemetry tests passed");
}
