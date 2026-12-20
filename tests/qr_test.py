"""Run with python3 tests/qr_test.py after installing cairosvg, pillow and zxing-cpp."""
from io import BytesIO
import os
from pathlib import Path
import subprocess
import tempfile

import cairosvg
from PIL import Image, ImageOps
import zxingcpp


def check_qr(program, ssid, password, hidden, expected):
    svg = subprocess.check_output([program, ssid, password, str(int(hidden))])
    png = cairosvg.svg2png(bytestring=svg)
    image = Image.open(BytesIO(png)).convert("L")
    code = zxingcpp.read_barcode(image)
    assert code and code.bytes == expected.encode(), (ssid, code)
    # A QR finder pattern is seven modules wide. Check the surrounding white
    # border is at least four modules on all sides at the native image size.
    left, top, right, bottom = ImageOps.invert(image).getbbox()
    finder = next(x - left for x in range(left, right) if image.getpixel((x, top)))
    assert min(left, top, image.width - right, image.height - bottom) * 7 >= 4 * finder


if __name__ == "__main__":
    os.chdir(Path(__file__).resolve().parents[1])
    with tempfile.TemporaryDirectory() as tmp:
        program = Path(tmp) / "qr_test"
        subprocess.run([
            os.getenv("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Itests/qr_stubs", "-Itests/stubs", "-Icomponents/http_server",
            "tests/qr_test.c", "components/http_server/wifi_qr.c",
            "components/http_server/qr/qrcodegen.c", "-o", program,
        ], check=True)
        check_qr(program, "@router", "https://192.168.4.1:8443", False, "https://192.168.4.1:8443")
        check_qr(program, "Guest", "", False, "WIFI:T:nopass;S:Guest;;")
        check_qr(program, "Legacy", "short", True, "WIFI:T:nopass;S:Legacy;H:true;;")
        check_qr(program, "Café", "abcdefgh", False, "WIFI:T:WPA;S:Café;P:abcdefgh;;")
        check_qr(program, 'A;,:"\\', '<&>"\\:;,', True,
                 r'WIFI:T:WPA;S:A\;\,\:\"\\;P:<&>\"\\\:\;\,;H:true;;')
        check_qr(program, ";" * 32, "\\" * 63, True,
                 "WIFI:T:WPA;S:" + r"\;" * 32 + ";P:" + "\\" * 126 + ";H:true;;")
        assert subprocess.check_output([program]) == b""
        print("Wi-Fi QR tests passed")
