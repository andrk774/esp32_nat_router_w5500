"""Offline contract and failure tests. Never access a host network device."""
from importlib.util import find_spec
from pathlib import Path
from tempfile import TemporaryDirectory
import os
import secrets
import shutil
import subprocess
import sys
import tomllib
import unittest
from unittest.mock import Mock, patch

import routerbox_os as rb

HERE = Path(__file__).parent
SAMPLE = HERE / "router.example.toml"
KEYS = {"fiber": {"user": "isp-account", "password": 'never print"\\this'}}


def fixture():
    return tomllib.loads(SAMPLE.read_text())


def state(device, addr, up=True):
    return {"ifname": device, "flags": ["UP", "LOWER_UP"] if up else [],
            "addr_info": [{"family": "inet", "local": addr, "scope": "global"}]}


class RouterTest(unittest.TestCase):
    def setUp(self):
        self.cfg = rb.parse(fixture())

    def test_invalid(self):
        for key, value in (("vlan", 0), ("vlan", 4095), ("vlan", True), ("weight", -2),
                           ("mode", "wire"), ("name", "backup"), ("port", "lo"),
                           ("port", "../eth"), ("port", "eth;run"), ("password", "no"),
                           ("ipv6_pd", True), ("weight", "1")):
            with self.subTest(key=key, value=value), self.assertRaises(ValueError):
                spec = fixture()
                spec["wan"][0][key] = value
                rb.parse(spec)
        for entry in ({"domain": "net", "wan": "backup"},
                      {"domain": "a.org\nserver=evil", "wan": "backup"},
                      {"domain": "a.org", "wan": "absent"},
                      {"domain": "a.Example.Org", "wan": "backup"}):
            with self.subTest(entry=entry), self.assertRaises(ValueError):
                spec = fixture()
                spec["route"].append(entry)
                rb.parse(spec)
        for addr in ("192.168.1.0/24", "192.168.1.2/32", "8.8.8.8/24", "::1/64"):
            spec = fixture()
            spec["lan"]["address"] = addr
            with self.assertRaises(ValueError):
                rb.parse(spec)
        spec = fixture()
        spec["wan"][1]["port"] = "eth1"
        with self.assertRaises(ValueError):
            rb.parse(spec)

    def test_preview_and_validation_are_offline(self):
        with patch("routerbox_os.subprocess.run", side_effect=AssertionError), \
                patch("routerbox_os.subprocess.Popen", side_effect=AssertionError), \
                patch("routerbox_os.os.unshare", side_effect=AssertionError, create=True):
            with patch("builtins.print") as output:
                rb.main(["preview", str(SAMPLE)])
                rb.main(["check", str(SAMPLE)])
            self.assertIn("pppoe.so", str(output.call_args_list))
            self.assertNotIn("isp-account", str(output.call_args_list))

    def test_secrets_not_in_errors(self):
        for keys in ({}, {"fiber": {"user": "isp-account", "password": "secret\noption"}}):
            with self.assertRaises(ValueError) as exc:
                rb.files(self.cfg, keys)
            self.assertNotIn("secret\noption", str(exc.exception))
        files = rb.files(self.cfg, KEYS)
        ppp = files["fiber.ppp"]
        self.assertIn('password "never print\\"\\\\this"', ppp)
        self.assertIn("nic-rbv0", ppp)
        self.assertIn("ifname rbp0", ppp)
        with TemporaryDirectory() as folder:
            rb.write_files(Path(folder), files)
            self.assertEqual((Path(folder) / "fiber.ppp").stat().st_mode & 0o777, 0o600)
            with self.assertRaises(FileExistsError):
                rb.write_files(Path(folder), files)

    def test_dns_firewall_and_pd(self):
        files = rb.files(self.cfg)
        self.assertIn("ia_pd 1 eth1/0/64", files["dhcpcd.conf"])
        self.assertIn("constructor:eth1,ra-only", files["dnsmasq.conf"])
        self.assertIn("nftset=/example.org/4#inet#routerbox#d0", files["dnsmasq.conf"])
        rules = files["rules.nft"]
        self.assertIn("policy drop", rules)
        self.assertIn("masquerade", rules)
        self.assertIn("meta mark set ct mark", rules)
        self.assertIn("ip daddr @d0 ct mark set 101", rules)
        self.assertLess(rules.index("@d0"), rules.index("jump balance"))
        self.assertIn('oifname "eth2" meta nfproto ipv6', rules)
        self.assertNotIn('oifname "rbp0" meta nfproto ipv6', rules)
        self.assertNotIn("flush ruleset", rules)

    def test_ppp_only_and_tagged_trunk(self):
        spec = fixture()
        spec["lan"].update(port="eth0", vlan=44)
        spec["wan"].pop()
        cfg = rb.parse(spec)
        self.assertEqual(cfg.ports, ("eth0",))
        files = rb.files(cfg)
        self.assertNotIn("dhcpcd.conf", files)
        self.assertNotIn("enable-ra", files["dnsmasq.conf"])
        spec["lan"]["vlan"] = 35
        with self.assertRaises(ValueError):
            rb.parse(spec)

    def test_selection_survives_changes(self):
        addrs = [state("rbp0", "100.64.0.12"), state("eth2", "10.0.0.9")]
        routes = [{"dev": "eth2", "gateway": "10.0.0.1", "dst": "default"}]
        active = rb.online(self.cfg, addrs, routes)
        self.assertEqual(active, {101: None, 102: "10.0.0.1"})
        selection = rb.balance(self.cfg, active)
        self.assertIn("ct state new ct mark 0", selection)
        self.assertIn("numgen random mod 4", selection)
        self.assertEqual(selection.count(": 101"), 3)
        addrs[0]["flags"] = []
        remaining = rb.online(self.cfg, addrs, routes)
        self.assertEqual(remaining, {102: "10.0.0.1"})
        self.assertNotIn(": 101", rb.balance(self.cfg, remaining))
        self.assertEqual(rb.online(self.cfg, addrs, []), {})
        self.assertNotIn("numgen", rb.balance(self.cfg, {}))
        addrs[1] = state("eth2", "192.168.75.23")
        self.assertEqual(rb.online(self.cfg, addrs, routes), {})

    def test_port_guard(self):
        free = [{"ifname": port, "flags": [], "addr_info": []} for port in self.cfg.ports]
        rb.guard(self.cfg, free, lambda _: True)
        for change in ({"master": "br0"}, {"flags": ["UP"]}, {"addr_info": [{}]}):
            with self.assertRaises(ValueError):
                rb.guard(self.cfg, [dict(free[0], **change)] + free[1:], lambda _: True)
        for links, physical in ((free, False), (free[:-1], True)):
            with self.assertRaises(ValueError):
                rb.guard(self.cfg, links, lambda _: physical)

    def test_route_updates(self):
        commands = []
        with patch.object(rb, "call", side_effect=lambda *args, **kwargs: commands.append((" ".join(args), kwargs))):
            rb.routes(self.cfg, {}, {101: None, 102: "10.0.0.1"})
            self.assertIn("via 10.0.0.1 dev eth2", str(commands))
            self.assertIn("mod 4", str(commands[-1]))
            commands.clear()
            rb.routes(self.cfg, {101: None}, {})
            self.assertIn("flush chain inet routerbox balance", str(commands))
            self.assertIn("flush table 101", str(commands))

    def test_setup(self):
        output = []
        with patch.object(rb, "call", side_effect=lambda *args: output.append(" ".join(args))):
            programs = rb.setup(self.cfg, rb.files(self.cfg, KEYS))
        self.assertIn("ip link add link eth0 name rbv0 type vlan id 35", output)
        self.assertIn("ip -4 rule add priority 202 fwmark 101 lookup 101", output)
        self.assertIn("ip -4 rule add priority 203 fwmark 101 unreachable", output)
        self.assertIn("net.ipv6.conf.eth2.accept_ra=2", output[-1])
        self.assertEqual([x[0] for x in programs], ["dnsmasq", "dhcpcd", "pppd"])
        self.assertNotIn("never print", str(programs))

    def test_fast_ppp_reconnect(self):
        original = dict(state("rbp0", "100.64.0.1"), ifindex=10)
        replacement = dict(original, ifindex=11)
        frames = [[original], [], [original], [], [replacement], []]
        proc = Mock(args=["pppd"])
        proc.poll.return_value = None
        with patch.object(rb.subprocess, "Popen", return_value=proc), \
                patch.object(rb, "snapshot", side_effect=frames), patch.object(rb, "routes") as update, \
                patch.object(rb.time, "sleep", side_effect=[None, None, StopIteration]), \
                self.assertRaises(StopIteration):
            rb.supervise(self.cfg, [["pppd"]])
        self.assertEqual(update.call_count, 2)

    def test_early_exit_stops_peers(self):
        exited = Mock(args=["dnsmasq"])
        exited.poll.return_value = 1
        running = Mock(args=["pppd"])
        running.poll.return_value = None
        with patch.object(rb.subprocess, "Popen", side_effect=(exited, running)), \
                self.assertRaisesRegex(ValueError, "dnsmasq exited"):
            rb.supervise(self.cfg, [["dnsmasq"], ["pppd"]])
        running.terminate.assert_called_once()
        running.wait.assert_called_once()

    def test_preflight_failure_before_first_port_move(self):
        spec = fixture()
        spec["wan"].pop(0)
        spec["route"] = []
        cfg = rb.parse(spec)
        calls = []

        def record(*args, **kwargs):
            calls.append(args[0])
            if args[0] == "dnsmasq":
                raise subprocess.CalledProcessError(1, ["dnsmasq"])

        with TemporaryDirectory() as folder, patch.object(rb, "WORK", Path(folder) / "run"), \
                patch.object(rb.os, "geteuid", return_value=0), patch.object(rb.os, "umask"), \
                patch.dict(rb.os.environ, INVOCATION_ID="fixture"), \
                patch.object(rb.os, "CLONE_NEWNET", create=True), \
                patch.object(rb.os, "unshare", create=True, side_effect=lambda flag: calls.append("isolate")), \
                patch.object(rb, "guard"), patch.object(rb, "snapshot"), \
                patch("builtins.open", return_value=SAMPLE.open("rb")), \
                patch.object(rb, "call", side_effect=record), self.assertRaises(subprocess.CalledProcessError):
            rb.run(cfg, None)
        self.assertEqual(calls, ["isolate", "nft", "nft", "dnsmasq"])

    def test_opt_in_required(self):
        with patch.object(rb, "run", side_effect=AssertionError), self.assertRaises(ValueError):
            rb.main(["run", str(SAMPLE)])

    def test_installer_preserves_owner_config(self):
        with TemporaryDirectory() as folder:
            def stage():
                subprocess.run(["sh", str(HERE / "install.sh")], check=True, stdout=subprocess.PIPE,
                               env=dict(os.environ, DESTDIR=folder))
            stage()
            config = Path(folder) / "etc/routerbox-os/router.toml"
            self.assertEqual(config.read_text(), SAMPLE.read_text())
            self.assertEqual(config.stat().st_mode & 0o777, 0o600)
            config.write_text("# custom")
            stage()
            self.assertEqual(config.read_text(), "# custom")
            unit = Path(folder) / "etc/systemd/system/routerbox-os.service"
            self.assertIn("--wireless-credentials /etc/routerbox-os/wireless.toml", unit.read_text())
            program = Path(folder) / "opt/routerbox-os"
            subprocess.run([sys.executable, "-I", "-B", program / "routerbox_os.py",
                            "check", program / "advanced.example.toml"], check=True, stdout=subprocess.PIPE)

    @unittest.skipUnless(find_spec("PIL"), "Install Companion requirements to exercise --check")
    def test_cloud_offline_config(self):
        with TemporaryDirectory() as folder:
            work = Path(folder)
            for rule in (HERE / "cloud/Dockerfile.dockerignore").read_text().splitlines():
                if rule.startswith("!"):
                    for item in HERE.parent.glob(rule[1:]):
                        shutil.copy(item, work / item.name)
            self.assertFalse(list(work.glob("*.toml")))
            self.assertFalse(list(work.glob("*.env")))
            cfg = ('[panel]\ntoken_env="RB_PANEL"\n[routers.home]\n'
                   'url="https://router.invalid"\ntoken_env="RB_HOME"\n'
                   '[ops]\n[iot]\n')
            (work / "config.toml").write_text(cfg)
            subprocess.run([sys.executable, "-B", "service.py", "config.toml", "--check"],
                           cwd=work, check=True, stdout=subprocess.PIPE,
                           env=dict(os.environ, RB_PANEL=secrets.token_hex(32), RB_HOME=secrets.token_hex(32)))

    def test_cloud_package(self):
        compose = (HERE / "cloud/compose.yaml").read_text()
        self.assertIn("network_mode: host", compose)
        self.assertNotIn("ports:", compose)
        self.assertIn("read_only: true", compose)
        self.assertIn("cap_drop:", compose)
        self.assertIn("RB_CLOUD_DIR:?", compose)
        self.assertIn("--check", (HERE / "cloud/Dockerfile").read_text())
        subprocess.run(["sh", "-n", str(HERE / "install.sh")], check=True)


if __name__ == "__main__":
    unittest.main()
