#!/bin/sh
# Build a test APK with a transient certificate. No external dependencies.
set -eu
cd "$(dirname "$0")"
: "${ANDROID_HOME:?Set ANDROID_HOME to Android SDK with platform 35 and build-tools 35.0.0}"
tools="$ANDROID_HOME/build-tools/35.0.0"
api="$ANDROID_HOME/platforms/android-35/android.jar"
out="out/routerbox-2.8.0-rc1-test.apk"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p out "$work/classes" "$work/dex"
javac --release 8 -encoding UTF-8 -d "$work/tests" src/Address.java test/AddressTest.java
java -ea -classpath "$work/tests" dev.routerbox.s3.AddressTest
"$tools/aapt2" compile --dir res -o "$work/res.zip"
"$tools/aapt2" link -I "$api" --manifest AndroidManifest.xml -o "$work/layout.apk" "$work/res.zip"
javac --release 8 -encoding UTF-8 -classpath "$api" -d "$work/classes" src/*.java
"$tools/d8" --min-api 26 --lib "$api" --output "$work/dex" "$work"/classes/dev/routerbox/s3/*.class
(cd "$work/dex" && jar uMf ../layout.apk classes.dex)
"$tools/zipalign" -f 4 "$work/layout.apk" "$work/aligned.apk"
keytool -genkeypair -keystore "$work/test.p12" -storepass android -keypass android -storetype PKCS12 \
    -alias rb-test -dname "CN=RouterBox Test" -keyalg RSA -keysize 2048 -validity 365 -noprompt
"$tools/apksigner" sign --ks "$work/test.p12" --ks-pass pass:android --out "$out" "$work/aligned.apk"
"$tools/apksigner" verify --verbose "$out"
"$tools/aapt" dump badging "$out" | grep -E 'package:|launchable-activity:|sdkVersion:'
