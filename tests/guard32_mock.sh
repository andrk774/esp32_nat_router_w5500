#!/bin/sh
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/mbedtls"
for header in esp_attr esp_heap_caps esp_heap_task_info esp_crt_bundle esp_http_client esp_random esp_timer mbedtls/platform_util; do
    : > "$work/$header.h"
done
for tracking in 0 1; do
    "${CC:-cc}" -std=gnu11 -Wall -Wextra -Werror -I"$work" -Itests/stubs -Itests/ota_stubs \
        -Iinclude -Imain -Iusb_modem_components/usb_modem_uplink -I"$1" \
        -DCONFIG_ROUTER_UNIVERSAL=1 -DCONFIG_HEAP_TASK_TRACKING="$tracking" \
        tests/guard32_mock.c "$1/cJSON.c" -lm -o "$work/guard"
    "$work/guard"
done
