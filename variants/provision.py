"""Build a private NVS partition for one RouterBox, using the active ESP-IDF tools."""
import argparse
import csv
import getpass
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import warnings


def validate(model, ap_ssid, ap_key, wan_ssid="", wan_key=""):
    def network(ssid, key, minimum):
        if not ssid.isprintable() or not 1 <= len(ssid.encode()) <= 32:
            raise ValueError("SSID must be printable and contain 1–32 UTF-8 bytes")
        if not (key.isascii() and key.isprintable() and minimum <= len(key) <= 63):
            raise ValueError(f"Passphrase must contain {minimum}–63 printable ASCII characters")

    network(ap_ssid, ap_key, 12)
    if model == "mini":
        network(wan_ssid, wan_key, 8)
        if ap_ssid == wan_ssid or ap_key == wan_key:
            raise ValueError("Use different SSIDs and different passphrases on LAN and WAN")
    elif model != "pro" or wan_ssid or wan_key:
        raise ValueError("Only Mini uses Wi-Fi WAN settings")


def generate(output, model, ap_ssid, ap_key, wan_ssid="", wan_key=""):
    validate(model, ap_ssid, ap_key, wan_ssid, wan_key)
    entries = dict(ap_ssid=ap_ssid, ap_key=ap_key)
    if model == "mini":
        entries.update(wan_ssid=wan_ssid, wan_key=wan_key)

    with tempfile.TemporaryDirectory() as directory:
        with (Path(directory) / "input.csv").open("w", encoding="utf-8", newline="") as source:
            writer = csv.writer(source)
            writer.writerow(("key", "type", "encoding", "value"))
            writer.writerow((model, "namespace", "", ""))
            for name, value in entries.items():
                writer.writerow((name, "data", "string", value))

        subprocess.run([sys.executable, "-m", "esp_idf_nvs_partition_gen", "generate",
                        "input.csv", "image.bin", "0x4000"], cwd=directory,
                       check=True, stdout=subprocess.DEVNULL)
        image = (Path(directory) / "image.bin").read_bytes()
        if len(image) != 0x4000:
            raise ValueError("Unexpected NVS image size")
        with os.fdopen(os.open(output, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "wb") as dest:
            dest.write(image)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("model", choices=["mini", "pro"])
    parser.add_argument("output", type=Path, help="New, private .bin file outside the repository")
    args = parser.parse_args()
    warnings.simplefilter("error", getpass.GetPassWarning)
    try:
        ap = input("LAN SSID: ")
        key = getpass.getpass("LAN passphrase: ")
        if key != getpass.getpass("Repeat LAN passphrase: "):
            parser.error("LAN passphrases do not match")
        wan = ()
        if args.model == "mini":
            wan = (input("WAN SSID: "), getpass.getpass("WAN passphrase: "))
        generate(args.output, args.model, ap, key, *wan)
    except (ValueError, OSError, getpass.GetPassWarning, subprocess.CalledProcessError) as exc:
        parser.error(str(exc))
    print("Private profile created. Keep this file out of firmware releases.")


if __name__ == "__main__":
    main()
