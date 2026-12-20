#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "rb27_hardware_json.h"
#include "rb27_sensors_core.h"

static void configuration(void)
{
    hw_config_t c = hw_defaults();
    assert(c.version == 4 && HW_V3_SIZE == 42 && !hw_pins(&c));
    assert(!c.shed && !c.pwm && !c.ota_guard && !c.co2 && !c.eink);
    uint8_t old[42] = {3,1,0,0,0,0,0,0,10,0,0,0,0,0,40,20};
    memcpy(&c, old, sizeof(old));
    assert(hw_valid(&c) && hw_pins(&c) == HW_I2C);
    c.eink = 1;
    assert(!hw_valid(&c));
    c.version = 4;
    assert(hw_valid(&c) && hw_pins(&c) == (HW_I2C | HW_EINK));
    assert((HW_EINK & SENSOR_CASE) && (HW_EINK & SENSOR_GPS) && (HW_EINK & SENSOR_RTU));
    assert((SENSOR_LEAK & HW_RELAYS) && (SENSOR_LEAK & HW_BUTTONS));
    c.tft = 1;
    assert(!hw_valid(&c));
    c.tft = 0;
    c.power = 1;
    assert(!hw_valid(&c));
    c.power = 0;
    c.buttons = 1;
    assert(!hw_valid(&c));
    c.buttons = c.eink = c.rtc = 0;
    c.co2 = 1;
    assert(hw_valid(&c) && hw_pins(&c) == HW_I2C);
    c.pwm = 1;
    assert(!hw_valid(&c));
    c.fan = c.bme = 1;
    assert(hw_valid(&c));
    c.shed = 1;
    assert(!hw_valid(&c));
    c.gauge = 1;
    assert(hw_valid(&c) && (hw_pins(&c) & HW_SHED));
    c.relays = 1;
    assert(!hw_valid(&c));
    c.relays = 0;
    c.buttons = 1;
    assert(!hw_valid(&c));
    c = hw_defaults();
    c.ota_guard = 1;
    assert(!hw_valid(&c));
    c.ina = 1;
    assert(!hw_valid(&c));
    c.sag_mv = 4750;
    assert(hw_valid(&c));

    cJSON *j=cJSON_Parse("{\"rtc\":false,\"ina\":false,\"shunt\":10,\"ups\":true,"
        "\"tf\":false,\"tft\":false,\"buttons\":false,\"power\":false,\"bme\":true,"
        "\"gauge\":true,\"fan\":true,\"relays\":false,\"saver\":false,\"rgb\":false,"
        "\"fanC\":40,\"lowPct\":20,\"retention\":0,\"colors\":[0,1,2,3,4,5],"
        "\"eink\":true,\"shed\":true,\"pwm\":true,\"otaGuard\":true,\"co2\":true,\"co2Limit\":1200}");
    assert(j && hw_parse_settings(j,&c) && c.ota_guard && c.pwm && c.shed && c.eink && c.co2);
    cJSON_ReplaceItemInObject(j,"co2Limit",cJSON_CreateNumber(66736));
    assert(!hw_parse_settings(j,&c));
    cJSON_ReplaceItemInObject(j,"co2Limit",cJSON_CreateNumber(1200.1));
    assert(!hw_parse_settings(j,&c));
    cJSON_ReplaceItemInObject(j,"co2Limit",cJSON_CreateNumber(1200));
    cJSON_ReplaceItemInObject(j,"shed",cJSON_CreateNumber(1));
    assert(!hw_parse_settings(j,&c));
    cJSON_Delete(j);
}

static void outputs(void)
{
    assert(hw_pwm_pct(false,true,3999,40) == 0);
    assert(hw_pwm_pct(false,true,4000,40) == 40);
    assert(hw_pwm_pct(true,true,3701,40) == 40);
    assert(hw_pwm_pct(true,true,3700,40) == 0);
    assert(hw_pwm_pct(true,true,4500,40) == 70);
    assert(hw_pwm_pct(true,true,8000,40) == 100);
    assert(hw_pwm_pct(false,false,0,40) == 100);

    int64_t since = 0;
    for (int i=10; i<10010; i+=100) assert(!hw_load_allowed(&since,i,true,false));
    assert(hw_load_allowed(&since,10010,true,false));
    assert(!hw_load_allowed(&since,10110,false,false));
    assert(!hw_load_allowed(&since,10210,true,false));
    assert(!hw_load_allowed(&since,20210,true,true));
    assert(!hw_load_allowed(&since,20211,true,false));
}

static void power(void)
{
    hw_config_t c = hw_defaults();
    hw_supply_t s = {0};
    assert(hw_ota_ok(&c,&s,1));
    c.ina = c.gauge = c.ups = c.ota_guard = 1;
    c.sag_mv = 4750;
    for (int i=1; i<=6001; i+=250) {
        hw_track_power(&s.ina,i,true,5000,1000);
        hw_track_power(&s.mains,i,true,0,500);
        if (i % 2000 == 1) hw_track_power(&s.cell,i,true,3990,4000);
        if (i < 5001) assert(!hw_ota_ok(&c,&s,i));
    }
    assert(hw_ota_ok(&c,&s,6001));
    assert(!hw_ota_ok(&c,&s,6502));
    c.ups = 0;
    assert(!hw_ota_ok(&c,&s,7002));
    c.ina = 0;
    assert(!hw_ota_ok(&c,&s,10002));
    c.ups = c.ina = 1;
    hw_supply_t copy=s;
    hw_track_power(&copy.ina,6251,true,4899,1000);
    assert(!hw_ota_ok(&c,&copy,6251)); // above threshold but unstable
    copy=s;
    hw_track_power(&copy.ina,6251,false,4730,1000);
    assert(!hw_ota_ok(&c,&copy,6251));
    copy=s;
    hw_track_power(&copy.cell,6251,false,0,4000);
    assert(!hw_ota_ok(&c,&copy,6251));
    copy=s;
    hw_track_power(&copy.mains,6251,false,0,500);
    hw_track_power(&copy.mains,6501,true,0,500);
    assert(!hw_ota_ok(&c,&copy,6501));
    c.ina = c.gauge = 0;
    hw_track_power(&s.mains,7501,true,0,500);
    assert(!hw_ota_ok(&c,&s,7501));
}

int main(void)
{
    configuration();
    outputs();
    power();
    puts("Hardware 3.0 configuration, GPIO, PWM, load and OTA guard passed");
}
