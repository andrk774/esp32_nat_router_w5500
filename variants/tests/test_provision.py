import importlib.util
import tempfile
import unittest
from pathlib import Path

import provision


class ProvisionTests(unittest.TestCase):
    def test_validation(self):
        provision.validate("mini", "Local", "fixture-only", "WAN", "00000000")
        provision.validate("pro", "А" * 16, "fixture-only")
        for invalid in [
            ("mini", "Router", "fixture-only"),
            ("mini", "Router", "fixture-only", "WAN", "fixture-only"),
            ("mini", "Router", "fixture-only", "Router", "00000000"),
            ("mini", "Router", "fixture-only", "WAN", "bad"),
            ("pro", "Router", "fixture-only", "WAN", "00000000"),
            ("pro", "А" * 17, "fixture-only"),
            ("pro", "Router", "1234567890\r\n"),
            ("pro", "Router", "x" * 64),
            ("pro", "Router", ""),
            ("unknown", "Router", "fixture-only"),
        ]:
            with self.assertRaises(ValueError):
                provision.validate(*invalid)

    @unittest.skipUnless(importlib.util.find_spec("esp_idf_nvs_partition_gen"),
                         "activate ESP-IDF for NVS binary checks")
    def test_real_generator(self):
        with tempfile.TemporaryDirectory() as temp:
            output = Path(temp) / "profile.bin"
            for model in ("mini", "pro"):
                args = ("ISP", "00000000") if model == "mini" else ()
                provision.generate(output, model, 'Lo,"cal', "fixture-only", *args)
                data = output.read_bytes()
                self.assertEqual(len(data), 0x4000)
                self.assertIn(model.encode() + b"\0", data)
                self.assertIn(b'Lo,"cal\0', data)
                self.assertEqual(b"wan_key" in data, model == "mini")
                self.assertEqual(output.stat().st_mode & 0o077, 0)
                with self.assertRaises(FileExistsError):
                    provision.generate(output, model, "Local", "fixture-only", *args)
                output.unlink()


if __name__ == "__main__":
    unittest.main()
