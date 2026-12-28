#!/bin/sh
# Local, explicit release signing. The default CI artifact always uses a temporary certificate.
set -eu
cd "$(dirname "$0")"
: "${ANDROID_HOME:?Set ANDROID_HOME to Android SDK with platform 35 and build-tools 35.0.0}"
tools="$ANDROID_HOME/build-tools/35.0.0"
api="$ANDROID_HOME/platforms/android-35/android.jar"
mode=${1-test}
package=dev.routerbox.s3
if [ "$#" -gt 1 ]; then echo "Usage: sh android/build.sh [test|release]" >&2; exit 2; fi
case "$mode" in
    test) ;;
    release)
        : "${ROUTERBOX_KEYSTORE:?Absolute path to an existing keystore outside the source tree}"
        : "${ROUTERBOX_KEY_ALIAS:?Existing signing alias}"
        : "${ROUTERBOX_CERT_SHA256:?Expected DER certificate digest, 64 hex digits}"
        case "$ROUTERBOX_KEYSTORE" in
            /*) ;;
            *) echo "ROUTERBOX_KEYSTORE must be an absolute path" >&2; exit 2 ;;
        esac
        test -f "$ROUTERBOX_KEYSTORE" && test -r "$ROUTERBOX_KEYSTORE" || {
            echo "Cannot read ROUTERBOX_KEYSTORE" >&2; exit 2;
        }
        case "$(realpath "$ROUTERBOX_KEYSTORE")" in
            "$(realpath ..)"/*) echo "Keep the release keystore outside the repository" >&2; exit 2 ;;
        esac
        digest=$(printf '%s' "$ROUTERBOX_CERT_SHA256" | tr A-F a-f)
        if [ "${#digest}" -ne 64 ] || ! printf '%s\n' "$digest" | grep -Eq '^[a-f0-9]{64}$'; then
            echo "Invalid ROUTERBOX_CERT_SHA256" >&2; exit 2
        fi
        package=dev.routerbox.s3.release ;;
    *) echo "Usage: sh android/build.sh [test|release]" >&2; exit 2 ;;
esac

out="out/routerbox-3.2.0-rc1-$mode.apk"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p out "$work/classes" "$work/dex"
sh zxing.sh "$work/core.jar"
export ZXING_JAR="$work/core.jar"
sh test.sh
sh usbserial.sh "$work/usbserial.jar" "$api"
label="RouterBox S3"
if [ "$mode" = test ]; then label="$label Test"; fi
sed "s/android:label=\"RouterBox S3\"/android:label=\"$label\"/g" AndroidManifest.xml > "$work/AndroidManifest.xml"
"$tools/aapt2" compile --dir res -o "$work/res.zip"
"$tools/aapt2" link -I "$api" -A assets --manifest "$work/AndroidManifest.xml" --rename-manifest-package "$package" \
    --java "$work/generated" -o "$work/layout.apk" "$work/res.zip"
javac --release 8 -encoding UTF-8 -classpath "$api:$ZXING_JAR:$work/usbserial.jar" -d "$work/classes" src/*.java "$work/generated/dev/routerbox/s3/R.java"
"$tools/d8" --min-api 26 --lib "$api" --output "$work/dex" "$work"/classes/dev/routerbox/s3/*.class "$ZXING_JAR" "$work/usbserial.jar"
(cd "$work/dex" && jar uMf ../layout.apk classes.dex)
"$tools/zipalign" -f 4 "$work/layout.apk" "$work/aligned.apk"

if [ "$mode" = test ]; then
    keytool -genkeypair -keystore "$work/test.p12" -storepass android -keypass android -storetype PKCS12 \
        -alias rb-test -dname "CN=RouterBox Test" -keyalg RSA -keysize 2048 -validity 365 -noprompt
    set -- --ks "$work/test.p12" --ks-pass pass:android
else
    # Let apksigner prompt. Real passwords must never appear in command arguments.
    set -- --ks "$ROUTERBOX_KEYSTORE" --ks-key-alias "$ROUTERBOX_KEY_ALIAS"
fi
"$tools/apksigner" sign "$@" --v4-signing-enabled false --out "$work/signed.apk" "$work/aligned.apk"
"$tools/apksigner" verify --verbose --print-certs "$work/signed.apk" > "$work/check"
if [ "$mode" = release ] && ! grep -Fxq "Signer #1 certificate SHA-256 digest: $digest" "$work/check"; then
    echo "Signing certificate mismatch" >&2
    exit 1
fi
grep -E '^Verified|^Number of signers:' "$work/check"
"$tools/aapt" dump badging "$work/signed.apk" > "$work/info"
grep -Fq "package: name='$package' versionCode='30201' versionName='3.2.0-rc1'" "$work/info"
grep -Fq "launchable-activity: name='dev.routerbox.s3.Dashboard'" "$work/info"
grep -Fxq "application-label:'$label'" "$work/info"
"$tools/aapt" dump xmltree "$work/signed.apk" AndroidManifest.xml > "$work/manifest"
jar tf "$work/signed.apk" | grep -Fxq assets/zxing.txt
jar tf "$work/signed.apk" | grep -Fxq assets/usb-serial-license.txt
"$tools/aapt" dump xmltree "$work/signed.apk" res/xml/status_widget.xml > "$work/widget"
grep -Fq 'dev.routerbox.s3.WidgetConfigure' "$work/widget"
"$tools/aapt" dump xmltree "$work/signed.apk" res/xml/speed_widget.xml > "$work/speed-widget"
grep -Fq 'dev.routerbox.s3.WidgetConfigure' "$work/speed-widget"
"$tools/aapt" dump xmltree "$work/signed.apk" res/layout/speed.xml | grep -q 'E: ImageView'
grep -Fq 'dev.routerbox.s3.SpeedWidget' "$work/manifest"
for feature in camera camera.autofocus location nfc wifi; do
    grep -Fq "uses-feature-not-required: name='android.hardware.$feature'" "$work/info"
done
if grep -Fq android.permission.ACCESS_BACKGROUND_LOCATION "$work/info"; then exit 1; fi
for item in dev.routerbox.s3.AlertHistory dev.routerbox.s3.WifiSettings dev.routerbox.s3.WidgetOpen \
    android.permission.ACCESS_WIFI_STATE android.permission.BIND_JOB_SERVICE \
    dev.routerbox.s3.Scanner dev.routerbox.s3.WidgetConfigure dev.routerbox.s3.WidgetRefresh \
    android.permission.CAMERA android.permission.NFC android.permission.ACCESS_FINE_LOCATION \
    dev.routerbox.s3.RouterMap dev.routerbox.s3.StatusTile android.permission.BIND_QUICK_SETTINGS_TILE android.service.quicksettings.action.QS_TILE; do
    grep -Fq "$item" "$work/manifest"
done
grep -E 'package:|launchable-activity:|sdkVersion:' "$work/info"
mv "$work/signed.apk" "$out"
printf 'Verified %s\n' "$out"
