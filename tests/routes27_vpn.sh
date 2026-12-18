#!/bin/sh
set -eu
# Define the minimal mocked SDK in one translation unit.
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT
mkdir -p "$temp"/lwip "$temp"/mbedtls "$temp"/freertos
for h in lwip/ip lwip/netif lwip/ip_addr lwip/arch lwip/pbuf lwip/netdb lwip/err \
         mbedtls/base64 freertos/task freertos/FreeRTOS esp_sntp esp_log esp_netif; do
    : > "$temp/$h.h"
done
"${CC:-cc}" -std=gnu11 -Wall -Werror -DCONFIG_ROUTER_UNIVERSAL=1 -DCONFIG_ETH_UPLINK=1 \
    -I"$temp" -Itests/routes27_stubs -Itests/stubs -Iinclude -Imain \
    -Icomponents/esp_wireguard/include -Icomponents/esp_wireguard/src \
    tests/routes27_vpn.c components/esp_wireguard/src/wireguard_awg.c "$@" -o "$temp/test"
"$temp/test"
