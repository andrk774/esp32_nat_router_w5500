#!/bin/sh
set -eu
# Official MIT source, pinned in vendor/usb-serial/SOURCE.md. Only IntDef is used at compile time.
out=$1
api=$2
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
curl --fail --silent --show-error --retry 2 --max-time 60 \
  https://dl.google.com/dl/android/maven2/androidx/annotation/annotation-jvm/1.10.0/annotation-jvm-1.10.0.jar -o "$work/annotation.jar"
echo "ddd072ddbb553178e205517ce777b2f05aa9e412982d9ecb4eedc74f1212f697  $work/annotation.jar" | sha256sum -c --status
mkdir -p "$work/classes"
printf 'package com.hoho.android.usbserial; public final class BuildConfig { public static final boolean DEBUG=false; }\n' > "$work/BuildConfig.java"
find vendor/usb-serial/java -name '*.java' > "$work/sources"
printf '%s\n' "$work/BuildConfig.java" >> "$work/sources"
javac --release 8 -encoding UTF-8 -cp "$api:$work/annotation.jar" -d "$work/classes" @"$work/sources"
jar cf "$out" -C "$work/classes" .
