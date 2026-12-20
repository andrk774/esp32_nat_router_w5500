"""Check the actual laboratory files after packaging. Never contact a device."""
from hashlib import sha256
import json
from pathlib import Path
import re
import sys
import subprocess
import tempfile
from zipfile import ZipFile


def verify_local_ota(image, kit):
    # Exercise the packaged signer on this build. No test keys or signed
    # images may enter a release archive.
    def run(*args):
        subprocess.run(args, cwd=kit, check=True, stdout=subprocess.DEVNULL)

    run("openssl", "genpkey", "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:P-256",
        "-out", "temporary.pem")
    run("openssl", "pkey", "-in", "temporary.pem", "-pubout", "-out", "public.pem")
    run(sys.executable, "-B", "tools/distribution/sign.py", "temporary.pem",
        str(image.resolve()), "candidate.signed.bin")
    signed = (kit / "candidate.signed.bin").read_bytes()
    assert signed.endswith(b"RB27SIG1")
    n = signed[-9]
    assert 8 <= n <= 72 and signed[:-9-n] == image.read_bytes()
    (kit / "signature.der").write_bytes(signed[-9-n:-9])
    run("openssl", "dgst", "-sha256", "-verify", "public.pem", "-signature", "signature.der",
        str(image.resolve()))


def verify(directory, tag=None):
    [image] = directory.glob("esp32-s3-router-*.bin")
    version = image.stem.removeprefix("esp32-s3-router-")
    ref = tag or subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip()
    for name in ("esp32-s3-router", "routerbox-companion"):
        with ZipFile(directory / f"{name}-{version}.zip") as archive:
            assert archive.testzip() is None
            entries = dict(line.split("  ", 1)[::-1] for line in
                           archive.read("SHA256SUMS").decode().splitlines())
            assert set(entries) == set(archive.namelist()) - {"SHA256SUMS"}
            for path, digest in entries.items():
                data = archive.read(path)
                assert sha256(data).hexdigest() == digest, path
                if path.endswith(".md"):
                    for link in re.findall(r"andrk774/esp32_nat_router_w5500/(?:tree|blob)/([^/]+)/",
                                           data.decode()):
                        if not tag and link == f"v{version}":
                            raise AssertionError(f"{path} links to an unpublished tag")
            manifest = json.loads(archive.read("compatibility.json"))
            assert manifest["sha256"] == sha256(image.read_bytes()).hexdigest() and manifest["version"] == version
            if name == "esp32-s3-router":
                build = json.loads(archive.read("build.json"))
                assert build["files"]["firmware.bin"] == manifest["sha256"] and build["version"] == version
                assert archive.read("firmware.bin") == image.read_bytes()
                assert f"/blob/{ref}/" in archive.read(f"ROUTER_{version.split('.')[0]}_{version.split('.')[1]}_RU.md").decode()
                continue
            for script in ("tools/distribution/sign.py", "tools/bench/bench.py", "tools/bench/test_bench.py",
                           "tools/bench/readiness.py", "tools/bench/test_readiness.py",
                           "tools/bench/compatibility.py", "tools/distribution/reproducibility.py"):
                assert archive.read(script) == Path(script).read_bytes()
            assert f'TARGET = "{version}"' in archive.read("tools/bench/bench.py").decode()
            with tempfile.TemporaryDirectory() as work:
                archive.extractall(work)
                verify_local_ota(image, Path(work))
                subprocess.run([sys.executable, "-B", "-m", "unittest", "discover", "-s", "tools/bench"],
                               cwd=work, check=True)
    print("Verified firmware, documentation references and laboratory kit", version)


if __name__ == "__main__":
    verify(Path(sys.argv[1]), sys.argv[2] if len(sys.argv) > 2 else None)
