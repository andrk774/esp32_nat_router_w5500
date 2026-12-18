#!/usr/bin/env python3
"""RouterBox OS for a dedicated Debian host. Only 'run' moves ports."""
import argparse
from dataclasses import dataclass
from ipaddress import IPv4Address, IPv4Interface, IPv4Network
import json
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import time
import tomllib

WORK = Path("/run/routerbox-os")
PRIVATE = [IPv4Network(x) for x in ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16")]


def require(ok, error):
    if not ok:
        raise ValueError(error)


def number(n, low, high):
    return type(n) is int and low <= n <= high


def table(data, mandatory, optional=()):
    require(isinstance(data, dict) and set(mandatory) <= data.keys()
            and data.keys() <= set(mandatory) | set(optional), "Missing or unknown configuration fields")


def matches(pattern, value):
    return isinstance(value, str) and re.fullmatch(pattern, value)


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
    address: IPv4Interface
    dns: tuple
    wans: tuple
    domains: tuple


def parse(data):
    table(data, ("lan", "wan"), ("route",))
    lan = data["lan"]
    table(lan, ("port", "address", "dns"), ("vlan",))
    require(isinstance(data["wan"], list) and 1 <= len(data["wan"]) <= 4, "Expected 1–4 WANs")
    ports, vlans, connections = [], [], set()

    def device(entry, index):
        port = entry["port"]
        require(matches("[A-Za-z][A-Za-z0-9_-]{0,14}", port)
                and not matches("lo|rb[vp][0-9]+|rblan|all|default", port), "Invalid port")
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
    require(isinstance(lan["address"], str), "Invalid LAN address")
    address = IPv4Interface(lan["address"])
    net = address.network
    require(net.prefixlen in range(16, 30) and address.ip == net.network_address + 1
            and any(net.subnet_of(block) for block in PRIVATE), "Use the first host of an RFC1918 /16–/29")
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
    return Config(tuple(ports), tuple(vlans), local, address, tuple(lan["dns"]),
                  tuple(wans.values()), tuple(domains.items()))


def firewall(cfg):
    lan, subnet = cfg.lan, cfg.address.network
    rules = ["table inet routerbox {"]
    for i, _ in enumerate(cfg.domains):
        rules.append(f" set d{i} {{ type ipv4_addr; flags timeout; timeout 1h; size 8192; }}")
    rules += [
        " chain balance { }",
        " chain classify {",
        "  type filter hook prerouting priority mangle; policy accept;",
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


def files(cfg, keys=None):
    out = {"rules.nft": firewall(cfg)}
    subnet = cfg.address.network
    dns = ["no-resolv", "no-hosts", "bind-dynamic", f"interface={cfg.lan}", "domain-needed",
           "pid-file=", "leasefile-ro", "max-cache-ttl=900", "max-ttl=900",
           f"dhcp-range={subnet.network_address + 2},{subnet.broadcast_address - 1},{subnet.netmask},12h",
           f"dhcp-option=option:router,{cfg.address.ip}", f"dhcp-option=option:dns-server,{cfg.address.ip}"]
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


def online(cfg, links, defaults):
    active = {}
    for w in cfg.wans:
        link = next((i for i in links if i["ifname"] == w.output), None)
        if not link or not {"UP", "LOWER_UP"} <= set(link["flags"]):
            continue
        subnets = [IPv4Network((a["local"], a.get("prefixlen", 32)), strict=False) for a in link["addr_info"]
                   if a["family"] == "inet" and a["scope"] == "global"]
        if not subnets or any(net.overlaps(cfg.address.network) for net in subnets):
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


def setup(cfg, generated):
    """Run inside the fresh namespace only. The host has no router firewall or sysctls."""
    call("ip", "link", "set", "lo", "up")
    for port in cfg.ports:
        call("ip", "link", "set", "dev", port, "up")
    for port, tag, dev in cfg.vlans:
        call("ip", "link", "add", "link", port, "name", dev, "type", "vlan", "id", str(tag))
        call("ip", "link", "set", "dev", dev, "up")
    call("ip", "-4", "addr", "add", str(cfg.address), "brd", "+", "dev", cfg.lan)
    for w in cfg.wans:
        # A domain pinned to a missing WAN cannot fall through to another gateway.
        for offset, target in enumerate((("lookup", str(w.mark)), ("unreachable",))):
            call("ip", "-4", "rule", "add", "priority", str(2 * w.mark + offset),
                 "fwmark", str(w.mark), *target)
    params = ["net.ipv4.ip_forward=1", "net.ipv6.conf.all.forwarding=1"]
    for dev in ["all", "default", *cfg.ports, *(name for _, _, name in cfg.vlans)]:
        params += [f"net.ipv4.conf.{dev}.rp_filter=0", f"net.ipv4.conf.{dev}.send_redirects=0",
                   f"net.ipv6.conf.{dev}.accept_ra=0"]
    for w in cfg.wans:
        if w.pd:
            params.append(f"net.ipv6.conf.{w.device}.accept_ra=2")
    call("sysctl", "-q", "-w", *params)

    programs = [["dnsmasq", "--keep-in-foreground", f"--conf-file={WORK}/dnsmasq.conf"]]
    if "dhcpcd.conf" in generated:
        devices = [w.device for w in cfg.wans if w.mode == "dhcp"]
        programs.append(["dhcpcd", "-B", "-c", "/bin/true", "-f", str(WORK / "dhcpcd.conf"),
                         *devices, cfg.lan])
    for w in cfg.wans:
        if w.mode == "pppoe":
            programs.append(["pppd", "file", str(WORK / f"{w.name}.ppp")])
    return programs


def supervise(cfg, programs):
    children = []
    try:
        for args in programs:
            # pppd option errors may echo lines from its private options file.
            quiet = args[0] == "pppd"
            children.append(subprocess.Popen(args, stdout=subprocess.DEVNULL if quiet else None,
                                              stderr=subprocess.DEVNULL if quiet else None))
        old, indexes = {}, {}
        while True:
            for proc in children:
                require(proc.poll() is None, f"{proc.args[0]} exited")
            links = snapshot("-4", "address")
            active = online(cfg, links, snapshot("-4", "route", "show", "default"))
            # A fast PPP reconnect may recreate the same device name between two polls.
            fresh = {link["ifname"]: link["ifindex"] for link in links}
            for w in cfg.wans:
                if w.mark in active and fresh.get(w.output) != indexes.get(w.output):
                    old.pop(w.mark, None)
            if old != active:
                routes(cfg, old, active)
                old = active
            indexes = fresh
            time.sleep(3)
    finally:
        for proc in children:
            if proc.poll() is None:
                proc.terminate()
        for proc in children:
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()


def run(cfg, secrets):
    require(os.geteuid() == 0 and hasattr(os, "unshare"), "Service requires root and Python 3.12+")
    require(os.environ.get("INVOCATION_ID"), "Start with routerbox-os.service")
    os.umask(0o077)
    keys = {}
    if any(w.mode == "pppoe" for w in cfg.wans):
        require(secrets is not None, "Missing PPP credentials file")
        with secrets.open("rb") as source:
            info = os.fstat(source.fileno())
            require(stat.S_ISREG(info.st_mode) and info.st_uid == 0 and not info.st_mode & 0o077,
                    "Use a root-owned private PPP credentials file")
            keys = tomllib.load(source)
    generated = files(cfg, keys)
    WORK.mkdir(mode=0o700)
    write_files(WORK, generated)

    def physical(port):
        dev = Path("/sys/class/net") / port
        return ((dev / "device").exists() and (dev / "type").read_text().strip() == "1"
                and not (dev / "wireless").exists() and not (dev / "phy80211").exists())

    guard(cfg, snapshot("address"), physical)
    # The sole command run in the original namespace after unshare is the move
    # of each explicitly listed port. On last process exit physical ports return.
    with open("/proc/self/ns/net", "rb") as original:
        fd = original.fileno()
        os.unshare(os.CLONE_NEWNET)
        call("nft", "-f", str(WORK / "rules.nft"))
        call("nft", "-c", "-f", "-", input=balance(cfg, {w.mark for w in cfg.wans}))
        call("dnsmasq", "--test", f"--conf-file={WORK}/dnsmasq.conf")
        for port in cfg.ports:
            call("nsenter", f"--net=/proc/self/fd/{fd}", "ip", "link", "set", "dev", port,
                 "netns", str(os.getpid()), pass_fds=(fd,))
    supervise(cfg, setup(cfg, generated))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("check", "preview", "run"))
    parser.add_argument("config", type=Path)
    parser.add_argument("--credentials", type=Path)
    parser.add_argument("--move-ports", action="store_true")
    args = parser.parse_args(argv)
    with args.config.open("rb") as source:
        cfg = parse(tomllib.load(source))
    if args.action == "run":
        require(args.move_ports, "Missing --move-ports")
        run(cfg, args.credentials)
        return
    print("Dedicated ports", ", ".join(cfg.ports))
    print("VLANs", cfg.vlans)
    print("LAN", cfg.lan, cfg.address)
    print("WANs", [(w.name, w.output, w.mark) for w in cfg.wans])
    if args.action == "preview":
        for name, content in files(cfg).items():
            print(f"\n--- {name} ---\n{content}")
        print("--- balance when all WANs are up ---")
        print(balance(cfg, {w.mark for w in cfg.wans}))


if __name__ == "__main__":
    try:
        main()
    except (tomllib.TOMLDecodeError, UnicodeError):
        sys.exit("Invalid TOML or encoding")
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
