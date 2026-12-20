#!/bin/sh
# Optional host-only integration test, using mbedTLS's published test key.
# Arguments: ESP-IDF components directory and host-built libmbedcrypto.a.
set -eu
cd "$(dirname "$0")/.."
mbed="$1/mbedtls/mbedtls"
json="$1/json/cJSON"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/freertos"
for name in sdkconfig esp_app_format esp_crt_bundle esp_heap_caps esp_http_client \
    esp_http_server esp_ota_ops esp_timer freertos/FreeRTOS freertos/task nvs; do
    : > "$tmp/$name.h"
done
python3 - "$tmp" <<'PY'
from pathlib import Path
import sys
app = bytearray(8192)
app[0], app[12] = 0xe9, 9
app[3] = 0x40
marker = b'RB-W5500:1:S3:16M:8M:SPI2:12,11,13,14,10,9:ETH\x00'
app[300:300+len(marker)] = marker
app[32:36] = bytes.fromhex('3254cdab')
app[48:53] = b'2.7.1'
app[80:96] = b'esp32_nat_router'
(Path(sys.argv[1]) / 'test.bin').write_bytes(app)
PY
"${CC:-cc}" -std=c11 -Wall -Werror -Icomponents/http_server -I"$mbed/include" \
    tests/assets32.c "$2" -o "$tmp/check-assets"
"$tmp/check-assets"
key="$mbed/framework/data_files/ec_256_prv.pem"
python3 tools/distribution/sign.py "$key" "$tmp/test.bin" "$tmp/test.signed.bin" > "$tmp/report"
openssl pkey -in "$key" -pubout -outform DER -out "$tmp/pub.der"
"${CC:-cc}" -std=gnu11 -Wall -Werror -DCONFIG_ROUTER_UNIVERSAL=1 \
    -I"$tmp" -Iinclude -Itests/stubs -I"$mbed/include" -I"$json" \
    tests/update27_signed.c "$json/cJSON.c" "$2" -lm -o "$tmp/check"
"$tmp/check" "$tmp/pub.der" "$tmp/test.signed.bin"
