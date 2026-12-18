#!/bin/sh
# Simulate the Wi-Fi driver, timers and persistence. No radio access.
set -eu
stubs=$(mktemp -d)
trap 'rm -rf "$stubs"' EXIT
mkdir "$stubs/mbedtls"
for header in sdkconfig.h esp_timer.h esp_wifi.h mbedtls/platform_util.h; do
    : > "$stubs/$header"
done
"${CC:-cc}" -std=gnu11 -Wall -Werror -DCONFIG_ROUTER_UNIVERSAL=1 -DCONFIG_ETH_UPLINK=1 \
    -I"$stubs" -Itests/stubs -Iinclude -Imain -I"$1" tests/rules28_mock.c \
    "$1/cJSON.c" -lm -o "$stubs/test"
"$stubs/test"
mkdir "$stubs/freertos" "$stubs/lwip"
for header in freertos/FreeRTOS.h freertos/semphr.h lwip/pbuf.h; do
    : > "$stubs/$header"
done
"${CC:-cc}" -std=gnu11 -Wall -Werror -DCONFIG_ROUTER_UNIVERSAL=1 -DCONFIG_ETH_UPLINK=1 \
    -ffunction-sections -Wl,--gc-sections -I"$stubs" -Itests/ota_stubs -Itests/profile_stubs -Itests/stubs \
    -Iinclude -Imain -I"$1" tests/rules28_policy.c -o "$stubs/policy"
"$stubs/policy"
