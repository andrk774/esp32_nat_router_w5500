# RouterBox S3 · 2.9.0-rc1

[Русский](ROUTER_2_9_RU.md) · [Releases](https://github.com/andrk774/esp32_nat_router_w5500/releases) ·
[Installation](#site) · [First boot](#setup) · [Tools](#tools) · [Projects](#projects) · [USB modems](#usb) · [Updates and recovery](#backup) · [Hardware checklist](#check)

The universal `esp32-s3-router` build shares an internet connection over
2.4 GHz Wi-Fi. You can change the uplink from the dashboard without flashing
the board again. Use a **Waveshare ESP32-S3-ETH or ESP32-S3-POE-ETH(-M)**
with a W5500, ESP32-S3R8, 16 MB flash and 8 MB octal PSRAM. This release
candidate still needs testing on a board, with modems, on a phone and with live services.

**Choose by task** · [Connection issues](docs/29/health.md) · [Cellular](docs/29/radio.md) · [Family and guests](docs/29/family.md) · [Admin access](docs/29/auth.md) · [Android](docs/29/android.md) · [Sensors](docs/29/sensors.md) · [Automation](docs/29/iot.md) · [Reports and fleet](docs/29/ops.md) · [Settings](docs/29/settings.md) · [Dashboard](docs/29/interface.md)

Start with the S3 firmware alone. The [100 entries](#tools) below identify features that need a particular modem, a sensor, a phone or a second computer. The [five related projects](#projects) have separate requirements.

## Wiring

[![Onboard W5500, modem on native USB OTG, UART0 console and optional SSD1306 display](docs/wiring.svg)](docs/wiring.svg)

The diagram shows signal names. Check the pin locations on your board revision.
Disconnect power before changing the wiring.

- **Ethernet.** The onboard W5500 is already wired to [SPI](sdkconfig.defaults.universal).
  Connect the RJ45 jack to a LAN port on a router that provides DHCP.
- **USB modem.** Use an OTG adapter on the native USB port. D− is GPIO19
  and D+ is GPIO20. Provide 5 V on VBUS with enough current for the modem's
  peak draw. If needed, use a powered hub that prevents backfeeding the host.
  Unplug the modem before flashing.
- **Console.** The universal build uses [UART0](sdkconfig.defaults.esp32s3_usb_modem)
  at 115200 8N1 in all modes. Connect RX on a 3.3 V USB–UART adapter to GPIO43,
  TX to GPIO44 and GND to GND. Leave the adapter's VCC disconnected when
  powering the board separately.
- **Optional OLED.** Use a 128×64 SSD1306 at I²C address `0x3C`.
  Connect SDA to GPIO17, SCL to GPIO18, VCC to 3V3 and GND to GND.
  The display is off by default. Run `set_oled enable` followed by `restart`
  in the console. Check the setting with `set_oled`. The display shows
  the active uplink, internet status and available modem readings.
  To switch it off, use `set_oled disable` and `restart`.

<a name="site"></a>

## Demo and browser installation

**[Back up your settings](#backup) and keep a working firmware image before
flashing.** When upgrading from 2.5, also record the network settings,
rules and quotas separately. Older exports may omit the universal profile.

[Open the demo](https://andrk774.github.io/esp32_nat_router_w5500/) or
[install via USB](https://andrk774.github.io/esp32_nat_router_w5500/install/).

The public site and [releases page](https://github.com/andrk774/esp32_nat_router_w5500/releases) may show an earlier version. Check for **2.9.0-rc1** in the installer or use the [source build](#build). For packaged builds, take the files you need and `SHA256SUMS` from the same trusted build. Before extraction run `sha256sum --ignore-missing -c SHA256SUMS` on GNU/Linux. Check that every downloaded file is listed and passes.

| Build output | Use |
|---|---|
| `esp32-s3-router-2.9.0-rc1.zip` | Full S3 USB flash, wiring and manuals |
| `esp32-s3-router-2.9.0-rc1.bin` | Single unsigned application image for [manual OTA](#backup) on a compatible router |
| `routerbox-site-2.9.0-rc1.zip` | Local simulator and USB installer |
| `routerbox-companion-2.9.0-rc1.zip` | Optional server, desktop Monitor, Linux OS and Cloud setup |
| `routerbox-2.9.0-rc1-test.apk` | Optional Android test build, signed with a temporary certificate |

To run the site locally, extract the site ZIP. In the directory with the top-level `index.html`, start Python 3.

```sh
python3 -m http.server --bind 127.0.0.1 8000
```

On Windows you can use `py -3` in place of `python3`. Open the
[demo](http://127.0.0.1:8000/) or [installer](http://127.0.0.1:8000/install/)
on the same computer. Press Ctrl+C to stop the server.

- **Demo.** The simulator uses sample data and runs independently of your router.
  Use fictional settings only. In **Tools**, device commands (POST) are disabled.
  Supported browsers can install the demo as a progressive web app (PWA)
  over HTTPS or on localhost. After the first load
  and caching, the demo works offline. In the browser menu, select **Install app**
  or **Add to Home Screen**. On iOS, use the Share menu.
- **Installer.** Use a current desktop version of Chrome or Edge with Web Serial.
  Close any serial monitors, connect the board using a USB data cable,
  acknowledge the backup prompt, select the board's port and follow the
  instructions. Choosing **Erase device** in ESP Web Tools wipes all data.
  If the board needs to enter download mode manually, hold BOOT, press and
  release RESET, then release BOOT. Press RESET after flashing if needed.

<a name="build"></a>

### Building from source

The source files linked in this guide are in the
[project repository](https://github.com/andrk774/esp32_nat_router_w5500).
Check that [PROJECT_VER](CMakeLists.txt) is `2.9.0-rc1`. Install PlatformIO
and run these commands from the project root. Replace
`COM5` with your port, for example `/dev/ttyACM0`.

```sh
pio device list
pio run -e esp32-s3-router
pio run -e esp32-s3-router -t upload --upload-port COM5
```

For a manual full flash, use all four files from the same
`esp32-s3-router-2.9.0-rc1.zip` archive. Select DIO, 80 MHz and 16 MB.

| Offset | File |
|---|---|
| `0x00000` | `bootloader.bin` |
| `0x08000` | `partitions.bin` |
| `0x19000` | `ota_data_initial.bin` |
| `0x20000` | `firmware.bin` |

A full flash replaces the bootloader and [partition table](partitions_16mb.csv)
and resets the OTA slot selection. A layout change can cause data loss.

<a name="setup"></a>

## First boot and confirmation

- On a clean board, join the open `ESP32_NAT_Router` network in a trusted
   location. Open [http://192.168.4.1/router](http://192.168.4.1/router).
   If an admin password is already set, sign in on the
   [home page](http://192.168.4.1/).
- If no admin password is set, use the wizard to choose a home network name
   (1–32 bytes), Wi-Fi password and separate admin password (8–63 bytes each).
   Click **Next** and choose an uplink from the table below. If you skipped
   the wizard, open it from **System**.
- Click **Apply**. After rebooting, join the new network and sign in with
   the new password if prompted. Reopen `/router` at the current gateway address.
   Check connectivity and **click Confirm settings within 180 seconds of boot**.
   If you lose access, wait for automatic recovery or restart the board
   during this trial. Reconnect with the previous settings.
- Use the RU/EN switch and choose a light or dark theme. If the address
   or port changes, append `/router` to the new address.

Initial setup uses HTTP. Next, enable [HTTPS](docs/28/access.md#https)
on an isolated, password-protected home network. The first upload sends the
certificate and private key in plaintext. Use a dedicated key, check the
hostname or IP in the SAN and establish client trust. After reboot, connect
over HTTPS on port 443 or the previously configured custom port. Set the
router time zone and check clock synchronization before enabling TOTP.

| Primary uplink | What to set in Network |
|---|---|
| Ethernet | DHCP by default. Optionally select one USB modem mode for failover |
| Wi-Fi | Upstream 2.4 GHz SSID and password, or select Open network |
| USB · PPP | Enter the carrier's APN if required. A blank value keeps the modem profile unless automatic APN is enabled |
| USB · RNDIS / CDC-ECM | Select the modem's USB network interface. The modem provides DHCP |

Use distinct subnets for the AP, primary uplink and backup. If an upstream
network uses `192.168.4.0/24`, set the AP address to `192.168.5.1` in
[advanced settings](http://192.168.4.1/config). Before changing the AP subnet, record DHCP reservations and port mappings. **Changing subnets clears port mappings.** Review the [migration rules](docs/29/health.md), allowlist and certificate SAN. Reconnect clients and check their new addresses.

<a name="usb"></a>

## USB modem compatibility

These are all the built-in PPP profiles in
[`s_modem_id_list`](usb_modem_components/usb_modem_uplink/usb_modem_uplink.c).
Check the USB VID/PID and interface numbers in the modem documentation
or with `lsusb -v` on Linux. Firmware variants of the same model can expose
different interfaces. The table describes driver support. Hardware testing
is still pending.

| PPP profile | VID:PID | PPP interface | Separate AT |
|---|---|---:|---:|
| China Mobile ML302 / Fibocom MC610-EU | `1782:4D11` | 2 | — |
| SIMCom A7600C1 / A7670E | `1E0E:9011` | 5 | — |
| SIMCom SIM7080G | `1E0E:9205` | 2 | — |
| Fibocom LE270-CN | `2CB7:0D01` | 2 | 6 |
| Quectel EC600N-CN | `2C7C:6001` | 4 | — |
| Quectel EP06 / EG06 · interface 3 class `0xFF` | `2C7C:0306` | 3 | 2 |
| Quectel EC20 / EC25 · interface 3 class `0xFF` | `2C7C:0125` | 3 | 2 |
| Quectel EC20 / EC25 · other layouts | `2C7C:0125` | 2 | — |
| YUGE YM310 X09 | `19D1:1003` | 2 | — |
| Luat Air780E | `19D1:0001` | 2 | — |

“—” means the profile has no separate AT port configured. For carrier, network and signal readings the firmware requires a separate AT port. For a custom profile run `pio run -e esp32-s3-router -t menuconfig`,
set [the four options](main/Kconfig.projbuild) `USB_MODEM_CUSTOM_VID`,
`USB_MODEM_CUSTOM_PID`, `USB_MODEM_CUSTOM_MODEM_ITF` and `USB_MODEM_CUSTOM_AT_ITF`
(`-1` for no separate port) and rebuild the firmware.

| USB network mode | What the driver looks for |
|---|---|
| RNDIS | `iot_usbh_rndis` looks for an RNDIS interface. Check the exact USB mode of Huawei E3372h HiLink variants |
| CDC-ECM | `iot_usbh_ecm` looks for a CDC-ECM interface |

These drivers have no VID/PID allowlist. Select the mode already exposed by
the modem. A device that only exposes a virtual CD-ROM, MBIM, NCM or QMI
needs a mode change using the manufacturer's tools, if available.

<a name="tools"></a>

## 100 features and their limits

Sign in as administrator and open **Tools**. The S3 safe mode and the reduced Mini mode limit the controls available. Save one section at a time and confirm each trial. The demo uses sample data. The entries below describe the implementation. Hardware, carrier services and extended runs are still [pending](#check).

[Dashboard preview](docs/screenshots/desktop-tools-29.png) · [2.8 guide](ROUTER_2_8_EN.md) · [VPN profiles](docs/27/routes.md) · [DNS and DuckDNS](docs/27/network.md) · [Telegram](docs/27/telegram.md)

### [Memory and connection](docs/29/health.md) on the S3

1. Check the last 12 one-minute RAM readings. A sustained decline suggests a leak. Compare at similar loads.
2. At 85% NAT use, check how many connections clients keep open.
3. Review the last eight reset reasons and the persistent crash count. A watchdog reset alone cannot identify the faulty task.
4. Restart just the DNS relay. It also reopens its sockets after repeated errors. This recovery only covers DNS.
5. Four uplink changes in two minutes pause automatic preference changes for five minutes if the current link works.
6. Check whether the router could parse settings at startup. This check cannot establish authenticity. Keep a known good export.
7. Monitor the router for 24, 48 or 72 hours. The test records minimum RAM, peak NAT use and offline time. A reboot interrupts it.
8. Set a low-voltage threshold with an [INA219 or INA226](docs/29/sensors.md). Brief dips can occur between samples.

### [LTE and SIM plans](docs/29/radio.md) and [link tests](docs/29/health.md)

Choose PPP with a separate AT port for radio commands. Verify the exact modem firmware, both SIMs and any paid commands before enabling automation.

9. Compare up to five observed networks by successful checks and RSRP. Try each SIM in the same location.
10. Review the last eight cell changes since boot. Short transitions may go unobserved.
11. Approve sending carrier IDs and an estimated base station ID to CellMapper to open an external map.
12. On a compatible EC25, let the router choose between observed LTE bands. Confirm writing the mask, then power cycle the modem.
13. Run a download on each available uplink. The 512 KiB Cloudflare sample consumes data. A mobile uplink must be active and unblocked.
14. A WAN address in `100.64.0.0/10` flags possible CGNAT. Ask your carrier to confirm.
15. Check one data amount extracted from a USSD response against the full carrier text.
16. Switch SIMs on a Quectel modem with two wired slots and zero-based QDSIM support. The link will drop.
17. Opt in to one automatic switch attempt per billing cycle on local allowance exhaustion. Verify both APNs first.
18. Enable a paid outage SMS after 180 seconds without internet. Home registration is required. At most one attempt per outage and per 24 hours.

### [Family and guests](docs/29/family.md)

19. Start a child profile with the one-hour preset, 08:00–20:00 window and category filters. DNS lists are incomplete.
20. Limit active minutes per local day. Background traffic can start a minute too.
21. Grant 30 extra minutes until midnight. Access hours and data limits still apply.
22. Share rules and daily allowances across up to eight stable MAC addresses in each of eight profiles.
23. Issue individual single-use vouchers before guest mode. One guest at a time replaces the home AP. Unused codes remain valid until revoked.
24. Upload a PNG or JPEG for the portal. It becomes a 40 × 40 monochrome logo.
25. Check the local vendor estimate by MAC prefix. Randomized addresses can obscure the vendor.
26. Inspect up to 20 RSSI readings per client in RAM.
27. Enable profile arrival logs and optionally Telegram alerts. A Wi-Fi join only identifies a device.
28. Schedule shared upload and download caps, including a window across midnight.

### [Access and security](docs/29/auth.md)

29. Store the eight single-use TOTP recovery codes offline. Existing 2.8 users with TOTP should generate codes using a fresh TOTP.
30. Inspect active sessions, roles, client IPv4 addresses and idle times.
31. End all web and app sessions, including your own. Revoke the service token separately.
32. Set an idle limit of 1–120 minutes. The default is 30 minutes. Sessions expire after 12 hours at most.
33. Allow up to eight exact IPv4 addresses. Reserve and include your own address and the Companion host before saving.
34. Check notifications and the audit log for sensitive changes and the role responsible.
35. Give three employees individual permissions for diagnostics, modem restart or SIM balance.
36. Check HTTPS expiration warnings 30 days before expiry. Verify the router clock.

### [Android test app](docs/29/android.md)

Use Android 8+ and join the router Wi-Fi. Changing test builds may require uninstalling the previous APK, which also removes stored credentials. Set up trusted HTTPS with the private IPv4 address in the certificate SAN. HTTP only exposes the public summary in the native client.

37. Edit selected WAN, DNS, limit and scheduling settings natively. Review, reconnect and confirm after restart. Use the browser for the full panel.
38. On Android 9+ enable biometric access to the saved password via Android Keystore. TOTP still applies.
39. Add the public status widget. Android can defer the 30-minute refresh.
40. Subscribe to a private local HTTPS ntfy topic with a read-only token. Restart after process termination. Android 15 limits background time. Missed events are not replayed.
41. Discover local HTTP and HTTPS services with mDNS. Verify the address before signing in.
42. Transfer an encrypted export between two routers with distinct TLS keys. Back up the target first. Reconnect using the source admin password and target TOTP.

### [Dashboard](docs/29/interface.md), [hardware](docs/29/sensors.md) and [Companion automation](docs/29/iot.md)

43. Zoom the live traffic graph with +/−. Compare two non-overlapping periods of 1, 3, 7 or 14 days in Data usage.
44. Select the question mark on a dashboard section or tool for local help.
45. Connect a GPS/GLONASS receiver to GPIO15 at 9600 8N1. A valid RMC fix expires after ten seconds.
46. With consent, enable GPS sharing and recording in Companion. Plot up to 2,048 points per router in RAM on a grid or local map tiles. GPX contains precise positions.
47. Connect a closed-lid dry contact from GPIO42 to ground after disconnecting the buttons. A broken wire appears open.
48. Select one INA219 or INA226 at address `0x40`. Set the actual shunt resistance and verify readings.
49. Pair a MAX17048 with a whole-load power measurement and usable battery Wh for a runtime estimate.
50. Build a visual rule in Companion. A fresh false-to-true threshold crossing can log an event or trigger an enabled action.

### [RouterBox OS on Linux](docs/29/linux.md)

Items 51–55 require a separate Debian host and dedicated network ports. The S3 retains its own uplink and failover modes.

51. Set the WAN mode to PPPoE and provide ISP credentials on the host.
52. Assign 802.1Q tags from 1 to 4094 to LAN or WAN ports.
53. Request IPv6 prefix delegation on one DHCP Ethernet uplink. The provider must offer a prefix for a /64 LAN.
54. Weight new IPv4 connections across up to four uplinks. A single flow stays on one link. Link checks cannot detect outages beyond the gateway.
55. Route IPv4 destinations learned through the router DNS by domain. Shared addresses and encrypted DNS can affect the result.

### [Addressing and connection quality](docs/29/health.md) on the S3

56. Check for overlapping subnets. A separate check is needed for two hosts using the same address.
57. Migrate eligible DHCP reservations by host number when changing the AP /24. Resolve conflicts first. Recreate port mappings afterward.
58. Compare jitter from the differences between successive latency samples.
59. Compare TCP latency before and during the download to see how load affects responses.
60. Set two distinct public IPv4 targets that accept TCP on port 443. Confirm after reboot.

### [Mobile costs and coverage](docs/29/radio.md)

61. Estimate cost at a rate in RUB per GiB. Check fixed fees and actual billing with the carrier.
62. Configure separate day and night allowances by router time.
63. Carry forward unused data for one cycle, capped at one full allowance.
64. Record top-ups manually. The ledger keeps the last six entries. Payments happen separately.
65. Review possible tariff changes flagged when you read a carrier SMS. Check the text for false matches.
66. Track usage for two SIM slots. Without QDSIM select the profile manually. Replacing a card retains its slot totals.
67. Compare observed hours per cell by connectivity and signal strength. Throughput may vary.
68. Inspect eight recent mobile outages with an estimated cause and duration.
69. Check active LTE-A carriers on modems reporting `QCAINFO`.
70. Check the hottest reported modem sensor with compatible `QTEMP` support.

### [Companion IoT](docs/29/iot.md) and [S3 receivers](docs/29/sensors.md)

71. Enable the limited MQTT 3.1.1 broker on Companion for one trusted group. LAN access requires TLS. Delivery uses QoS 0.
72. Serve host time over SNTP on a private subnet. Synchronize the computer first.
73. Receive unencrypted BTHome v2 advertising bytes over ESP-NOW from one MAC on the current Wi-Fi channel.
74. Listen passively for one fixed BLE sensor with the same format. MAC filtering provides no authentication.
75. Read Tasmota energy data in Companion. Enable commands only for a single relay driving a safe, noncritical load.
76. Read a Modbus TCP value via function 03 or 04 from an isolated network. Writes are disabled.
77. Use a 3.3 V RS-485 transceiver on the S3 to read one unsigned Modbus RTU register at 9600 8N1.
78. View fresh readings grouped by device on the [local sensor page](http://127.0.0.1:8787/iot.html).
79. Select fields for Home Assistant MQTT Discovery. Coordinates and speed are excluded.
80. Log cumulative utility readings and export CSV before the shared 100,000-sample history rotates.

### [Reports and monitoring](docs/29/ops.md) on Companion

81. Allow Prometheus to scrape metrics with a dedicated token using the [example](companion/prometheus.example.yml).
82. Import the [Grafana dashboard](companion/grafana.json) and connect the Prometheus data source.
83. Review 365 days of observed availability. Gaps in polling are excluded.
84. Label uplinks by provider to track each link’s downtime, including physical loss while the backup is active.
85. Compare observed latency and availability by local weekday.
86. Rank the top 20 clients by sampled counter differences. Disconnects and reboots can cause undercounts.
87. Flag large hourly traffic spikes against prior usage and a minimum threshold. Alert delivery is opt-in.
88. Read positive load Wh from the [S3 power monitor](docs/29/sensors.md). The counter resets on reboot and skips long gaps.
89. Download a monthly PDF or enable automatic local generation. Keep reports containing MAC addresses private.
90. Compare availability and latency by firmware version before and after an update. Workload changes can affect results.

### [Maintenance](docs/29/settings.md), [dashboard](docs/29/interface.md) and [hardware](docs/29/sensors.md)

91. Compare two encrypted local copies or one copy against current settings. Only selected fields show values. Other differences are counted.
92. Restore selected settings for Wi-Fi channel, hidden SSID, TTL, TX power or the reconnect watchdog.
93. Preview the selected restore or proposed edits before applying them as administrator.
94. Schedule changes once in UTC, one minute to 30 days ahead. This shares a slot with scheduled OTA. Allow for the five-minute execution window and confirm within 180 seconds of reboot.
95. Use the star in search or help to save favorite sections in this browser.
96. Use the magnifier or Ctrl/⌘+K for local bilingual search across settings, tool names and help.
97. Tap GPIO numbers on the interactive map. Check physical header positions against your board revision.
98. Resolve conflicting pin assignments and power down before changing wiring. Software cannot verify the electrical connections.

### [Staged updates](docs/29/ops.md) from Companion

99. Choose an ordered group of eligible routers and one newer signed release. Each router needs a trusted pinned key and explicit fleet permission.
100. Companion waits for two successful checks on each router before starting the next one. An error or timeout stops further starts. Stopping cannot cancel a flash in progress.

<a name="projects"></a>

## Five related projects

| Project | Where to start | Limits |
|---|---|---|
| [RouterBox Mini](docs/29/variants.md) | [ESP32-C3 source](variants/mini/main/mini.c), at least 2 MiB flash | Experimental Wi-Fi uplink and up to four AP clients. Independent of the S3 Mini mode |
| [RouterBox Pro](docs/29/variants.md) | [ESP32-P4 Function EV Board source](variants/pro/main/pro.c), IP101 Ethernet | Up to eight Wi-Fi clients via ESP32-C6 with matching ESP-Hosted slave firmware |
| [RouterBox OS](docs/29/linux.md) | [Linux configuration](linux/router.example.toml) on a dedicated Raspberry Pi or Orange Pi running Debian 13 | Separate management access required. Applying the configuration takes control of network ports |
| [RouterBox Cloud](docs/29/linux.md) | [Self-hosted setup](linux/cloud/compose.yaml) | Run Companion with Docker Compose for up to 32 routers over LAN or VPN. Use an SSH tunnel for remote access |
| [RouterBox Monitor](docs/29/ops.md) | Windows or Linux with Python, Tk and [Monitor](companion/monitor.py) | Read-only Companion token, loopback connection or local tunnel |

The Companion ZIP includes Monitor and the `linux/` directory for OS and Cloud. For `variants/`, download the GitHub source archive. Mini and Pro use separate experimental ESP-IDF projects and private configuration. Neither includes the S3 dashboard, modem controls or OTA. Never flash an S3 image to those boards.

### Starting Companion

On a separate computer with Python 3.11+, follow [Companion setup](docs/28/companion.md) using the current [TOML example](companion/config.example.toml). Install requirements, set trusted HTTPS router URLs and CA paths, and create separate panel and router tokens. Use environment variables for secret values. Enable `[ops]` for reports or add the [IoT example](companion/iot.example.toml) for sensors. From the extracted archive root run `python3 -B companion/service.py config.toml --check` with the actual configuration path. Omit `--check` to start. Open the [panel](http://127.0.0.1:8787/) or [reports](http://127.0.0.1:8787/ops.html) on that computer.

<a name="backup"></a>

## Updates and recovery

- Before flashing, open `/config` → **Config Backup / Restore**, set a passphrase and choose **Write Config**. Without it, exports omit secrets and binary profiles. Store the encrypted export and its password separately.
- To restore, choose the file, enter its passphrase and select **Read Config**. Sign in with the restored password and confirm within 180 seconds. Record [access settings](docs/29/auth.md) separately. HTTPS keys, TOTP, employee credentials, service tokens, vouchers and access logs stay outside configuration exports.
- For manual OTA with a compatible partition table and rollback bootloader, upload the application image only via the OTA section on `/config`. For a layout change use full USB flashing. Keep the board powered.
- For GitHub OTA from 2.8, first verify that the target release and asset are available. After clock synchronization, enter `v2.9.0-rc1` in **Tools → Firmware update**. A blank tag selects the latest stable release. An unpinned router requires explicit consent for an unsigned GitHub update. SHA-256 checks integrity alone.
- **Fleet installs require a signed image.** The release owner must [sign the image](docs/27/update.md) with a private P-256 key and provide the matching public key for independent verification. The normal build produces an unsigned BIN. Confirm that signed updates are available before pinning. Once pinned, OTA only accepts newer matching signed images. A physical factory reset clears trust, settings and local copies.
- If an update fails, check the boot log and actual version before retrying. Use the pre-OTA settings snapshot in **Firmware update** when appropriate. Saving new access options may prevent older firmware from opening the panel.

<a name="check"></a>

## Before deployment

- [ ] On a spare board check UART0, boot, memory, login, encrypted restore, confirmation and trial rollback. Verify DHCP and the allowlist after a subnet change.
- [ ] Run a 24–72 hour test under normal traffic. Exercise Ethernet failover, PPP, SIM selection, signal readings and recovery on the intended power supply.
- [ ] Check the portal, roles, TOTP recovery, phone login, transfer, widget, mDNS and ntfy with real devices.
- [ ] Check sensor accuracy and radio coexistence. Test relays unloaded. Verify retention and permissions for GPS and reports.
- [ ] Test Linux routing and service integrations in an isolated network. Verify a signed update and a stopped rollout on spare boards before selecting a group.
