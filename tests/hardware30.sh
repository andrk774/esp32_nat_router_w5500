#!/bin/sh
set -eu
dir=$(mktemp -d)
bin=$dir/test
trap 'rm -rf "$dir"' EXIT
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain -I"$1" tests/hardware30.c "$1/cJSON.c" -lm -o "$bin"
"$bin"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain tests/hardware30_drivers.c -o "$bin"
"$bin"

mkdir "$dir/driver" "$dir/freertos"
for name in driver/pulse_cnt sdmmc_cmd sdkconfig esp_wifi esp_timer led_strip_status esp_sntp esp_rom_sys esp_vfs_fat esp_netif driver/sdspi_host driver/i2c_master driver/ledc driver/gpio freertos/FreeRTOS freertos/task oled_display router_config vpn_config wireguard_awg; do
    : > "$dir/$name.h"
done
"${CC:-cc}" -std=gnu11 -Wall -Werror -DCONFIG_ROUTER_UNIVERSAL=1 -I"$dir" -Itests/stubs -Iinclude -Imain -I"$1" tests/hardware30_mock.c "$1/cJSON.c" -lm -o "$dir/test"
"$dir/test"

for source in tests/hardware31.c tests/sensors31.c; do
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain -I"$1" "$source" -o "$bin"
    "$bin"
done
