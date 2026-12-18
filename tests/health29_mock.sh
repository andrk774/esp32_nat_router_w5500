#!/bin/sh
set -eu
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/lwip"
for mod in esp_heap_caps esp_psram esp_ota_ops esp_image_format esp_vfs_fat esp_netif esp_system esp_timer lwip/stats lwip/lwip_napt; do
    : > "$tmp/$mod.h"
done
"${CC:-cc}" -std=gnu11 -Wall -Werror -I"$tmp" -Itests/stubs -Iinclude -Imain -I"$1" \
    tests/health29_mock.c "$1/cJSON.c" -lm -o "$tmp/test"
"$tmp/test"
