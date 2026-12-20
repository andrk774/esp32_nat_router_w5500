#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
bin=$(mktemp)
trap 'rm -f "$bin"' EXIT
compile_and_run() {
    "$CC" -std=c11 -Wall -Wextra -Werror -Iinclude -Icomponents/http_server -Itests/stubs \
        "$@" -o "$bin"
    "$bin"
}
: "${CC:=cc}"
compile_and_run tests/router_test.c components/http_server/captive_dns.c
for mode in wifi eth usb; do
    set -- tests/settings_test.c components/cmd_router/wifi_settings.c
    case "$mode" in
        eth) set -- "$@" -DCONFIG_ETH_UPLINK=1 ;;
        usb) set -- "$@" -DCONFIG_ETH_UPLINK=1 -DCONFIG_USB_MODEM_UPLINK=1 ;;
    esac
    compile_and_run "$@"
    echo "Settings tests passed ($mode)"
done
compile_and_run tests/wan_test.c
compile_and_run tests/maintenance28_test.c
compile_and_run tests/resources30.c
compile_and_run tests/watch31.c
compile_and_run tests/health32.c
compile_and_run -DOLED_WIDTH=128 -DOLED_HEIGHT=64 tests/oled31.c
compile_and_run -DOLED_WIDTH=72 -DOLED_HEIGHT=40 tests/oled31.c
compile_and_run -Wno-unused-parameter tests/local30.c
compile_and_run tests/health29.c
compile_and_run tests/modem28_test.c
compile_and_run tests/insight28_test.c
compile_and_run tests/hardware28_test.c
compile_and_run tests/rules28_test.c
sh tests/access28.sh
sh tests/routes27_vpn.sh
compile_and_run tests/system27_test.c
compile_and_run tests/hardware27_test.c
compile_and_run tests/modem27_test.c
compile_and_run tests/network27_test.c
compile_and_run tests/link_quality_test.c
compile_and_run tests/telemetry_test.c
compile_and_run tests/dns_filter_test.c
compile_and_run tests/modem_status_test.c
compile_and_run tests/policy_test.c
compile_and_run tests/ota_test.c main/ota_trial.c -Itests/ota_stubs -DCONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=1
compile_and_run tests/ota_test.c main/ota_trial.c -Itests/ota_stubs

# The full profile round trip also exercises JSON parsing and serialization.
# Point CJSON_DIR at the ESP-IDF cJSON sources to enable this optional test.
if [ -n "${CJSON_DIR:-}" ]; then
    sh tests/guard32_mock.sh "$CJSON_DIR"
    compile_and_run tests/ota_test.c main/ota_trial.c -Itests/ota_stubs -DCONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=1 -DCONFIG_ROUTER_UNIVERSAL=1 -I"$CJSON_DIR"
    compile_and_run -I"$CJSON_DIR" tests/integrity30.c "$CJSON_DIR/cJSON.c" -lm
    wg=components/esp_wireguard/src
    set -- "$wg/crypto.c" "$wg/crypto/refc/chacha20.c" "$wg/crypto/refc/chacha20poly1305.c" "$wg/crypto/refc/poly1305-donna.c"
    "$CC" -std=gnu11 -Wall -Werror -DCONFIG_ETH_UPLINK=1 -DCONFIG_ROUTER_UNIVERSAL=1 \
        -Itests/profile_stubs -Itests/ota_stubs -Itests/stubs -Iinclude -Imain \
        -I"$CJSON_DIR" tests/profile_test.c "$CJSON_DIR/cJSON.c" -lm -o "$bin"
    "$bin"
    "$CC" -std=gnu11 -Wall -Werror -DCONFIG_ROUTER_UNIVERSAL=1 \
        -Itests/recovery_stubs -Itests/ota_stubs -Itests/stubs -Iinclude \
        -I"$CJSON_DIR" tests/recovery_test.c "$@" "$CJSON_DIR/cJSON.c" -lm -o "$bin"
    "$bin"
    compile_and_run -I"$CJSON_DIR" -Imain -Itests/telegram27_stubs -Itests/ota_stubs \
        -DCONFIG_ROUTER_UNIVERSAL=1 tests/telegram27_test.c "$CJSON_DIR/cJSON.c" -lm
    compile_and_run -I"$CJSON_DIR" tests/update27_test.c "$CJSON_DIR/cJSON.c" -lm
    "$CC" -std=gnu11 -Wall -Werror -DCONFIG_ROUTER_UNIVERSAL=1 \
        -Itests/recovery_stubs -Itests/ota_stubs -Itests/stubs -Iinclude \
        -I"$CJSON_DIR" tests/update27_backup.c "$@" "$CJSON_DIR/cJSON.c" -lm -o "$bin"
    "$bin"
    "$CC" -std=gnu11 -Wall -Werror -DCONFIG_ROUTER_UNIVERSAL=1 -DCONFIG_ETH_UPLINK=1 \
        -Itests/routes27_stubs -Itests/ota_stubs -Itests/stubs -Iinclude -Imain \
        -Icomponents/esp_wireguard/include -I"$CJSON_DIR" tests/routes27_test.c \
        components/esp_wireguard/src/wireguard_awg.c "$CJSON_DIR/cJSON.c" -lm -o "$bin"
    "$bin"
    compile_and_run -I"$CJSON_DIR" tests/hardware28_json.c "$CJSON_DIR/cJSON.c" -lm
    compile_and_run -I"$CJSON_DIR" -Imain -Itests/telegram27_stubs -Itests/ota_stubs \
        -Itests/modem28_stubs -Iusb_modem_components/usb_modem_uplink \
        -DCONFIG_ROUTER_UNIVERSAL=1 tests/modem28_api.c "$CJSON_DIR/cJSON.c" -lm
    sh tests/settings29.sh "$CJSON_DIR"
    sh tests/health29_mock.sh "$CJSON_DIR"
    sh tests/family29_mock.sh "$CJSON_DIR"
    sh tests/radio29.sh "$CJSON_DIR"
    compile_and_run -I"$CJSON_DIR" -Imain tests/sensors29.c "$CJSON_DIR/cJSON.c" -lm
    sh tests/sensors29_mock.sh "$CJSON_DIR"
    sh tests/hardware30.sh "$CJSON_DIR"
    sh tests/network27_mock.sh "$CJSON_DIR"
    sh tests/diag31_mock.sh "$CJSON_DIR"
    sh tests/maintenance28_mock.sh "$CJSON_DIR"
    sh tests/rules28_mock.sh "$CJSON_DIR"
    sh tests/insight28_mock.sh "$CJSON_DIR"
    compile_and_run -I"$CJSON_DIR" tests/release_test.c "$CJSON_DIR/cJSON.c" -lm
fi
