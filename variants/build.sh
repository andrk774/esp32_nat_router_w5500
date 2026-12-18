#!/bin/sh
# Run from an activated ESP-IDF shell. No flash or monitor commands.
set -eu
cd "$(dirname "$0")"
: "${IDF_PATH:?Activate ESP-IDF 5.5.3 first}"
case "${1:-}" in
    mini|pro)
        model=$1
        cd "$model"
        python "$IDF_PATH/tools/idf.py" build merge-bin -o "routerbox_$model.factory.bin"
        python ../tests/check_build.py "$model" build
        ;;
    c6)
        # Build the exact co-processor shipped with the resolved host component.
        # Keep generated config, dependencies and build outputs outside managed_components.
        hosted=pro/managed_components/espressif__esp_hosted
        if [ ! -d "$hosted/slave" ]; then
            echo "Build Pro before the C6 companion" >&2
            exit 1
        fi
        work=$(mktemp -d)
        trap 'rm -rf "$work"' EXIT
        cp -R "$hosted/common" "$hosted/slave" "$work/"
        mkdir -p pro/build
        python "$IDF_PATH/tools/idf.py" -C "$work/slave" -DIDF_TARGET=esp32c6 \
            build merge-bin -o routerbox_c6.factory.bin
        python tests/check_build.py c6 "$work/slave/build"
        cp "$work/slave/build/routerbox_c6.factory.bin" pro/build/
        ;;
    *)
        echo "Usage: $0 mini|pro|c6" >&2
        exit 2
        ;;
esac
