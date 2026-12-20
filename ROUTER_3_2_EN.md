# RouterBox S3 · 3.2.0-rc1

[Русский](ROUTER_3_2_RU.md) · [Changes](#tools) · [Acceptance procedure](docs/32/acceptance.md) · [3.1 guide](ROUTER_3_1_EN.md)

This candidate targets a spare Waveshare ESP32-S3-ETH or ESP32-S3-POE-ETH(-M) board with W5500, 16 MB flash and 8 MB octal PSRAM. Use the [3.1 RC2 revision](https://github.com/andrk774/esp32_nat_router_w5500/tree/cde2d659645681c74bf3dcc322d1a1e6d691efc2) or its [build](https://github.com/andrk774/esp32_nat_router_w5500/actions/runs/50595771709) for upgrade testing. Physical acceptance is pending.

[Network map](docs/screenshots/desktop-map-32.png) · [Mobile layout](docs/screenshots/mobile-map-32.png) · [Favourites](docs/screenshots/mobile-favourites-32.png) · [Change preview](docs/screenshots/mobile-preview-32.png)

<a name="site"></a>
<a name="backup"></a>

## Setup and recovery

1. Save the working firmware, an [encrypted backup](ROUTER_2_9_EN.md#backup) and a copy of the stopped Companion database. Disconnect the modem and actuators. Keep USB recovery available. Restore the matching backup if you return to older firmware.
2. Extract the `routerbox-s3` artifact for this branch. Check `sha256sum -c SHA256SUMS`. Use one build throughout the trial.
3. Extract the site ZIP, run `python3 -m http.server 8000 --bind 127.0.0.1` inside it, then open the [demo](http://127.0.0.1:8000/) or the [USB installer](http://127.0.0.1:8000/install/) in Chrome or Edge. Check the version. Installation can erase your settings.
4. For manual USB flashing use the complete firmware ZIP. Write the bootloader at 0x0, partitions at 0x8000, initial OTA data at 0x19000 and the application at 0x20000. The separate application BIN is for compatible OTA only. A signed deployment requires the [owner's key](docs/27/update.md). No production signing credentials are included.
5. Join `ESP32_NAT_Router`, open the [wizard](http://192.168.4.1/router), set passwords and choose the primary uplink. Confirm trial settings within 180 seconds of restarting. Modem power recovery and diagnostics forwarding are opt-in and must be configured separately on replacement boards.
6. Extract the Companion archive in a separate directory and run `python3 -B tools/bench/bench.py all` there for a simulation. The test APK uses a temporary certificate.

<a name="build"></a>

## Build

Use PlatformIO 6.2.0 and `pio run -e esp32-s3-router` in a clean checkout. Keep the optional `esp32-s3-router-diag` build separate for per-task heap instrumentation. See [packaging](tools/distribution/README.md) and [independent build comparison](docs/32/build.md).

<a name="tools"></a>

## Features 201–230

| ID | Guide | Scope |
|---|---|---|
| 201 | [Modem](docs/32/health.md) | Recovery of an unresponsive PPP modem using a separate AT interface and external power switch. |
| 202 | [Memory](docs/32/health.md) | Estimate time to the 12 KiB internal memory reserve. |
| 203 | [Memory](docs/32/health.md) | Identify sustained per-task allocation growth in the diagnostic build. |
| 204 | [Companion](docs/32/companion.md) | Stage fault snapshots and forward over HTTPS when available. |
| 205 | [Build](docs/32/build.md) | Verify six dashboard resources before serving and accepting OTA. |
| 206 | [Quality](docs/32/quality.md) | Estimate bufferbloat using TCP latency during a short download. |
| 207 | [Quality](docs/32/quality.md) | Suggest an hour for downloads using measured demand. |
| 208 | [Quality](docs/32/quality.md) | Estimate suitability for games, calls and 1080p video. |
| 209 | [Quality](docs/32/quality.md) | Identify duplicate visible DHCP assignments. |
| 210 | [Quality](docs/32/quality.md) | Compare LAN results at different Wi-Fi transmit limits. |
| 211 | [SIM](docs/32/radio.md) | Forecast data exhaustion by plan period. |
| 212 | [SIM](docs/32/radio.md) | Compare user-defined costs, including overage. |
| 213 | [SIM](docs/32/radio.md) | Keep up to 30 days of per-slot quality observations in the browser while Tools is open. |
| 214 | [SIM](docs/32/radio.md) | Compare throughput and modem temperature. |
| 215 | [SIM](docs/32/radio.md) | Compare antenna positions using repeated signal samples. |
| 216 | [Panel](docs/32/panel.md) | Inspect link, router and client nodes. |
| 217 | [Panel](docs/32/panel.md) | Star and reorder favourite sections. |
| 218 | [Panel](docs/32/panel.md) | Switch between beginner and expert views with the same permissions. |
| 219 | [Panel](docs/32/panel.md) | Preview network changes before saving. |
| 220 | [Panel](docs/32/panel.md) | Replay up to 120 network snapshots in the current tab. |
| 221 | [Companion](docs/32/companion.md) | Notify when mains power returns. |
| 222 | [Android](docs/32/android.md) | Show a timestamped WAN speed graph on the home screen. |
| 223 | [Companion](docs/32/companion.md) | Explain possible causes and recommended actions in incident reports. |
| 224 | [Companion](docs/32/companion.md) | Require a designated Telegram administrator to approve an Ops deployment within 120 seconds. |
| 225 | [Companion](docs/32/companion.md) | Use /fleet in a private administrator chat. |
| 226 | [Bench](docs/32/acceptance.md) | Check enabled hardware and pin assignments before OTA. |
| 227 | [Bench](docs/32/acceptance.md) | Compare settings across OTA without logging their values. |
| 228 | [Build](docs/32/build.md) | Compare all four local images against GitHub Actions. |
| 229 | [Bench](docs/32/acceptance.md) | Produce an offline HTML report for a seven-day run. |
| 230 | [Bench](docs/32/acceptance.md) | Review build evidence, journals and operator checks together. |

<a name="check"></a>

## Before Stable

Use a separate [test series](docs/32/acceptance.md) for each board and modem mode. Check signed upgrades from 2.9 RC1, 3.0 RC1, 3.1 RC1 and 3.1 RC2, interrupted OTA recovery, client traffic, 100 failovers, 100 power cycles outside OTA and 168 continuous hours. Check all advertised peripherals, Android and deployed services. Simulated logs do not qualify. Publication requires a separate release decision.
