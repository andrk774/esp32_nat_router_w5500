#include <assert.h>
#include <stdio.h>
#include "../main/rb27_hardware_json.h"

int main(void)
{
    hw_config_t cfg;
    cJSON *j = cJSON_Parse("{\"rtc\":true,\"ina\":false,\"shunt\":10,\"ups\":true,"
                           "\"tf\":true,\"tft\":false,\"buttons\":false,\"power\":false,"
                           "\"bme\":true,\"gauge\":true,\"fan\":true,\"relays\":true,"
                           "\"saver\":true,\"rgb\":true,\"fanC\":40,\"lowPct\":20,"
                           "\"retention\":7,\"colors\":[0,1,2,3,4,16777215]}");
    assert(j && hw_parse_settings(j, &cfg));
    assert(cfg.relays && cfg.retention == 7 && cfg.colors[RGB_HOT][2] == 255);
    cJSON *fan = cJSON_GetObjectItemCaseSensitive(j, "fanC");
    cJSON_SetNumberValue(fan, 40.1);
    assert(!hw_parse_settings(j, &cfg));
    cJSON_SetNumberValue(fan, 296);
    assert(!hw_parse_settings(j, &cfg));
    cJSON_SetNumberValue(fan, 40);
    cJSON *colors = cJSON_GetObjectItemCaseSensitive(j, "colors");
    cJSON_SetNumberValue(cJSON_GetArrayItem(colors, 0), 16777216);
    assert(!hw_parse_settings(j, &cfg));
    cJSON_SetNumberValue(cJSON_GetArrayItem(colors, 0), 0);
    cJSON_ReplaceItemInObject(j, "buttons", cJSON_CreateTrue());
    assert(!hw_parse_settings(j, &cfg));
    cJSON_ReplaceItemInObject(j, "buttons", cJSON_CreateNumber(0));
    assert(!hw_parse_settings(j, &cfg));
    cJSON_Delete(j);
    j = cJSON_CreateObject();
    int i, sec;
    assert(!hw_parse_relay(j, &i, &sec));
    cJSON *relay = cJSON_AddNumberToObject(j, "relay", 1);
    cJSON *seconds = cJSON_AddNumberToObject(j, "seconds", 300);
    assert(hw_parse_relay(j, &i, &sec) && i == 0 && sec == 300);
    cJSON_SetNumberValue(seconds, 301);
    assert(!hw_parse_relay(j, &i, &sec));
    cJSON_SetNumberValue(seconds, -1);
    assert(!hw_parse_relay(j, &i, &sec));
    cJSON_SetNumberValue(seconds, 0);
    cJSON_SetNumberValue(relay, 2);
    assert(hw_parse_relay(j, &i, &sec) && i == 1 && sec == 0);
    cJSON_SetNumberValue(relay, 2.5);
    assert(!hw_parse_relay(j, &i, &sec));
    cJSON_SetNumberValue(relay, 0);
    assert(!hw_parse_relay(j, &i, &sec));
    cJSON_Delete(j);
    puts("Hardware JSON tests passed");
}
