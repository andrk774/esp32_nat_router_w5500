import json
import tempfile
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/distribution"))
import reproducibility as repro


class RebuildTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.local, self.ci = Path(tmp.name) / "local", Path(tmp.name) / "ci"
        self.fixture(self.local)
        self.fixture(self.ci)

    def fixture(self, path, changed=None, commit="1"*40, clean=True):
        path.mkdir(exist_ok=True)
        content = {name: b"#"*48 + b"3.2.0-rc1\0" + bytes([changed == name]) for name in repro.KNOWN}
        for name, data in content.items():
            (path / name).write_bytes(data)
        with patch.dict(repro.os.environ, GITHUB_ACTIONS="true" if path == self.ci else "false"):
            info = repro.record(path, "3.2.0-rc1", content)
        info.update(commit=commit, clean=clean)
        (path/"build.json").write_text(json.dumps(info))

    def test_identical(self):
        self.assertTrue(repro.compare(self.local, self.ci)["identical"])

    def test_difference(self):
        for part in repro.KNOWN:
            self.fixture(self.ci, part)
            result = repro.compare(self.local, self.ci)
            self.assertFalse(result["identical"])
            self.assertEqual(result["changed"], [part])

    def test_same_file_or_changed_source(self):
        with self.assertRaises(ValueError):
            repro.compare(self.local, self.local)
        with self.assertRaises(ValueError):
            repro.compare(self.ci, self.local)
        for opts in [{"commit":"2"*40}, {"clean":False}]:
            self.fixture(self.ci, **opts)
            self.assertFalse(repro.compare(self.local, self.ci)["identical"])

    def test_tampered(self):
        (self.ci/"partitions.bin").write_bytes(b"?")
        with self.assertRaises(ValueError):
            repro.compare(self.local, self.ci)


if __name__ == "__main__":
    unittest.main()
