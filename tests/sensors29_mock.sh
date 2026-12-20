#!/bin/sh
set -eu
stubs=$(mktemp -d)
trap 'rm -rf "$stubs"' EXIT
mkdir "$stubs/driver" "$stubs/nimble" "$stubs/host" "$stubs/freertos"
for h in esp_rom_sys sdkconfig driver/gpio driver/uart esp_now esp_timer esp_psram freertos/FreeRTOS freertos/task host/ble_hs nimble/nimble_port nimble/nimble_port_freertos; do
    : > "$stubs/$h.h"
done
"${CC:-cc}" -std=gnu11 -Wall -Werror -DCONFIG_ROUTER_UNIVERSAL=1 -DCONFIG_BT_NIMBLE_ENABLED=1 \
    -DCONFIG_BT_NIMBLE_MEM_ALLOC_MODE_EXTERNAL=1 -I"$stubs" -Itests/stubs \
    -Iinclude -Imain -I"$1" tests/sensors29_mock.c "$1/cJSON.c" -lm -o "$stubs/test"
"$stubs/test"
