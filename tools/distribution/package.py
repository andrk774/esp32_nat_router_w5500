"""Verify the universal PlatformIO build and package the release and static site."""

import argparse
import hashlib
import json
import posixpath
import re
import subprocess
import sys
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

ROOT = Path(__file__).resolve().parents[2]
PROFILE = "esp32-s3-router"
BUILD = ROOT / ".pio/build" / PROFILE
INSTALLER = ROOT / "web/installer"
FEATURES = ("system", "modem", "network", "routes", "telegram", "hardware", "update", "access", "rules", "maintenance", "health", "radio", "family", "sensors", "quality32", "radio32")
SCRIPTS = [ROOT / "web/features" / f"{name}.js" for name in FEATURES]
PARTS = {
    "bootloader.bin": ("bootloader", 0),
    "partitions.bin": ("partition-table", 0x8000),
    "ota_data_initial.bin": ("otadata", 0x19000),
    "firmware.bin": ("app", 0x20000),
}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))


def checked_images(version):
    project = read_json(BUILD / "project_description.json")
    require(project["project_version"] == version, "Rebuild after changing PROJECT_VER")
    require((ROOT / "routerbox-s3.lock").read_bytes() == (BUILD / "routerbox-s3.lock").read_bytes(),
            "Rebuild with the committed ESP-IDF component lock")
    idf = Path(project["idf_path"])
    esptool = idf.parent / "tool-esptoolpy/esptool.py"
    genpart = idf / "components/partition_table/gen_esp32part.py"
    config = (BUILD / "config/sdkconfig.h").read_text().splitlines()
    for flag in ("ROUTER_UNIVERSAL", "IDF_TARGET_ESP32S3", "ESPTOOLPY_FLASHSIZE_16MB",
                 "SPIRAM", "SPIRAM_MODE_OCT", "ETH_PHY_SPI_W5500", "USB_MODEM_UPLINK",
                 "BOOTLOADER_APP_ROLLBACK_ENABLE", "SPI_FLASH_ENABLE_COUNTERS", "LWIP_STATS",
                 "BT_NIMBLE_ENABLED", "APP_REPRODUCIBLE_BUILD",
                 "BT_NIMBLE_MEM_ALLOC_MODE_EXTERNAL"):
        require(f"#define CONFIG_{flag} 1" in config, f"Missing CONFIG_{flag}")
    args = read_json(BUILD / "flasher_args.json")
    require(args["extra_esptool_args"]["chip"] == "esp32s3" and
            len(args["flash_files"]) == len(PARTS), "Unexpected target or image count")
    require(args["flash_settings"] == {
        "flash_mode": "dio", "flash_freq": "80m", "flash_size": "16MB"
    }, "Unexpected flash settings")
    for name, (key, offset) in PARTS.items():
        item = args[key]
        require(int(item["offset"], 0) == offset and
                args["flash_files"][item["offset"]] == item["file"],
                f"Unexpected offset for {name}")

    images = {name: (BUILD / name).read_bytes() for name in PARTS}
    require(0 < len(images["bootloader.bin"]) <= 0x8000, "Invalid bootloader size")
    require(0 < len(images["firmware.bin"]) <= 0x400000, "Invalid OTA image size")
    require(images["ota_data_initial.bin"] == b"\xff" * 0x2000, "Invalid initial OTA data")
    generated = subprocess.check_output([
        sys.executable, genpart, "--flash-size", "16MB", ROOT / "partitions_16mb.csv"
    ])
    require(images["partitions.bin"] == generated, "Build does not match partitions_16mb.csv")
    table = subprocess.check_output([
        sys.executable, genpart, "--flash-size", "16MB", BUILD / "partitions.bin"
    ], text=True).splitlines()
    for entry in ("nvs,data,nvs,0x9000,64K,", "otadata,data,ota,0x19000,8K,",
                  "ota_0,app,ota_0,0x20000,4M,", "ota_1,app,ota_1,0x420000,4M,"):
        require(entry in table, f"Unexpected partition layout, expected {entry}")

    for name in ("bootloader.bin", "firmware.bin"):
        info = subprocess.check_output([
            sys.executable, esptool, "--chip", "esp32s3", "image_info",
            "--version", "2", BUILD / name
        ], text=True).splitlines()
        required = ["Chip ID: 9 (ESP32-S3)", "Flash size: 16MB", "Flash mode: DIO",
                    "Flash freq: 80m", "ESP-IDF: 5.5.3"]
        if name == "firmware.bin":
            required.extend(["Project name: esp32_nat_router", f"App version: {version}"])
        for line in required:
            require(line in info, f"{name} missing {line}")
        for key in ("Checksum", "Validation hash"):
            require(any(s.startswith(key + ": ") and s.endswith(" (valid)") for s in info),
                    f"Invalid {key} in {name}")
    for model in ("ETH", "POE", "POE-M"):
        layout = "RB-W5500:1:S3:16M:8M:SPI2:12,11,13,14,10,9:" + model
        require(layout.encode() + b"\0" in images["firmware.bin"], "Board layout mismatch")
    web = ROOT / "components/http_server"
    assets = [web / "pages/router.html", *SCRIPTS]
    assets.extend(web / "pwa" / name for name in ("router.webmanifest", "router-sw.js", "icon-192.png", "icon-512.png"))
    for asset in assets:
        require(asset.stat().st_size and asset.read_bytes() in images["firmware.bin"], f"Embedded {asset.name} is stale")
    # Generated digests are also checked by the ESP32 during the OTA trial.
    for payload in (assets[0].read_bytes(), *(p.read_bytes() for p in assets[-4:]),
                    b"".join(p.read_bytes()+b"\n" for p in SCRIPTS)):
        require(hashlib.sha256(payload).digest() in images["firmware.bin"], "Stale web digest")
    return images


def checksums(files):
    return "".join(f"{hashlib.sha256(data).hexdigest()}  {name}\n"
                   for name, data in sorted(files.items())).encode()


def archive(path, files):
    # Stable timestamps make repeated packaging of the same build reproducible.
    with ZipFile(path, "w") as package:
        for name, data in sorted(files.items()):
            entry = ZipInfo(name)
            entry.external_attr = 0o100644 << 16
            package.writestr(entry, data, compress_type=ZIP_DEFLATED, compresslevel=9)
    with ZipFile(path) as package:
        for name, data in files.items():
            require(package.read(name) == data, f"ZIP verification failed for {name}")


def web_licenses():
    texts = []
    for path, item in read_json(INSTALLER / "package-lock.json")["packages"].items():
        if path and not item.get("dev"):
            for license_file in (INSTALLER / path).glob("LICENSE*"):
                name = path.removeprefix("node_modules/")
                texts.append(f"{name} {item['version']}\n".encode() + license_file.read_bytes())
    return b"\n\n".join(texts)


def install_site(site, images, version, qr_license):
    demo = {"index.html", "router.webmanifest", "router-sw.js", "icon-192.png", "icon-512.png"}
    require({p.name for p in site.iterdir()} == demo and
            all(p.is_file() and not p.is_symlink() for p in site.iterdir()),
            "Use a fresh directory containing only the output of tools/demo.cjs")
    page = (site / "index.html").read_bytes()
    for script in SCRIPTS:
        require(script.read_bytes() in page, f"Demo is missing the current {script.name}")
    install = site / "install"
    vendor = INSTALLER / "node_modules/esp-web-tools"
    require((vendor / "dist/web/install-button.js").is_file(),
            "Run npm ci --prefix web/installer --ignore-scripts first")
    pinned = read_json(INSTALLER / "package.json")["dependencies"]["esp-web-tools"]
    require(read_json(vendor / "package.json")["version"] == pinned, "ESP Web Tools version mismatch")

    # A stale installer must never mix a cached manifest with a newer image.
    folder = version + "-" + hashlib.sha256(checksums(images)).hexdigest()[:16]
    parts = [{"path": name, "offset": offset} for name, (_, offset) in PARTS.items()]
    manifest = {
        "name": "RouterBox S3",
        "version": version,
        "new_install_prompt_erase": True,
        "new_install_improv_wait_time": 0,
        "builds": [{"chipFamily": "ESP32-S3", "parts": parts}],
    }
    html = (INSTALLER / "index.html").read_text(encoding="utf-8")
    html = html.replace("@VERSION@", version).replace("@FOLDER@", folder).replace("@TOOLS@", pinned)
    files = {
        "index.html": html.encode(),
        f"{folder}/manifest.json": (json.dumps(manifest, indent=2) + "\n").encode(),
        f"{folder}/SHA256SUMS": checksums(images),
        **{f"{folder}/{name}": data for name, data in images.items()},
        **{f"esp-web-tools/{p.name}": p.read_bytes() for p in (vendor / "dist/web").glob("*.js")},
        "esp-web-tools/LICENSE.txt": web_licenses(),
        "QR-LICENSE.txt": qr_license,
    }
    for name, data in files.items():
        path = install / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    (site / ".nojekyll").touch()


def package(output, site, tag, android=False):
    cmake = (ROOT / "CMakeLists.txt").read_text()
    match = re.search(r'^set\(PROJECT_VER "(\d+\.\d+\.\d+(?:-rc\d+)?)"\)$', cmake, re.M)
    require(match, "Expected PROJECT_VER X.Y.Z or X.Y.Z-rcN")
    version = match.group(1)
    require(tag is None or tag == f"v{version}", f"Tag must be v{version}")
    images = checked_images(version)
    output.mkdir(parents=True, exist_ok=True)
    basename = output / f"{PROFILE}-{version}"
    ota = Path(f"{basename}.bin")
    ota.write_bytes(images["firmware.bin"])
    bundle = Path(f"{basename}.zip")
    qr = (ROOT / "components/http_server/qr/qrcodegen.c").read_bytes()
    files = {**images, "QR-LICENSE.txt": qr.split(b"*/", 1)[0] + b"*/\n"}
    import reproducibility
    sys.path.insert(0, str(ROOT / "tools/bench"))
    from compatibility import descriptor
    files["compatibility.json"] = (json.dumps(descriptor(version, images["firmware.bin"]), indent=2) + "\n").encode()
    files["routerbox-s3.lock"] = (ROOT / "routerbox-s3.lock").read_bytes()
    files["build.json"] = (json.dumps(reproducibility.record(ROOT, version, images), indent=2) + "\n").encode()
    major, minor, _ = version.split(".")
    source = "https://github.com/andrk774/esp32_nat_router_w5500"
    # Branch artifacts precede a release tag. Use the immutable source
    # revision when available, even when repackaging a previous checkout.
    ref = tag or "master"
    if not tag and (ROOT / ".git").exists():
        ref = subprocess.check_output(["git", "rev-parse", "--verify", "HEAD"],
                                      text=True, cwd=ROOT).strip()
    def link_guides(contents):
        # Resolve links separately for each archive. Keep local references to
        # bundled files and direct source-only references to the matching revision.
        def guide_link(match):
            rel, anchor = match.groups()
            target = posixpath.normpath(posixpath.join(posixpath.dirname(name), rel))
            directory = (ROOT / target).is_dir()
            require(not target.startswith("..") and (ROOT / target).exists(),
                    f"Broken guide link in {name}: {rel}")
            if target in contents or (directory and any(p.startswith(target + "/") for p in contents)):
                return match.group()
            kind = "tree" if directory else "blob"
            return f"]({source}/{kind}/{ref}/{target}{anchor or ''})"

        for name in contents:
            if name.endswith(".md"):
                text = (ROOT / name).read_text(encoding="utf-8")
                contents[name] = re.sub(r"\]\(([a-zA-Z0-9_./-]+)(#[^)]+)?\)", guide_link, text).encode()

    for folder, names in (("27",("network","routes","telegram","update","hardware","modem")),
                          ("28",("maintenance","hardware","access","insight","rules","modem","android","companion")),
                          ("29",("android","auth","family","health","interface","iot","linux","ops",
                                 "radio","sensors","settings","variants")),
                          ("30",("android","companion","family","hardware","interface",
                                 "linux","radio","update","wan")),
                          ("31",("acceptance","android","bench","companion","family","hardware","health",
                                 "interface","linux","radio")),
                          ("32",("acceptance","android","companion","health","panel","radio","quality","build"))):
        for name in names:
            rel = f"docs/{folder}/{name}.md"
            files[rel] = b""
    for edition in ("28","29"):
        screenshot = f"docs/screenshots/desktop-tools-{edition}.png"
        files[screenshot] = (ROOT / screenshot).read_bytes()
    for view in ("desktop-overview", "desktop-tools", "desktop-coverage", "desktop-flow",
                 "mobile-coverage", "mobile-dark"):
        screenshot = f"docs/screenshots/{view}-30.png"
        files[screenshot] = (ROOT / screenshot).read_bytes()
    for view in ("desktop-overview","desktop-tools","desktop-coverage","desktop-flow",
                 "desktop-monitor","desktop-layouts","mobile-coverage","mobile-dark"):
        screenshot = f"docs/screenshots/{view}-31.png"
        files[screenshot] = (ROOT / screenshot).read_bytes()
    for view in ("desktop-map", "mobile-preview", "mobile-favourites", "mobile-map"):
        screenshot = f"docs/screenshots/{view}-32.png"
        files[screenshot] = (ROOT / screenshot).read_bytes()
    for language in ("RU", "EN"):
        files[f"ROUTER_2_9_{language}.md"] = b""
        files[f"ROUTER_3_0_{language}.md"] = b""
        files[f"ROUTER_3_1_{language}.md"] = b""
        files[f"ROUTER_{major}_{minor}_{language}.md"] = b""
    files["docs/wiring.svg"] = (ROOT / "docs/wiring.svg").read_bytes()
    link_guides(files)
    files["SHA256SUMS"] = checksums(files)
    archive(bundle, files)
    assets = [ota, bundle]
    # Package only the example settings. Never ship a local configuration,
    # database, certificate, debug keystore or files from a running instance.
    companion = output / f"routerbox-companion-{version}.zip"
    runtime = ("service.py", "router.py", "chats.py", "incidents.py", "index.html", "panel.js", "panel.css",
               "requirements.txt", "config.example.toml", "home-assistant.yaml", "routerbox.service",
               "monitor.py", "monitor.cmd", "iot.py", "iot_net.py", "iot.example.toml",
               "iot.js", "iot.css", "iot.html", "ops.py", "ops.css", "ops.html", "ops.js",
               "prometheus.example.yml", "grafana.json")
    service = {f"companion/{p}": (ROOT / "companion" / p).read_bytes() for p in runtime}
    # Include the full set of allowlisted module guides so cross-links work offline.
    service.update({k:v for k,v in files.items() if k.startswith("docs/") and k.endswith(".md")})
    service["docs/wiring.svg"] = files["docs/wiring.svg"]
    service["tools/distribution/sign.py"] = (ROOT / "tools/distribution/sign.py").read_bytes()
    service["compatibility.json"] = files["compatibility.json"]
    service["routerbox-s3.lock"] = files["routerbox-s3.lock"]
    service["tools/distribution/reproducibility.py"] = (ROOT / "tools/distribution/reproducibility.py").read_bytes()
    for p in ("bench.py", "test_bench.py", "kea_pair.py", "compatibility.py", "readiness.py", "test_readiness.py"):
        service["tools/bench/" + p] = (ROOT / "tools/bench" / p).read_bytes()
    for p in ("routerbox_monitor.py","routerbox_dashboard.py","branches.example.toml","monitor.example.toml",
              "routerbox_os.py","routerbox_features.py","advanced.example.toml","routerbox-os.service","router.example.toml","install.sh",
              "cloud/Dockerfile","cloud/Dockerfile.dockerignore","cloud/compose.yaml"):
        service["linux/" + p] = (ROOT / "linux" / p).read_bytes()
    link_guides(service)
    service["SHA256SUMS"] = checksums(service)
    archive(companion, service)
    assets.append(companion)
    if android:
        apk = output / f"routerbox-{version}-test.apk"
        binary = ROOT / "android/out" / apk.name
        with ZipFile(binary) as package_file:
            require("classes.dex" in package_file.namelist() and not package_file.testzip(),
                    "Invalid Android app")
        apk.write_bytes(binary.read_bytes())
        assets.append(apk)
    if site:
        install_site(site, images, version, files["QR-LICENSE.txt"])
        site_zip = output / f"routerbox-site-{version}.zip"
        archive(site_zip, {p.relative_to(site).as_posix(): p.read_bytes()
                           for p in site.rglob("*") if p.is_file()})
        assets.append(site_zip)
    sums = checksums({p.name: p.read_bytes() for p in assets})
    (output / "SHA256SUMS").write_bytes(sums)
    print(sums.decode(), end="")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path, help="Release assets directory")
    parser.add_argument("--site", type=Path, help="Freshly generated static demo directory")
    parser.add_argument("--tag", help="Check that the release tag matches PROJECT_VER")
    parser.add_argument("--android", action="store_true", help="Include the verified test APK from android/build.sh")
    args = parser.parse_args()
    try:
        package(args.output, args.site, args.tag, args.android)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
