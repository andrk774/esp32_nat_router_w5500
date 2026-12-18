#!/bin/sh
# Build both network modules with simulated transports. No ESP-IDF or sockets required.
set -eu
stubs=$(mktemp -d)
trap 'rm -rf "$stubs"' EXIT
mkdir "$stubs/freertos" "$stubs/lwip" "$stubs/mbedtls"
for h in sdkconfig.h freertos/FreeRTOS.h freertos/task.h freertos/queue.h esp_crt_bundle.h \
         esp_http_client.h esp_netif.h esp_sntp.h esp_timer.h esp_log.h esp_random.h \
         lwip/sockets.h mbedtls/platform_util.h; do
    : > "$stubs/$h"
done
"${CC:-cc}" -std=gnu11 -Wall -Werror -DCONFIG_ROUTER_UNIVERSAL=1 \
    -I"$stubs" -Itests/stubs -Iinclude -Imain -I"$1" tests/network27_mock.c \
    "$1/cJSON.c" -lm -o "$stubs/test"
"$stubs/test"
