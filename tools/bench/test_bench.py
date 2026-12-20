"""All tests exercise the same scenario runner with a virtual clock and an in-memory device."""
import unittest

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
