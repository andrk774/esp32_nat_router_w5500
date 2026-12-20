"""Optional RouterBox OS radio, shaping and gateway failover settings."""
from dataclasses import dataclass
from ipaddress import IPv4Address, IPv4Interface, IPv4Network
import json
import re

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


def valid_port(port):
    return matches("[A-Za-z][A-Za-z0-9_-]{0,14}", port) and not matches(
        "lo|rb[vp][0-9]+|rblan|all|default", port)


def subnet(value):
    require(isinstance(value, str), "Invalid LAN address")
    address = IPv4Interface(value)
    net = address.network
    require(net.prefixlen in range(16, 30) and address.ip == net.network_address + 1
            and any(net.subnet_of(block) for block in PRIVATE), "Use the first host of an RFC1918 /16–/29")
    return address


def network_name(value):
    require(isinstance(value, str) and value.isprintable() and value.strip()
            and len(value.encode()) <= 32, "SSID or mesh ID needs 1–32 printable UTF-8 bytes")
    return value


@dataclass(frozen=True)
class Radio:
    interface: str
    name: str
    channel: int

    @property
    def frequency(self):
        return (2407 if self.channel <= 13 else 5000) + self.channel * 5


@dataclass(frozen=True)
class Guest:
    name: str
    address: IPv4Interface


@dataclass(frozen=True)
class Radius:
    nas: IPv4Address
    server: IPv4Address
    port: int


@dataclass(frozen=True)
class Shaper:
    output: str
    ifb: str
    upload: int
    download: int

    def commands(self, create=True):
        # A PPP reconnect creates a new output device but the IFB survives.
        if create:
            yield ["ip", "link", "add", self.ifb, "type", "ifb"]
            yield ["ip", "link", "set", "dev", self.ifb, "up"]
            yield ["tc", "qdisc", "replace", "dev", self.ifb, "root", "cake", "bandwidth",
                   f"{self.download}kbit", "besteffort", "dual-dsthost", "nat", "ingress"]
        yield ["tc", "qdisc", "replace", "dev", self.output, "root", "cake", "bandwidth",
               f"{self.upload}kbit", "besteffort", "dual-srchost", "nat"]
        yield ["tc", "qdisc", "add", "dev", self.output, "handle", "ffff:", "ingress"]
        yield ["tc", "filter", "add", "dev", self.output, "parent", "ffff:", "protocol", "all",
               "matchall", "action", "mirred", "egress", "redirect", "dev", self.ifb]


@dataclass(frozen=True)
class Failover:
    node: int
    vrid: int
    local: IPv4Address
    peer: IPv4Address
    sync_leases: bool = False

    def kea(self, lan, vip):
        # Kea runs on both physical addresses independently of VIP ownership.
        net = vip.network
        peers = [{"name": f"rb{i}", "role": role, "auto-failover": True,
                  "url": f"https://{vip.ip + i}:8001/"}
                 for i, role in enumerate(("primary", "standby"), 1)]
        pair = {
            "this-server-name": f"rb{self.node}", "mode": "hot-standby", "peers": peers,
            "send-lease-updates": True, "sync-leases": True,
            "heartbeat-delay": 10000, "max-response-delay": 60000, "max-ack-delay": 10000,
            "max-unacked-clients": 1, "restrict-commands": True, "require-client-certs": True,
            "trust-anchor": "/etc/kea/routerbox-ca.pem", "cert-file": "/etc/kea/routerbox-cert.pem",
            "key-file": "/etc/kea/routerbox-key.pem",
            "multi-threading": {"enable-multi-threading": True, "http-dedicated-listener": True},
        }
        dhcp = {
            "interfaces-config": {"interfaces": [f"{lan}/{self.local}"], "service-sockets-require-all": True},
            "multi-threading": {"enable-multi-threading": True, "thread-pool-size": 2, "packet-queue-size": 64},
            "lease-database": {"type": "memfile", "name": "kea-leases4.csv", "persist": True},
            "hooks-libraries": [{"library": "libdhcp_lease_cmds.so"},
                                {"library": "libdhcp_ha.so", "parameters": {"high-availability": [pair]}}],
            "valid-lifetime": 43200,
            "subnet4": [{
                "id": 1, "subnet": str(net),
                "pools": [{"pool": f"{vip.ip + 3} - {net.broadcast_address - 1}", "client-class": "HA_rb1"}],
                "option-data": [{"name": name, "data": str(vip.ip)} for name in ("routers", "domain-name-servers")],
            }],
        }
        return json.dumps({"Dhcp4": dhcp}, indent=2) + "\n"

    def config(self, lan, vip):
        return f"""vrrp_instance ROUTERBOX {{
    state BACKUP
    interface {lan}
    virtual_router_id {self.vrid}
    priority {150 if self.node == 1 else 100}
    advert_int 1
    version 3
    check_unicast_src
    unicast_src_ip {self.local}
    unicast_peer {{
        {self.peer} min_ttl 255 max_ttl 255
    }}
    virtual_ipaddress {{
        {vip} dev {lan}
    }}
}}
"""


@dataclass(frozen=True)
class Options:
    wifi: Radio | None
    guest: Guest | None
    radius: Radius | None
    mesh: Radio | None
    sqm: tuple
    ha: Failover | None

    @property
    def radios(self):
        return [radio for radio in (self.wifi, self.mesh) if radio]

    @property
    def credentials(self):
        names = ["radius" if self.radius else "main"] if self.wifi else []
        if self.guest:
            names.append("guest")
        if self.mesh:
            names.append("mesh")
        return names

    def wireless_files(self, keys):
        names = self.credentials
        if keys is None:
            keys = dict.fromkeys(names, "<hidden>")
        else:
            table(keys, names)
            for name, secret in keys.items():
                low = 16 if name == "radius" else 12
                require(matches(r"[a-zA-Z0-9._~!@$%+=:/-]+", secret) and low <= len(secret) <= 63,
                        f"Use {low}–63 supported ASCII characters for wireless key {name}")
            require(len(set(keys.values())) == len(names), "Use distinct wireless keys")
        out = {}
        if self.wifi:
            ap = self.wifi
            lines = [f"interface={ap.interface}", "driver=nl80211", "bridge=rbbr",
                     f"hw_mode={'g' if ap.channel <= 13 else 'a'}", f"channel={ap.channel}",
                     "logger_syslog=0", "logger_stdout=0"]

            def bss(name):
                lines.extend([f"ssid2={name.encode().hex()}", "utf8_ssid=1",
                              "auth_algs=1", "wpa=2", "rsn_pairwise=CCMP"])

            bss(ap.name)
            if self.radius:
                lines.extend(["ieee8021x=1", "wpa_key_mgmt=WPA-EAP",
                              f"own_ip_addr={self.radius.nas}",
                              f"auth_server_addr={self.radius.server}",
                              f"auth_server_port={self.radius.port}",
                              f"auth_server_shared_secret={keys['radius']}"])
            else:
                lines.extend(["wpa_key_mgmt=WPA-PSK", f"wpa_passphrase={keys['main']}"])
            if self.guest:
                lines.extend(["bss=rbguest", "ap_isolate=1"])
                bss(self.guest.name)
                lines.extend(["wpa_key_mgmt=WPA-PSK", f"wpa_passphrase={keys['guest']}"])
            out["hostapd.conf"] = "\n".join(lines) + "\n"
        if self.mesh:
            out["mesh.conf"] = f"""user_mpm=1
network={{
    ssid={self.mesh.name.encode().hex()}
    mode=5
    frequency={self.mesh.frequency}
    key_mgmt=SAE
    ieee80211w=2
    sae_password="{keys['mesh']}"
}}
"""
        return out


def options(data, ports, address, dns, wans):
    available = set(ports)

    def radio(section, key):
        if section not in data:
            return None
        spec = data[section]
        table(spec, ("interface", key, "channel"), ("role",) if section == "mesh" else ())
        port, channel = spec["interface"], spec["channel"]
        require(valid_port(port) and port not in available, "Use dedicated Wi-Fi interfaces")
        require(number(channel, 1, 13) or (type(channel) is int and channel in (36, 40, 44, 48)),
                "Use channels 1–13 or 36/40/44/48")
        available.add(port)
        return Radio(port, network_name(spec[key]), channel)

    wifi = radio("wifi", "ssid")
    mesh = radio("mesh", "id")
    if mesh:
        require(data["mesh"].get("role", "portal") in ("portal", "leaf"), "Unknown mesh role")
    if wifi or mesh:
        require(not available.intersection(("rbbr", "rbguest")), "Reserved wireless interface name")
    guest = radius = ha = None
    if "guest" in data:
        spec = data["guest"]
        require(wifi and address, "Guest network requires an AP on a router")
        table(spec, ("ssid", "address"))
        guest = Guest(network_name(spec["ssid"]), subnet(spec["address"]))
        require(guest.name != wifi.name and not guest.address.network.overlaps(address.network),
                "Use distinct SSIDs and non-overlapping LAN and guest subnets")
        require(all(IPv4Address(s).is_global for s in dns), "Guest clients require public upstream DNS")
    if "radius" in data:
        spec = data["radius"]
        require(wifi and address, "RADIUS requires an AP on a router")
        table(spec, ("server",), ("port",))
        require(isinstance(spec["server"], str), "Invalid RADIUS server")
        radius = Radius(address.ip, IPv4Address(spec["server"]), spec.get("port", 1812))
        require(number(radius.port, 1, 65535) and radius.server in address.network
                and address.ip < radius.server < address.network.broadcast_address,
                "Use a dedicated RADIUS host on the trusted LAN and a valid UDP port")
    if "ha" in data:
        spec = data["ha"]
        table(spec, ("node", "vrid"), ("sync_leases",))
        node = spec["node"]
        sync = spec.get("sync_leases", False)
        require(type(sync) is bool, "Expected a boolean for sync_leases")
        require(number(node, 1, 2) and number(spec["vrid"], 1, 255), "Expected HA node 1–2 and VRID 1–255")
        require(not (wifi or mesh or any(w.pd for w in wans)), "HA requires a wired IPv4 router")
        ha = Failover(node, spec["vrid"], address.ip + node, address.ip + (3 - node), sync)
    sqm = []
    entries = data.get("sqm", [])
    require(isinstance(entries, list) and len(entries) <= len(wans), "Use one SQM profile per WAN")
    for spec in entries:
        table(spec, ("wan", "upload_kbit", "download_kbit"))
        w = next((w for w in wans if w.name == spec["wan"]), None)
        rates = spec["upload_kbit"], spec["download_kbit"]
        require(w and all(s.output != w.output for s in sqm) and all(number(n, 64, 10000000) for n in rates),
                "Use distinct existing WANs and rates of 64–10000000 kbit/s")
        require(w.output not in ports or sum(entry["port"] == w.output
                for entry in [data["lan"], *data["wan"]]) == 1,
                "Apply SQM to a VLAN or PPP interface on a shared trunk")
        device = f"rbifb{w.mark - 101}"
        require(device not in available, "Reserved IFB name")
        sqm.append(Shaper(w.output, device, *rates))
    return Options(wifi, guest, radius, mesh, tuple(sqm), ha)


def radio_inventory(devices, name):
    """Moving a wiphy moves EVERY interface. Require one idle station and no P2P siblings."""
    entries = re.split(r"(?m)^phy#(\d+)[^\n]*\n", devices)
    for phy, group in zip(entries[1::2], entries[2::2]):
        interfaces = re.findall(r"(?m)^\s*Interface\s+(\S+)", group)
        if name in interfaces:
            require(len(interfaces) == 1 and "Unnamed/non-netdev" not in group
                    and re.findall(r"(?m)^\s*type\s+(\S+)", group) == ["managed"],
                    f"Use a dedicated managed radio for {name}")
            return "phy" + phy
    raise ValueError(f"No dedicated radio for {name}")


def check_capabilities(caps, radio, mode, dual):
    require(re.search(rf"(?m)^\s*\* {mode}\s*$", caps), f"{radio.interface} lacks {mode} mode")
    channel = re.search(rf"(?m)^\s*\* {radio.frequency} MHz \[{radio.channel}\](.*)$", caps)
    require(channel and not re.search("disabled|no IR|radar|passive", channel[1], re.I),
            f"Channel unavailable for {radio.interface}")
    if dual:
        # A combination may span several lines, with a joint limit for AP and mesh.
        for combination in re.split(r"(?m)^\s*\*\s+#", caps)[1:]:
            limits = re.findall(r"\{([^}]*)\}\s*<=\s*(\d+)", combination)
            total = re.search(r"total\s*<=\s*(\d+)", combination)
            if total and int(total[1]) >= 2 and any(
                    "AP" in [item.strip() for item in modes.split(",")] and int(count) >= 2
                    for modes, count in limits):
                return
        raise ValueError("The adapter must advertise two AP interfaces")
