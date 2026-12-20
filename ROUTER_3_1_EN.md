# RouterBox S3 · 3.1.0-rc2

[RC2 changes and hardware validation](docs/31/acceptance.md) · [Lab commands](docs/31/bench.md)

[Русский](ROUTER_3_1_RU.md) · [Install](#site) · [Items 151–200](#tools) · [Hardware checklist](#check) · [101–150](ROUTER_3_0_EN.md#tools) · [1–100](ROUTER_2_9_EN.md#tools)

This trial build targets Waveshare ESP32-S3-ETH and ESP32-S3-POE-ETH(-M) with W5500, 16 MB flash and 8 MB octal PSRAM. Use a spare router with USB recovery available. Board, phone, modem and live service tests are pending.

<a name="site"></a>
<a name="backup"></a>

## Install or upgrade from 2.9 or 3.0

1. Keep the working image, an [encrypted backup](ROUTER_2_9_EN.md#backup) and its passphrase. Older builds might not read profiles changed in 3.1. Restore a matching backup when reverting.
2. Check the board and the bundle with `sha256sum -c SHA256SUMS`. Provide stable power and disconnect the modem and actuators. See the [wiring diagram](docs/wiring.svg).
3. Verify the version in the [online installer](https://andrk774.github.io/esp32_nat_router_w5500/install/). It may still host an older build. To use the local kit, unzip `routerbox-site-3.1.0-rc2.zip` and run `python3 -m http.server 8000 --bind 127.0.0.1` inside it. Open the [demo](http://127.0.0.1:8000/) or [installer](http://127.0.0.1:8000/install/) in desktop Chrome or Edge.
4. Use the full S3 ZIP for a first install. Erasing flash removes saved settings. The standalone BIN is for compatible OTA only. This RC ships without a production `.signed.bin`. Devices enforcing signatures require an owner-signed image.
5. On a clean board join `ESP32_NAT_Router`, open the [dashboard](http://192.168.4.1/router), set passwords and choose an uplink. Reconnect and confirm trial settings within 180 seconds after restarting. Check [power restrictions and OTA recovery](docs/30/update.md) before updating.

<a name="build"></a>
<a name="usb"></a>

## Build and compatibility

Run `pio run -e esp32-s3-router` at the source root. See the [packaging instructions](tools/distribution/README.md), [modem compatibility](ROUTER_2_9_EN.md#usb) and [first boot](ROUTER_2_9_EN.md#setup). The S3 partition layout is unchanged. Available SIM and APN features depend on the modem. Local spending estimates may differ from the operator's bill.

<a name="projects"></a>

## Components

The dashboard runs on S3. Companion requires a separate computer with Python 3.11+. RouterBox OS targets dedicated Linux routers. The Android app runs on the phone. [Mini and Pro](docs/29/variants.md) are separate experimental projects.

[Dashboard](docs/screenshots/desktop-overview-31.png) · [Tools](docs/screenshots/desktop-tools-31.png) · [Wi-Fi coverage](docs/screenshots/desktop-coverage-31.png) · [Traffic](docs/screenshots/desktop-flow-31.png) · [Mobile](docs/screenshots/mobile-coverage-31.png) · [Night mode](docs/screenshots/mobile-dark-31.png)

Back up the stopped Companion SQLite database and the Linux configuration. External probes, sensors and supplementary services are optional. The test APK has a temporary certificate. Review the [Android migration guide](docs/31/android.md) before replacing it.

[Monitor](docs/screenshots/desktop-monitor-31.png) · [Workspaces](docs/screenshots/desktop-layouts-31.png)

<a name="tools"></a>

## Items 151–200

Follow the links for setup, limitations and tests.

| № | Guide | Feature |
|---|---|---|
| 151 | [Health](docs/31/health.md) | Eight recent samples of memory, tasks and Ethernet errors from before a reset. |
| 152 | [Hardware](docs/31/hardware.md) | Sample FAT32 metadata and read back appended log records on microSD. |
| 153 | [Health](docs/31/health.md) | Rehearse restoring one of the three local snapshots into RAM. |
| 154 | [Health](docs/31/health.md) | Watch four worker loops with an independent timer. |
| 155 | [Health](docs/31/health.md) | Request cooperative service recovery after a delay or on demand. |
| 156 | [Health](docs/31/health.md) | Show W5500 link speed and duplex. |
| 157 | [Health](docs/31/health.md) | Count W5500 driver transmit attempts and failures. |
| 158 | [Health](docs/31/health.md) | Compare three public DNS response times every 15 minutes. |
| 159 | [Health](docs/31/health.md) | Check selected GitHub, Telegram and VK websites with anonymous HTTPS requests. |
| 160 | [Companion](docs/31/companion.md) | Exclude scheduled ISP work from applicable uptime statistics. |
| 161 | [Modem](docs/31/radio.md) | Choose a SIM by link quality with a switching cooldown. |
| 162 | [Modem](docs/31/radio.md) | Anchor 28-day or 30-day billing periods to a date. |
| 163 | [Modem](docs/31/radio.md) | Compare a recognized USSD balance to local usage. |
| 164 | [Modem](docs/31/radio.md) | Suggest a daily budget per allowance. |
| 165 | [Modem](docs/31/radio.md) | Detect SIM changes and suggest a matching saved plan. |
| 166 | [Dashboard](docs/31/interface.md) | Overlay the Wi-Fi grid on a local floor plan. |
| 167 | [Dashboard](docs/31/interface.md) | Walk with a phone and tap each position to record signal samples. |
| 168 | [Dashboard](docs/31/interface.md) | Compare matched spots before and after moving the router. |
| 169 | [Health](docs/31/health.md) | Plot hourly interference scores for channels 1, 6 and 11 over 24 hours. |
| 170 | [Health](docs/31/health.md) | Warn after three disconnects from the same device in a ten-minute interval. |
| 171 | [Family](docs/31/family.md) | Share a weekly time budget within a profile. |
| 172 | [Family](docs/31/family.md) | Set distinct schedules for odd and even ISO weeks. |
| 173 | [Family](docs/31/family.md) | Grant 30 bonus minutes for a parent-confirmed daily task. |
| 174 | [Family](docs/31/family.md) | Set a traffic cap per guest voucher and show remaining allowance. |
| 175 | [Family](docs/31/family.md) | Preview saved rules at a chosen date and time. |
| 176 | [Dashboard](docs/31/interface.md) | Set card widths on desktop. |
| 177 | [Dashboard](docs/31/interface.md) | Save up to six browser workspaces. |
| 178 | [Dashboard](docs/31/interface.md) | Use compact desktop navigation with tooltips. |
| 179 | [Dashboard](docs/31/interface.md) | Show a read-only wall display without a signed-in session. |
| 180 | [Dashboard](docs/31/interface.md) | Transfer appearance between browsers with JSON. |
| 181 | [Android](docs/31/android.md) | Read or write a dashboard URI on an NFC tag. |
| 182 | [Android](docs/31/android.md) | Match the active Wi-Fi network to a router in the foreground. |
| 183 | [Android](docs/31/android.md) | Scan dashboard QR codes with the built-in camera reader. |
| 184 | [Android](docs/31/android.md) | Opt in to local history for up to 30 ntfy messages. |
| 185 | [Android](docs/31/android.md) | Assign a different router to each Android widget. |
| 186 | [Hardware](docs/31/hardware.md) | Read up to four DS18B20 probes on one bus. |
| 187 | [Hardware](docs/31/hardware.md) | Measure fan speed with a tachometer. |
| 188 | [Hardware](docs/31/hardware.md) | Warn when a commanded fan stops spinning. |
| 189 | [Hardware](docs/31/hardware.md) | Read a PMS5003 particulate sensor over UART. |
| 190 | [Hardware](docs/31/hardware.md) | Estimate capacity and battery wear from measured discharge intervals. |
| 191 | [Companion](docs/31/companion.md) | Navigate Telegram and VK with role-aware menu buttons. |
| 192 | [Companion](docs/31/companion.md) | Apply quiet hours to routine Companion notifications. |
| 193 | [Companion](docs/31/companion.md) | Acknowledge an incident as the assigned staff member. |
| 194 | [Companion](docs/31/companion.md) | Escalate an unacknowledged incident to the next staff member. |
| 195 | [Companion](docs/31/companion.md) | Request a privacy-filtered support report with /support and confirmation. |
| 196 | [Linux](docs/31/linux.md) | Generate a read-only Net-SNMP profile for SNMPv3 monitoring. |
| 197 | [Linux](docs/31/linux.md) | Forward selected rsyslog events over TLS. |
| 198 | [Linux](docs/31/linux.md) | Export monitoring data to Zabbix Agent 2. |
| 199 | [Linux](docs/31/linux.md) | Synchronize DHCPv4 leases on paired wired gateways using Kea HA. |
| 200 | [Linux](docs/31/linux.md) | Generate an HTML dashboard grouped by site from SNMPv3 polling. |

<a name="check"></a>

## Hardware release gates

The [bench guide](docs/31/bench.md) describes simulated and hardware cases. Simulated measurements do not establish hardware reliability. These checks are still pending.

- [ ] Verify USB installation, settings restoration and signed upgrades from 2.9 and 3.0 on a spare board.
- [ ] Run a seven-day soak, 100 power cycles and 100 Ethernet to 4G failovers with recovery. Check [interrupted OTA](docs/30/update.md) separately.
- [ ] Validate sensor accuracy, SD health, fan feedback, SIM billing and link recovery.
- [ ] Test real Android NFC, camera and Wi-Fi transitions, widgets and bot accounts.
- [ ] Validate Kea startup, TLS and failover on two test gateways. Check monitoring permissions.
