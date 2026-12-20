"""Offline tests only. All board responses and evidence in this file are synthetic."""
import base64
import contextlib
from datetime import datetime, timedelta, timezone
from hashlib import pbkdf2_hmac, sha256
import io
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import bench
import compatibility as compat
import readiness as review


def application():
    test = bytearray(112)
    test[0], test[3], test[12], test[23] = 0xe9, 0x4f, 9, 1
    test[32:36] = b"2T\xcd\xab"
    test[48:80] = bench.TARGET.encode().ljust(32, b"\0")
    test[80:112] = b"esp32_nat_router".ljust(32, b"\0")
    for board in compat.BOARDS:
        test.extend(f"RB-W5500:1:S3:16M:8M:SPI2:12,11,13,14,10,9:{board}\0".encode())
    test.extend(b"x27_hw\0x27_sensors\0bleSupported\0otaPowerOk\0sdHealth\0")
    return test + sha256(test).digest()


def record(key, blob):
    return dict(key=key, type=66, val=bytes(blob).hex())


class Compatibility(unittest.TestCase):
    def test_legacy_and_current_targets(self):
        for target in (bench.PREVIOUS, bench.TARGET):
            with self.subTest(target=target), contextlib.redirect_stdout(io.StringIO()) as out:
                bench.main(["all", "--target", target])
                results = [json.loads(line) for line in out.getvalue().splitlines()]
                self.assertTrue(all(r["target"] == target and r["simulation"] for r in results))
                self.assertEqual(any(r["case"] == "upgrade312" for r in results), target == bench.TARGET)
        with self.assertRaises(bench.Failure):
            bench.run(bench.Simulation(bench.PREVIOUS), "upgrade312", target=bench.PREVIOUS)

    def test_manifest_and_binary_checked_before_live_access(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(bench, "live") as live:
            firmware = Path(tmp) / "app.bin"
            manifest = Path(tmp) / "compatibility.json"
            args = ["compatibility", "--live", "--confirm", "compatibility", "--board", "ETH",
                    "--image", str(firmware), "--manifest", str(manifest), "--ip", "10.1.0.1", "--ca", "ca"]
            data = application()
            firmware.write_bytes(data)
            info = compat.descriptor(bench.TARGET, data)
            manifest.write_text(json.dumps(info))
            self.assertEqual(compat.candidate(bench.TARGET, firmware, manifest), info)
            info["modules"].remove("rtc")
            manifest.write_text(json.dumps(info))
            with self.assertRaises(bench.Failure):
                bench.main(args)
            data[160] ^= 1
            firmware.write_bytes(data)
            with self.assertRaises(bench.Failure):
                bench.main(args)
            with self.assertRaises(bench.Failure):
                compat.descriptor(bench.PREVIOUS, application())
            live.assert_not_called()

    def test_conflicting_modules_mini_and_unsupported_cannot_install(self):
        unsupported = compat.descriptor(bench.TARGET, application())
        unsupported["modules"].remove("rtc")
        for extra, manifest in (
            ([record("x27_system", [1, 3] + [0]*14)], None),
            ([record("x27_sensors", [9]*24)], None),
            ([dict(key="oled_en", type=20, val=1), dict(key="oled_sda", type=20, val=5)], None),
            ([dict(key="led_gpio", type=20, val=17)], None),
            ([dict(key="led_gpio", type=20, val=12)], None),
            ([record("x27_hw", [1]+[0]*8)], None),
            ([], unsupported),
        ):
            device = bench.Simulation(bench.PREVIOUS)
            device.rows.extend(extra)
            with self.subTest(extra=extra), self.assertRaises(bench.Failure):
                bench.run(device, "upgrade312", board="ETH", manifest=manifest)
            self.assertEqual(device.installs, 0)

    def test_current_hardware_and_sensor_records(self):
        device = bench.Simulation()
        hw = bytearray(56)
        hw[0], hw[8], hw[14], hw[15], hw[51], hw[54] = 5, 10, 40, 20, 2, 1
        hw[48:50] = (1200).to_bytes(2, "little")
        for flag in ("rtc", "tf", "tfCheck", "bme", "fan", "tach"):
            hw[compat.HW[flag]] = 1
        sensors = bytearray(24)
        sensors[0], sensors[5], sensors[6], sensors[22], sensors[23] = 3, 1, 4, 1, 1
        device.rows[1] = record("x27_hw", hw)
        device.rows.extend([record("x27_sensors", sensors), dict(key="oled_en", type=20, val=1)])
        result = bench.run(device, "compatibility")
        self.assertTrue({"oled", "tfCheck", "tach", "ds", "pms", "rtc"} <= set(result["modules"]))
        hw[7] = 1  # modem power and DS18B20 both use GPIO16
        device.rows[1] = record("x27_hw", hw)
        with self.assertRaises(bench.Failure):
            bench.run(device, "compatibility")

    def test_encrypted_export(self):
        try:
            from nacl.bindings import crypto_aead_xchacha20poly1305_ietf_encrypt as encrypt
        except ImportError:
            self.skipTest("PyNaCl is optional for offline use")
        passwords = []
        rows = bench.Simulation().rows

        def api(path, post):
            self.assertEqual(path, "/api/config-export")
            passwords.append(post["pass"])
            salt, nonce = bytes(16), bytes(24)
            key = pbkdf2_hmac("sha256", post["pass"].encode(), salt, 10000)
            cipher = encrypt(json.dumps(rows).encode(), None, nonce, key)
            return dict(enc=1, s=salt.hex(), n=nonce.hex(), c=base64.b64encode(cipher).decode())

        self.assertEqual(compat.exported(api), rows)
        self.assertEqual(compat.exported(api), rows)
        self.assertNotEqual(*passwords)
        with self.assertRaises(bench.Failure):
            compat.exported(lambda *a: dict(api(*a), c="AAAAAAAAAAAA"))

    def test_only_settings_categories_logged(self):
        class Changed(bench.Simulation):
            def install(self):
                super().install()
                self.rows[0]["val"] = "do-not-print"
                self.rows.append(dict(key="private", type=33, val="more-secrets"))
                self.settings["watchdog"] = False

        rows = []
        with self.assertRaises(bench.Failure) as err:
            bench.run(Changed(bench.PREVIOUS), "upgrade312", progress=rows.append)
        self.assertEqual(rows[-1]["settings"]["changed"], ["access", "other", "runtime"])
        for marker in ("do-not-print", "more-secrets", "private", "web_password", "watchdog"):
            self.assertNotIn(marker, str(rows) + str(err.exception))

    def test_device_must_confirm_settings_integrity_after_upgrade(self):
        class Invalid(bench.Simulation):
            def state(self):
                return dict(super().state(), integrity=not self.installs)
        with self.assertRaisesRegex(bench.Failure, "integrity"):
            bench.run(Invalid(bench.PREVIOUS), "upgrade312")

    def test_policy_changes_detected_and_counters_excluded(self):
        device = bench.Simulation()
        policy = bytearray(56)
        device.rows.append(record("policy1_00", policy))

        def snap():
            return compat.snapshot(device.rows, device.settings, bytes(32), {"modules": compat.MODULES})

        before = snap()
        policy[32] = 1
        device.rows[-1] = record("policy1_00", policy)
        device.rows += [record("x27_bat_hist", [1]), record("x27_minutes", [1])]
        device.rows.reverse()
        self.assertEqual(before.diff(snap())["changed"], [])
        policy[21] = 1
        device.rows[2] = record("policy1_00", policy)
        self.assertEqual(before.diff(snap())["changed"], ["rules"])


# These fixtures exist only in temporary test directories and never enter a release.
DATE = datetime(2025, 1, 1, tzinfo=timezone.utc)
SHA = "a"*64


def fixtures(case):
    rows = []
    lab = bench.Simulation(bench.UPGRADES.get(case, bench.TARGET))

    def reply(data):
        stamp = DATE + timedelta(seconds=lab.now)
        rows.append(dict(data, started_utc=DATE.isoformat(), utc=stamp.isoformat(),
                         simulation=False, sha256=SHA, board="ETH"))

    reply(bench.run(lab, case, progress=reply))
    return rows


def write(path, rows):
    path.write_text("".join(json.dumps(row) + "\n" for row in rows))


class Review(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)

    def test_reject_short_changed_or_unmarked_evidence(self):
        for case in bench.CASES:
            with self.subTest(case=case):
                rows = fixtures(case)
                self.assertEqual(review.evaluate(case, rows), "pass")
                if len(rows) > 1:
                    self.assertEqual(review.evaluate(case, rows[:-1]), "short")
                    self.assertEqual(review.evaluate(case, rows[1:]), "short")
                rows[0]["simulation"] = True
                self.assertEqual(review.evaluate(case, rows), "simulation")
                del rows[0]["simulation"]
                write(self.root / "tmp.jsonl", rows)
                self.assertFalse(review.assess(self.root)["ready"])
                self.assertEqual(review.assess(self.root)["automatic"][case], "invalid")

    def test_bogus_observations(self):
        for case, index, key, value in (
            ("power", 35, "cycles", 14), ("failover", 1, "utc", DATE.isoformat()),
            ("soak", 2, "samples", 10081), ("soak", 4, "max_gap", 91),
            ("soak", 16, "boots", 2), ("soak", 165, "observed", 100),
            ("soak", 3, "min_ram", 1), ("soak", -1, "delta_ram", -18000),
            ("soak", 0, "utc", DATE.isoformat()), ("soak", 4, "simulation", 0),
            ("upgrade312", 0, "compatible", False),
            ("upgrade29", -1, "settings", {"changed": ["access"], "compared": 4}),
            ("upgrade30", -1, "confirmations", 1), ("preflight", 0, "target", bench.PREVIOUS)
        ):
            with self.subTest(case=case, key=key):
                rows = fixtures(case)
                rows[index][key] = value
                write(self.root / "example.jsonl", rows)
                self.assertEqual(review.assess(self.root)["automatic"][case], "invalid")

    def test_complete_review_requires_all_sources_and_exact_build(self):
        for case in bench.CASES:
            write(self.root / (case + ".jsonl"), fixtures(case))
        build, manual = self.root / "build.json", self.root / "manual.json"
        self.assertFalse(review.assess(self.root)["ready"])
        build_result = dict(schema=1, version=bench.TARGET, sha256=SHA, reference_sha256=SHA,
                            identical=True, commit="0"*40, reference_commit="0"*40, same_source=True, changed=[])
        build.write_text(json.dumps(build_result))
        review.main([str(self.root), "--build", str(build), "--template", str(manual)])
        info = json.loads(manual.read_text())
        self.assertFalse(review.assess(self.root, build, manual)["ready"])
        info.update(simulation=False, checks=dict.fromkeys(review.MANUAL, True), utc=DATE.isoformat())
        manual.write_text(json.dumps(info))
        self.assertTrue(review.assess(self.root, build, manual)["ready"])
        for edit in (dict(sha256="b"*64), dict(reference_commit="f"*40), dict(changed=["bootloader.bin"]),
                     dict(same_source=False), dict(simulation=True), dict(identical=False)):
            build.write_text(json.dumps(dict(build_result, **edit)))
            self.assertFalse(review.assess(self.root, build, manual)["ready"])
        build.write_text(json.dumps(build_result))
        manual.write_text(json.dumps(dict(info, board="POE")))
        self.assertFalse(review.assess(self.root, build, manual)["ready"])
        manual.write_text(json.dumps(info))
        write(self.root / "extra.jsonl", fixtures("preflight"))
        self.assertFalse(review.assess(self.root, build, manual)["ready"])

    def test_safe_output_even_on_malformed_input(self):
        for data in ('{"case":"</li><script>private</script>"}\n', '{"case":"soak","case":"power"}\n',
                     '["secret"]\n', 'x'*262145, '{}'):
            (self.root / "invalid.jsonl").write_text(data)
            result = review.assess(self.root)
            self.assertEqual(result["automatic"]["input"], "invalid")
            html = review.stable_html(result)
            self.assertNotIn("<script", html)
            self.assertNotIn("private", html)
            self.assertIn("Выпуск пока не готов", html)

    def test_failed_soak_keeps_the_last_completed_hour(self):
        class Broken(bench.Simulation):
            def state(self):
                state = super().state()
                if self.now > 3600:
                    state["heapFree"] = 200
                return state
        path = self.root / "short.jsonl"
        with patch.object(bench, "Simulation", Broken), contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaises(bench.Failure):
                bench.main(["soak", "--report", str(path)])
        self.assertFalse(review.load_rows(path)[-1]["passed"])
        html = Path(str(path)+".html").read_text()
        self.assertIn("1 / 168", html)
        self.assertIn("ниже 12 КиБ", html)

    def test_combined_virtual_runs_never_count(self):
        path = self.root / "virtual.jsonl"
        with contextlib.redirect_stdout(io.StringIO()):
            bench.main(["all", "--report", str(path)])
        result = review.assess(self.root)
        self.assertFalse(result["ready"])
        self.assertEqual(result["automatic"], dict.fromkeys(bench.CASES, "simulation"))

    def test_week_and_dashboard_are_offline_and_exclusive(self):
        log = self.root / "soak.jsonl"
        output = self.root / "stable.html"
        with contextlib.redirect_stdout(io.StringIO()):
            bench.main(["soak", "--report", str(log)])
            weekly = Path(str(log) + ".html").read_text()
            self.assertIn("Симуляция", weekly)
            self.assertIn("168 / 168", weekly)
            self.assertIn("По суткам", weekly)
            args = [str(self.root), "--output", str(output)]
            self.assertEqual(review.main(args), 1)
            self.assertIn("Симуляция", output.read_text())
            with self.assertRaises(FileExistsError):
                review.main(args)
