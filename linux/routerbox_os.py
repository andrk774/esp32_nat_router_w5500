#!/usr/bin/env python3
"""RouterBox OS for a dedicated Debian host. Only 'run' moves ports."""
import argparse
from dataclasses import dataclass
from ipaddress import IPv4Address, IPv4Interface, IPv4Network
import json
import os
from pathlib import Path
import shutil
import signal
import stat
import subprocess
import sys
import time
import tomllib

# The service uses Python -I. Load the companion module only from the installed
# script directory and keep cwd and user site packages off the search path.
if sys.flags.isolated:
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from routerbox_features import (Options, check_capabilities, matches, number, options,
                                radio_inventory, require, subnet, table, valid_port)
from routerbox_monitor import Monitoring, Reporter, monitoring

WORK = Path("/run/routerbox-os")
KEA_STATE = Path("/var/lib/routerbox-os/kea")


@dataclass(frozen=True)
class Wan:
    name: str
    device: str
    mode: str
    weight: int
    pd: bool
    mark: int

    @property
    def output(self):
        return f"rbp{self.mark - 101}" if self.mode == "pppoe" else self.device


@dataclass(frozen=True)
class Config:
    ports: tuple
    vlans: tuple
    lan: str
    address: IPv4Interface | None
    dns: tuple
    wans: tuple
    domains: tuple
    ethernet: str
    extra: Options
    monitor: Monitoring = Monitoring()


def parse(data):
    require(isinstance(data, dict), "Expected a configuration table")
    leaf = isinstance(data.get("mesh"), dict) and data["mesh"].get("role") == "leaf"
    if leaf:
        table(data, ("lan", "mesh"), ("wifi",))
        table(data["lan"], ("port",), ("vlan",))
    else:
        table(data, ("lan", "wan"), ("route", "wifi", "guest", "radius", "mesh", "sqm", "ha",
                                     "snmp", "syslog", "zabbix"))
        table(data["lan"], ("port", "address", "dns"), ("vlan",))
        require(isinstance(data["wan"], list) and 1 <= len(data["wan"]) <= 4, "Expected 1–4 WANs")
    lan = data["lan"]
    ports, vlans, connections = [], [], set()

    def device(entry, index):
        port = entry["port"]
        require(valid_port(port), "Invalid port")
        tag = entry.get("vlan")
        require(tag is None or number(tag, 1, 4094), "Invalid VLAN ID")
        require((port, tag) not in connections, "Duplicate port and VLAN")
        connections.add((port, tag))
        if port not in ports:
            ports.append(port)
        if tag is None:
            return port
        name = "rblan" if index is None else f"rbv{index}"
        vlans.append((port, tag, name))
        return name

    local = device(lan, None)
    if leaf:
        extra = options(data, ports, None, (), ())
        return Config(tuple(ports), tuple(vlans), "rbbr", None, (), (), (), local, extra)
    address = subnet(lan["address"])
    net = address.network
    require(isinstance(lan["dns"], list) and 1 <= len(lan["dns"]) <= 4, "Expected 1–4 DNS servers")
    for server in lan["dns"]:
        require(isinstance(server, str), "Invalid DNS server")
        ip = IPv4Address(server)
        require(ip not in net and not (ip.is_loopback or ip.is_unspecified or ip.is_multicast
                or ip.is_reserved or ip.is_link_local), "Expected upstream IPv4 DNS address")
    wans = {}
    for index, entry in enumerate(data["wan"]):
        table(entry, ("name", "port", "mode"), ("vlan", "weight", "ipv6_pd"))
        name = entry["name"]
        require(matches("[a-z][a-z0-9_-]{0,23}", name) and name not in wans, "Invalid or duplicate WAN name")
        mode, weight, pd = entry["mode"], entry.get("weight", 1), entry.get("ipv6_pd", False)
        require(mode in ("dhcp", "pppoe") and number(weight, 1, 16), "Expected dhcp or pppoe and weight 1–16")
        require(type(pd) is bool and (not pd or mode == "dhcp"), "IPv6 PD needs DHCP Ethernet")
        wans[name] = Wan(name, device(entry, index), mode, weight, pd, 101 + index)
    require(sum(w.pd for w in wans.values()) <= 1, "Choose one IPv6 PD upstream")
    rules = data.get("route", [])
    require(isinstance(rules, list) and len(rules) <= 128, "Too many domain routes")
    domains = {}
    for item in rules:
        table(item, ("domain", "wan"))
        host, name = item["domain"], item["wan"]
        require(matches(r"(?:[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?\.)+[A-Za-z]{2,63}", host)
                and len(host) <= 253 and isinstance(name, str) and name in wans, "Invalid domain or target")
        host = host.lower()
        require(all(not ("." + host).endswith("." + d) and not ("." + d).endswith("." + host)
                    for d in domains), "Overlapping domains")
        domains[host] = wans[name].mark
    dns = tuple(lan["dns"])
    upstreams = tuple(wans.values())
    extra = options(data, ports, address, dns, upstreams)
    return Config(tuple(ports), tuple(vlans), "rbbr" if extra.radios else local,
                  address, dns, upstreams, tuple(domains.items()), local, extra, monitoring(data, net, extra.guest))


def firewall(cfg):
    if not cfg.address:
        return """table inet routerbox {
 chain input { type filter hook input priority filter; policy drop; }
 chain forward { type filter hook forward priority filter; policy drop; }
}
"""
    lan, subnet = cfg.lan, cfg.address.network
    guest, ha = cfg.extra.guest, cfg.extra.ha
    rules = ["table inet routerbox {"]
    if guest:
        rules += [
            " chain guest_source {",
            "  type filter hook prerouting priority raw; policy accept;",
            '  iifname "rbguest" ip saddr 0.0.0.0 udp sport 68 udp dport 67 return',
            f'  iifname "rbguest" ip saddr {guest.address.network} return',
            '  iifname "rbguest" drop',
            " }",
        ]
    for i, _ in enumerate(cfg.domains):
        rules.append(f" set d{i} {{ type ipv4_addr; flags timeout; timeout 1h; size 8192; }}")
    rules += [
        " chain balance { }",
        " chain classify {",
        "  type filter hook prerouting priority mangle; policy accept;",
    ]
    if guest:
        rules += ['  iifname "rbguest" udp sport 68 udp dport 67 return',
                  '  iifname "rbguest" ct state new ct mark 0 jump balance',
                  '  iifname "rbguest" meta mark set ct mark']
    rules += [
        f'  iifname != "{lan}" return',
        "  meta nfproto != ipv4 return",
        f"  ip saddr != {subnet} return",
        f"  ip daddr {subnet} return",
        "  ip daddr { 224.0.0.0/4, 255.255.255.255 } return",
    ]
    for i, (_, mark) in enumerate(cfg.domains):
        rules.append(f"  ct state new ct mark 0 ip daddr @d{i} ct mark set {mark}")
    rules += [
        "  ct state new ct mark 0 jump balance",
        "  meta mark set ct mark",
        " }",
        " chain input {",
        "  type filter hook input priority filter; policy drop;",
        '  iifname "lo" accept',
    ]
    if guest:
        rules += ['  iifname "rbguest" ip daddr { 255.255.255.255, '
                  + str(guest.address.ip) + ' } udp sport 68 udp dport 67 accept',
                  '  iifname "rbguest" drop']
    if ha:
        rules += [f'  iifname "{lan}" ip saddr {ha.peer} ip daddr {ha.local} ip ttl 255 ip protocol 112 accept',
                  "  ip protocol 112 drop"]
        if ha.sync_leases:
            rules += [f'  iifname "{lan}" ip saddr {ha.peer} ip daddr {ha.local} tcp dport 8001 accept']
    rules += [
        "  ct state established,related accept",
        f'  iifname "{lan}" udp dport {{ 53, 67 }} accept',
        f'  iifname "{lan}" tcp dport 53 accept',
        f'  iifname "{lan}" ip protocol icmp accept',
        f'  iifname "{lan}" meta l4proto ipv6-icmp accept',
    ]
    for wan in cfg.wans:
        if wan.mode == "dhcp":
            rules.append(f'  iifname "{wan.device}" udp sport 67 udp dport 68 accept')
        if wan.pd:
            rules += [f'  iifname "{wan.device}" udp sport 547 udp dport 546 accept',
                      f'  iifname "{wan.device}" meta l4proto ipv6-icmp accept']
    rules += [
        " }",
        " chain forward {",
        "  type filter hook forward priority filter; policy drop;",
        "  ct state invalid drop",
        "  tcp flags & syn == syn tcp option maxseg size > 1452 tcp option maxseg size set 1452",
    ]
    if guest:
        # A guest may never hit the main LAN return rule, even if conntrack
        # recognizes a tuple. Limit both directions to the selected uplinks.
        rules += [f'  iifname "{lan}" ip daddr {guest.address.network} drop',
                  '  iifname "rbguest" ip daddr { 0.0.0.0/8, 10.0.0.0/8, 100.64.0.0/10, '
                  '127.0.0.0/8, 169.254.0.0/16, 172.16.0.0/12, 192.168.0.0/16, '
                  '198.18.0.0/15, 224.0.0.0/4, 240.0.0.0/4 } drop']
        for wan in cfg.wans:
            rules += [f'  iifname "rbguest" oifname "{wan.output}" ip saddr {guest.address.network} '
                      f'ct mark {wan.mark} accept',
                      f'  iifname "{wan.output}" oifname "rbguest" ct state established,related accept']
        rules.append('  iifname "rbguest" drop')
    rules += [
        f'  oifname "{lan}" ct state established,related accept',
    ]
    for wan in cfg.wans:
        pair = f'  iifname "{lan}" oifname "{wan.output}"'
        rules.append(f"{pair} ip saddr {subnet} ct mark {wan.mark} accept")
        if wan.pd:
            rules.append(f"{pair} meta nfproto ipv6 accept")
    rules += [
        " }",
        " chain rb_nat {",
        "  type nat hook postrouting priority srcnat; policy accept;",
    ]
    for wan in cfg.wans:
        rules.append(f'  oifname "{wan.output}" ip saddr {subnet} masquerade')
        if guest:
            rules.append(f'  oifname "{wan.output}" ip saddr {guest.address.network} masquerade')
    return "\n".join(rules + [" }", "}", ""])


def balance(cfg, active):
    # Atomic replacement of this one chain preserves DNS sets and existing conntrack marks.
    choices = [w.mark for w in cfg.wans if w.mark in active for _ in range(w.weight)]
    batch = "flush chain inet routerbox balance\n"
    if choices:
        mapping = ", ".join(f"{i}: {m}" for i, m in enumerate(choices))
        batch += ("add rule inet routerbox balance ct state new ct mark 0 "
                  f"ct mark set numgen random mod {len(choices)} map {{ {mapping} }}\n")
    return batch


def quoted(value):
    require(matches(r"[ -~]{1,127}", value), "Invalid PPP login or password")
    return '"' + value.replace("\\", "\\\\").replace('"', '\\"') + '"'


def pools(cfg):
    net = cfg.address.network
    first, last = net.network_address + 2, net.broadcast_address - 1
    if cfg.extra.ha:
        # Reserve the virtual gateway and both physical addresses. Split the
        # remainder so an unsynchronized standby never reissues an active lease.
        middle = net.network_address + net.num_addresses // 2
        return [(first + 2, middle)] if cfg.extra.ha.node == 1 else [(middle + 1, last)]
    if cfg.extra.radius:
        server = cfg.extra.radius.server
        return [(a, b) for a, b in ((first, server - 1), (server + 1, last)) if a <= b]
    return [(first, last)]


def files(cfg, keys=None, wireless=None):
    out = {"rules.nft": firewall(cfg), **cfg.extra.wireless_files(wireless)}
    if not cfg.address:
        return out
    subnet = cfg.address.network
    if cfg.extra.ha:
        out["keepalived.conf"] = cfg.extra.ha.config(cfg.lan, cfg.address)
    if cfg.extra.guest:
        addr = cfg.extra.guest.address
        net = addr.network
        out["guest.conf"] = "\n".join([
            "port=0", "bind-dynamic", "interface=rbguest", "pid-file=", "leasefile-ro",
            f"dhcp-range={net.network_address + 2},{net.broadcast_address - 1},{net.netmask},1h",
            f"dhcp-option=option:router,{addr.ip}", f"dhcp-option=option:dns-server,{','.join(cfg.dns)}", ""])
    dns = ["no-resolv", "no-hosts", "bind-dynamic", f"interface={cfg.lan}", "domain-needed",
           "pid-file=", "leasefile-ro", "max-cache-ttl=900", "max-ttl=900"]
    if cfg.extra.ha and cfg.extra.ha.sync_leases:
        out["kea-dhcp4.conf"] = cfg.extra.ha.kea(cfg.lan, cfg.address)
    else:
        dns += [f"dhcp-range={a},{b},{subnet.netmask},12h" for a, b in pools(cfg)]
        dns += [f"dhcp-option=option:router,{cfg.address.ip}", f"dhcp-option=option:dns-server,{cfg.address.ip}"]
    dns += [f"server={s}" for s in cfg.dns]
    dns += [f"nftset=/{domain}/4#inet#routerbox#d{i}" for i, (domain, _) in enumerate(cfg.domains)]
    if any(w.pd for w in cfg.wans):
        dns += ["enable-ra", f"dhcp-range=::,constructor:{cfg.lan},ra-only,64,1h"]
    out["dnsmasq.conf"] = "\n".join(dns) + "\n"
    if keys is not None:
        table(keys, [w.name for w in cfg.wans if w.mode == "pppoe"])
    dhcp = ["timeout 0", "noipv4ll", "duid", "option routers,subnet_mask",
            "nooption classless_static_routes,ms_classless_static_routes,static_routes"]
    for w in cfg.wans:
        if w.mode == "pppoe":
            key = keys[w.name] if keys is not None else {"user": "<hidden>", "password": "<hidden>"}
            table(key, ("user", "password"))
            options = ["nodetach", "persist", "maxfail 0", "holdoff 5", "noauth", "hide-password",
                       "noipdefault", "nodefaultroute", "noipv6", "mtu 1492", "mru 1492",
                       "lcp-echo-interval 10", "lcp-echo-failure 3", "plugin pppoe.so", f"nic-{w.device}",
                       f"ifname {w.output}", f'user {quoted(key["user"])}', f'password {quoted(key["password"])}']
            out[w.name + ".ppp"] = "\n".join(options) + "\n"
        else:
            dhcp += [f"interface {w.device}", f"metric {w.mark}"]
            dhcp += ["ipv6rs", "ia_na 1", f"ia_pd 1 {cfg.lan}/0/64"] if w.pd else ["noipv6"]
    if any(w.mode == "dhcp" for w in cfg.wans):
        dhcp += [f"interface {cfg.lan}", "noipv4", "noipv6rs"]
        out["dhcpcd.conf"] = "\n".join(dhcp) + "\n"
    return out


def write_files(folder, generated):
    for name, content in generated.items():
        with os.fdopen(os.open(folder / name, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w") as f:
            f.write(content)


def call(*args, **kwargs):
    return subprocess.run(args, check=True, text=True, **kwargs).stdout


def snapshot(*args):
    return json.loads(call("ip", "-j", *args, stdout=subprocess.PIPE))


def guard(cfg, links, physical):
    by_name = {link["ifname"]: link for link in links}
    for port in cfg.ports:
        link = by_name.get(port)
        require(link and physical(port) and "UP" not in link["flags"]
                and not link.get("master") and not link.get("addr_info")
                and not any(other.get("link") == port for other in links),
                f"Port {port} must be an unused physical Ethernet interface, down with no addresses")


def radios(cfg, links):
    if not cfg.extra.radios:
        return []
    devices = call("iw", "dev", stdout=subprocess.PIPE)
    phys = []
    for radio in cfg.extra.radios:
        name = radio.interface
        link = next((link for link in links if link["ifname"] == name), None)
        require(link and "UP" not in link["flags"] and not link.get("master") and not link.get("addr_info")
                and not any(other.get("link") == name for other in links),
                f"Use an idle Wi-Fi interface, down with no addresses for {name}")
        phy = radio_inventory(devices, name)
        caps = call("iw", "phy", phy, "info", stdout=subprocess.PIPE)
        ap = radio == cfg.extra.wifi
        check_capabilities(caps, radio, "AP" if ap else "mesh point", ap and cfg.extra.guest)
        require(phy not in phys, "AP and mesh require separate radios")
        phys.append(phy)
    return phys


def online(cfg, links, defaults):
    active = {}
    for w in cfg.wans:
        link = next((i for i in links if i["ifname"] == w.output), None)
        if not link or not {"UP", "LOWER_UP"} <= set(link["flags"]):
            continue
        subnets = [IPv4Network((a["local"], a.get("prefixlen", 32)), strict=False) for a in link["addr_info"]
                   if a["family"] == "inet" and a["scope"] == "global"]
        if not subnets or any(net.overlaps(cfg.address.network) or
                              (cfg.extra.guest and net.overlaps(cfg.extra.guest.address.network))
                              for net in subnets):
            continue
        if w.mode == "pppoe":
            active[w.mark] = None
        else:
            for route in defaults:
                if (route.get("dev") == w.output and route.get("dst") == "default"
                        and route.get("gateway") and "linkdown" not in route.get("flags", [])):
                    active[w.mark] = str(IPv4Address(route["gateway"]))
                    break
    return active


def routes(cfg, old, active):
    for w in cfg.wans:
        mark = str(w.mark)
        if w.mark in old and w.mark not in active:
            call("ip", "-4", "route", "flush", "table", mark)
            if w.mode == "pppoe":
                call("ip", "-4", "route", "flush", "table", "main", "proto", mark)
        if w.mark not in active:
            continue
        gateway = active[w.mark]
        if w.mark in old and gateway == old[w.mark]:
            continue
        via = ["via", gateway] if gateway else []
        call("ip", "-4", "route", "replace", "table", mark, "default", *via, "dev", w.output)
        # Locally originated DNS uses the main table. DHCP supplies its own default.
        if w.mode == "pppoe":
            call("ip", "-4", "route", "replace", "default", "dev", w.output, "metric", mark, "proto", mark)
    call("nft", "-f", "-", input=balance(cfg, active))
    print("Active IPv4 uplinks", [w.name for w in cfg.wans if w.mark in active], flush=True)


def dnsmasq(config="dnsmasq.conf"):
    return ["dnsmasq", "--keep-in-foreground", f"--conf-file={WORK}/{config}"]


def setup_wireless(cfg):
    programs = []
    call("ip", "link", "add", "name", cfg.lan, "type", "bridge")
    call("ip", "link", "set", "dev", cfg.ethernet, "master", cfg.lan)
    call("ip", "link", "set", "dev", cfg.lan, "up")
    if cfg.extra.mesh:
        name = cfg.extra.mesh.interface
        call("iw", "dev", name, "set", "type", "mp")
        call("ip", "link", "set", "dev", name, "master", cfg.lan)
        call("ip", "link", "set", "dev", name, "up")
        programs.append(["wpa_supplicant", "-Dnl80211", "-i", name, "-b", cfg.lan,
                         "-c", str(WORK / "mesh.conf")])
    if cfg.extra.wifi:
        # hostapd changes the station to AP mode, then attaches only the main BSS.
        programs.append(["hostapd", str(WORK / "hostapd.conf")])
    return programs


def setup(cfg, generated):
    """Run inside the fresh namespace only. The host has no router firewall or sysctls."""
    call("ip", "link", "set", "lo", "up")
    for port in cfg.ports:
        call("ip", "link", "set", "dev", port, "up")
    for port, tag, dev in cfg.vlans:
        call("ip", "link", "add", "link", port, "name", dev, "type", "vlan", "id", str(tag))
        call("ip", "link", "set", "dev", dev, "up")
    programs = setup_wireless(cfg) if cfg.extra.radios else []
    if not cfg.address:
        return programs
    address = (f"{cfg.extra.ha.local}/{cfg.address.network.prefixlen}"
               if cfg.extra.ha else str(cfg.address))
    call("ip", "-4", "addr", "add", address, "brd", "+", "dev", cfg.lan)
    for w in cfg.wans:
        # A domain pinned to a missing WAN cannot fall through to another gateway.
        for offset, target in enumerate((("lookup", str(w.mark)), ("unreachable",))):
            call("ip", "-4", "rule", "add", "priority", str(2 * w.mark + offset),
                 "fwmark", str(w.mark), *target)
    params = ["net.ipv4.ip_forward=1", "net.ipv6.conf.all.forwarding=1"]
    devices = ["all", "default", *cfg.ports, *(name for _, _, name in cfg.vlans)]
    if cfg.extra.radios:
        devices.append(cfg.lan)
    for dev in devices:
        params += [f"net.ipv4.conf.{dev}.rp_filter=0", f"net.ipv4.conf.{dev}.send_redirects=0",
                   f"net.ipv6.conf.{dev}.accept_ra=0"]
    for w in cfg.wans:
        if w.pd:
            params.append(f"net.ipv6.conf.{w.device}.accept_ra=2")
    call("sysctl", "-q", "-w", *params)

    if not cfg.extra.ha:
        programs.append(dnsmasq())
    elif cfg.extra.ha.sync_leases:
        # Kea checks that the requested physical LAN address already exists.
        call("kea-dhcp4", "-t", str(WORK / "kea-dhcp4.conf"))
        programs.append(["kea-dhcp4", "-c", str(WORK / "kea-dhcp4.conf")])
    if "dhcpcd.conf" in generated:
        devices = [w.device for w in cfg.wans if w.mode == "dhcp"]
        programs.append(["dhcpcd", "-B", "-c", "/bin/true", "-f", str(WORK / "dhcpcd.conf"),
                         *devices, cfg.lan])
    for w in cfg.wans:
        if w.mode == "pppoe":
            programs.append(["pppd", "file", str(WORK / f"{w.name}.ppp")])
    return programs


def start(args):
    # Daemon parse errors can echo lines from private configuration files.
    quiet = args[0] in ("pppd", "hostapd", "wpa_supplicant")
    return subprocess.Popen(args, stdout=subprocess.DEVNULL if quiet else None,
                            stderr=subprocess.DEVNULL if quiet else None)


def stop(proc):
    if proc.poll() is None:
        proc.terminate()
    try:
        proc.wait(timeout=3)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.wait()


def prepare_guest(guest, ap):
    for _ in range(100):
        require(ap.poll() is None, "hostapd exited during setup")
        link = next((d for d in snapshot("link") if d["ifname"] == "rbguest"), None)
        if link:
            require(not link.get("master"), "Guest interface must be isolated")
            call("sysctl", "-q", "-w", "net.ipv6.conf.rbguest.disable_ipv6=1",
                 "net.ipv4.conf.rbguest.arp_ignore=1")
            call("ip", "-4", "addr", "add", str(guest.address), "brd", "+", "dev", "rbguest")
            return
        time.sleep(0.1)
    raise ValueError("Guest BSS did not appear")


def failover(cfg, children, links, active):
    lan = next((link for link in links if link["ifname"] == cfg.lan), {})
    ready = bool(active) and "LOWER_UP" in lan.get("flags", [])
    owner = ready and any(a["local"] == str(cfg.address.ip) for a in lan.get("addr_info", []))
    if "dns" in children and not owner:
        stop(children.pop("dns"))
        print("HA standby", flush=True)
    if "vrrp" in children and not ready:
        stop(children.pop("vrrp"))
    elif ready and "vrrp" not in children:
        children["vrrp"] = start(["keepalived", "-n", "-P", "-f", str(WORK / "keepalived.conf")])
    elif owner and "dns" not in children:
        children["dns"] = start(dnsmasq())
        print("HA gateway active", flush=True)


def supervise(cfg, programs):
    children = {}
    report = Reporter(cfg) if cfg.monitor.files() else None
    try:
        for index, args in enumerate(programs):
            children[index] = start(args)
            if args[0] == "hostapd" and cfg.extra.guest:
                prepare_guest(cfg.extra.guest, children[index])
                children["guest"] = start(dnsmasq("guest.conf"))
        old, indexes, shaped = {}, {}, {}
        while True:
            for proc in children.values():
                require(proc.poll() is None, f"{proc.args[0]} exited")
            if not cfg.address:
                time.sleep(3)
                continue
            links = snapshot("address")
            if cfg.extra.guest:
                guest = next((link for link in links if link["ifname"] == "rbguest"), None)
                require(guest and not guest.get("master") and any(
                    addr["local"] == str(cfg.extra.guest.address.ip) for addr in guest["addr_info"]),
                    "Guest interface lost its address or isolation")
            active = online(cfg, links, snapshot("-4", "route", "show", "default"))
            # A fast PPP reconnect may recreate the same device name between two polls.
            fresh = {link["ifname"]: link["ifindex"] for link in links}
            for profile in cfg.extra.sqm:
                name = profile.output
                if name in fresh and fresh[name] != shaped.get(name):
                    for command in profile.commands(create=name not in shaped):
                        call(*command)
                    shaped[name] = fresh[name]
            for w in cfg.wans:
                if w.mark in active and fresh.get(w.output) != indexes.get(w.output):
                    old.pop(w.mark, None)
            if old != active:
                routes(cfg, old, active)
                old = active
            indexes = fresh
            if cfg.extra.ha:
                failover(cfg, children, links, active)
            if report:
                report.observe(active, "dns" in children if cfg.extra.ha else bool(active))
            time.sleep(1 if cfg.extra.ha else 3)
    finally:
        if report:
            report.stop()
        for proc in reversed(children.values()):
            stop(proc)


def credentials(path):
    require(path is not None, "Missing credentials file")
    with path.open("rb") as source:
        info = os.fstat(source.fileno())
        require(stat.S_ISREG(info.st_mode) and info.st_uid == 0 and not info.st_mode & 0o077,
                "Use a root-owned private credentials file")
        return tomllib.load(source)


def prepare_kea():
    for app in ("kea-dhcp4", "kea-lfc"):
        require(shutil.which(app), f"Missing {app}")
    for part in ("ca", "cert", "key"):
        path = Path(f"/etc/kea/routerbox-{part}.pem")
        info = path.lstat()
        unsafe = 0o077 if part == "key" else 0o022
        require(stat.S_ISREG(info.st_mode) and info.st_uid == 0 and not info.st_mode & unsafe,
                f"Check ownership and permissions on {path}")
    require(os.environ.get("KEA_DHCP_DATA_DIR") == str(KEA_STATE), "Install the current RouterBox OS unit")
    KEA_STATE.mkdir(mode=0o700, exist_ok=True)
    info = KEA_STATE.lstat()
    require(stat.S_ISDIR(info.st_mode) and info.st_uid == 0 and not info.st_mode & 0o077,
            "Expected a private Kea state directory")
    for name in ("/run/kea", "/run/lock/kea"):
        Path(name).mkdir(mode=0o700, parents=True, exist_ok=True)


def run(cfg, secrets, wireless=None):
    require(os.geteuid() == 0 and hasattr(os, "unshare"), "Service requires root and Python 3.12+")
    require(os.environ.get("INVOCATION_ID"), "Start with routerbox-os.service")
    os.umask(0o077)
    keys = credentials(secrets) if any(w.mode == "pppoe" for w in cfg.wans) else {}
    wifi_keys = credentials(wireless) if cfg.extra.radios else {}
    generated = files(cfg, keys, wifi_keys)
    WORK.mkdir(mode=0o700)
    write_files(WORK, generated)

    if cfg.extra.ha and cfg.extra.ha.sync_leases:
        prepare_kea()

    for enabled, program in ((cfg.extra.wifi, "hostapd"), (cfg.extra.mesh, "wpa_supplicant"),
                             (cfg.extra.sqm, "tc"), (cfg.extra.ha, "keepalived")):
        if enabled:
            require(shutil.which(program), f"Missing {program}")

    def physical(port):
        dev = Path("/sys/class/net") / port
        return ((dev / "device").exists() and (dev / "type").read_text().strip() == "1"
                and not (dev / "wireless").exists() and not (dev / "phy80211").exists())

    links = snapshot("address")
    guard(cfg, links, physical)
    phys = radios(cfg, links)
    # The only changes to the initial namespace are moves of dedicated devices.
    with open("/proc/self/ns/net", "rb") as original:
        fd = original.fileno()
        os.unshare(os.CLONE_NEWNET)
        call("nft", "-f", str(WORK / "rules.nft"))
        if cfg.address:
            call("nft", "-c", "-f", "-", input=balance(cfg, {w.mark for w in cfg.wans}))
            call("dnsmasq", "--test", f"--conf-file={WORK}/dnsmasq.conf")
            if cfg.extra.guest:
                call("dnsmasq", "--test", f"--conf-file={WORK}/guest.conf")
        for phy in phys:
            call("nsenter", f"--net=/proc/self/fd/{fd}", "iw", "phy", phy, "set",
                 "netns", str(os.getpid()), pass_fds=(fd,))
        for port in cfg.ports:
            call("nsenter", f"--net=/proc/self/fd/{fd}", "ip", "link", "set", "dev", port,
                 "netns", str(os.getpid()), pass_fds=(fd,))
    try:
        supervise(cfg, setup(cfg, generated))
    finally:
        if cfg.extra.guest:
            # A crashed hostapd may leave its virtual interface on the radio.
            try:
                if any(link["ifname"] == "rbguest" for link in snapshot("link")):
                    call("iw", "dev", "rbguest", "del")
            except (OSError, subprocess.CalledProcessError, ValueError):
                print("Check guest interface after stop", file=sys.stderr)
        for radio in cfg.extra.radios:
            for cmd in (["ip", "link", "set", "dev", radio.interface, "down"],
                        ["ip", "link", "set", "dev", radio.interface, "nomaster"],
                        ["iw", "dev", radio.interface, "set", "type", "managed"]):
                try:
                    call(*cmd)
                except (OSError, subprocess.CalledProcessError):
                    print(f"Check {radio.interface} after stop", file=sys.stderr)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("check", "preview", "export-monitor", "run"))
    parser.add_argument("config", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--credentials", type=Path)
    parser.add_argument("--wireless-credentials", type=Path)
    parser.add_argument("--move-ports", action="store_true")
    args = parser.parse_args(argv)
    with args.config.open("rb") as source:
        cfg = parse(tomllib.load(source))
    require(bool(args.output) == (args.action == "export-monitor"), "Use --output only with export-monitor")
    if args.action == "export-monitor":
        require(cfg.monitor.files(), "No monitoring enabled")
        args.output.mkdir(mode=0o700)
        write_files(args.output, cfg.monitor.files())
        return
    if args.action == "run":
        require(args.move_ports, "Missing --move-ports")
        signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
        run(cfg, args.credentials, args.wireless_credentials)
        return
    print("Dedicated ports", ", ".join(cfg.ports))
    print("VLANs", cfg.vlans)
    print("LAN", cfg.lan, cfg.address or "mesh leaf")
    if cfg.extra.radios:
        print("Dedicated radios", [(r.interface, r.name, r.channel) for r in cfg.extra.radios])
        print("Required wireless keys", cfg.extra.credentials)
    if cfg.extra.ha:
        print("HA", cfg.extra.ha)
    if cfg.extra.sqm:
        print("SQM", cfg.extra.sqm)
    if cfg.monitor.files():
        print("Management host", ", ".join(cfg.monitor.files()))
    print("WANs", [(w.name, w.output, w.mark) for w in cfg.wans])
    if args.action == "preview":
        for name, content in {**files(cfg), **cfg.monitor.files()}.items():
            print(f"\n--- {name} ---\n{content}")
        if cfg.wans:
            print("--- balance when all WANs are up ---")
            print(balance(cfg, {w.mark for w in cfg.wans}))
        for profile in cfg.extra.sqm:
            print(f"--- SQM {profile.output} ---")
            for command in profile.commands():
                print(" ".join(command))


if __name__ == "__main__":
    try:
        main()
    except (tomllib.TOMLDecodeError, UnicodeError):
        sys.exit("Invalid TOML or encoding")
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
