#!/bin/sh
set -eu
stubs=$(mktemp -d)
trap 'rm -rf "$stubs"' EXIT
for h in esp_app_desc esp_chip_info esp_flash esp_heap_caps esp_http_server esp_psram esp_timer esp_ota_ops; do
    : > "$stubs/$h.h"
done
"${CC:-cc}" -std=gnu11 -Wall -Werror -DCONFIG_ROUTER_UNIVERSAL=1 -I"$stubs" -Itests/stubs \
    -Iinclude -Imain -I"$1" tests/maintenance28_mock.c "$1/cJSON.c" -lm -o "$stubs/test"
"$stubs/test"
