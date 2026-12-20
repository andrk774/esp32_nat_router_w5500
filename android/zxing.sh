#!/bin/sh
# Copy into the disposable build directory and verify the exact bytes used by javac and d8.
set -eu
if [ -n "${ZXING_JAR:-}" ]; then
    cp "$ZXING_JAR" "$1"
else
    curl --fail --silent --show-error --retry 2 --max-time 60 \
        https://repo.maven.apache.org/maven2/com/google/zxing/core/3.5.4/core-3.5.4.jar -o "$1"
fi
echo "71de5d89341b5fcf5dd89da7f44e84d825d0e084cdf3ec77c9abe26b0f0ceb13  $1" | sha256sum -c --status || {
    echo "Unexpected ZXing Core digest" >&2
    exit 1
}
