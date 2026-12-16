#include <assert.h>
#include <stdio.h>
#include "../main/policy_core.h"

static void addresses(void)
{
    uint8_t mac[6];
    assert(!policy_parse_mac(NULL, mac));
    assert(!policy_parse_mac("00:00:00:00:00:00", mac));
    assert(!policy_parse_mac("01:20:30:40:50:60", mac));
    assert(!policy_parse_mac("ff:ff:ff:ff:ff:ff", mac));
    assert(!policy_parse_mac("02:20:30:40:50:6x", mac));
    assert(!policy_parse_mac("02:20:30:40:50:6", mac));
    assert(!policy_parse_mac("02:20:30:40:50:60x", mac));
    assert(!policy_parse_mac("02-20:30:40:50:60", mac));
    assert(policy_parse_mac("02:Bb:30:40:5F:60", mac));
    assert(!memcmp(mac, (uint8_t[]){2, 187, 48, 64, 95, 96}, 6));

    uint8_t frame[POLICY_HEADER_LEN] = { [12] = 0x08, [14] = 0x45 };
    const uint8_t ap[] = {192, 168, 4, 1};
    const uint8_t remote[] = {1, 1, 1, 1};
    uint32_t ip;
    memcpy(&ip, ap, 4);
    memcpy(frame+6, mac, 6);
    memcpy(frame+30, remote, 4);
    assert(policy_frame_mac(frame, false, ip) == frame+6);
    memcpy(frame+30, ap, 4);
    assert(!policy_frame_mac(frame, false, ip));  /* Administration */
    memset(frame+30, 255, 4);
    assert(!policy_frame_mac(frame, false, ip));  /* DHCP */
    memcpy(frame, mac, 6);
    memcpy(frame+26, ap, 4);
    assert(!policy_frame_mac(frame, true, ip));
    memcpy(frame+26, remote, 4);
    assert(policy_frame_mac(frame, true, ip) == frame);
    frame[13] = 6;
    assert(!policy_frame_mac(frame, true, ip));   /* ARP */
}

static void schedules(void)
{
    policy_rule_t rule = { .start = 480, .end = 600 };
    policy_time_t now = {0};
    assert(policy_in_window(&rule, now));
    rule.days = 1;
    assert(!policy_in_window(&rule, now));
    now.date = 20260105;
    now.minute = 479;
    assert(!policy_in_window(&rule, now));
    now.minute = 480;
    assert(policy_in_window(&rule, now));
    now.minute = 599;
    assert(policy_in_window(&rule, now));
    now.minute = 600;
    assert(!policy_in_window(&rule, now));
    rule.end = rule.start;
    assert(policy_in_window(&rule, now));
    now.weekday = 1;
    assert(!policy_in_window(&rule, now));

    /* Sunday and Tuesday, 23:00 until 01:00 on the following day. */
    rule.days = 0x42;
    rule.start = 1380;
    rule.end = 60;
    for (unsigned day = 0; day < 7; ++day) {
        now.weekday = day;
        for (unsigned minute = 0; minute < 1440; ++minute) {
            now.minute = minute;
            bool expected = ((day == 6 || day == 1) && minute >= 1380) ||
                            ((day == 0 || day == 2) && minute < 60);
            assert(policy_in_window(&rule, now) == expected);
        }
    }
}

static void rate_limits(void)
{
    policy_time_t now = {0};
    policy_slot_t a = {.record.rule = {.down = 1, .up = 2}};
    policy_slot_t b = a;
    assert(policy_accept(&a, now, true, 1536, 100));
    assert(!policy_accept(&a, now, true, 100, 100));
    assert(policy_accept(&a, now, false, 1536, 100));
    assert(policy_accept(&b, now, true, 1536, 100));
    /* A rejected packet cannot consume credit. A stale timestamp cannot refill. */
    assert(!policy_accept(&a, now, true, 100, 800099));
    assert(!policy_accept(&a, now, true, 100, 99));
    assert(policy_accept(&a, now, true, 100, 800100));
    assert(policy_accept(&a, now, false, 200, 800100));
    assert(a.record.day_bytes == 3372 && b.record.day_bytes == 1536);

    policy_bucket_t bucket = {0};
    /* 1000 kbit/s supplies 12,500 bytes per 100 ms. */
    assert(policy_take(&bucket, 1000, 12500, 1));
    assert(!policy_take(&bucket, 1000, 1, 1));
    for (unsigned us = 9; us <= 800001; us += 8)
        assert(policy_take(&bucket, 1000, 1, us));
    assert(!policy_take(&bucket, 1000, 1, 800001));
    assert(!policy_take(&bucket, 1000, 12501, UINT64_MAX));
    assert(policy_take(&bucket, 1000, 12500, UINT64_MAX));
    assert(policy_take(&bucket, 0, UINT16_MAX, UINT64_MAX));
}

static void quotas(void)
{
    policy_time_t now = {0};
    policy_slot_t slot = {.record.rule = {.daily = 1, .monthly = 2}};
    slot.record.rule.blocked = 1;
    assert(!policy_accept(&slot, now, true, 100, 1));
    slot.record.rule.blocked = 0;
    assert(policy_accept(&slot, now, false, 100, 1));
    now.date = 20251230;
    policy_rollover(&slot, now.date);
    assert(slot.record.day_bytes == 100 && slot.record.month_bytes == 100);
    slot.record.day_bytes = slot.record.month_bytes = POLICY_MIB - 100;
    slot.urgent = false;
    assert(!policy_accept(&slot, now, true, 101, 2) && slot.urgent);
    assert(policy_accept(&slot, now, false, 100, 3));
    assert(!policy_accept(&slot, now, true, 1, 4));
    assert(slot.record.day_bytes == POLICY_MIB && slot.record.month_bytes == POLICY_MIB);
    policy_rollover(&slot, 0);
    policy_rollover(&slot, 20251229);
    policy_rollover(&slot, 20251230);
    assert(!policy_accept(&slot, now, true, 1, 5));
    now.date = 20251231;
    policy_rollover(&slot, now.date);
    assert(!slot.record.day_bytes && slot.record.month_bytes == POLICY_MIB);
    slot.record.rule.daily = 0;
    for (int i = 0; i < 1024; ++i)
        assert(policy_accept(&slot, now, i % 2, 1024, 6));
    assert(!policy_accept(&slot, now, false, 1, 7));
    now.date = 20260101;
    policy_rollover(&slot, now.date);
    assert(!slot.record.day_bytes && !slot.record.month_bytes);
    assert(policy_accept(&slot, now, true, 1514, 8));

    slot.record.rule.monthly = 10000;
    slot.record.month_bytes = 10000 * POLICY_MIB - 400;
    assert(policy_accept(&slot, now, true, 400, 9));
    assert(!policy_accept(&slot, now, true, 400, 10));

    /* Cold boot with a saved date. Don't lose traffic from before SNTP. */
    now.date = 0;
    slot.record.rule.monthly = 0;
    assert(policy_accept(&slot, now, true, 123, 11));
    policy_rollover(&slot, 0);
    assert(slot.record.month_bytes == 10000 * POLICY_MIB + 123);
    policy_rollover(&slot, 20260201);
    assert(slot.record.day_bytes == 123 && slot.record.month_bytes == 123);
    assert(policy_accept(&slot, now, false, 456, 12));
    policy_rollover(&slot, 20260202);
    assert(slot.record.day_bytes == 456 && slot.record.month_bytes == 579);
    policy_rollover(&slot, 20260203);
    assert(slot.record.day_bytes == 0 && slot.record.month_bytes == 579);
}

int main(void)
{
    addresses();
    schedules();
    rate_limits();
    quotas();
    puts("Client policy tests passed");
    return 0;
}
