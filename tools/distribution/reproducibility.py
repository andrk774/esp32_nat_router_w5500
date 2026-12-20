"""Compare two extracted universal firmware ZIPs, including the raw OTA bytes."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys

KNOWN = ("firmware.bin", "bootloader.bin", "partitions.bin", "ota_data_initial.bin")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def record(root, version, images):
    def git(*args):
        return subprocess.check_output(["git", *args], cwd=root, text=True).strip()

    commit = git("rev-parse", "HEAD") if (root / ".git").exists() else None
    clean = bool(commit) and not git("status", "--porcelain", "--untracked-files=normal",
                                     "--", "main", "include", "components", "usb_modem_components",
                                     "web/features", "CMakeLists.txt", "platformio.ini", "routerbox-s3.lock",
                                     "sdkconfig.defaults*", "partitions_16mb.csv", "tools/distribution")
    return {
        "schema": 1, "profile": "esp32-s3-router", "version": version, "commit": commit,
        "clean": clean, "source": "github" if os.getenv("GITHUB_ACTIONS") == "true" else "local",
        "files": {k: digest(images[k]) for k in KNOWN},
    }


def read_bundle(path):
    metadata = path / "build.json"
    if not metadata.is_file() or metadata.stat().st_size > 4096:
        raise ValueError("Missing or oversized build.json")
    data = json.loads(metadata.read_bytes())
    if (not isinstance(data, dict) or data.get("schema") != 1 or
            data.get("profile") != "esp32-s3-router" or data.get("source") not in ("local", "github") or
            not re.fullmatch(r"[0-9a-f]{40}", str(data.get("commit"))) or
            not re.fullmatch(r"\d+\.\d+\.\d+(?:-rc\d+)?", str(data.get("version"))) or
            not isinstance(data.get("files"), dict)):
        raise ValueError("Missing or invalid build provenance")
    for name in KNOWN:
        f = path / name
        if not f.is_file() or not 0 < f.stat().st_size <= 4194304:
            raise ValueError("Missing or oversized " + name)
        blob = f.read_bytes()
        if digest(blob) != data["files"].get(name):
            raise ValueError("Checksum mismatch in " + name)
        if name == "firmware.bin" and blob[48:80].split(b"\0")[0] != data["version"].encode():
            raise ValueError("Application version differs from build.json")
    return data


def compare(local, reference):
    if local.resolve() == reference.resolve():
        raise ValueError("Supply independent local and GitHub builds")
    a, b = read_bundle(local), read_bundle(reference)
    if (a["source"], b["source"]) != ("local", "github"):
        raise ValueError("Expected local then GitHub Actions build")
    changed = [k for k in KNOWN if a["files"][k] != b["files"][k]]
    same_source = (a.get("clean") is True and b.get("clean") is True and
                   a["commit"] == b["commit"] and a["version"] == b["version"])
    return {"schema": 1, "version": a["version"], "commit": a["commit"],
            "reference_commit": b["commit"], "sha256": a["files"]["firmware.bin"],
            "reference_sha256": b["files"]["firmware.bin"], "changed": changed,
            "same_source": same_source, "identical": bool(same_source and not changed)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("local", type=Path)
    parser.add_argument("github", type=Path)
    parser.add_argument("--output", type=Path, help="New JSON result file")
    args = parser.parse_args()
    try:
        report = compare(args.local, args.github)
        encoded = json.dumps(report, indent=2)
        if args.output:
            with args.output.open("x", encoding="utf-8") as f:
                f.write(encoded + "\n")
        print(encoded)
        return 0 if report["identical"] else 1
    except (OSError, ValueError) as err:
        parser.error(str(err))


if __name__ == "__main__":
    sys.exit(main())
