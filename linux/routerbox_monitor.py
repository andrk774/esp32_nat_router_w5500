"""Generate host agent configurations and publish numeric RouterBox OS health."""
from dataclasses import dataclass
from ipaddress import IPv4Address
import os
from pathlib import Path
import sys
import tempfile
import time

if sys.flags.isolated:
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from routerbox_features import PRIVATE, matches, number, require, table

STATUS = Path("/run/routerbox-status/status")
METRICS = ("running", "active", "total", "gateway", "uptime", "mask")
STOPPED = dict.fromkeys(METRICS, 0)
# NET-SNMP-EXTEND-MIB::nsExtendOutput1Line."routerbox"
OID = ".1.3.6.1.4.1.8072.1.3.2.3.1.1.9.114.111.117.116.101.114.98.111.120"
COMMAND = "/usr/bin/python3 -I -B /opt/routerbox-os/routerbox_monitor.py"


def management(address):
    require(isinstance(address, str), "Expected management IPv4 address")
    ip = IPv4Address(address)
    require(any(ip in net for net in PRIVATE), "Use a private IPv4 management network")
    return ip


def identifier(value):
    require(matches("[A-Za-z][A-Za-z0-9_-]{0,31}", value), "Invalid monitoring identifier")
    return value


def server(value):
    require(matches(r"(?:[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?\.)+[a-zA-Z]{2,63}", value)
            and len(value) <= 253, "Expected a server DNS name")
    return value


@dataclass(frozen=True)
class Monitoring:
    snmp: str = ""
    syslog: str = ""
    zabbix: str = ""

    def files(self):
        return {name: config for name, config in (
            ("snmpd.conf", self.snmp), ("routerbox-syslog.conf", self.syslog),
            ("zabbix_agent2.conf", self.zabbix)) if config}


def monitoring(data, lan, guest):
    snmp = syslog = zabbix = ""
    if "snmp" in data:
        spec = data["snmp"]
        table(spec, ("address", "user"))
        ip = management(spec["address"])
        require(ip not in lan and not (guest and ip in guest.address.network),
                "Use a separate host management network")
        snmp = f"""agentaddress udp:{ip}:161
view rbStatus included {OID}
rouser {identifier(spec['user'])} priv -V rbStatus
extend routerbox {COMMAND} snmp
"""
    if "syslog" in data:
        spec = data["syslog"]
        table(spec, ("collector",), ("port",))
        name = server(spec["collector"])
        port = spec.get("port", 6514)
        require(number(port, 1, 65535), "Invalid Syslog port")
        # Forward only the numeric events emitted below, never arbitrary daemon messages.
        syslog = f"""if ($inputname == "imuxsock" and $programname == "routerbox-os" and
    re_match($msg, '^[[:space:]]*routerbox running=[01] active=[0-4] total=[0-4] gateway=[01] mask=[0-9]+$')) then {{
  action(type="omfwd" target="{name}" port="{port}" protocol="tcp"
    template="RSYSLOG_SyslogProtocol23Format" TCP_Framing="octet-counted"
    StreamDriver="gtls" StreamDriverMode="1" StreamDriverAuthMode="x509/name"
    StreamDriverPermittedPeers="{name}"
    StreamDriver.CAFile="/etc/rsyslog.d/routerbox-ca.pem"
    StreamDriver.CertFile="/etc/rsyslog.d/routerbox-cert.pem"
    StreamDriver.KeyFile="/etc/rsyslog.d/routerbox-key.pem"
    queue.type="LinkedList" queue.size="1024" action.resumeRetryCount="-1")
}}
"""
    if "zabbix" in data:
        spec = data["zabbix"]
        table(spec, ("server", "host"))
        host = identifier(spec["host"])
        zabbix = f"""LogType=console
ServerActive={server(spec["server"])}:10051
Hostname={host}
TLSConnect=psk
TLSPSKIdentity=routerbox-{host}
TLSPSKFile=/etc/zabbix/routerbox.psk
AllowKey=routerbox.*
DenyKey=*
""" + "".join(f"UserParameter=routerbox.{key},{COMMAND} {key}\n" for key in METRICS)
    return Monitoring(snmp, syslog, zabbix)


def decode(line):
    require(matches(r"[01] [0-4] [0-4] [01] [0-9]{1,10} [0-9]{1,2}", line), "Invalid router status")
    state = dict(zip(METRICS, map(int, line.split())))
    require(state["running"] <= state["total"] and state["active"] <= state["total"]
            and state["mask"] < (1 << state["total"])
            and state["mask"].bit_count() == state["active"], "Inconsistent WAN status")
    return state


def publish(state):
    # Only these numeric fields cross the private namespace boundary. Replace atomically.
    with tempfile.NamedTemporaryFile(dir=STATUS.parent, mode="w", delete=False) as out:
        try:
            out.write(" ".join(str(state[name]) for name in METRICS))
            out.flush()
            os.fchmod(out.fileno(), 0o644)
            os.replace(out.name, STATUS)
        finally:
            Path(out.name).unlink(missing_ok=True)


def read_status():
    try:
        with STATUS.open() as source:
            age = time.time() - os.fstat(source.fileno()).st_mtime
            if 0 <= age <= 15:
                return decode(source.read(64))
    except (OSError, ValueError):
        pass
    return STOPPED


class Reporter:
    def __init__(self, cfg):
        self.cfg = cfg
        self.started = time.monotonic()
        self.last = None
        self.failed = False

    def observe(self, active, gateway, running=True):
        mask = sum(1 << i for i, wan in enumerate(self.cfg.wans) if wan.mark in active)
        event = dict(running=int(running), active=len(active), total=len(self.cfg.wans),
                     gateway=int(gateway), mask=mask)
        if self.cfg.monitor.syslog and self.last != event:
            print("routerbox", *(f"{k}={v}" for k, v in event.items()), flush=True)
        self.last = event
        if self.cfg.monitor.snmp or self.cfg.monitor.zabbix:
            try:
                publish(dict(event, uptime=int(time.monotonic() - self.started) if running else 0))
                self.failed = False
            except OSError:
                if not self.failed:
                    print("Cannot publish RouterBox status", file=sys.stderr)
                self.failed = True

    def stop(self):
        self.observe({}, False, False)


if __name__ == "__main__":
    if len(sys.argv) != 2 or sys.argv[1] not in (*METRICS, "snmp"):
        sys.exit("Expected snmp or a RouterBox metric")
    status = read_status()
    if sys.argv[1] == "snmp":
        print(*(status[key] for key in METRICS))
    else:
        print(status[sys.argv[1]])
