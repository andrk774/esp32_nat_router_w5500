"""RouterBox lab runner. Default is a virtual clock, with no network or GPIO access."""

import argparse
import contextlib
import ipaddress
import json
import os
import ssl
import statistics
import sys
import time
from pathlib import Path

TARGET = "3.1.0-rc1"
UPGRADES = {"upgrade29": "2.9.0-rc1", "upgrade30": "3.0.0-rc1"}
CASES = ("soak", "power", "failover", *UPGRADES)
GOOD = ("valid", "confirmed")
MOBILE = ("ppp", "rndis", "ecm")


class Failure(Exception):
    pass


def check(ok, message):
    if not ok:
        raise Failure(message)


class Simulation:
    """No real time, files, credential reads, external requests or hardware."""
    def __init__(self, version=TARGET):
        self.version = version
        self.now, self.boot = 0, -600
        self.cut = None
        self.releases = self.installs = 0
        self.warming = self.switch_at = 0

    def sleep(self, seconds):
        self.now += seconds

    def state(self):
        if self.cut == "power" or self.now < self.warming:
            raise OSError("Simulated power outage")
        backup = bool(self.cut) or self.now < self.switch_at
        return dict(version=self.version, uptime=self.now-self.boot, ota="confirmed", internet=True,
                    mode="ppp" if backup else "eth", backup="ppp", heapFree=86000-(self.now//60%20)*57,
                    fleet=True, policy="signed", busy=False, stage="idle", crashes=0)

    @contextlib.contextmanager
    def interrupt(self, kind):
        self.cut = kind
        try:
            yield
        finally:
            self.cut = None
            self.releases += 1
            if kind == "power":
                self.boot = self.now
                self.warming = self.now + 15
            else:
                self.switch_at = self.now + 180

    def install(self):
        self.installs += 1
        self.boot = self.now
        self.warming = self.now+80
        self.version = TARGET


class Hardware:
    @property
    def now(self):
        return int(time.monotonic())

    sleep = staticmethod(time.sleep)

    def __init__(self, address, ca, pin):
        sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "companion"))
        import router
        self.request = router.request
        self.url = "https://" + str(address)
        self.token = router.secret("ROUTERBOX_BENCH_TOKEN")
        self.tls = ssl.create_default_context(cafile=ca)
        self.pin = pin

    def api(self, path, data=None):
        return self.request(self.url+path, data, tls=self.tls, token=self.token, timeout=12)

    def state(self):
        state = self.api("/router/status")
        extra = self.api("/router/extra")
        update = extra["update"]
        health = extra["health"]
        return dict(version=state["version"], uptime=state["uptime"], ota=state["ota"],
                    internet=state.get("internet"), mode=state["mode"], backup=state["settings"]["backup"],
                    heapFree=health["heapFree"], crashes=health["crashes"], busy=update["busy"],
                    policy=update.get("policy"), fleet=update.get("fleet"), stage=update["stage"])

    @contextlib.contextmanager
    def interrupt(self, kind):
        # The only driven output is the explicitly supplied test-fixture GPIO.
        # Wire an isolated normally closed low-voltage relay with fail-open drive.
        from gpiozero import OutputDevice
        with OutputDevice(self.pin, active_high=True, initial_value=False) as relay:
            try:
                relay.on()
                yield
            finally:
                relay.off()

    def install(self):
        # Deliberately one attempt. An indeterminate POST must never be replayed.
        result = self.api("/router/extra", dict(module="update", op="install",
                                                tag="v"+TARGET, allowUnsigned=False))
        check(result.get("ok") is True, "OTA request rejected")


def live(case, address, ca, pin, confirm):
    check(confirm == case, "Select a lab case explicitly with --confirm CASE")
    ip = ipaddress.IPv4Address(address)
    check(any(ip in subnet for subnet in map(ipaddress.ip_network,
          ("10.0.0.0/8","172.16.0.0/12","192.168.0.0/16"))) and ca and Path(ca).is_file(),
          "Use the private IPv4 and TLS CA of the test router")
    if case in ("power", "failover"):
        check(pin in range(2,28), "Select a dedicated GPIO BCM pin")
    return Hardware(ip, ca, pin)


def wait(lab, condition, timeout, *, latest_boot=None):
    deadline = lab.now + timeout
    while lab.now <= deadline:
        lab.sleep(5)
        queried = lab.now
        try:
            state = lab.state()
        except (ssl.SSLError, PermissionError):
            raise
        except (OSError, ConnectionError):
            continue
        check(state["ota"] not in ("rolled back","rolling back","rolled_back") and
              not state["stage"].lower().endswith("error"), "Rollback or update error")
        # Compare the request start with the previous response time. Do not
        # count time spent awaiting this response against the reported uptime.
        if latest_boot is not None:
            check(state["uptime"] >= queried - latest_boot, "Restart during failover")
        if condition(state):
            return state
    raise Failure("Timeout waiting for expected device state")


def healthy(state):
    return (state["internet"] is True and state["ota"] in GOOD and state["busy"] is False
            and state["stage"] == "idle" and state["heapFree"] > 0)


def run(lab, case, cycles=100, progress=lambda report: None):
    check(case in CASES and 1 <= cycles <= 100, "Invalid scenario or cycle count")
    start = lab.now
    first = lab.state()
    check(healthy(first), "A healthy idle lab router is required")
    expected = UPGRADES.get(case,TARGET)
    check(first["version"] == expected, "Unexpected starting firmware")
    report = dict(case=case, simulation=isinstance(lab,Simulation), start_version=expected)
    if case == "soak":
        values = [first["heapFree"]]
        last = first
        while (remaining := start + 7*86400 - lab.now) > 0:
            lab.sleep(min(60, remaining))
            s = lab.state()
            check(healthy(s) and s["version"]==TARGET and s["uptime"]>last["uptime"] and
                  s["crashes"]==first["crashes"] and abs((s["uptime"]-first["uptime"])-(lab.now-start))<45,
                  "Gap, restart, crash or loss of connectivity during soak")
            values.append(s["heapFree"])
            last = s
            if len(values)%60==0:
                progress(dict(report, samples=len(values), min_ram=min(values)))
        change = statistics.median(values[-60:])-statistics.median(values[:60])
        check(len(values)>=7*24*40 and change>=-16384 and min(values)>=12288,
              "Sampling gap or internal RAM decline")
        report.update(samples=len(values), min_ram=min(values), delta_ram=change)
    elif case in UPGRADES:
        check(first["fleet"] is True and first["policy"]=="signed","Requires signed fleet updates")
        lab.install()
        for _ in range(2):
            last = wait(lab,lambda s: healthy(s) and s["version"]==TARGET and s["fleet"] is True
                        and s["policy"]=="signed",1200)
        report.update(version=last["version"])
    else:
        check(first["mode"]=="eth", "Start with Ethernet active")
        if case == "failover":
            check(first["backup"] in MOBILE, "Configure a mobile backup first")
        delays = []
        for i in range(cycles):
            before = lab.state()
            check(healthy(before) and before["mode"]=="eth" and before["version"]==TARGET,
                  "Preflight failed")
            started = lab.now
            # Both clocks report integer seconds. Allow one second for rounding.
            latest_boot = started - before["uptime"] + 1 if case == "failover" else None
            with lab.interrupt(case):
                if case=="power":
                    lab.sleep(5)
                    try:
                        lab.state()
                    except ssl.SSLError:
                        raise
                    except OSError:
                        pass
                    else:
                        raise Failure("Router still powered")
                else:
                    wait(lab, lambda s: healthy(s) and s["mode"]==first["backup"],
                         240, latest_boot=latest_boot)
                delays.append(lab.now-started)
            last = wait(lab, lambda s: healthy(s) and s["mode"]=="eth",
                        3900 if case=="failover" else 240, latest_boot=latest_boot)
            check(last["version"]==TARGET, "Unexpected firmware change")
            elapsed=lab.now-started
            if case=="power":
                check(last["uptime"]<=elapsed+5 and before["uptime"]+elapsed-last["uptime"]>=5,
                      "No restart observed")
            else:
                check(last["crashes"]==first["crashes"],
                      "Restart during failover")
            progress(dict(report,cycles=i+1))
            lab.sleep(30)
        report.update(cycles=cycles, longest_interrupt=max(delays))
    return dict(report, seconds=lab.now-start, passed=True)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("case",choices=(*CASES,"all"))
    parser.add_argument("--live",action="store_true",help="Operate dedicated lab hardware")
    parser.add_argument("--confirm",choices=CASES)
    parser.add_argument("--ip")
    parser.add_argument("--ca")
    parser.add_argument("--pin",type=int)
    parser.add_argument("--cycles",type=int,default=100)
    args=parser.parse_args()
    if args.live and args.case=="all":
        parser.error("Use a single live scenario with the appropriate wiring")
    for case in CASES if args.case=="all" else (args.case,):
        if args.live:
            lab=live(case,args.ip,args.ca,args.pin,args.confirm)
        else:
            lab=Simulation(UPGRADES.get(case,TARGET))
        def progress(data):
            if args.live:
                print(json.dumps(data), flush=True)
        print(json.dumps(run(lab,case,args.cycles,progress)),flush=True)


if __name__=="__main__":
    try:
        main()
    except Failure as exc:
        sys.exit(str(exc))
    except (OSError, ValueError, KeyError, ImportError, TypeError) as exc:
        sys.exit("Lab check failed: "+type(exc).__name__)
