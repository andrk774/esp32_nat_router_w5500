#!/bin/sh
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/lwip" "$work/freertos"
for hdr in esp_attr esp_timer esp_heap_caps esp_eth esp_crt_bundle esp_http_client esp_system lwip/inet freertos/FreeRTOS; do
    : > "$work/$hdr.h"
done
"${CC:-cc}" -std=gnu11 -Wall -Werror -I"$work" -Itests/stubs -Iinclude -Imain -I"$1" \
    tests/diag31_mock.c "$1/cJSON.c" -lm -o "$work/mock"
"$work/mock"
