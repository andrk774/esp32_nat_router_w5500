#!/bin/sh
# Run the firmware status/actions against cJSON and an in-memory NVS.
set -eu
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
mkdir "$d/freertos"
for f in esp_system.h esp_timer.h esp_random.h esp_crt_bundle.h esp_http_client.h \
         freertos/FreeRTOS.h freertos/task.h freertos/semphr.h; do
    : > "$d/$f"
done
"${CC:-cc}" -std=gnu11 -Wall -Werror -DCONFIG_ROUTER_UNIVERSAL=1 -I"$d" -Itests/profile_stubs \
    -Itests/stubs -Itests/ota_stubs -Iinclude -Imain -I"$1" \
    tests/insight28_mock.c "$1/cJSON.c" -lm -o "$d/test"
"$d/test"
