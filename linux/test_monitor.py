"""RouterBox OS 3.1 offline tests. No network interfaces, daemons or real credentials."""
import json
import os
from pathlib import Path
import stat
import subprocess
import sys
from tempfile import TemporaryDirectory
import tomllib
import unittest
from unittest.mock import Mock, patch

import routerbox_dashboard as dashboard
import routerbox_monitor as monitor
import routerbox_os as rb
from test_features import config, HA, link

HERE = Path(__file__).parent
SAMPLE = HERE / "monitor.example.toml"
SYNC = dict(HA, sync_leases=True)
SNMP = {"address": "10.90.0.5", "user": "branch1"}
SYSLOG = {"collector": "logs.example.org"}
ZABBIX = {"server": "zbx.example.org", "host": "branch1"}


class Monitor(unittest.TestCase):
    def test_no_implicit_activation(self):
        files = rb.files(rb.parse(config(ha=HA)))
        self.assertFalse(set(files) & {"kea-dhcp4.conf", "snmpd.conf", "routerbox-syslog.conf", "zabbix_agent2.conf"})
        self.assertNotIn("8001", files["rules.nft"])
        with patch.object(monitor, "publish") as status, patch.object(rb.time, "sleep", side_effect=StopIteration), \
                patch.object(rb, "snapshot", return_value=[]), self.assertRaises(StopIteration):
            rb.supervise(rb.parse(config()), [])
        status.assert_not_called()

    def test_invalid_fields(self):
        for fields in (
            {"ha": dict(HA, sync_leases="yes")}, {"sync_leases": True},
            {"snmp": dict(SNMP, address="192.168.75.5")}, {"snmp": dict(SNMP, address="8.8.8.8")},
            {"snmp": dict(SNMP, address="::1")}, {"snmp": dict(SNMP, user="x\nrouser write")},
            {"snmp": dict(SNMP, passphrase="secret")}, {"snmp": dict(SNMP, user="-h")},
            {"syslog": dict(SYSLOG, port=False)}, {"syslog": dict(SYSLOG, port=65536)},
            {"syslog": {"collector": 'host"\nstop'}}, {"zabbix": dict(ZABBIX, server="x\nBad")},
            {"zabbix": dict(ZABBIX, host="zbx\nAllowKey=*")}, {"zabbix": dict(ZABBIX, psk="unexpected")}
        ):
            with self.subTest(fields=fields), self.assertRaises(ValueError):
                rb.parse(config(**fields))

    def test_kea_two_nodes(self):
        for node, local, peer in [(1, "192.168.75.2", "192.168.75.3"), (2, "192.168.75.3", "192.168.75.2")]:
            cfg = rb.parse(config(ha=dict(SYNC, node=node)))
            out = rb.files(cfg)
            self.assertNotIn("dhcp-", out["dnsmasq.conf"])
            self.assertIn("server=1.1.1.1", out["dnsmasq.conf"])
            kea = json.loads(out["kea-dhcp4.conf"])["Dhcp4"]
            self.assertEqual(kea["interfaces-config"]["interfaces"], ["lan0/" + local])
            self.assertTrue(kea["lease-database"]["persist"])
            ha = kea["hooks-libraries"][1]["parameters"]["high-availability"][0]
            self.assertEqual(ha["mode"], "hot-standby")
            self.assertTrue(ha["sync-leases"] and ha["send-lease-updates"] and ha["require-client-certs"])
            self.assertTrue(ha["multi-threading"]["http-dedicated-listener"])
            self.assertEqual(ha["this-server-name"], ha["peers"][node - 1]["name"])
            self.assertEqual(ha["peers"][node - 1]["url"], f"https://{local}:8001/")
            subnet = kea["subnet4"][0]
            self.assertEqual(subnet["pools"][0]["pool"], "192.168.75.4 - 192.168.75.254")
            self.assertEqual([item["data"] for item in subnet["option-data"]], ["192.168.75.1"] * 2)
            self.assertIn(f'iifname "lan0" ip saddr {peer} ip daddr {local} tcp dport 8001 accept', out["rules.nft"])
            with patch.object(rb, "call") as command:
                programs = rb.setup(cfg, out)
            command.assert_called_with("kea-dhcp4", "-t", str(rb.WORK / "kea-dhcp4.conf"))
            self.assertEqual([p[0] for p in programs].count("kea-dhcp4"), 1)
            self.assertNotIn("dnsmasq", str(programs))
            children = {"kea": Mock(), "vrrp": Mock()}
            with patch.object(rb, "start", return_value=Mock()) as start, patch.object(rb, "stop") as stop:
                rb.failover(cfg, children, [link("lan0", local, "192.168.75.1")], {101: None})
                self.assertEqual(start.call_args.args[0][0], "dnsmasq")
                rb.failover(cfg, children, [link("lan0", local)], {101: None})
                self.assertEqual(stop.call_count, 1)
                self.assertIn("kea", children)

    def test_kea_prerequisites_and_privacy(self):
        with patch.object(rb.shutil, "which", return_value=None), self.assertRaisesRegex(ValueError, "kea-dhcp4"):
            rb.prepare_kea()
        public = Mock(st_uid=0, st_mode=stat.S_IFREG | 0o644)
        private = Mock(st_uid=0, st_mode=stat.S_IFREG | 0o600)
        folder = Mock(st_uid=0, st_mode=stat.S_IFDIR | 0o700)
        with patch.object(rb.shutil, "which", return_value=True), patch.object(Path, "mkdir") as mkdir, \
                patch.object(Path, "lstat") as metadata, patch.dict(os.environ, KEA_DHCP_DATA_DIR=str(rb.KEA_STATE)):
            metadata.side_effect = [public] * 3
            with self.assertRaisesRegex(ValueError, "routerbox-key"):
                rb.prepare_kea()
            mkdir.assert_not_called()
            metadata.side_effect = [public, public, private, public]
            with self.assertRaisesRegex(ValueError, "state directory"):
                rb.prepare_kea()
            metadata.side_effect = [public, public, private, folder]
            rb.prepare_kea()
            self.assertEqual(mkdir.call_count, 4)

    def test_agent_files_and_staged_install(self):
        with TemporaryDirectory() as temp:
            folder = Path(temp)
            subprocess.run(["sh", HERE / "install.sh"], env=dict(os.environ, DESTDIR=temp), check=True,
                           stdout=subprocess.DEVNULL)
            dest = folder / "opt/routerbox-os"
            script = [sys.executable, "-I", "-B", dest / "routerbox_os.py"]
            preview = subprocess.check_output([*script, "preview", dest / SAMPLE.name], text=True)
            self.assertIn("hot-standby", preview)
            export = folder / "export"
            args = ["export-monitor", str(SAMPLE), "--output", str(export)]
            with patch.object(rb, "credentials", side_effect=AssertionError), \
                    patch.object(rb, "call", side_effect=AssertionError):
                rb.main(args)
                with self.assertRaises(FileExistsError):
                    rb.main(args)
            self.assertEqual(len(list(export.iterdir())), 3)
            snmp = (export / "snmpd.conf").read_text()
            self.assertIn(" priv -V ", snmp)
            self.assertIn(monitor.OID, snmp)
            self.assertNotIn("community", snmp)
            rsyslog = (export / "routerbox-syslog.conf").read_text()
            self.assertIn("x509/name", rsyslog)
            self.assertIn("re_match", rsyslog)
            zbx = (export / "zabbix_agent2.conf").read_text()
            self.assertIn("TLSConnect=psk", zbx)
            self.assertIn("DenyKey=*", zbx)
            self.assertNotIn("\nServer=", zbx)
            self.assertIn("UserParameter=routerbox.active,", zbx)
            self.assertNotIn("[*]", zbx)
            subprocess.run([sys.executable, "-I", "-B", dest / "routerbox_dashboard.py",
                            "check", dest / "branches.example.toml"], check=True)

    def test_numeric_snapshot_and_expiry(self):
        with TemporaryDirectory() as temp, patch.object(monitor, "STATUS", Path(temp) / "status"):
            cfg = rb.parse(config(snmp=SNMP, syslog=SYSLOG, zabbix=ZABBIX))
            self.assertEqual(monitor.read_status()["running"], 0)
            report = monitor.Reporter(cfg)
            with patch("builtins.print") as event:
                report.observe({101: "10.0.0.1"}, True)
                report.observe({101: "10.0.0.1"}, True)
                self.assertEqual(event.call_count, 1)
                self.assertNotIn("10.0.0.1", str(event.call_args))
                state = monitor.read_status()
                self.assertEqual((state["running"], state["active"], state["total"], state["gateway"]), (1, 1, 1, 1))
                self.assertEqual(monitor.STATUS.stat().st_mode & 0o777, 0o644)
                with patch.object(monitor.time, "time", return_value=0):
                    self.assertEqual(monitor.read_status()["running"], 0)
                monitor.STATUS.write_text("invalid")
                self.assertEqual(monitor.read_status()["running"], 0)
                report.observe({}, False)
                self.assertEqual(monitor.read_status()["active"], 0)
                report.stop()
                self.assertEqual(monitor.read_status()["running"], 0)
                self.assertEqual(event.call_count, 3)

    def test_stale_read_and_write_failure(self):
        with TemporaryDirectory() as temp, patch.object(monitor, "STATUS", Path(temp) / "status"):
            report = monitor.Reporter(rb.parse(config(snmp=SNMP)))
            report.observe({101: None}, True)
            os.utime(monitor.STATUS, (1, 1))
            self.assertEqual(monitor.read_status(), monitor.STOPPED)
            with patch.object(monitor, "publish", side_effect=OSError), patch("builtins.print") as warning:
                report.observe({}, False)
                report.observe({}, False)
                self.assertEqual(warning.call_count, 1)
            report.observe({101: None}, True)
            self.assertEqual(monitor.read_status()["running"], 1)

    def test_supervisor_reports_ha_changes(self):
        cfg = rb.parse(config(snmp=SNMP, ha=HA))
        standby, master = link("lan0", "192.168.75.2"), link("lan0", "192.168.75.2", "192.168.75.1")
        wan = link("wan0", "10.0.0.2")
        route = [{"dev": "wan0", "gateway": "10.0.0.1", "dst": "default"}]
        with patch.object(rb, "snapshot", side_effect=[[standby, wan], route, [master, wan], route]), \
                patch.object(rb, "routes"), patch.object(rb, "start", return_value=Mock(args=["ha"], poll=lambda: None)), \
                patch.object(rb, "stop"), patch.object(monitor, "publish") as publish, \
                patch.object(rb.time, "sleep", side_effect=[None, StopIteration]), self.assertRaises(StopIteration):
            rb.supervise(cfg, [])
        self.assertEqual([c.args[0]["gateway"] for c in publish.call_args_list], [0, 1, 0])
        self.assertEqual(publish.call_args.args[0]["running"], 0)


class Dashboard(unittest.TestCase):
    def setUp(self):
        self.items = tomllib.loads((HERE / "branches.example.toml").read_text())

    def test_inventory(self):
        first = self.items["router"][0]
        for data in [[], [first, first], [dict(first, name="../evil")], [dict(first, address="8.8.8.8")],
                     [dict(first, facility="")], [dict(first, key="invalid")], [first] * 129]:
            with self.subTest(data=data[:2]), self.assertRaises(ValueError):
                dashboard.inventory({"router": data})

    def test_grouping_escaping_and_partial_outage(self):
        self.items["router"][0]["facility"] = "Depot <x>"
        targets = dashboard.inventory(self.items)
        state = dict(running=1, active=1, total=2, gateway=1, uptime=123, mask=1)
        with patch.object(dashboard, "poll", side_effect=[state, None, dict(state, running=0)]):
            page = dashboard.render(targets, Path("."), "en")
        self.assertIn("Depot &lt;x&gt;", page)
        self.assertNotIn("<x>", page)
        for word in ["Unreachable", "Stopped", "Degraded", "1 / 2"]:
            self.assertIn(word, page)
        with patch.object(dashboard, "poll", side_effect=AssertionError):
            page = dashboard.render(targets, None, "ru")
        self.assertIn("Предпросмотр", page)
        normal = tomllib.loads((HERE / "branches.example.toml").read_text())["router"]
        self.assertEqual(dashboard.render(normal, None, "en").count("<details open>"), 2)

    def test_poll_authpriv_timeout_and_malformed_result(self):
        target = dashboard.inventory(self.items)[0]
        with TemporaryDirectory() as tmp:
            profile = Path(tmp) / target["name"]
            profile.mkdir(mode=0o700)
            cfg = profile / "snmp.conf"
            cfg.write_text("# fixture only")
            cfg.chmod(0o644)
            with patch.object(dashboard.subprocess, "run", side_effect=AssertionError):
                self.assertIsNone(dashboard.poll(target, Path(tmp)))
            cfg.chmod(0o600)
            with patch.object(dashboard.subprocess, "run", return_value=Mock(stdout='"1 1 2 1 123 1"\n')) as invoke:
                self.assertEqual(dashboard.poll(target, Path(tmp))["uptime"], 123)
                args = invoke.call_args.args[0]
                self.assertIn("authPriv", args)
                self.assertIn(monitor.OID, args)
                self.assertEqual(invoke.call_args.kwargs["env"]["SNMPCONFPATH"], str(profile))
                for bad in ("1 99 2 1 123 1", "untrusted", "1 1 2 1 123 1\n<bad>"):
                    invoke.return_value.stdout = bad
                    self.assertIsNone(dashboard.poll(target, Path(tmp)))
                invoke.side_effect = subprocess.TimeoutExpired("snmpget", 4)
                self.assertIsNone(dashboard.poll(target, Path(tmp)))


if __name__ == "__main__":
    unittest.main()
