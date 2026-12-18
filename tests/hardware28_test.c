#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../main/rb27_hardware_core.h"
#include "../main/rb27_hardware_log.h"
#include "../main/rb27_hardware_bme.h"

static void config_tests(void)
{
    hw_config_t c = hw_defaults();
    assert(hw_valid(&c) && hw_pins(&c) == 0);
    uint8_t old[] = {1, 1, 0, 0, 1, 0, 0, 1, 25};
    memcpy(&c, old, HW_V1_SIZE);
    assert(hw_valid(&c) && c.shunt_mohm == 25 && hw_pins(&c) == (HW_I2C | HW_TF | HW_POWER));
    c.fan = 1;
    assert(!hw_valid(&c));
    c.version = 2;
    assert(!hw_valid(&c));
    c.bme = c.gauge = 1;
    c.relays = 1;
    assert(hw_valid(&c));
    assert(hw_pins(&c) == (HW_I2C | HW_TF | HW_POWER | HW_FAN | HW_RELAYS));
    assert(hw_oled_conflict(hw_pins(&c), 40, 41));
    c.buttons = 1;
    assert(!hw_valid(&c));
    c.buttons = 0;
    c.saver = 1;
    assert(!hw_valid(&c));
    c.ups = 1;
    c.retention = 31;
    assert(hw_valid(&c));
    c.tf = 0;
    assert(!hw_valid(&c));
    c.tf = 1;
    c.retention = 32;
    assert(!hw_valid(&c));
    c.retention = 0;
    c.fan_c = 81;
    assert(!hw_valid(&c));
    c.fan_c = 40;
    c.low_pct = 4;
    assert(!hw_valid(&c));
}

static void sensor_tests(void)
{
    float c, rh;
    const uint8_t t[] = {112,107,67,103,24,252};
    const uint8_t h[] = {106,1,0,20,37,3,30}; // H2=362, H4=325, H5=50
    uint8_t raw[] = {0x7e,0xed,0x00,0x88,0xb8};
    assert(bme_compensate(t, 75, h, raw, &c, &rh));
    assert(c > 25.08f && c < 25.09f && rh > 78.45f && rh < 78.46f);
    assert(bme_signed12(0xfff) == -1 && bme_signed12(0x800) == -2048);
    raw[3] = raw[4] = 0;
    assert(bme_compensate(t, 75, h, raw, &c, &rh) && rh == 0);
    raw[3] = 0x80;
    assert(!bme_compensate(t, 75, h, raw, &c, &rh));
    memset(raw, 0, sizeof(raw));
    raw[0] = 0x80;
    assert(!bme_compensate(t, 75, h, raw, &c, &rh));
    int mv, pct;
    assert(hw_charge(0x0012, 51200, 50*256 + 128, &mv, &pct) && mv == 4000 && pct == 51);
    assert(hw_charge(0x0011, 53760, 101*256, &mv, &pct) && mv == 4200 && pct == 100);
    assert(!hw_charge(0x0012, 0, 0, &mv, &pct));
    assert(!hw_charge(0xffff, 51200, 0, &mv, &pct));
    assert(!hw_charge(0x0012, 51200, 65535, &mv, &pct));
}

static void control_tests(void)
{
    assert(hw_fan(false, false, 0, 40));
    assert(!hw_fan(false, true, 3990, 40));
    assert(hw_fan(false, true, 4000, 40));
    assert(hw_fan(true, true, 3710, 40));
    assert(!hw_fan(true, true, 3700, 40));
    assert(hw_gauge_low(false, 20, 20) && hw_gauge_low(true, 24, 20));
    assert(!hw_gauge_low(true, 25, 20));
    assert(!hw_relay_allowed(-1, true, false, false, false, 1000, 1000));
    assert(!hw_relay_allowed(2, true, false, false, false, 1000, 1000));
    assert(!hw_relay_allowed(1, true, true, false, false, 1000, 1000));
    assert(!hw_relay_allowed(1, true, true, true, true, 1000, 1000));
    assert(hw_relay_allowed(1, true, true, true, false, 1000, 1000));
    assert(hw_relay_allowed(-1, false, false, false, false, 1000, 1000));
    assert(hw_rgb_event(true, false, false, -1, false) == RGB_ONLINE);
    assert(hw_rgb_event(true, true, false, 0, false) == RGB_TRAFFIC);
    assert(hw_rgb_event(false, true, false, 0, false) == RGB_OFFLINE);
    assert(hw_rgb_event(false, true, false, 1, false) == RGB_UPS);
    assert(hw_rgb_event(false, true, true, 1, false) == RGB_HOT);
    assert(hw_rgb_event(true, true, true, 1, true) == RGB_LOW);
    assert(hw_rgb_event(true, true, true, 3, false) == RGB_LOW);
    assert(hw_relay_left(0, 1050) == 0);
    assert(hw_relay_left(2600, 1000) == 2);
    assert(hw_relay_left(1000, 1200) == 1);
    assert(!hw_relay_expired(0, 10, true, false));
    assert(!hw_relay_expired(10, 9, false, true));
    assert(hw_relay_expired(10, 10, false, true));
    assert(hw_relay_expired(10, 9, true, true));
    assert(hw_relay_expired(10, 9, false, false));
    assert(hw_saving(false, true, 1) && hw_saving(true, false, 3));
    assert(!hw_saving(false, false, 1) && !hw_saving(true, true, -1));
    assert(!hw_saving(true, false, 2));

    hw_ups_t u = {0};
    for (int ms = 50; ms < 10050; ms += 50) assert(!hw_ups_delay(&u, 1, ms, 10000));
    assert(hw_ups_delay(&u, 1, 10050, 10000));
}

static void power_tests(void)
{
    int stable = -1;
    hw_supervisor_t s = {0};
    int64_t ms;
    for (ms = 50; ms <= 2050; ms += 50)
        assert(hw_power_events(&s, 0, ms, false, true, &stable) == 0);
    assert(stable == 0);
    for (; ms < 4100; ms += 50)
        assert(!hw_power_events(&s, 1, ms, false, true, &stable));
    assert(hw_power_events(&s, 1, ms, false, true, &stable) == HW_MAINS_LOST);
    assert(stable == 1);
    for (ms += 50; ms < 4100 + HW_REMINDER_MS; ms += 50)
        assert(!hw_power_events(&s, 1, ms, false, true, &stable));
    assert(hw_power_events(&s, 1, ms, false, true, &stable) == HW_OUTAGE_REMINDER);
    int64_t transition = ms + 2050;
    for (ms += 50; ms < transition; ms += 50)
        assert(!hw_power_events(&s, 0, ms, false, true, &stable));
    assert(hw_power_events(&s, 0, ms, false, true, &stable) == HW_MAINS_BACK && !stable);
    // Brief car dropout followed by a critical low-UPS signal.
    transition = ms + 5000;
    for (ms += 50; ms < transition; ms += 50)
        assert(!hw_power_events(&s, 1, ms, true, false, &stable));
    transition = ms + 2000;
    for (; ms < transition; ms += 50)
        assert(!hw_power_events(&s, 3, ms, true, false, &stable));
    assert(hw_power_events(&s, 3, ms, true, false, &stable) == (HW_MAINS_LOST | HW_UPS_LOW));

    // Alternating mains contacts must not hide a continuously asserted LOW.
    s = (hw_supervisor_t){0};
    stable = -1;
    for (ms = 50; ms <= 2050; ms += 50)
        assert(!hw_power_events(&s, 0, ms, false, false, &stable));
    assert(stable == 0);
    for (; ms <= 7100; ms += 50) {
        int bits = 2 | (((ms - 2100) / 1000) & 1);
        unsigned event = hw_power_events(&s, bits, ms, false, false, &stable);
        assert(event == (ms == 4100 ? HW_UPS_LOW : 0));
        if (ms >= 4100) assert(stable == 2);
        assert(!hw_relay_allowed(stable, true, false, false, false, s.low_valid_ms, ms));
    }
    // Return to mains, then stop all samples during a simulated SD stall.
    transition = ms + 2000;
    for (; ms <= transition; ms += 50) hw_power_events(&s, 0, ms, false, false, &stable);
    assert(stable == 0 && hw_relay_allowed(stable, true, false, false, false, s.low_valid_ms, ms));
    assert(hw_ups_fresh(s.low_valid_ms, s.low_valid_ms + 500));
    assert(!hw_ups_fresh(s.low_valid_ms, s.low_valid_ms + 501));
    ms += 12000;
    assert(!hw_relay_allowed(stable, true, false, false, false, s.low_valid_ms, ms));
    transition = ms + 2000;
    for (; ms < transition; ms += 50) {
        assert(!hw_power_events(&s, 0, ms, false, false, &stable));
        assert(stable == -1);
        assert(!hw_relay_allowed(stable, true, false, false, false, s.low_valid_ms, ms));
    }
    assert(!hw_power_events(&s, 0, ms, false, false, &stable));
    assert(hw_relay_allowed(stable, true, false, false, false, s.low_valid_ms, ms));
}

static void make_log(const char *dir, int day, int slot, char path[64])
{
    char header[HW_HEADER_SIZE];
    hw_day_path(path, dir, slot);
    hw_day_header(header, day);
    FILE *fp = fopen(path, "a+");
    assert(fp && hw_write_row(fp, "foo\n", 4, header) == 1 && !fclose(fp));
}

static void retention_tests(void)
{
    char dir[] = "/tmp/routerbox-logs-XXXXXX";
    assert(mkdtemp(dir));
    const int today = 20001;
    char recent[64], expired[64], future[64], wrong[64], unrelated[64], legacy[64];
    make_log(dir, today-2, (today-2)%31, recent);
    make_log(dir, today-3, (today-3)%31, expired);
    make_log(dir, today+1, (today+1)%31, future);
    make_log(dir, today-7, (today-9)%31, wrong);
    hw_day_path(unrelated, dir, today%31);
    FILE *fp = fopen(unrelated, "w");
    assert(fp && fputs("user data\n", fp) > 0 && !fclose(fp));
    snprintf(legacy, sizeof(legacy), "%s/RB27.CSV", dir);
    fp = fopen(legacy, "a+");
    assert(fp && hardware_log_write(fp, "foo\n", 4) == 1 && !fclose(fp));
    unsigned removed = 0;
    assert(!hw_log_sweep(dir, 0, 3, &removed));
    assert(!hw_log_sweep(dir, today, 0, &removed));
    assert(!hw_log_sweep(dir, today, 32, &removed));
    assert(!removed && !access(expired, F_OK));
    assert(hw_log_sweep(dir, today, 3, &removed) && removed == 1 && access(expired, F_OK));
    fp = fopen(unrelated, "a+");
    char header[HW_HEADER_SIZE];
    hw_day_header(header, today);
    assert(fp && hw_write_row(fp, "foo\n", 4, header) == -1 && !fclose(fp));
    assert(!remove(recent) && !remove(future) && !remove(wrong));
    assert(!remove(unrelated) && !remove(legacy) && !rmdir(dir));
}

int main(void)
{
    config_tests();
    sensor_tests();
    control_tests();
    power_tests();
    retention_tests();
    puts("Hardware 2.8 tests passed");
}
