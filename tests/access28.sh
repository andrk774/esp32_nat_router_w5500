#!/bin/sh
# No arguments tests the portable TOTP and blocking logic. For the integration
# suite pass the ESP-IDF components directory and host mbedTLS library directory.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
if [ "$#" -eq 0 ]; then
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain tests/access28.c -lcrypto -o "$tmp/check"
    "$tmp/check"
else
    json="$1/json/cJSON"
    mbed="$1/mbedtls/mbedtls"
    "${CC:-cc}" -std=gnu11 -Wall -Werror -Wno-unused-function -DCONFIG_ROUTER_UNIVERSAL=1 \
        -Iinclude -Itests/telegram27_stubs -Itests/recovery_stubs -Itests/ota_stubs -Itests/stubs \
        -I"$mbed/include" -I"$json" tests/access28.c "$json/cJSON.c" \
        "$2/libmbedx509.a" "$2/libmbedcrypto.a" -lm -o "$tmp/check"
    openssl req -new -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -days 1 \
        -subj '/CN=router.test' -addext subjectAltName=DNS:router.test -keyout "$tmp/key" -out "$tmp/cert"
    openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-256 -out "$tmp/wrong"
    "$tmp/check" "$tmp/cert" "$tmp/key" "$tmp/wrong"
fi
