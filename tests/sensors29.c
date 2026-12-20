#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "rb27_hardware_json.h"
#include "rb27_sensors_core.h"

static void power(void)
{
    cJSON *j = cJSON_Parse("{\"rtc\":false,\"ina\":true,\"shunt\":100,\"ups\":false,"
        "\"tf\":false,\"tft\":false,\"buttons\":false,\"power\":false,\"bme\":false,"
        "\"gauge\":true,\"fan\":false,\"relays\":false,\"saver\":false,\"rgb\":false,"
        "\"fanC\":40,\"lowPct\":20,\"retention\":0,\"colors\":[0,1,2,3,4,5],"
        "\"ina219\":true,\"sagMv\":4750,\"capacityWh\":36}");
    hw_config_t parsed;
    assert(j && hw_parse_settings(j,&parsed) && parsed.ina219 && parsed.sag_mv == 4750 &&
           parsed.capacity_wh == 36);
    cJSON_ReplaceItemInObject(j,"sagMv",cJSON_CreateNumber(0.5));
    assert(!hw_parse_settings(j,&parsed));
    cJSON_ReplaceItemInObject(j,"sagMv",cJSON_CreateNumber(65536+4750));
    assert(!hw_parse_settings(j,&parsed));
    cJSON_Delete(j);
    assert(HW_V2_SIZE == 36);
    hw_config_t h = hw_defaults();
    assert(h.version == 5 && hw_valid(&h) && !h.sag_mv && !h.capacity_wh);
    h.version = 3; // prior meter record remains readable
    h.ina = h.ina219 = 1;
    h.sag_mv = 4750;
    h.capacity_wh = 40;
    assert(hw_valid(&h));
    h.ina219 = 2;
    assert(!hw_valid(&h));
    h.ina219 = 0;
    h.sag_mv = 230;
    assert(!hw_valid(&h));
    h.sag_mv = 4750;
    h.capacity_wh = 60000;
    assert(!hw_valid(&h));
    int mv, ma;
    assert(ina219_sample(0x399f, 10002, 5000, 100, &mv, &ma));
    assert(mv == 5000 && ma == 500);
    assert(ina219_sample(0x399f, 10002, -5000, 100, &mv, &ma) && ma == -500);
    assert(!ina219_sample(0x4127, 10002, 0, 10, &mv, &ma)); // INA226
    assert(!ina219_sample(0x399f, 10003, 0, 10, &mv, &ma)); // math overflow
    assert(!ina219_sample(0x399f, 10000, 0, 10, &mv, &ma)); // not ready
    assert(!ina219_sample(0x399f, 10002, 32000, 10, &mv, &ma));
    assert(!ina219_sample(0x219f, 10002, -4000, 10, &mv, &ma));
    assert(!ina219_sample(0x399f, 55002, 0, 10, &mv, &ma));
    hw_energy_t e = {0};
    for (int i = 0; i <= 3600000; i += 250)
        hw_energy_update(&e, i+1, true, 5000, 1000, 4750);
    assert(e.mw_ms == 18000000000ULL && !e.sags && e.minimum_mv == 5000);
    assert(hw_runtime_minutes(&e, 40, 50) == 240);
    assert(hw_runtime_minutes(&e, 0, 50) < 0);
    hw_energy_update(&e, 3605001, true, 4600, 1000, 4750);
    assert(e.mw_ms == 18000000000ULL && e.sag && e.sags == 1);
    hw_energy_update(&e, 3605251, true, 4800, 1000, 4750);
    assert(e.sag && e.sags == 1 && e.minimum_mv == 4600);
    hw_energy_update(&e, 3605501, true, 4850, 1000, 4750);
    assert(!e.sag);
    uint64_t energy = e.mw_ms;
    hw_energy_update(&e, 3605751, false, 0, 0, 4750);
    hw_energy_update(&e, 3606001, true, 4800, -1000, 4750);
    hw_energy_update(&e, 3606251, true, 4800, -1000, 4750);
    assert(e.mw_ms == energy && hw_runtime_minutes(&e, 40, 50) < 0);
}

static void serial(void)
{
    double lat, lon, speed;
    const char *rmc = "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A";
    assert(sensor_rmc(rmc, &lat, &lon, &speed) == 1);
    assert(fabs(speed - 41.4848) < 0.00001);
    assert(fabs(lat - 48.1173) < 0.000001 && fabs(lon - 11.516667) < 0.000001);
    assert(!sensor_rmc("$GPRMC,123519,A,4807.038,N,01131.000,E*00", &lat, &lon, &speed));
    const char *body[] = {"GNRMC,000000,A,0102.0,S,11717.0,W,,,,,,A",
        "GLRMC,000000,V,,,,,,,,,,N", "GLRMC,000000,A,9060.0,N,00001.0,E",
        "GLRMC,000000,A,0901.0,N,18000.1,E", "GLRMC,000000,A,0901.0,E,18000.0,W",
        "GLRMC,000000,A,nan,N,00001.0,E", "GARMC,000000,A,0000.0,N,01131.0,E"};
    for (size_t i = 0; i < sizeof(body)/sizeof(*body); i++) {
        char sentence[96];
        unsigned sum = 0;
        for (const char *p=body[i]; *p; p++) sum ^= *p;
        snprintf(sentence, sizeof sentence, "$%s*%02X", body[i], sum);
        assert(sensor_rmc(sentence, &lat, &lon, &speed) == (i == 0 ? 1 : i == 1 ? -1 : 0));
        if (!i) assert(lat < -1.03 && lon < -117.28);
    }
    uint8_t query[8];
    sensor_query(query, 1, 3, 0);
    assert(!memcmp(query, (uint8_t[]){1,3,0,0,0,1,0x84,0x0a}, 8));
    uint8_t response[] = {1,3,2,0,42,0x39,0x9b};
    assert(sensor_register(response, 7, 1, 3) == 42);
    assert(sensor_register(response, 6, 1, 3) < 0);
    assert(sensor_register(response, 7, 1, 4) < 0);
    assert(sensor_register(response, 7, 2, 3) < 0);
    response[4] ^= 1;
    assert(sensor_register(response, 7, 1, 3) < 0);
    sensor_contact_t c = {0};
    assert(!sensor_debounce(&c, true, 100));
    assert(!sensor_debounce(&c, false, 130));
    assert(!sensor_debounce(&c, true, 150));
    assert(!sensor_debounce(&c, true, 200));
    assert(sensor_debounce(&c, true, 250) && c.open);
    assert(!sensor_debounce(&c, true, 300));
    assert(!sensor_debounce(&c, false, 350));
    assert(!sensor_debounce(&c, false, 900)); // missed samples
    assert(sensor_debounce(&c, false, 1000) && !c.open);
}

static void radio(void)
{
    const uint8_t ad[] = {2,1,6, 14,0x16,0xd2,0xfc,0x40, 0,42, 1,90, 2,0x18,0xfc, 3,0x88,0x13};
    sensor_env_t v;
    assert(sensor_ad(ad, sizeof ad, &v));
    assert(v.centi_c == -1000 && v.centi_rh == 5000 && v.pct == 90);
    assert(!sensor_ad(ad, sizeof ad-1, &v));
    assert(!sensor_ad((uint8_t[]){7,0x16,0xd2,0xfc,0x41,2,1,2}, 8, &v));
    assert(!sensor_ad((uint8_t[]){6,0x16,0xd2,0xfc,0x40,1,101}, 7, &v));
    assert(!sensor_ad((uint8_t[]){6,0x16,0xd2,0xfc,0x40,3,1}, 7, &v));
    assert(sensor_ad((uint8_t[]){6,0x16,0xd2,0xfc,0x44,0x2e,50}, 7, &v));
    assert(v.centi_rh == 5000 && v.pct < 0 && v.centi_c == INT16_MIN);
    assert(!sensor_fresh(0, 100, 500) && !sensor_fresh(50, 551, 500));
    assert(sensor_fresh(50, 550, 500));
}

static void settings(void)
{
    for (int pin=0;pin<=48;pin++) {
        bool fixed = pin==0 || pin==3 || pin==19 || pin==20 || (pin>=22 && pin<=37) ||
                     (pin>=43 && pin<=46);
        assert(hw_fixed_pin(pin) == fixed);
    }
    assert(hw_fixed_pin(49) && hw_fixed_pin(-1));
    sensor_cfg_t cfg = sensor_defaults();
    assert(sensor_valid(&cfg) && !sensor_pins(&cfg));
    cJSON *j=cJSON_Parse("{\"gps\":true,\"shareGps\":false,\"contact\":true,\"rtu\":true,"
        "\"slave\":247,\"reg\":65535,\"function\":4,\"espMac\":\"02:10:E0:44:55:66\",\"bleMac\":\"\"}");
    assert(j && sensor_parse(j, &cfg));
    assert((sensor_pins(&cfg) & HW_TFT) && (sensor_pins(&cfg) & HW_BUTTONS));
    assert(!(sensor_pins(&cfg) & (HW_TF|HW_I2C|HW_RELAYS|HW_UPS|HW_POWER|HW_FAN)));
    assert(cfg.esp[2] == 224 && !sensor_mac_set(cfg.ble));
    cJSON_ReplaceItemInObject(j,"slave", cJSON_CreateNumber(248));
    assert(!sensor_parse(j, &cfg));
    cJSON_ReplaceItemInObject(j,"slave", cJSON_CreateNumber(1));
    cJSON_ReplaceItemInObject(j,"function", cJSON_CreateNumber(6));
    assert(!sensor_parse(j, &cfg));
    cJSON_ReplaceItemInObject(j,"function", cJSON_CreateNumber(3));
    cJSON_ReplaceItemInObject(j,"gps", cJSON_CreateFalse());
    cJSON_ReplaceItemInObject(j,"shareGps", cJSON_CreateTrue());
    assert(!sensor_parse(j, &cfg));
    cJSON_ReplaceItemInObject(j,"shareGps", cJSON_CreateFalse());
    cJSON_ReplaceItemInObject(j,"reg", cJSON_CreateNumber(0.5));
    assert(!sensor_parse(j, &cfg));
    cJSON_ReplaceItemInObject(j,"reg", cJSON_CreateNumber(12));
    assert(sensor_parse(j, &cfg));
    const char *bad[] = {"11:22:33:00:00:00", "00:00:00:00:00:00", "0:11:22:33:44:55", "00:11:22:33:44:ff!"};
    for (unsigned i=0;i<sizeof bad/sizeof *bad;i++) {
        cJSON_ReplaceItemInObject(j,"espMac", cJSON_CreateString(bad[i]));
        assert(!sensor_parse(j, &cfg));
    }
    cJSON_Delete(j);
}

int main(void)
{
    settings();
    power();
    serial();
    radio();
    puts("2.9 sensor inputs, radio frames and power calculations passed");
}
