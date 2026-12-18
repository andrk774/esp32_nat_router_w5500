# RouterBox S3 · 2.8.0-rc1

[Русский](ROUTER_2_8_RU.md) · [Release v2.8.0-rc1](https://github.com/andrk774/esp32_nat_router_w5500/releases/tag/v2.8.0-rc1) ·
[Installation](#site) · [First boot](#setup) · [Tools](#tools) · [USB modems](#usb) · [Updates and recovery](#backup) · [Hardware checklist](#check)

The universal `esp32-s3-router` build shares an internet connection over
2.4 GHz Wi-Fi. You can change the uplink from the dashboard without flashing
the board again. Use a **Waveshare ESP32-S3-ETH or ESP32-S3-POE-ETH(-M)**
with a W5500, ESP32-S3R8, 16 MB flash and 8 MB octal PSRAM. This release
candidate still needs testing on a board, with modems, on a phone and with live services.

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

Check the installer version. On the [releases page](https://github.com/andrk774/esp32_nat_router_w5500/releases),
select the `v2.8.0-rc1` **Pre-release** and download `SHA256SUMS` alongside
your chosen files. Check them before extraction. On GNU/Linux run
`sha256sum --ignore-missing -c SHA256SUMS` and check that every downloaded
asset was verified. The router works independently of the optional server
and phone app.

To run locally, download `routerbox-site-2.8.0-rc1.zip` from
[Release v2.8.0-rc1](https://github.com/andrk774/esp32_nat_router_w5500/releases/tag/v2.8.0-rc1)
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
Use the source tree for tag `v2.8.0-rc1`. Install PlatformIO
and run these commands from the project root. Replace
`COM5` with your port, for example `/dev/ttyACM0`.

```sh
pio device list
pio run -e esp32-s3-router
pio run -e esp32-s3-router -t upload --upload-port COM5
```

For a manual full flash, use all four files from the same
`esp32-s3-router-2.8.0-rc1.zip` archive. Select DIO, 80 MHz and 16 MB.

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
[advanced settings](http://192.168.4.1/config). Changing the AP subnet
clears DHCP reservations and port mappings.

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

## 60 features in 2.8

Sign in as administrator and open **Tools**. Save one section at a time and confirm trial settings after reboot. Mini and recovery modes limit the available tools.

[Dashboard with sample data](docs/screenshots/desktop-tools-28.png) · [2.7 baseline](ROUTER_2_7_EN.md) · [VPN and Wi-Fi](docs/27/routes.md) · [DoH and DuckDNS](docs/27/network.md)

### [USB modem and SIM](docs/28/modem.md)

SIM commands and LTE metrics require PPP with a separate AT port. Automatic APN and roaming protection are off by default.

1. Leave APN blank and enable automatic selection for a recognized Russian home carrier. A manual APN takes precedence.
2. Read Cell ID and, on compatible Quectel EC25 variants, PCI and EARFCN.
3. Align the antenna using browser tones. Stronger signals produce higher, faster tones.
4. Confirm one SMS of up to 70 UCS-2 characters. Carrier charges may apply.
5. Home-only mode also blocks unknown registration, ECM and RNDIS. Ask your carrier to enforce a hard roaming block.
6. Set renewal day 1–31 under [Maintenance](docs/28/maintenance.md). Shorter months use their last day.
7. [Allow up to 16 MAC addresses](docs/28/rules.md) to use 4G during Ethernet failover. This applies only to the backup modem.
8. Review automatic troubleshooting hints covering SIM, registration, signal, quota, IP, DNS and carrier connectivity.

### [Internet access and Wi-Fi](docs/28/rules.md) and [devices](docs/28/insight.md)

9. Set guest download and upload caps in kbit/s. Guest mode temporarily replaces home Wi-Fi for one client.
10. Replace the home password for 5–1440 minutes or until reboot. This grants LAN access.
11. Schedule Wi-Fi off periods by local day and time. The first five minutes after reboot allow recovery access.
12. Enable automatic channel selection. Two matching interference readings while idle allow switching to 1, 6 or 11. Wi-Fi uplink fixes the AP channel.
13. Select a map node in My network to save names and icons for up to 16 MAC addresses.
14. Check unknown-device alerts. Telegram delivery is opt-in. Randomized MAC addresses can trigger new alerts.
15. Reserve host 42 and enter `printer 42` to resolve `printer.home.arpa` using the router DNS server.
16. Prioritize calls and games by remote TCP or UDP port. Set a cap for other traffic. The rule uses no payload inspection.

### [Access and security](docs/28/access.md)

17. After HTTPS setup, back up the TOTP seed separately. Enroll with a six-digit SHA-1 code on a 30-second cycle.
18. Install a matching PEM certificate and key for HTTPS. TLS startup failure leaves HTTP disabled.
19. Set an observer password for read-only access to signal and traffic. Administrators can change settings.
20. Inspect the 20 most recent sign-in and dashboard audit events.
21. Five sign-in failures within a minute block that IP for five minutes.
22. New local snapshots, including OTA and settings trials, use XChaCha20-Poly1305 with a device key.
23. Use [Internet access and Wi-Fi](docs/28/rules.md) to pause internet for all clients while retaining local access. Resume manually or reboot.

### [Companion and messaging](docs/28/companion.md)

Extract `routerbox-companion-2.8.0-rc1.zip` on a separate Python 3.11+ host, install requirements and copy the TOML example. Set HTTPS URLs, trusted CA paths and secret environment variable names. Issue a dedicated token on each router. For the example configuration, set `RB_PANEL` and `RB_HOME` to the panel and router tokens respectively. Run `python -B companion/service.py config.toml --check` and then omit `--check` to start. Sign in to the [local panel](http://127.0.0.1:8787/) using a separate panel token on that computer.

24. Configure VK community messaging or a dedicated Telegram bot. Both accept the same commands. Each allowed private user controls all configured routers.
25. Set `daily_at`, time zone and `notify` recipients for daily reports.
26. Request `/chart` for a PNG of the last seven available traffic days.
27. Enable `events` and wire UPS contacts for mains failure alerts. Keep both router and server powered.
28. Use `/clients` to find a MAC. Confirm `/block MAC` or `/unblock MAC` within 45 seconds.
29. Authorize selected recipients for encrypted `/backup` exports. Keep the file passphrase outside chat.
30. Set `sim_expires` to the first unpaid SIM day and `sim_days` to the warning interval. Update the date after payment.

### [Overview and My network](docs/28/insight.md)

31. Select a device on the network map. Wait for two readings to see its upload and download rates.
32. Review up to 128 Wi-Fi joins and leaves over 30 days. Persistence requires clock synchronization.
33. Export daily traffic and connection history to separate CSV files. The latter contains MAC addresses.
34. Open system resources to see five minutes of chip temperature readings.
35. Set the allowance in MiB to estimate depletion from average use since renewal.
36. Customize the overview with four themes or a custom color.
37. Simple mode shows the overview and clients. Full dashboard restores controls. Permissions stay unchanged.
38. Open the bell for the latest 12 alerts since boot and recent outages.

### [Hardware and power](docs/28/hardware.md)

Disconnect power before wiring. Use 3.3 V logic and separate load drivers. Enable only attached modules and test outputs unloaded.

39. Connect a BME280 to SDA17 and SCL18 at `0x76` for ambient temperature and humidity.
40. A MAX17048 on the same bus measures one protected Li-ion cell. Provide separate charging and protection.
41. Set the BME280 threshold for fan control on GPIO40. Sensor failure requests cooling.
42. Assign six event colors to a single WS2812 on GPIO21.
43. Disconnect buttons on GPIO39 and GPIO41 before fitting two relay drivers. Use 1–300 second pulses on safe low-voltage loads only.
44. Set FAT32 microSD log retention to 1–31 UTC days. Check the clock. Zero keeps the original log without deletion.
45. On UPS battery, power saving caps Wi-Fi at 7 dBm, blanks RGB and reduces TFT updates and logging.

### [Maintenance](docs/28/maintenance.md)

46. Inspect chip, flash, heap and OTA slot checks at startup.
47. Repeat the sample RAM and PSRAM tests. They cover allocated blocks only.
48. Select one of three local restore points to save or restore settings.
49. Select internet, Wi-Fi, modem or update in the troubleshooting wizard and follow the steps.
50. Order [fallback DNS servers](docs/28/rules.md) for automatic failover after primary failure. DoH or VPN disables this option.
51. Specify a newer exact tag and start hour from 00 to 05. One attempt during the next matching hour in router time requires internet access.
52. Update checks default to stable releases. Opt in to include release candidates.
53. Select the Waveshare model manually. OTA checks memory, slot, family and layout marker, and silicon revision. **Verify the physical PCB revision and wiring yourself.**

### Integrations, profiles and mobile access

54. Connect Home Assistant using the [REST example](docs/28/companion.md) and a dedicated read-only token.
55. For local notifications, configure a private ntfy topic and publishing token in Companion.
56. Open the [public status page](docs/28/access.md) at `/status` on home Wi-Fi. Guest access is disabled.
57. In My network, Car mode tries saved Wi-Fi uplinks and ignores mains dips under ten seconds.
58. Dacha mode repeats outage reminders every 30 minutes. Enable [UPS inputs](docs/28/hardware.md) separately for both profiles.
59. Manage up to 32 routers in [Companion](docs/28/companion.md). Keep the panel on loopback and use SSH tunneling for remote access.
60. On [Android 8+](docs/28/android.md), install `routerbox-2.8.0-rc1-test.apk` (`dev.routerbox.s3`). Join home Wi-Fi and enter a private IPv4 origin without a path. The app shows local status and opens a browser for administration. The temporary signing certificate may require uninstalling before changing builds.

<a name="backup"></a>

## Updates and recovery

Before flashing, open `/config` → **Config Backup / Restore**, set a passphrase and select **Write Config**. Without a passphrase, exports omit secrets and binary profiles. To import, select the file, enter its passphrase and choose **Read Config**. Sign in with the restored password and confirm within 180 seconds.

HTTPS, TOTP, observer and server credentials and the audit log live outside backups. After a successful upgrade, the web task attempts to encrypt the 2.7 pre-OTA copy. The old file may remain readable if migration fails. Protect physical access to flash. Holding BOOT for five seconds clears settings and local copies.

With a compatible partition layout and rollback bootloader, upload only `esp32-s3-router-2.8.0-rc1.bin` via OTA on `/config`. A pinned key requires a newer [signed image](docs/27/update.md). Layout changes require a full USB flash. Maintain power throughout.

To upgrade from 2.7 through GitHub, open **Tools → Firmware update** after
clock synchronization and enter `v2.8.0-rc1`. A blank field selects the
latest stable release. Without a pinned key, consent to an unsigned install
is required. SHA-256 checks file integrity. Verifying the publisher
independently requires a signature and a trusted key. The router saves a
separate settings snapshot before writing. Restore it from the same section.
When upgrading from 2.7, that previous firmware creates the snapshot under
its own backup policy.

<a name="check"></a>

## Checks before deployment

- [ ] Check UART0 boot, memory, version, phone and desktop access, confirmation and trial rollback.
- [ ] Verify WAN, failover, metering, modem and sensors on the real supply. Compare billing with the carrier.
- [ ] Verify roles, HTTPS, TOTP, APK, bot permissions and alert delivery. Exercise restore and OTA on a spare board.
