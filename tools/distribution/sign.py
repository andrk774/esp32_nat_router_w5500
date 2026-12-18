"""Package one RouterBox application for OTA with an existing P-256 key."""

import argparse
import subprocess
from pathlib import Path


def sign(key: Path, image: Path, output: Path):
    pub = subprocess.check_output(
        ["openssl", "pkey", "-in", key, "-pubout", "-outform", "DER"]
    )
    prefix = bytes.fromhex("3059301306072a8648ce3d020106082a8648ce3d03010703420004")
    if len(pub) != 91 or not pub.startswith(prefix):
        raise ValueError("Expected an uncompressed P-256 public key")
    data = image.read_bytes()
    if not (288 <= len(data) <= 4 * 1024 * 1024 and data[0] == 0xE9
            and data[12:14] == b"\x09\0" and data[80:112].split(b"\0")[0] == b"esp32_nat_router"):
        raise ValueError("Expected a RouterBox ESP32-S3 application image")
    signature = subprocess.check_output(
        ["openssl", "dgst", "-sha256", "-sign", key], input=data
    )
    if not 8 <= len(signature) <= 72:
        raise ValueError("Unexpected DER signature length")
    with output.open("xb") as file:
        file.write(data + signature + bytes([len(signature)]) + b"RB27SIG1")
    print("P-256 public key (SPKI hex)", pub.hex())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("key", type=Path, help="existing P-256 PEM private key")
    parser.add_argument("image", type=Path, help="firmware.bin")
    parser.add_argument("output", type=Path, help="new esp32-s3-router-<version>.signed.bin")
    sign(**vars(parser.parse_args()))
