#!/bin/sh
set -eu
bin=$(mktemp)
trap 'rm -f "$bin"' EXIT
wg=components/esp_wireguard/src
"${CC:-cc}" -std=gnu11 -Wall -Werror -DCONFIG_ROUTER_UNIVERSAL=1 \
    -Itests/recovery_stubs -Itests/ota_stubs -Itests/stubs -Iinclude \
    -I"$1" tests/settings29.c "$wg/crypto.c" "$wg/crypto/refc/chacha20.c" \
    "$wg/crypto/refc/chacha20poly1305.c" "$wg/crypto/refc/poly1305-donna.c" \
    "$1/cJSON.c" -lm -o "$bin"
"$bin"
