"""Offline RouterBox OS 3 tests. Never invoke the host's networking programs."""
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import Mock, patch

import routerbox_os as rb

HERE = Path(__file__).parent
RADIO = {"interface": "wlan0", "ssid": "Офис", "channel": 6}
GUEST = {"ssid": "Visitors", "address": "192.168.80.1/24"}
MESH = {"interface": "wlan1", "id": "Site", "channel": 36}
RADIUS = {"server": "192.168.75.5", "port": 1812}
HA = {"node": 1, "vrid": 51}
SQM = {"wan": "fiber", "upload_kbit": 11000, "download_kbit": 95000}
KEYS = {"main": "unit-main-test", "guest": "unit-guest-test", "mesh": "unit-mesh-test",
        "radius": "unit-radius-test-value"}


def config(**options):
    return {"lan": {"port": "lan0", "address": "192.168.75.1/24", "dns": ["1.1.1.1"]},
            "wan": [{"port": "wan0", "mode": "dhcp", "name": "fiber"}], **options}


def link(name, *addresses):
    return {"ifname": name, "flags": ["UP", "LOWER_UP"] if addresses else [], "ifindex": 13,
            "addr_info": [{"local": ip, "family": "inet", "scope": "global", "prefixlen": 24}
                          for ip in addresses]}


class Features(unittest.TestCase):
    def test_fields_and_dependencies(self):
        for options in (
            {"guest": GUEST}, {"radius": RADIUS}, {"wifi": dict(RADIO, ssid="x\ny")},
            {"wifi": dict(RADIO, ssid="Я" * 17)}, {"wifi": dict(RADIO, channel=True)},
            {"wifi": dict(RADIO, interface="lan0")}, {"wifi": dict(RADIO, interface="rbguest")},
            {"wifi": dict(RADIO, password="test")}, {"wifi": RADIO, "guest": dict(GUEST, ssid="Офис")},
            {"wifi": RADIO, "guest": dict(GUEST, address="192.168.75.1/26")},
            {"wifi": RADIO, "guest": dict(GUEST, address="198.51.100.1/24")},
            {"wifi": RADIO, "mesh": dict(MESH, interface="wlan0")},
            {"wifi": RADIO, "radius": dict(RADIUS, server="127.0.0.1")},
            {"wifi": RADIO, "radius": dict(RADIUS, port=65536)},
            {"mesh": dict(MESH, channel=0)}, {"mesh": dict(MESH, role="leaf")},
            {"sqm": [dict(SQM, upload_kbit=True)]}, {"sqm": [dict(SQM, wan="absent")]},
            {"sqm": [SQM, SQM]}, {"sqm": [dict(SQM, download_kbit=0)]},
            {"ha": dict(HA, node=3)}, {"ha": dict(HA, vrid=256)},
            {"ha": HA, "wifi": RADIO},
        ):
            with self.subTest(options=options), self.assertRaises(ValueError):
                rb.parse(config(**options))

    def test_dual_bss_secrets_and_isolation(self):
        cfg = rb.parse(config(wifi=RADIO, guest=GUEST))
        generated = rb.files(cfg, {}, {"main": KEYS["main"], "guest": KEYS["guest"]})
        ap = generated["hostapd.conf"]
        self.assertIn("bridge=rbbr", ap)
        self.assertIn("bss=rbguest", ap)
        self.assertNotIn("bridge=", ap.split("bss=rbguest")[1])
        self.assertIn("ap_isolate=1", ap)
        self.assertEqual(ap.count("wpa=2\n"), 2)
        guest = generated["guest.conf"]
        self.assertIn("interface=rbguest", guest)
        self.assertIn("port=0", guest)
        self.assertIn("option:router,192.168.80.1", guest)
        self.assertNotIn("rbguest", generated["dnsmasq.conf"])
        rules = generated["rules.nft"]
        self.assertIn('iifname "rbguest" drop', rules)
        self.assertLess(rules.index('iifname "rbguest" drop'), rules.index("ct state established"))
        self.assertIn('iifname "rbguest" oifname "wan0" ip saddr 192.168.80.0/24 ct mark 101 accept', rules)
        self.assertIn('oifname "rbguest" ct state established,related accept', rules)
        self.assertIn("192.168.0.0/16", rules)
        self.assertIn("169.254.0.0/16", rules)
        self.assertIn("ip saddr 192.168.80.0/24 masquerade", rules)
        self.assertEqual(rb.online(cfg, [link("wan0", "192.168.80.77")],
                                   [{"dev": "wan0", "dst": "default", "gateway": "192.168.80.254"}]), {})

    def test_radius_and_mesh(self):
        spec = config(wifi=RADIO, guest=GUEST, mesh=MESH, radius=RADIUS)
        cfg = rb.parse(spec)
        keys = {k: v for k, v in KEYS.items() if k != "main"}
        files = rb.files(cfg, {}, keys)
        main, guest = files["hostapd.conf"].split("bss=rbguest")
        self.assertIn("wpa_key_mgmt=WPA-EAP", main)
        self.assertIn("ieee8021x=1", main)
        self.assertIn("auth_server_addr=192.168.75.5", main)
        self.assertIn("own_ip_addr=192.168.75.1", main)
        self.assertIn("auth_server_shared_secret=" + keys["radius"], main)
        self.assertNotIn("WPA-PSK", main)
        self.assertIn("WPA-PSK", guest)
        self.assertNotIn("radius", guest)
        self.assertNotIn("192.168.75.2,192.168.75.254,", files["dnsmasq.conf"])
        for item in ("mode=5", "key_mgmt=SAE", "frequency=5180", "ieee80211w=2"):
            self.assertIn(item, files["mesh.conf"])
        for key in keys.values():
            self.assertNotIn(key, str(rb.files(cfg)))
        for key in keys:
            for value in ("tiny", "test-password\nbridge=evil", 123, " " * 30):
                with self.subTest(key=key), self.assertRaises(ValueError) as exc:
                    rb.files(cfg, {}, dict(keys, **{key: value}))
                self.assertNotIn("test-password", str(exc.exception))

    def test_mesh_leaf(self):
        cfg = rb.parse({"lan": {"port": "lan0"}, "wifi": RADIO, "mesh": dict(MESH, role="leaf")})
        files = rb.files(cfg)
        self.assertNotIn("dnsmasq.conf", files)
        self.assertNotIn("masquerade", files["rules.nft"])
        commands = []
        with patch.object(rb, "call", side_effect=lambda *args: commands.append(" ".join(args))):
            programs = rb.setup(cfg, files)
        self.assertIn("ip link set dev lan0 master rbbr", commands)
        self.assertIn("iw dev wlan1 set type mp", commands)
        self.assertIn("ip link set dev wlan1 master rbbr", commands)
        self.assertNotIn("ip_forward=1", str(commands))
        self.assertEqual({p[0] for p in programs}, {"hostapd", "wpa_supplicant"})

    def test_radio_preflight(self):
        cfg = rb.parse(config(wifi=RADIO, guest=GUEST))
        inventory = "phy#2\n\tInterface wlan0\n\t\ttype managed\n"
        caps = " * AP\n * 2437 MHz [6] (20.0 dBm)\n * #{ AP } <= 2, total <= 2, #channels <= 1\n"
        links = [link("wlan0")]
        for devs, info, data in (
            (inventory, caps.replace("<= 2", "<= 1"), links),
            (inventory, caps.replace("20.0 dBm", "no IR"), links),
            (inventory, caps.replace("total <= 2", "total <= 1"), links),
            (inventory + "\tUnnamed/non-netdev interface\n", caps, links),
            (inventory + "\tInterface wlan2\n", caps, links),
            (inventory, caps, [link("wlan0", "10.1.1.1")]),
            (inventory.replace("managed", "AP"), caps, links)
        ):
            with patch.object(rb, "call", side_effect=[devs, info]), self.assertRaises(ValueError):
                rb.radios(cfg, data)
        with patch.object(rb, "call", side_effect=[inventory, caps]):
            self.assertEqual(rb.radios(cfg, links), ["phy2"])

    def test_cake_commands_on_ppp_replacement(self):
        data = config(sqm=[SQM])
        data["wan"][0]["mode"] = "pppoe"
        cfg = rb.parse(data)
        first = link("rbp0", "100.64.0.1")
        frames = [[first], [], [first], [], [dict(first, ifindex=14)], []]
        commands = []
        with patch.object(rb, "snapshot", side_effect=frames), patch.object(rb, "routes"), \
                patch.object(rb, "call", side_effect=lambda *args: commands.append(" ".join(args))), \
                patch.object(rb.time, "sleep", side_effect=[None, None, StopIteration]), self.assertRaises(StopIteration):
            rb.supervise(cfg, [])
        self.assertEqual(sum("rbp0 root cake bandwidth 11000kbit" in cmd for cmd in commands), 2)
        self.assertTrue(any("mirred egress redirect dev rbifb0" in cmd for cmd in commands))
        self.assertTrue(any("rbifb0 root cake bandwidth 95000kbit" in cmd for cmd in commands))

    def test_ha_pair_and_failover(self):
        cfg = rb.parse(config(ha=HA))
        other = rb.parse(config(ha=dict(HA, node=2)))
        for c, local, peer, pool in ((cfg, "2", "3", "4,192.168.75.128"),
                                     (other, "3", "2", "129,192.168.75.254")):
            files = rb.files(c)
            keep = files["keepalived.conf"]
            self.assertIn("192.168.75.1/24", keep)
            self.assertIn("unicast_src_ip 192.168.75." + local, keep)
            self.assertIn("192.168.75." + peer, keep)
            self.assertIn("ip protocol 112", files["rules.nft"])
            self.assertIn("dhcp-range=192.168.75." + pool, files["dnsmasq.conf"])
            self.assertIn("option:router,192.168.75.1", files["dnsmasq.conf"])
        data = config(ha=HA)
        data["wan"][0]["ipv6_pd"] = True
        with self.assertRaises(ValueError):
            rb.parse(data)
        standby, master = link("lan0", "192.168.75.2"), link("lan0", "192.168.75.2", "192.168.75.1")
        wan = link("wan0", "10.0.0.2")
        route = [{"dev": "wan0", "gateway": "10.0.0.1", "dst": "default"}]
        frames = [[standby], [], [standby, wan], route, [master, wan], route,
                  [standby, wan], route, [standby], []]
        calls = []

        def spawn(args, **kwargs):
            calls.append(args[0])
            child = Mock(args=args)
            child.poll.return_value = None
            child.terminate.side_effect = lambda: calls.append("-" + args[0])
            return child

        with patch.object(rb, "call"), patch.object(rb.subprocess, "Popen", side_effect=spawn), \
                patch.object(rb, "snapshot", side_effect=frames), patch.object(rb, "routes"), \
                patch.object(rb.time, "sleep", side_effect=[None] * 4 + [StopIteration]), self.assertRaises(StopIteration):
            rb.supervise(cfg, rb.setup(cfg, rb.files(cfg)))
        self.assertEqual(calls, ["dhcpcd", "keepalived", "dnsmasq", "-dnsmasq", "-keepalived", "-dhcpcd"])

    def test_disabled_and_private_guards(self):
        cfg = rb.parse(config())
        out = rb.files(cfg)
        for token in ("hostapd", "keepalived", "mesh.conf", "rbguest", "cake", "rbbr"):
            self.assertNotIn(token, str(out))
        with self.assertRaisesRegex(ValueError, "Missing credentials"):
            rb.credentials(None)
        with TemporaryDirectory() as folder:
            secret = Path(folder) / "wireless.toml"
            secret.write_text('main = "offline-test-only"')
            secret.chmod(0o644)
            with self.assertRaisesRegex(ValueError, "root-owned"):
                rb.credentials(secret)
        cfg = rb.parse(config(wifi=RADIO, guest=GUEST))
        with self.assertRaisesRegex(ValueError, "distinct"):
            rb.files(cfg, {}, {"main": KEYS["main"], "guest": KEYS["main"]})

    def test_sqm_shared_interface(self):
        spec = config(sqm=[SQM])
        spec["lan"].update(port="wan0", vlan=20)
        with self.assertRaisesRegex(ValueError, "trunk"):
            rb.parse(spec)
        spec["wan"][0]["vlan"] = 21
        self.assertEqual(rb.parse(spec).extra.sqm[0].output, "rbv0")

    def test_guest_start_and_early_exit(self):
        cfg = rb.parse(config(wifi=RADIO, guest=GUEST))
        guest = link("rbguest")
        ap = Mock(args=["hostapd"])
        ap.poll.return_value = None
        with patch.object(rb, "snapshot", return_value=[dict(guest, master="rbbr")]), \
                patch.object(rb, "call", side_effect=AssertionError), self.assertRaisesRegex(ValueError, "isolated"):
            rb.prepare_guest(cfg.extra.guest, ap)
        with patch.object(rb, "snapshot", return_value=[guest]), patch.object(rb, "call") as call:
            rb.prepare_guest(cfg.extra.guest, ap)
            self.assertIn("net.ipv6.conf.rbguest.disable_ipv6=1", str(call.call_args_list))
            self.assertIn("192.168.80.1/24", str(call.call_args_list))
        ap.poll.return_value = 1
        with patch.object(rb.subprocess, "Popen", return_value=ap) as spawn, \
                self.assertRaisesRegex(ValueError, "hostapd exited"):
            rb.supervise(cfg, [["hostapd"]])
        self.assertEqual(spawn.call_args.kwargs["stderr"], subprocess.DEVNULL)
        self.assertEqual(spawn.call_args.kwargs["stdout"], subprocess.DEVNULL)
        self.assertEqual(spawn.call_count, 1)

    def test_guest_loses_isolation(self):
        cfg = rb.parse(config(wifi=RADIO, guest=GUEST))
        links = [dict(link("rbguest", "192.168.80.1"), master="rbbr")]
        with patch.object(rb, "snapshot", side_effect=[links, []]), \
                patch.object(rb.time, "sleep", side_effect=AssertionError), \
                self.assertRaisesRegex(ValueError, "Guest interface"):
            rb.supervise(cfg, [])

    def test_move_only_after_preflight_and_cleanup(self):
        cfg = rb.parse(config(wifi=RADIO, guest=GUEST))
        calls = []

        def record(*args, **kwargs):
            calls.append(" ".join(args))

        with TemporaryDirectory() as folder, patch.object(rb, "WORK", Path(folder) / "run"), \
                patch.object(rb.os, "geteuid", return_value=0), patch.object(rb.os, "umask"), \
                patch.dict(rb.os.environ, INVOCATION_ID="fixture"), patch.object(rb.shutil, "which", return_value=True), \
                patch.object(rb.os, "CLONE_NEWNET", create=True), \
                patch.object(rb.os, "unshare", create=True, side_effect=lambda flag: calls.append("isolate")), \
                patch.object(rb, "guard"), patch.object(rb, "snapshot", return_value=[link("rbguest")]), \
                patch.object(rb, "radios", return_value=["phy9"]), \
                patch.object(rb, "credentials", return_value={"guest": KEYS["guest"], "main": KEYS["main"]}), \
                patch.object(rb, "supervise", side_effect=StopIteration), \
                patch("builtins.open", return_value=(HERE / "router.example.toml").open("rb")), \
                patch.object(rb, "call", side_effect=record), self.assertRaises(StopIteration):
            rb.run(cfg, None, Path("wireless.toml"))
        self.assertEqual(calls[0], "isolate")
        self.assertIn("guest.conf", calls[4])
        self.assertIn("iw phy phy9 set netns", calls[5])
        self.assertIn("ip link set dev lan0 netns", calls[6])
        self.assertIn("iw dev rbguest del", calls)
        self.assertEqual(calls[-1], "iw dev wlan0 set type managed")
        self.assertNotIn(KEYS["guest"], str(calls))

    def test_isolated_preview(self):
        example = HERE / "advanced.example.toml"
        result = subprocess.run([sys.executable, "-I", "-B", HERE / "routerbox_os.py",
                                "preview", example], capture_output=True, text=True, check=True)
        for value in ("hostapd.conf", "mesh.conf", "guest.conf", "cake bandwidth", "<hidden>"):
            self.assertIn(value, result.stdout)


if __name__ == "__main__":
    unittest.main()
