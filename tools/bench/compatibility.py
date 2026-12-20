"""Universal S3 image, module and settings checks shared by packaging and the bench."""

import base64
from dataclasses import dataclass
import hashlib
import hmac
import json
import re
import secrets


class Failure(Exception):
    """A fixed diagnostic safe to include in a laboratory log."""


def check(ok, message):
    if not ok:
        raise Failure(message)


def unique(pairs):
    result = {}
    for key, value in pairs:
        check(key not in result, "Duplicate JSON key")
        result[key] = value
    return result


def read_file(path, limit):
    check(path.is_file(), "Expected a regular file")
    with path.open("rb") as stream:
        data = stream.read(limit + 1)
    check(0 < len(data) <= limit, "Empty or oversized file")
    return data


BOARDS = ("ETH", "POE", "POE-M")
WANS = ("off", "eth", "wifi", "ppp", "rndis", "ecm")
# Binary offsets from rb27_hardware_core.h and rb27_sensors_core.h. The
# lengths distinguish records whose extensions default to disabled.
HW_LENGTHS = (9, 36, 42, 50, 56)
SENSOR_LENGTHS = (22, 22, 24)
HW = dict(rtc=1, ina=2, ups=3, tf=4, tft=5, buttons=6, power=7, bme=9, gauge=10,
          fan=11, relays=12, saver=13, rgb=17, ina219=40, eink=42, co2=43, pwm=44,
          shed=45, otaGuard=46, tach=50, tfCheck=52, aging=53)
SENSORS = dict(gps=1, contact=3, rtu=4, leak=7, ds=22, pms=23)
PINS = dict(ups=(1, 2), tf=(4, 5, 6, 7), tft=(15, 38, 47, 48), buttons=(39, 41, 42),
            power=(16,), fan=(40,), relays=(39, 41), eink=(15, 16, 38, 42, 47, 48),
            shed=(41,), tach=(42,), gps=(15,), contact=(42,), rtu=(38, 47, 48),
            leak=(39,), ds=(16,), pms=(15,))
MODULES = sorted({*HW, *SENSORS, *WANS[1:], "espNow", "ble", "oled", "led", "pixel", "antenna"})


def descriptor(version, image):
    """This allowlist is specific to the checked universal PlatformIO build."""
    check(160 <= len(image) <= 0x400000 and image[0] == 0xe9 and image[12:14] == b"\x09\0"
          and image[3] >> 4 == 4 and image[23] == 1 and image[32:36] == b"2T\xcd\xab"
          and image[48:80].split(b"\0")[0] == version.encode()
          and image[80:112].split(b"\0")[0] == b"esp32_nat_router"
          and hashlib.sha256(image[:-32]).digest() == image[-32:],
          "Expected a matching plain ESP32-S3 16 MB application image")
    for board in BOARDS:
        check(f"RB-W5500:1:S3:16M:8M:SPI2:12,11,13,14,10,9:{board}\0".encode() in image,
              "Unexpected W5500 layout")
    check(all(marker in image for marker in (b"x27_hw\0", b"x27_sensors\0", b"bleSupported\0",
                                             b"otaPowerOk\0", b"sdHealth\0")),
          "Missing universal hardware support")
    return dict(schema=1, version=version, profile="esp32-s3-router", boards=list(BOARDS),
                modules=MODULES.copy(), sha256=hashlib.sha256(image).hexdigest())


def candidate(version, image_path, manifest_path=None):
    expected = descriptor(version, read_file(image_path, 0x400000))
    if manifest_path:
        supplied = json.loads(read_file(manifest_path, 8192), object_pairs_hook=unique)
        check(supplied == expected and type(supplied["schema"]) is int, "Firmware and compatibility manifest do not match")
    return expected


def exported(api):
    """Read one authenticated device export. The passphrase never leaves this HTTPS exchange."""
    try:
        from nacl.bindings import crypto_aead_xchacha20poly1305_ietf_decrypt as decrypt
        from nacl.exceptions import CryptoError
    except ImportError:
        raise Failure("Install PyNaCl to compare encrypted settings") from None
    password = secrets.token_hex(32)
    obj = api("/api/config-export", {"pass": password})
    check(type(obj) is dict and set(obj) == {"enc", "s", "n", "c"} and type(obj["enc"]) is int
          and obj["enc"] == 1 and re.fullmatch("[0-9a-f]{32}", obj["s"])
          and re.fullmatch("[0-9a-f]{48}", obj["n"]) and len(obj["c"]) <= 8 * 65536,
          "Malformed encrypted settings")
    key = hashlib.pbkdf2_hmac("sha256", password.encode(), bytes.fromhex(obj["s"]), 10000, 32)
    try:
        plain = decrypt(base64.b64decode(obj["c"], validate=True), None, bytes.fromhex(obj["n"]), key)
        return json.loads(plain, object_pairs_hook=unique)
    except (CryptoError, ValueError, TypeError, RecursionError):
        raise Failure("Invalid encrypted settings") from None


def records(rows):
    check(type(rows) is list and 0 < len(rows) <= 2048, "Incomplete settings")
    result = {}
    for row in rows:
        check(type(row) is dict and set(row) == {"key", "type", "val"}, "Invalid settings row")
        key, kind, value = row["key"], row["type"], row["val"]
        check(type(key) is str and 0 < len(key) <= 15 and key not in result and type(kind) is int,
              "Duplicate or invalid settings record")
        if kind == 0x42:  # NVS_TYPE_BLOB
            check(type(value) is str and len(value) <= 131072 and
                  re.fullmatch("[a-fA-F0-9]*", value) and len(value) % 2 == 0, "Invalid settings blob")
            value = bytes.fromhex(value)
        elif kind == 0x21:
            check(type(value) is str and len(value) < 4000, "Invalid settings string")
        elif kind in (8, 24):
            check(type(value) is str and re.fullmatch("-?[0-9]{1,20}", value), "Invalid 64-bit setting")
        else:
            check(kind in (1, 2, 4, 17, 18, 20) and type(value) is int, "Invalid numeric setting")
        result[key] = (kind, value)
    # An authenticated Companion export always includes a configured administrator.
    check(result.get("web_password", (None,))[0] == 0x21 and result["web_password"][1],
          "Incomplete encrypted settings export")
    return result


def enabled(values, settings):
    def blob(key, sizes):
        if key not in values:
            return b""
        kind, data = values[key]
        check(kind == 0x42 and data and 1 <= data[0] <= len(sizes) and sizes[data[0]-1] == len(data),
              "Unsupported hardware record layout")
        return data

    hardware = blob("x27_hw", HW_LENGTHS)
    sensors = blob("x27_sensors", SENSOR_LENGTHS)
    system = blob("x27_system", (16,))
    active = set()
    for flags, record in ((HW, hardware), (SENSORS, sensors)):
        for name, offset in flags.items():
            if offset < len(record):
                check(record[offset] in (0, 1), "Invalid hardware flag")
                if record[offset]:
                    active.add(name)
    if sensors:
        check((sensors[0] != 1 or not sensors[7]) and sensors[2] <= sensors[1]
              and 1 <= sensors[5] <= 247 and sensors[6] in (3, 4)
              and not sensors[10] & 1 and sensors[16:22] != b"\xff"*6, "Invalid sensor configuration")
        if any(sensors[10:16]):
            active.add("espNow")
        if any(sensors[16:22]):
            active.add("ble")
    if hardware:
        sag = int.from_bytes(hardware[36:38], "little")
        check(1 <= hardware[8] <= 100 and
              (len(hardware) < 36 or (15 <= hardware[14] <= 80 and 5 <= hardware[15] <= 50
                                       and hardware[16] <= (31 if "tf" in active else 0))) and
              (len(hardware) < 42 or (not hardware[41] and
                  (not sag or 1000 <= sag <= 25000) and
                  int.from_bytes(hardware[38:40], "little") <= 10000)) and
              (len(hardware) < 50 or (not hardware[47] and
                                       600 <= int.from_bytes(hardware[48:50], "little") <= 5000)) and
              (len(hardware) < 56 or (not hardware[55] and 1 <= hardware[51] <= 4 and hardware[54])),
              "Invalid hardware configuration")
        if "ina" not in active:
            active.discard("ina219")
    for name, needed in {"fan": {"bme"}, "pwm": {"fan"}, "tach": {"fan"}, "tfCheck": {"tf"},
                         "aging": {"ina", "gauge", "ups"}, "saver": {"ups"}}.items():
        check(name not in active or needed <= active, "Missing dependency for " + name)
    check(("aging" not in active or any(hardware[38:40])) and
          ("shed" not in active or active & {"ups", "gauge"}) and
          ("otaGuard" not in active or (active & {"ina", "ups", "gauge"} and
                                        ("ina" not in active or any(hardware[36:38])))),
          "Incomplete power monitoring")
    check(not system or (system[1] <= 5 and (system[1] != 3 or not active)),
          "Mini disables configured accessories or invalid preset")

    def gpio(key, default):
        kind, pin = values.get(key, (20, default))
        check(kind == 20, "Invalid GPIO setting")
        return pin

    used = set()
    allowed = {1, 2, 4, 5, 6, 7, 8, 15, 16, 17, 18, 21, 38, 39, 40, 41, 42, 47, 48}

    def reserve(pins, name):
        for pin in pins:
            check(pin in allowed and pin not in used, "GPIO conflict for " + name)
            used.add(pin)

    for name, pins in PINS.items():
        if name in active:
            reserve(pins, name)
    i2c = active & {"rtc", "ina", "gauge", "bme", "co2"}
    if i2c:
        reserve((17, 18), "I2C")
    if gpio("oled_en", 0):
        pair = gpio("oled_sda", 17), gpio("oled_scl", 18)
        check(set(pair) <= {1, 2, 15, 16, 17, 18, 38, 39, 40, 41, 42, 47, 48},
              "Unsupported OLED wiring")
        if not i2c or pair != (17, 18):
            reserve(pair, "oled")
        active.add("oled")
    for key, name, default in (("led_gpio", "led", -1), ("ls_gpio", "pixel", 21),
                               ("ant_gpio", "antenna", -1), ("ant_en", "antenna", -1)):
        pin = gpio(key, default)
        if pin != -1:
            reserve((pin,), name)
            active.add(name)
    check("rgb" not in active or "pixel" in active, "RGB requires the LED strip")
    for key in ("mode", "backup"):
        check(settings.get(key) in WANS, "Missing WAN settings")
        if settings[key] != "off":
            active.add(settings[key])
    check(settings["mode"] != "off" and (settings["backup"] == "off" or
          (settings["mode"] == "eth" and settings["backup"] in ("ppp", "rndis", "ecm"))),
          "Unsupported WAN combination")
    return active


def group(key):
    if key in ("x27_hw", "x27_sensors", "x27_system", "led_gpio", "ls_gpio", "ant_gpio", "ant_en") or key.startswith("oled_"):
        return "hardware"
    if key.startswith(("policy1_", "x27_rules", "x27_family")):
        return "rules"
    if key in ("router_v1", "rb_options", "x27_routes", "x27_network") or key.startswith(("ap_", "vpn_")):
        return "network"
    if key in ("x27_radio", "x27_ussd", "x27_plans"):
        return "modem"
    if key in ("web_password", "x27_telegram"):
        return "access"
    return "other"


@dataclass(repr=False)
class Snapshot:
    modules: list
    signatures: dict

    def diff(self, other):
        changed = sorted(key for key in self.signatures.keys() | other.signatures.keys()
                         if self.signatures.get(key) != other.signatures.get(key))
        return {"compared": len(self.signatures), "changed": changed}


def snapshot(rows, settings, key, manifest):
    values = records(rows)
    modules = enabled(values, settings)
    check(modules <= set(manifest["modules"]), "Unsupported active hardware module")
    check(all(type(settings.get(name)) is bool for name in ("adblock", "watchdog", "smart"))
          and type(settings.get("mobileLimit")) is int, "Incomplete live settings")
    visible = {name: settings[name] for name in ("mode", "backup", "watchdog", "smart", "adblock", "mobileLimit")}
    # Never persist raw names, values or even their digests. Aggregate by public category.
    groups = {"runtime": hmac.new(key, json.dumps(visible, sort_keys=True).encode(), "sha256")}
    for name, (kind, value) in sorted(values.items()):
        if name in ("x27_minutes", "x27_bat_hist"):  # counters only
            continue
        if re.fullmatch("policy1_[0-9]{2}", name):
            check(kind == 0x42 and len(value) == 56, "Unsupported policy record")
            value = value[:28]  # policy_rule_t, excluding date and traffic counters
        category = group(name)
        if category not in groups:
            groups[category] = hmac.new(key, digestmod="sha256")
        groups[category].update(json.dumps([name, kind, value.hex() if kind == 0x42 else value]).encode())
    return Snapshot(sorted(modules), {name: mac.digest() for name, mac in groups.items()})
