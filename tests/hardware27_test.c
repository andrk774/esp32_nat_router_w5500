#include <assert.h>
#include <stdio.h>
#include "../main/rb27_hardware_core.h"
#include "../main/rb27_hardware_log.h"

static void pin_tests(void)
{
    hw_config_t c = {.version = 1, .shunt_mohm = 10};
    assert(hw_valid(&c) && hw_pins(&c) == 0);
    c.rtc = 1;
    assert(hw_pins(&c) == HW_I2C);
    assert(!hw_oled_conflict(hw_pins(&c), 17, 18));
    assert(hw_oled_conflict(hw_pins(&c), 18, 17));
    assert(hw_oled_conflict(hw_pins(&c), 16, 18));
    c.ina = c.power = c.buttons = c.tf = c.tft = c.ups = 1;
    uint64_t all = hw_pins(&c);
    assert(hw_valid(&c) && hw_oled_conflict(all, 15, 16));
    assert(!hw_has_pin(all, -1) && !hw_has_pin(all, 64));
    for (int i = 0; i < 49; i++) {
        bool allowed = i == 1 || i == 2 || (i >= 4 && i <= 7) ||
                       (i >= 15 && i <= 18) || i == 38 || i == 39 ||
                       i == 41 || i == 42 || i == 47 || i == 48;
        assert(hw_has_pin(all, i) == allowed);
    }
    uint64_t groups[] = {HW_I2C, HW_POWER, HW_TFT, HW_TF, HW_UPS, HW_BUTTONS};
    for (unsigned i = 0; i < 6; ++i)
        for (unsigned j = i+1; j < 6; ++j) assert(!(groups[i] & groups[j]));
    c.power = 2;
    assert(!hw_valid(&c));
    c.power = 1;
    c.shunt_mohm = 0;
    assert(!hw_valid(&c));
    c.shunt_mohm = 101;
    assert(!hw_valid(&c));
    c.shunt_mohm = 100;
    c.version = 0;
    assert(!hw_valid(&c));
}

static void clock_tests(void)
{
    uint8_t p[7] = {0,0,0,2,1,1,0x24};
    assert(rtc_epoch(p,0) == 1704067200);
    assert(!rtc_epoch(p,0x80));
    p[2] = 0x52;
    assert(rtc_epoch(p,0) == 1704067200);
    p[2] = 0x72;
    assert(rtc_epoch(p,0) == 1704067200 + 43200);
    p[2] = 0x73;
    assert(!rtc_epoch(p,0));
    p[2] = 0;
    p[5] = 2;
    p[4] = 0x29;
    assert(rtc_epoch(p,0) == 1709164800);
    p[6] = 0x25;
    assert(!rtc_epoch(p,0));
    p[5] = 0x82;
    assert(!rtc_epoch(p,0));
    p[5] = 0x12;
    p[0] = 0x1a;
    assert(!rtc_epoch(p,0));
    p[0] = 0x60;
    assert(!rtc_epoch(p,0));
    // Check all dates including leap days, the 2038 boundary and UTC conversion.
    for (int64_t t = 1704067200; t < 4102444800LL; t += 86400) {
        time_t now = (time_t)t;
        if ((int64_t)now != t) break;
        struct tm *tm = gmtime(&now);
        uint8_t date[] = {0x59, 0x59, 0x23, tm->tm_wday+1, rtc_bcd(tm->tm_mday),
                          rtc_bcd(tm->tm_mon+1), rtc_bcd(tm->tm_year-100)};
        assert(rtc_epoch(date,0) == t+86399);
    }
}

static void meter_tests(void)
{
    int mv, ma;
    assert(ina_sample(4000, 4000, 10, &mv, &ma) && mv == 5000 && ma == 1000);
    assert(ina_sample(3999, -400, 1, &mv, &ma) && mv == 4999 && ma == -1000);
    assert(!ina_sample(4000, INT16_MIN, 10, &mv, &ma));
    assert(!ina_sample(4000, INT16_MAX, 10, &mv, &ma));
    assert(!ina_sample(28801, 400, 10, &mv, &ma));
    assert(!ina_sample(4000, 400, 0, &mv, &ma));
}

static void button_tests(void)
{
    hw_button_t b = {0};
    int ms;
    for (ms = 50; ms <= 3000; ms += 50) assert(!hw_press(&b, true, ms));
    for (; ms <= 3200; ms += 50) assert(!hw_press(&b, false, ms));
    for (; ms < 4750; ms += 50) assert(!hw_press(&b, true, ms));
    assert(hw_press(&b, true, ms));
    assert(!hw_press(&b, false, 4800));
    for (ms = 4850; ms <= 7000; ms += 50) assert(!hw_press(&b, true, ms));
    assert(!hw_press(&b, false, 7100));
    assert(!hw_press(&b, false, 7250));
    assert(!hw_press(&b, true, 7300));
    assert(!hw_press(&b, true, 9800));
}

static void ups_tests(void)
{
    hw_ups_t u = {0};
    for (int i = 50; i < 2050; i += 50) assert(!hw_stable_ups(&u, 1, i));
    assert(hw_stable_ups(&u, 1, 2050));
    assert(!hw_stable_ups(&u, 3, 2100));
    assert(!hw_stable_ups(&u, 1, 2150));
    assert(!hw_stable_ups(&u, 1, 5150));
}

static void card_tests(void)
{
    FILE *fp = tmpfile();
    assert(fp);
    assert(hardware_log_write(fp, "row1\n", 5) == 1);
    long first = ftell(fp);
    assert(first > 5 && hardware_log_write(fp, "row2\n", 5) == 1);
    assert(ftell(fp) == first + 5);
    assert(fputs("partial", fp) >= 0);
    assert(hardware_log_write(fp, "row3\n", 5) == -1);
    assert(!fseek(fp, CSV_LIMIT - 1, SEEK_SET) && fputc('\n', fp) == '\n');
    assert(hardware_log_write(fp, "row3\n", 5) == -2);
    fclose(fp);
    fp = tmpfile();
    assert(fp && fputs("unrelated\n", fp) >= 0);
    assert(hardware_log_write(fp, "row1\n", 5) == -1);
    assert(!fseek(fp, 0, SEEK_END) && ftell(fp) == 10);
    fclose(fp);
}

int main(void)
{
    pin_tests();
    clock_tests();
    meter_tests();
    button_tests();
    ups_tests();
    card_tests();
    puts("Hardware tests passed");
}
