#pragma once
#include "rb27_hardware_core.h"
#include "cJSON.h"

static inline bool hw_parse_settings(const cJSON *in, hw_config_t *next)
{
    *next = hw_defaults();
    const struct { const char *name; uint8_t *dest; } fields[] = {
        {"rtc", &next->rtc}, {"ina", &next->ina}, {"ups", &next->ups}, {"tf", &next->tf},
        {"tft", &next->tft}, {"buttons", &next->buttons}, {"power", &next->power},
        {"bme", &next->bme}, {"gauge", &next->gauge}, {"fan", &next->fan},
        {"relays", &next->relays}, {"saver", &next->saver}, {"rgb", &next->rgb}
    };
    for (unsigned i = 0; i < sizeof(fields)/sizeof(*fields); ++i) {
        const cJSON *j = cJSON_GetObjectItemCaseSensitive(in, fields[i].name);
        if (!cJSON_IsBool(j)) return false;
        *fields[i].dest = cJSON_IsTrue(j);
    }
    const struct { const char *name; uint8_t *dest; } numbers[] = {
        {"shunt", &next->shunt_mohm}, {"fanC", &next->fan_c},
        {"lowPct", &next->low_pct}, {"retention", &next->retention}
    };
    for (unsigned i = 0; i < sizeof(numbers)/sizeof(*numbers); ++i) {
        const cJSON *j = cJSON_GetObjectItemCaseSensitive(in, numbers[i].name);
        if (!cJSON_IsNumber(j) || j->valuedouble != j->valueint ||
            j->valueint < 0 || j->valueint > 255) return false;
        *numbers[i].dest = j->valueint;
    }
    const cJSON *colors = cJSON_GetObjectItemCaseSensitive(in, "colors");
    if (!cJSON_IsArray(colors) || cJSON_GetArraySize(colors) != RGB_COUNT) return false;
    for (int i = 0; i < RGB_COUNT; i++) {
        const cJSON *j = cJSON_GetArrayItem(colors, i);
        if (!cJSON_IsNumber(j) || j->valuedouble != j->valueint ||
            j->valueint < 0 || j->valueint > 0xffffff) return false;
        for (int b = 0; b < 3; b++) next->colors[i][b] = j->valueint >> (16 - 8*b);
    }
    const cJSON *ina219 = cJSON_GetObjectItemCaseSensitive(in, "ina219");
    const cJSON *sag = cJSON_GetObjectItemCaseSensitive(in, "sagMv");
    const cJSON *wh = cJSON_GetObjectItemCaseSensitive(in, "capacityWh");
    if (ina219 || sag || wh) {
        if (!cJSON_IsBool(ina219) || !cJSON_IsNumber(sag) || !cJSON_IsNumber(wh) ||
            sag->valuedouble != sag->valueint || sag->valueint < 0 || sag->valueint > 25000 ||
            wh->valuedouble != wh->valueint || wh->valueint < 0 || wh->valueint > 10000)
            return false;
        next->ina219 = cJSON_IsTrue(ina219);
        next->sag_mv = sag->valueint;
        next->capacity_wh = wh->valueint;
    }
    // 2.8/2.9 panels omit the whole extension. A partial edit is invalid.
    const cJSON *limit = cJSON_GetObjectItemCaseSensitive(in, "co2Limit");
    const struct { const char *name; uint8_t *dest; } extra[] = {
        {"eink",&next->eink}, {"co2",&next->co2}, {"pwm",&next->pwm},
        {"shed",&next->shed}, {"otaGuard",&next->ota_guard}
    };
    for (size_t i = 0; i < sizeof(extra)/sizeof(*extra); ++i) {
        const cJSON *j = cJSON_GetObjectItemCaseSensitive(in,extra[i].name);
        if (!j && !limit) continue;
        if (!limit || !cJSON_IsBool(j)) return false;
        *extra[i].dest = cJSON_IsTrue(j);
    }
    if (limit) {
        if (!cJSON_IsNumber(limit) || limit->valueint != limit->valuedouble ||
            limit->valueint < 600 || limit->valueint > 5000) return false;
        next->co2_limit = limit->valueint;
    }
    const cJSON *tach = cJSON_GetObjectItemCaseSensitive(in, "tach");
    const cJSON *ppr = cJSON_GetObjectItemCaseSensitive(in, "ppr");
    const cJSON *check = cJSON_GetObjectItemCaseSensitive(in, "tfCheck");
    const cJSON *aging = cJSON_GetObjectItemCaseSensitive(in, "aging");
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(in, "batteryId");
    if (tach || ppr || check || aging || id) {
        if (!cJSON_IsBool(tach) || !cJSON_IsBool(check) || !cJSON_IsBool(aging) ||
            !cJSON_IsNumber(ppr) || ppr->valueint != ppr->valuedouble || ppr->valueint < 1 || ppr->valueint > 4 ||
            !cJSON_IsNumber(id) || id->valueint != id->valuedouble || id->valueint < 1 || id->valueint > 255)
            return false;
        next->tach = cJSON_IsTrue(tach);
        next->tf_check = cJSON_IsTrue(check);
        next->aging = cJSON_IsTrue(aging);
        next->battery_id = id->valueint;
        next->ppr = ppr->valueint;
    }
    return hw_valid(next);
}

static inline bool hw_parse_relay(const cJSON *in, int *i, int *seconds)
{
    const cJSON *index = cJSON_GetObjectItemCaseSensitive(in, "relay");
    const cJSON *sec = cJSON_GetObjectItemCaseSensitive(in, "seconds");
    if (!cJSON_IsNumber(index) || index->valuedouble != index->valueint ||
        index->valueint < 1 || index->valueint > 2 ||
        !cJSON_IsNumber(sec) || sec->valuedouble != sec->valueint ||
        sec->valueint < 0 || sec->valueint > HW_MAX_RELAY_SECONDS) return false;
    *i = index->valueint - 1;
    *seconds = sec->valueint;
    return true;
}
