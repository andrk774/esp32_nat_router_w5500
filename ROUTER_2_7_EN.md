# RouterBox S3 · 2.7.0-rc1

[Русский](ROUTER_2_7_RU.md) · [Release v2.7.0-rc1](https://github.com/andrk774/esp32_nat_router_w5500/releases/tag/v2.7.0-rc1) ·
[Installation](#site) · [First boot](#setup) · [Tools](#tools) · [USB modems](#usb) · [Updates and recovery](#backup) · [Hardware checklist](#check)

The universal `esp32-s3-router` build shares an internet connection over
2.4 GHz Wi-Fi. You can change the uplink from the dashboard without flashing
the board again. Use a **Waveshare ESP32-S3-ETH or ESP32-S3-POE-ETH(-M)**
with a W5500, ESP32-S3R8, 16 MB flash and 8 MB octal PSRAM. This release
candidate still needs testing on a physical board and with real modems.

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

To run locally, download `routerbox-site-2.7.0-rc1.zip` from
[Release v2.7.0-rc1](https://github.com/andrk774/esp32_nat_router_w5500/releases/tag/v2.7.0-rc1)
and extract it. Start a Python 3 server in the directory that contains `index.html`.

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

### Building from source

The source files linked in this guide are in the
[project repository](https://github.com/andrk774/esp32_nat_router_w5500).
Use the source tree for tag `v2.7.0-rc1`. Install PlatformIO
and run these commands from the project root. Replace
`COM5` with your port, for example `/dev/ttyACM0`.

```sh
pio device list
pio run -e esp32-s3-router
pio run -e esp32-s3-router -t upload --upload-port COM5
```

For a manual full flash, use all four files from the same
`esp32-s3-router-2.7.0-rc1.zip` archive. Select DIO, 80 MHz and 16 MB.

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

1. On a clean board, join the open `ESP32_NAT_Router` network in a trusted
   location. Open [http://192.168.4.1/router](http://192.168.4.1/router).
   If an admin password is already set, sign in on the
   [home page](http://192.168.4.1/).
2. If no admin password is set, use the wizard to choose a home network name
   (1–32 bytes), Wi-Fi password and separate admin password (8–63 bytes each).
   Click **Next** and choose an uplink from the table below. If you skipped
   the wizard, open it from **System**.
3. Click **Apply**. After rebooting, join the new network and sign in with
   the new password if prompted. Reopen `/router` at the current gateway address.
   Check connectivity and **click Confirm settings within 180 seconds of boot**.
   If you lose access, wait for automatic recovery or restart the board
   during this trial. Reconnect with the previous settings.
4. Use the RU/EN switch and choose a light or dark theme. If the address
   or port changes, append `/router` to the new address.

The device serves the dashboard over **HTTP**. Configure it on a trusted
network. You can bookmark `http://192.168.4.1`. Browsers disable service workers
at this address. PWA features on a real device require a local HTTPS proxy
with a trusted certificate. Proxy the whole site from `/` with the original
`Host` header (including any nonstandard port) and unchanged paths.
Open `/router` without a trailing slash. Keep `/router.webmanifest`
and `/router-sw.js` at the site root.
Live status and configuration require a connection to the router.

| Primary uplink | What to set in Network |
|---|---|
| Ethernet | DHCP by default. Optionally select one USB modem mode for failover |
| Wi-Fi | Upstream 2.4 GHz SSID and password, or select Open network |
| USB · PPP | Enter the carrier's APN if required. Leave it blank to keep the modem's profile |
| USB · RNDIS / CDC-ECM | Select the modem's USB network interface. The modem provides DHCP |

Use distinct subnets for the AP, primary uplink and backup. If an upstream
network uses `192.168.4.0/24`, set the AP address to `192.168.5.1` in
[advanced settings](http://192.168.4.1/config). Changing the AP subnet
clears DHCP reservations and port mappings.

<a name="tools"></a>

## Tools in 2.7

Set an administrator password, sign in and open **Tools** on [the dashboard](http://192.168.4.1/router#tools).
If sign-in returns HTTP 429 after five failed attempts from your address, wait a minute.
Finish any pending settings or firmware trial first. When a change restarts the router,
reconnect and confirm within 180 seconds. Save one section at a time.

[See Tools with sample data](docs/screenshots/desktop-tools.png).
Use the checkboxes in **Overview** to choose which widgets to show.
The browser remembers this choice locally. Other browsers keep their own layout.

### My network

- Select a device on the map or enter its MAC. Set a shared rate for the
  **other** clients in kbit/s. It applies separately in each direction during
  priority traffic and for two seconds afterwards. Zero disables priority.
  Individual quotas and limits still apply.
- With Ethernet and a configured USB backup, **Switch link** changes the
  preferred uplink until restart. Failover remains active. Choose **Automatic**
  to return to the configured policy. **Measure speed** downloads 512 KiB via
  HTTPS from Cloudflare on the active link. Mobile charges may apply. The
  result reflects ESP32 download performance, including its processing limits.
- After clock sync, select a day in the calendar to see received and sent bytes.
  Set a monthly allowance in **Network** to estimate days left using this
  month's average mobile usage. **Pause cellular data at 100%** removes the
  mobile route when the allowance runs out. Counting covers the active link
  after clock sync. It can differ from your bill. If cellular is the only
  uplink, use the local panel to allow it temporarily. The override ends on
  reboot, at the next month or when you resume the cutoff.
- **Connection history** holds the latest 32 Wi-Fi join and leave events.
  With Telegram alerts configured, enable **Notify about new devices on Telegram**
  to report a joining MAC absent from that history. A randomized MAC or a
  returning device can trigger another alert. The modem chart holds up to
  24 hours of signal readings in 15-minute intervals. Gaps mean no reading.
  Both histories live in RAM and clear at restart.
- **Export diagnostics** downloads `RouterBox-diagnostics.json` in the
  browser. It includes the firmware version, reset reason, memory, link
  quality and outage information. It excludes credentials, client addresses
  and SMS. Use a separate [settings backup](#backup) for recovery.

| Operating profile | What changes |
|---|---|
| Home | Uses your network settings |
| Travel | In Wi-Fi uplink mode, uses DHCP and tries saved networks, including any saved open networks |
| Industrial | Checks connectivity every 15 seconds and enables modem recovery |
| Mini | Pauses optional tools, displays and Telegram control. My network and Firmware update remain available. A previously selected DoH provider stays active |

### Setup by task

| Tool | First steps and limits |
|---|---|
| [USB modem and SIM](docs/27/modem.md) | Check the APN against your plan. SMS reading, USSD balance and radio metrics require a compatible PPP modem with a separate AT port. LTE band selection is limited to supported EC25 variants and persists on the modem |
| [VPN and Wi-Fi profiles](docs/27/routes.md) | Save up to six Wi-Fi networks and four WireGuard/AmneziaWG profiles. Select one tunnel for all clients or up to ten MACs. Selected clients lose internet if the tunnel drops. Router DNS remains shared |
| [DNS and local network](docs/27/network.md) | Choose a DoH resolver, adjust age filters, configure DuckDNS or send a wake packet on the AP network. Filters only cover listed domains queried through the router. Configured DoH needs time sync and fails without plaintext fallback |
| [Telegram control](docs/27/telegram.md) | Enable alerts under Network, then allow one to four user IDs. The alert chat alone grants no control. Send `/start` privately for the Russian menu. Confirm disruptive commands within 45 seconds |
| [Hardware](docs/27/hardware.md) | Check the pin table before attaching a DS3231, INA226, UPS contacts, FAT32 microSD, ST7789, buttons or an external modem power switch. Enable only installed modules. Use 3.3 V GPIO logic |
| [Firmware update](docs/27/update.md) | Install a newer GitHub release or restore the local settings copy made before OTA. Read the signing requirements before pinning a key |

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
| Quectel EC20 / EC25 · interface 3 class `0xFF` | `2C7C:0125` | 3 | 2 |
| Quectel EC20 / EC25 · other layouts | `2C7C:0125` | 2 | — |
| YUGE YM310 X09 | `19D1:1003` | 2 | — |
| Luat Air780E | `19D1:0001` | 2 | — |

“—” means the profile has no separate AT port configured. The firmware
only polls the carrier, network type and signal strength on a separate AT port
while PPP is up. For a custom profile run `pio run -e esp32-s3-router -t menuconfig`,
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

## Link quality and diagnostics

- In **Network**, select Ethernet and a USB backup. Ethernet has priority
  by default. On link or IP loss, the router uses a ready backup. If the IP
  address remains valid, the router checks for repeated connectivity failures.
  Existing connections may drop when the route changes.
- Enable **Smart link selection** if you are willing to use mobile data while
  Ethernet is still online. The router weighs latency, failed checks and
  availability. A switch for better quality requires three consecutive
  successful checks on the alternative link and at least a minute since
  the previous switch. Ethernet wins close comparisons.
- In **System**, run diagnostics. Each link is checked independently for
  gateway reachability, DNS resolution of `example.com` and TCP connectivity
  to `1.1.1.1:443` with `8.8.8.8:443` as fallback. Blocking both addresses
  can cause false alarms. Checks also consume data on a standby modem.
- In **Overview**, latency is the mean time for successful TCP connections.
  Loss is the fraction of unanswered ICMP echo requests to the gateway over
  up to 12 samples. Some gateways ignore ICMP, so the router uses a separate
  TCP failure rate when choosing the uplink. Stability
  is the percentage of the last minute with link, internet and DNS service.
  Readings may be empty until samples arrive.
- Click **Scan** under **Network** to estimate 2.4 GHz Wi-Fi channel overlap
  and signal strength.
  To use the suggested channel (1, 6 or 11), set **Channel** in `/config`.
  When Wi-Fi is the uplink, the AP follows the upstream channel.
  Scanning leaves the settings unchanged.
- If a modem stays offline, check the power supply, USB mode and APN.
  Restarting the modem re-enumerates USB devices. Whether this cuts power
  to VBUS depends on the hardware.

## Usage, outages and alerts

1. Set a POSIX time zone, for example `MSK-3` for Moscow, and verify time sync.
   Reports show incoming and outgoing traffic for today, since Monday and
   since the beginning of the calendar month. The daily history covers up
   to 31 days. The router saves statistics about every five minutes.
   A sudden power loss may discard the latest changes.
2. Enter the monthly mobile data threshold in MiB. For example, 10 GiB is
   `10240` MiB. The router counts both directions when PPP, RNDIS or ECM
   is active. Warnings appear at 80% and 100%. Traffic continues by default.
   Enable the [optional cutoff in Tools](#tools) to pause the mobile link.
   Set zero to disable alerts and cutoff. Check the carrier's records for billing.
3. In **System**, open **Outages and link changes**. The log lists the last
   12 events, including duration and cause for link, internet and DNS failures.
   It uses the browser's time zone. Charts in **Overview** show transfer
   rates, CPU and memory usage. Temperature refers to the ESP32-S3 die.
4. To enable Telegram, set an admin password, create a bot via
   [BotFather](https://t.me/BotFather), start a chat with it, then enter
   the token and numeric chat ID in the router dashboard. Enable notifications,
   save and confirm. Empty fields keep stored values. The bot sends alerts
   in Russian about outages, recovery, link changes and mobile data usage.
   HTTPS delivery requires the correct time and internet access.
   Delivery may be delayed during an outage.
   The queue is limited and clears on reboot.
5. Enter a local time in `HH:MM` format for a daily reboot or leave the field
   empty to disable it. Scheduled restarts are skipped while waiting for clock
   sync or testing settings or an OTA image.

### Clients and guests

Under **Clients**, select a device by MAC address and set speed limits
in kbit/s, daily or monthly quotas in MiB and permitted days. Scheduled
clients wait for clock sync. **Guest mode temporarily replaces the home
network for one guest** for 5–1440 minutes. Save home network changes separately
before starting guest mode. Show the QR code before saving guest settings.
The guest cannot access the dashboard or LAN. Home Wi-Fi returns on timeout
or reboot. DNS filtering applies to queries sent to the router's DNS server.
See the [2.5 guide in Russian](ROUTER_2_5_RU.md) for more on client rules,
guest mode and DNS.

<a name="backup"></a>

## Updates and recovery

- Sign in with the admin password and open [`/config`](http://192.168.4.1/config)
  → **Config Backup / Restore**. For a full settings backup enter a passphrase
  (up to 127 UTF-8 bytes) and click **Write Config**. Keep the file and
  passphrase separately. The backup contains passwords, keys and profiles.
  Without a passphrase, exports omit secrets and binary profiles. Importing
  such a file preserves existing secrets. Statistics and events are stored
  separately on the device.
- To restore, select the JSON file, supply the passphrase if encrypted and
  click **Read Config**. A full backup replaces the current settings, including
  the admin password. Sign in with the restored credentials and
  [confirm the settings on `/router`](#setup) after reboot.
  The same 180-second trial applies to home network changes in the dashboard
  and AP and static IP changes in `/config`. Guest mode runs separately.
- Older plaintext backups that contain binary profiles are rejected as a
  whole. Export an encrypted copy before updating whenever possible.
- If rollback encounters a read or write error, the router retains the
  snapshot and retries before starting the network. Check the UART log.
  Holding BOOT for five seconds after power-up triggers a factory reset
  and deletes settings and statistics.
- After time sync, click **Check for updates** in **System**. The router
  checks GitHub releases, including release candidates. You can retry after
  a minute. For a manual update, download the files for the desired version
  and `SHA256SUMS`. Run `sha256sum -c SHA256SUMS` in the folder containing
  the listed assets and the checksum file. On GNU/Linux add
  `--ignore-missing` to check a subset of the assets. The firmware archive
  includes its own checksums.
- With a compatible layout and rollback bootloader and no pinned key,
  use **Firmware Update (OTA)** on `/config` to
  upload only `esp32-s3-router-2.7.0-rc1.bin` or the identical `firmware.bin`
  from the archive. Wait for reboot, then check the version and OTA status.
  The firmware automatically tests local services and the AP. Rollback
  needs a working previous slot. If you see `bootloader incompatible`,
  perform a full flash over USB.

### GitHub OTA and signatures

On a device already running 2.7, open **Tools → Firmware update**.
The GitHub installer requires a rollback bootloader and working PSRAM.
With a working internet connection and synchronized clock, leave the tag
empty for the latest stable release or enter the exact tag of a newer
release candidate. Confirm the download. Keep power connected. The router
checks the GitHub asset and SHA-256 digest. Without a pinned key this
requires explicit consent to an unsigned download. The digest alone cannot
authenticate the publisher independently.

Pin a verified P-256 public key only if signed releases are available to you.
Once pinned, both manual and GitHub OTA require newer `.signed.bin` files.
A physical factory reset clears the key and the settings. For USB flashing
use the ordinary images. See [OTA policy and signing](docs/27/update.md).

Before writing the inactive slot, 2.7 stores an **unencrypted** local settings
copy including secrets. Failure to save cancels the update. The next update
replaces this copy. To recover it, choose **Restore pre-OTA settings**, sign
in with the previous password and confirm within 180 seconds.

### Recovery mode

Three consecutive panic or watchdog resets before each boot reaches 90 seconds
trigger recovery mode. Join the saved home Wi-Fi using its usual credentials.
Open [http://192.168.4.1/router](http://192.168.4.1/router) on port 80,
even if the normal address or port differs. The AP is visible on channel 1.
Ethernet, upstream Wi-Fi, USB modem, NAT and VPN are paused. Use local
diagnostics, check the settings and restart normally. These temporary
overrides leave the saved network settings intact. Ordinary restarts do
not count as crashes.

<a name="check"></a>

## Hardware validation checklist

These are checks to perform on a board. Physical validation of 2.7 is pending.

- [ ] Verify the PCB revision, 16 MB flash and 8 MB octal PSRAM. Check UART0
  boot messages and the dashboard version after installation.
- [ ] Check DHCP, web access and administrator sign-in from a phone and a
  computer. Confirm a settings change. Let a second harmless change time
  out and verify the previous settings return.
- [ ] Check Ethernet, upstream Wi-Fi and the modem modes your hardware supports.
  Record modem model, firmware, VID/PID and power supply. Disconnect and
  reconnect Ethernet to check failover and return.
- [ ] After clock sync, compare usage and signal readings. Test the cutoff
  and local override with a small allowance if mobile charges are acceptable.
- [ ] If enabled, compare public IPv4 and DNS from two clients with different
  VPN rules. Check access with the tunnel down and after it reconnects.
- [ ] If you use Telegram, verify that only authorized private chats can
  use the menu. Check new-device alerts with an approved test device.
- [ ] Test accessories one at a time. Verify switched VBUS without the modem
  before connecting a load. Check a sample `RB27.CSV` row on the card.
- [ ] On a test board with a known-good previous slot and backup, check OTA
  startup, settings restoration and recovery. Keep USB and UART0 available.

If a phone loses dashboard access, check that it stayed on the router's
Wi-Fi, try the HTTP gateway address on a computer and inspect `show status`,
`show routes` and `show ota` over UART0.

[Builds and project history](README.md) · [Upstream martin-ger/esp32_nat_router](https://github.com/martin-ger/esp32_nat_router)
