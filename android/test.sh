#!/bin/sh
set -eu
cd "$(dirname "$0")"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
sh zxing.sh "$out/core.jar"
javac --release 8 -cp "$out/core.jar" -encoding UTF-8 -d "$out" src/Address.java src/RouterApi.java src/Events.java src/Display.java src/Snapshot.java src/SitePlan.java src/Voice.java \
    src/QrFrame.java src/WifiMatch.java src/AlertLog.java src/WidgetTargets.java src/SpeedChart.java src/SerialLog.java test/*.java
java -ea -cp "$out:$out/core.jar" dev.routerbox.s3.LinksTest
java -ea -cp "$out" dev.routerbox.s3.AddressTest
java -ea -cp "$out" dev.routerbox.s3.DisplayTest
java -ea -cp "$out" dev.routerbox.s3.MobileTest
java -ea -cp "$out" dev.routerbox.s3.SpeedChartTest
java -ea -cp "$out" dev.routerbox.s3.SerialLogTest
java -ea -cp "$out" dev.routerbox.s3.ProtocolTest
# The temporary credential protects only a disposable loopback TLS fixture.
password=$(od -An -N16 -tx1 /dev/urandom | tr -d ' \n')
keytool -genkeypair -alias localhost -keyalg EC -keystore "$out/mock.p12" -storetype PKCS12 \
    -storepass "$password" -dname CN=localhost -ext SAN=ip:127.0.0.1 -validity 1 -noprompt
java -ea -cp "$out" dev.routerbox.s3.TlsTest "$out/mock.p12" "$password"
