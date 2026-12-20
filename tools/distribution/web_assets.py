"""Refresh ESP-IDF configure-time web headers when PlatformIO would skip CMake."""
from hashlib import sha256
import os
from pathlib import Path

Import("env")  # supplied by SCons


def matches(root, manifest):
    try:
        rows = manifest.read_text(encoding="utf-8").splitlines()
        if not rows:
            return False
        for row in rows:
            digest, name = row.split("  ", 1)
            path = (root / name).resolve()
            if root not in path.parents or sha256(path.read_bytes()).hexdigest() != digest:
                return False
        return True
    except (OSError, ValueError):
        return False


build = Path(env.subst("$BUILD_DIR"))
root = Path(env.subst("$PROJECT_DIR")).resolve()
if (build / "CMakeCache.txt").is_file() and (build / "config").is_dir():
    if not matches(root, build / "esp-idf/http_server/router-assets.sha256"):
        # The espressif32 6.x builder checks this generated directory's mtime
        # before starting CMake. Do not touch tracked files or delete caches.
        print("RouterBox web assets changed. Refreshing generated headers.")
        os.utime(build / "config", None)
