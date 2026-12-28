#!/bin/sh
# Exercise both package identities in a disposable directory. No release credentials.
set -eu
cd "$(dirname "$0")/.."
testroot=$(mktemp -d)
trap 'rm -rf "$testroot"' EXIT
mkdir -p "$testroot/repo/android"
cp -R AndroidManifest.xml build.sh test.sh zxing.sh usbserial.sh vendor assets src res test "$testroot/repo/android"
cd "$testroot/repo/android"
unset ROUTERBOX_KEYSTORE ROUTERBOX_KEY_ALIAS ROUTERBOX_CERT_SHA256
if sh build.sh release > "$testroot/release.log" 2>&1; then
    echo 'Release build accepted missing keystore' >&2
    exit 1
fi
grep -q ROUTERBOX_KEYSTORE "$testroot/release.log"
if sh build.sh typo > "$testroot/typo.log" 2>&1; then
    echo 'Unknown build mode accepted' >&2
    exit 1
fi
if ZXING_JAR=assets/zxing.txt sh zxing.sh "$testroot/invalid.jar" > "$testroot/hash.log" 2>&1; then
    echo 'Unverified ZXing JAR accepted' >&2
    exit 1
fi
grep -q 'Unexpected ZXing Core digest' "$testroot/hash.log"
sh zxing.sh "$testroot/core.jar"
export ZXING_JAR="$testroot/core.jar"
sh build.sh
test -s out/routerbox-3.2.0-rc1-test.apk
# Temporary test certificate. Exercise a first install and a subsequent build with the same signer.
export ROUTERBOX_KEYSTORE="$testroot/fixture.p12" ROUTERBOX_KEY_ALIAS=fixture
keytool -genkeypair -keystore "$ROUTERBOX_KEYSTORE" -storepass android -storetype PKCS12 \
    -alias fixture -dname "CN=Disposable Test" -keyalg RSA -keysize 2048 -validity 1 -noprompt
keytool -exportcert -keystore "$ROUTERBOX_KEYSTORE" -storepass android -alias fixture -file "$testroot/test.der"
export ROUTERBOX_CERT_SHA256=0000000000000000000000000000000000000000000000000000000000000000
if printf 'android\n' | sh build.sh release > "$testroot/pin.log" 2>&1; then
    echo 'Release accepted incorrect signing certificate' >&2
    exit 1
fi
grep -q 'certificate mismatch' "$testroot/pin.log" || { cat "$testroot/pin.log" >&2; exit 1; }
apk=out/routerbox-3.2.0-rc1-release.apk
test ! -e "$apk"
ROUTERBOX_CERT_SHA256=$(sha256sum "$testroot/test.der" | cut -d ' ' -f 1)
for run in 1 2; do
    printf 'android\n' | sh build.sh release
    "$ANDROID_HOME/build-tools/35.0.0/apksigner" verify --print-certs "$apk" > "$testroot/cert"
    grep -Fq "certificate SHA-256 digest: $ROUTERBOX_CERT_SHA256" "$testroot/cert"
done
echo 'Android package and persistent signer checks passed'
