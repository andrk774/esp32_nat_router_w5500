#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
bin=$(mktemp)
trap 'rm -f "$bin"' EXIT
"${CC:-cc}" -std=gnu11 -Wall -Wextra -Werror -DCONFIG_ROUTER_UNIVERSAL=1 \
  -Itests/radio29_stubs -Itests/stubs -Itests/telegram27_stubs -Itests/modem28_stubs \
  -Itests/ota_stubs -Iusb_modem_components/usb_modem_uplink -Iinclude -Imain -I"$1" \
  tests/radio29.c "$1/cJSON.c" -lm -o "$bin"
TZ=UTC "$bin"
