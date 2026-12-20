# RouterBox S3 · 3.0.0-rc1

[Русский](ROUTER_3_0_RU.md) · [Install](#site) · [Items 101–150](#tools) · [Hardware checklist](#check) · [Previous 100 items](ROUTER_2_9_EN.md#tools)

This trial build targets Waveshare ESP32-S3-ETH and ESP32-S3-POE-ETH(-M) with W5500, 16 MB flash and 8 MB octal PSRAM. Use a spare router with USB recovery available. Board, phone, modem and live service tests are pending.

<a name="site"></a>
<a name="backup"></a>

## Install or upgrade from 2.9

1. Keep the working image, an [encrypted backup](ROUTER_2_9_EN.md#backup) and its passphrase. Older builds might not read profiles changed in 3.0. Restore a matching backup when reverting.
2. Check the board and the bundle with `sha256sum -c SHA256SUMS`. Provide stable power and disconnect the modem and actuators. See the [wiring diagram](docs/wiring.svg).
3. Verify the version in the [online installer](https://andrk774.github.io/esp32_nat_router_w5500/install/). It may still host an older build. To use the local kit, unzip `routerbox-site-3.0.0-rc1.zip` and run `python3 -m http.server 8000 --bind 127.0.0.1` inside it. Open the [demo](http://127.0.0.1:8000/) or [installer](http://127.0.0.1:8000/install/) in desktop Chrome or Edge.
4. Use the full S3 ZIP for a first install. Erasing flash removes saved settings. The standalone BIN is for compatible OTA only. This RC ships without a production `.signed.bin`. Devices enforcing signatures require an owner-signed image.
5. On a clean board join `ESP32_NAT_Router`, open the [dashboard](http://192.168.4.1/router), set passwords and choose an uplink. Reconnect and confirm trial settings within 180 seconds after restarting. Check [power restrictions and OTA recovery](docs/30/update.md) before updating.

<a name="build"></a>
<a name="usb"></a>

## Build and compatibility

Run `pio run -e esp32-s3-router` at the source root. See the [packaging instructions](tools/distribution/README.md), [modem compatibility](ROUTER_2_9_EN.md#usb) and [first boot](ROUTER_2_9_EN.md#setup). The S3 partition layout is unchanged. Available SIM and APN features depend on the modem. Local spending estimates may differ from the operator's bill.

<a name="projects"></a>

## Components

The dashboard runs on S3. Companion requires a separate computer with Python 3.11+. RouterBox OS targets dedicated Linux routers. The Android app runs on the phone. [Mini and Pro](docs/29/variants.md) are separate experimental projects.

[Dashboard](docs/screenshots/desktop-overview-30.png) · [Tools](docs/screenshots/desktop-tools-30.png) · [Wi-Fi coverage](docs/screenshots/desktop-coverage-30.png) · [Traffic](docs/screenshots/desktop-flow-30.png) · [Mobile](docs/screenshots/mobile-coverage-30.png) · [Night mode](docs/screenshots/mobile-dark-30.png)

<a name="tools"></a>

## Items 101–150

Use the linked guides for setup, device requirements and limitations.

| # | Guide | Feature and scope |
|---|---|---|
| 101 | [OTA](docs/30/update.md) | Resume GitHub OTA with Range while staged data is in PSRAM. |
| 102 | [Hardware](docs/30/hardware.md) | Require stable power readings for OTA using configured sensors. |
| 103 | [Overview](docs/30/interface.md) | Reduce dashboard memory usage automatically when RAM runs low. |
| 104 | [Overview](docs/30/interface.md) | Track flash writes and erasures since boot, without inferring remaining lifespan. |
| 105 | [OTA](docs/30/update.md) | Simulate interrupted OTA and follow the separate hardware test procedure. |
| 106 | [WAN](docs/30/wan.md) | Warn about rising latency and repeated failed checks. |
| 107 | [WAN](docs/30/wan.md) | Delay automatic failback until the primary has been stable for three minutes by default. |
| 108 | [WAN](docs/30/wan.md) | Measure upload after confirming a transfer of up to 256 KiB to Cloudflare. |
| 109 | [WAN](docs/30/wan.md) | Estimate IPv4 MTU when ICMP probes are permitted. |
| 110 | [WAN](docs/30/wan.md) | Show the time from detected failure to a successful backup probe. |
| 111 | [Modem](docs/30/radio.md) | Validate automatic PPP APNs using TCP and DNS and bound retries. |
| 112 | [Modem](docs/30/radio.md) | Keep separate APN and allowance settings for each SIM slot. |
| 113 | [Modem](docs/30/radio.md) | Suggest a virtual operator from SIM or network name with a confidence label. |
| 114 | [Modem](docs/30/radio.md) | Apply a combined monthly spending cap using estimated RUB charges for both SIMs. |
| 115 | [Modem](docs/30/radio.md) | Reserve the final share of day and night allowances for priority devices. |
| 116 | [Overview](docs/30/interface.md) | Map Wi-Fi signal on a manually sampled 24-point grid. |
| 117 | [Overview](docs/30/interface.md) | Measure both directions of the local HTTP link without WAN traffic. |
| 118 | [WAN](docs/30/wan.md) | Pin a saved Wi-Fi uplink to a specific BSSID. |
| 119 | [WAN](docs/30/wan.md) | Detect possible hotel sign-in requirements on demand. |
| 120 | [Overview](docs/30/interface.md) | Suggest placement based on the strongest and weakest points. |
| 121 | [Family](docs/30/family.md) | Request 30 extra minutes on the home AP at /child. |
| 122 | [Companion](docs/30/companion.md) | Approve or deny via private Telegram or VK chats with a separate parent grant. |
| 123 | [Family](docs/30/family.md) | Define holiday hours for one inclusive date range per profile. |
| 124 | [Family](docs/30/family.md) | Explain why internet access is restricted for the requesting device. |
| 125 | [Family](docs/30/family.md) | Print batches of one-use voucher codes for the guest portal. |
| 126 | [Overview](docs/30/interface.md) | Reorder cards with drag and drop or arrows and keep the layout locally. |
| 127 | [Overview](docs/30/interface.md) | Use a fullscreen wallboard in the existing admin session. |
| 128 | [Overview](docs/30/interface.md) | Animate traffic from per-client counter samples. |
| 129 | [Overview](docs/30/interface.md) | Filter an event timeline of outages, notices, joins and access logs. |
| 130 | [Overview](docs/30/interface.md) | Schedule dark mode using the browser clock. |
| 131 | [Android](docs/30/android.md) | Add the router URL with a compatible external Android QR scanner. |
| 132 | [Android](docs/30/android.md) | Check status and open the dashboard from the Android Quick Settings tile. |
| 133 | [Android](docs/30/android.md) | Optionally retain a timestamped offline summary. |
| 134 | [Android](docs/30/android.md) | Place up to 36 routers on a local grid or floor plan. |
| 135 | [Android](docs/30/android.md) | Use a separate release package with an owner-supplied persistent signing key. |
| 136 | [Hardware](docs/30/hardware.md) | Display a snapshot on a monochrome 1.54-inch V2 SSD1681. |
| 137 | [Hardware](docs/30/hardware.md) | Detect a wet contact on GPIO39. |
| 138 | [Hardware](docs/30/hardware.md) | Read SCD40 or SCD41 CO₂ measurements over I²C. |
| 139 | [Hardware](docs/30/hardware.md) | Control a 25 kHz PWM fan on GPIO40 with a cooling fallback. |
| 140 | [Hardware](docs/30/hardware.md) | Shed a noncritical load on low battery through an external GPIO41 driver. |
| 141 | [Companion](docs/30/companion.md) | Use /why for guided connectivity diagnostics. |
| 142 | [Companion](docs/30/companion.md) | Group recurring fault alerts. |
| 143 | [Companion](docs/30/companion.md) | Retry queued notifications when connectivity returns. |
| 144 | [Android](docs/30/android.md) | Confirm voice commands in the Android app. |
| 145 | [Companion](docs/30/companion.md) | Request weekly advice with /weekly or schedule it. |
| 146 | [Linux](docs/30/linux.md) | Run simultaneous home and guest BSSs on a compatible Linux adapter. |
| 147 | [Linux](docs/30/linux.md) | Use a dedicated radio for an 802.11s mesh. |
| 148 | [Linux](docs/30/linux.md) | Apply CAKE shaping to upload and download. |
| 149 | [Linux](docs/30/linux.md) | Authenticate enterprise Wi-Fi with a RADIUS server. |
| 150 | [Linux](docs/30/linux.md) | Configure high availability across two physical routers. |

<a name="check"></a>

## Before production use

- [ ] Test login, restore, [interrupted OTA recovery](docs/30/update.md) and reconnection on a spare board.
- [ ] Run a real 72-hour soak under load. Record minimum heap, largest block and outage history, then compare throughput against 2.9.
- [ ] Check supply drops, unloaded relays, CO₂ readings, leak detection and automatic load restoration.
- [ ] Check both SIM slots, APNs, time synchronization, return to Ethernet and actual carrier charges.
- [ ] Check the Android app, printed vouchers, parent approvals and notification retries using test accounts.
- [ ] Validate guest isolation, mesh, RADIUS, CAKE and gateway failover on an isolated Linux bench.
