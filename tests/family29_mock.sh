#!/bin/sh
# Simulate both directions of the existing SoftAP policy and the voucher store.
set -eu
stubs=$(mktemp -d)
trap 'rm -rf "$stubs"' EXIT
mkdir "$stubs/mbedtls" "$stubs/freertos" "$stubs/lwip"
for h in sdkconfig.h esp_timer.h esp_random.h esp_wifi.h mbedtls/platform_util.h mbedtls/sha256.h freertos/FreeRTOS.h freertos/semphr.h lwip/pbuf.h; do
    : > "$stubs/$h"
done
"${CC:-cc}" -std=gnu11 -Wall -Werror -DCONFIG_ROUTER_UNIVERSAL=1 -DCONFIG_ETH_UPLINK=1 \
    -ffunction-sections -Wl,--gc-sections -I"$stubs" -Itests/ota_stubs -Itests/profile_stubs -Itests/stubs \
    -Iinclude -Imain -Icomponents/http_server -I"$1" tests/family29_mock.c components/http_server/qr/qrcodegen.c "$1/cJSON.c" -lm -o "$stubs/test"
"$stubs/test"
