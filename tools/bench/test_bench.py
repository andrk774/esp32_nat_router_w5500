"""All tests exercise the same scenario runner with a virtual clock and an in-memory device."""
import contextlib
import io
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import bench


class BenchTest(unittest.TestCase):
    def test_week(self):
        report = bench.run(bench.Simulation(), "soak")
        self.assertEqual(report["seconds"], 604800)
        self.assertEqual(report["samples"], 10081)
        self.assertGreater(report["min_ram"], 24000)

    def test_interrupts_and_transitions(self):
        for case in ("power", "failover"):
            lab = bench.Simulation()
            result = bench.run(lab, case)
            self.assertEqual(result["cycles"], 100)
            self.assertFalse(lab.cut)
            self.assertEqual(lab.releases, 100)

    def test_versions(self):
        for case, version in (("upgrade29","2.9.0-rc1"), ("upgrade30","3.0.0-rc1")):
            device = bench.Simulation(version)
            result = bench.run(device, case)
            self.assertEqual(result["version"], bench.TARGET)
            self.assertEqual(device.installs, 1)
            with self.assertRaises(bench.Failure):
                bench.run(device, case)
            self.assertEqual(device.installs, 1)

    def test_reject_fake_soak_and_leak(self):
        class Bad(bench.Simulation):
            def state(self):
                s=super().state()
                s["heapFree"]-=self.now//10
                return s
        with self.assertRaises(bench.Failure):
            bench.run(Bad(),"soak")
        class Crash(bench.Simulation):
            def state(self):
                s=super().state()
                if self.now>1000:
                    s["uptime"]%=600
                return s
        with self.assertRaises(bench.Failure):
            bench.run(Crash(),"soak")

    def test_failover_detects_restart_after_recent_boot(self):
        class Restart(bench.Simulation):
            def state(self):
                if self.cut:
                    self.boot = self.now
                return super().state()
        device = Restart()
        device.boot = -5
        with self.assertRaises(bench.Failure):
            bench.run(device, "failover", 1)
        self.assertFalse(device.cut)

    def test_link_always_restored_on_error(self):
        class NoBackup(bench.Simulation):
            def state(self):
                s=super().state()
                s["mode"]="eth"
                return s
        lab=NoBackup()
        with self.assertRaises(bench.Failure):
            bench.run(lab,"failover")
        self.assertFalse(lab.cut)
        self.assertEqual(lab.releases,1)

    def test_unverified_or_busy_router(self):
        class Busy(bench.Simulation):
            def state(self):
                s=super().state()
                s['busy']=True
                return s
        for op in ("failover","power","upgrade29"):
            lab=Busy("2.9.0-rc1")
            with self.assertRaises(bench.Failure):
                bench.run(lab,op)
            self.assertFalse(lab.cut)
            self.assertEqual(lab.installs,0)

    def test_no_simulated_success_for_live_without_confirmation(self):
        with self.assertRaises(bench.Failure):
            bench.live('power', None, None, None, None)

    def test_deadline_includes_http_and_sleep(self):
        class Slow(bench.Simulation):
            def state(self):
                self.sleep(2)
                return super().state()
        with self.assertRaises(bench.Failure):
            bench.wait(Slow(), lambda s: True, 6)
        with self.assertRaises(bench.Failure):
            bench.wait(bench.Simulation(), lambda s: True, 4)

    def test_soak_rejects_a_single_hour_gap(self):
        class Gap(bench.Simulation):
            def sleep(self, seconds):
                super().sleep(3600 if self.now == 60 else seconds)
        with self.assertRaises(bench.Failure):
            bench.run(Gap(), "soak")

    def test_soak_rejects_restart_when_uptime_increases(self):
        class Reset(bench.Simulation):
            def state(self):
                state = super().state()
                if self.now:
                    state["boots"] = 2
                    state["uptime"] -= 6
                return state
        device=Reset()
        device.boot = -5
        with self.assertRaises(bench.Failure):
            bench.run(device, "soak")

    def test_soak_keeps_one_minute_cadence(self):
        class Latency(bench.Simulation):
            def state(self):
                self.sleep(2)
                return super().state()
        result = bench.run(Latency(), "soak")
        self.assertEqual(result["samples"], 10081)
        # Start after preflight. Only the first gap includes the initial
        # two-second response latency. It cannot accumulate over the week.
        self.assertEqual(result["max_gap"], 62)
        self.assertEqual(result["observed"], 604802)

    def test_no_failover_credit_for_standby_result(self):
        class Unverified(bench.Simulation):
            def state(self):
                s = super().state()
                if self.cut:
                    s["wanVerified"] = False
                return s
        lab = Unverified()
        with self.assertRaises(bench.Failure):
            bench.run(lab, "failover", 1)
        self.assertFalse(lab.cut)

    def test_power_requires_a_single_boot_and_no_crash(self):
        class Broken(bench.Simulation):
            def state(self):
                s = super().state()
                s["crashes"] = self.releases
                return s
        with self.assertRaises(bench.Failure):
            bench.run(Broken(), "power", 1)

    def test_signed_local_ota_observation_never_posts(self):
        class Manual(bench.Simulation):
            def state(self):
                if self.now >= 25:
                    self.version = bench.TARGET
                s = super().state()
                s["fleet"] = False
                return s
            def install(self):
                self.fail("Observer must not issue an install")
        lab = Manual("3.1.0-rc1")
        result = bench.run(lab, "upgrade31", observe=True)
        self.assertEqual(result["version"], bench.TARGET)
        self.assertEqual(result["method"], "observe")
        self.assertEqual(lab.installs, 0)

    def test_two_consecutive_replies_required(self):
        class Intermittent(bench.Simulation):
            def state(self):
                s = super().state()
                s["internet"] = self.now == 0 or self.now % 10 == 5
                return s
        with self.assertRaises(bench.Failure):
            bench.run(Intermittent("3.0.0-rc1"), "upgrade30")

    def test_preflight_read_only(self):
        lab = bench.Simulation()
        result = bench.run(lab, "preflight")
        self.assertTrue(result["passed"] and result["simulation"])
        self.assertEqual(result["backup"], "ppp")
        self.assertEqual(lab.releases + lab.installs, 0)

    def test_cli_no_implicit_simulation_or_real_action(self):
        for argv in [["power", "--ip", "192.168.4.1"], ["power", "--confirm", "power"],
                     ["power", "--pin", "17"], ["all", "--live"], ["power", "--live", "--confirm", "power"]]:
            with self.subTest(argv=argv), patch.object(bench, "live") as live, contextlib.redirect_stderr(io.StringIO()):
                with self.assertRaises(SystemExit):
                    bench.main(argv)
                live.assert_not_called()

    def test_report_progress_and_no_overwrite(self):
        with tempfile.TemporaryDirectory() as tmp, contextlib.redirect_stdout(io.StringIO()):
            path = Path(tmp) / "soak.jsonl"
            argv = ["soak", "--report", str(path)]
            bench.main(argv)
            data=path.read_bytes()
            rows=[json.loads(line) for line in data.splitlines()]
            self.assertEqual(len(rows), 169)
            self.assertTrue(all(row["simulation"] is True for row in rows))
            self.assertTrue(rows[-1]["passed"])
            self.assertNotIn("passed", rows[0])
            self.assertEqual(rows[-1]["samples"], 10081)
            with self.assertRaises(FileExistsError):
                bench.main(argv)
            self.assertEqual(data, path.read_bytes())

    def test_reject_mixed_api_snapshots_and_stale_route(self):
        hw=object.__new__(bench.Hardware)
        status=dict(version=bench.TARGET, uptime=755, ota="valid", internet=True,
                    mode="eth", settings=dict(backup="ecm"), wanVerified=False)
        update=dict(version=bench.TARGET, busy=False, stage="idle", policy="signed", fleet=True)
        extra=dict(update=update, health=dict(boots=3, crashes=0, heapFree=65536))
        hw.api=lambda path: {"/router/status":status, "/router/extra":extra}[path]
        self.assertFalse(bench.healthy(hw.state()))
        status["wanVerified"]=True
        self.assertTrue(bench.healthy(hw.state()))
        update["version"]="3.1.0-rc1"
        with self.assertRaises(ConnectionError):
            hw.state()

    def test_malfunction_after_last_cycle_must_fail(self):
        class Reboot(bench.Simulation):
            def sleep(self, seconds):
                super().sleep(seconds)
                if seconds==30:
                    self.boots+=1
        for case in ("power","failover"):
            with self.assertRaises(bench.Failure):
                bench.run(Reboot(), case, 1)
