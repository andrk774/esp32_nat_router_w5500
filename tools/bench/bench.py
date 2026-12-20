"""RouterBox lab runner. Default is a virtual clock, with no network or GPIO access."""

import argparse
from collections import deque
import contextlib
from datetime import datetime, timezone
import ipaddress
import json
import ssl
import statistics
import sys
import time
from pathlib import Path

TARGET = "3.1.0-rc2"
UPGRADES = {"upgrade29": "2.9.0-rc1", "upgrade30": "3.0.0-rc1", "upgrade31": "3.1.0-rc1"}
CASES = ("preflight", "soak", "power", "failover", *UPGRADES)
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
        self.boots = 1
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
                    fleet=True, policy="signed", busy=False, stage="idle", crashes=0,
                    boots=self.boots, wanVerified=True)

    @contextlib.contextmanager
    def interrupt(self, kind):
        self.cut = kind
        try:
            yield
        finally:
            self.cut = None
            self.releases += 1
            if kind == "power":
                self.boots += 1
                self.boot = self.now
                self.warming = self.now + 15
            else:
                self.switch_at = self.now + 180

    def install(self):
        self.installs += 1
        self.boots += 1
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
        # A reboot between the two responses can mix different firmwares.
        if state["version"] != update["version"]:
            raise ConnectionError("Firmware changed during sample")
        return dict(version=state["version"], uptime=state["uptime"], ota=state["ota"],
                    internet=state.get("internet"), mode=state["mode"], backup=state["settings"]["backup"],
                    boots=health.get("boots"), wanVerified=state.get("wanVerified"),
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


def wait(lab, condition, timeout, *, latest_boot=None, consecutive=1):
    deadline = lab.now + timeout
    matches = 0
    while lab.now + 5 <= deadline:
        lab.sleep(5)
        queried = lab.now
        if queried > deadline:
            break
        try:
            state = lab.state()
        except (ssl.SSLError, PermissionError):
            raise
        except OSError:
            matches = 0
            continue
        if lab.now > deadline:
            break
        check(state["ota"] not in ("rolled back", "rolling back", "rolled_back") and
              not state["stage"].lower().endswith("error"), "Rollback or update error")
        if latest_boot is not None:
            check(state["uptime"] >= queried - latest_boot, "Restart during failover")
        matches = matches + 1 if condition(state) else 0
        if matches >= consecutive:
            return state
    raise Failure("Timeout waiting for expected device state")


def healthy(state):
    # Older, pre-upgrade versions do not expose the route proof or boot counter.
    if state["version"] == TARGET and (state.get("wanVerified") is not True or
            type(state.get("boots")) is not int or state["boots"] <= 0):
        return False
    return (state["internet"] is True and state["ota"] in GOOD and state["busy"] is False
            and state["stage"] == "idle" and state["heapFree"] > 0)


def soak(lab, first, report, progress):
    # Anchor to completed preflight. HTTP latency must not accumulate over a week.
    start = previous = lab.now
    previous_uptime = first["uptime"]
    initial = [first["heapFree"]]
    recent = deque(initial, maxlen=60)
    minimum = first["heapFree"]
    max_gap = 0
    check(minimum >= 12288, "Low initial RAM")
    for minute in range(1, 7 * 24 * 60 + 1):
        lab.sleep(max(0, start + minute * 60 - lab.now))
        state = lab.state()
        now = lab.now
        gap = now - previous
        check(0 < gap <= 90, "Gap in soak observations")
        check(healthy(state) and state["version"] == TARGET and state["uptime"] > previous_uptime
              and state["boots"] == first["boots"] and state["crashes"] == first["crashes"]
              and abs((state["uptime"] - first["uptime"]) - (now - start)) < 45,
              "Restart, crash or loss of connectivity during soak")
        previous, previous_uptime = now, state["uptime"]
        max_gap = max(max_gap, gap)
        minimum = min(minimum, state["heapFree"])
        check(minimum >= 12288, "Low RAM during soak")
        if len(initial) < 60:
            initial.append(state["heapFree"])
        recent.append(state["heapFree"])
        if minute % 60 == 0:
            report.update(samples=minute + 1, min_ram=minimum, max_gap=max_gap, observed=now-start)
            progress(dict(report))
    change = statistics.median(recent) - statistics.median(initial)
    check(report["observed"] >= 604800 and change >= -16384, "Short run or internal RAM decline")
    report.update(delta_ram=change)


def run(lab, case, cycles=100, progress=lambda report: None, *, observe=False):
    check(case in CASES and 1 <= cycles <= 100, "Invalid scenario or cycle count")
    check(not observe or case in UPGRADES, "Observation is only for signed upgrades")
    start = lab.now
    first = lab.state()
    check(healthy(first), "A healthy idle lab router with a verified WAN is required")
    expected = UPGRADES.get(case, TARGET)
    check(first["version"] == expected, "Unexpected starting firmware")
    report = dict(case=case, simulation=isinstance(lab, Simulation), start_version=expected,
                  target=TARGET, mode=first["mode"], backup=first["backup"])
    if case == "preflight":
        report.update(heap_free=first["heapFree"], boots=first["boots"], policy=first["policy"])
    elif case == "soak":
        soak(lab, first, report, progress)
    elif case in UPGRADES:
        check(first["policy"] == "signed", "Requires signed updates")
        if observe:
            report.update(method="observe")
            progress(dict(report, waiting_for="manual_signed_upload"))
        else:
            check(first["fleet"] is True, "Requires fleet permission")
            report.update(method="fleet")
            lab.install()
        last = wait(lab, lambda s: healthy(s) and s["version"] == TARGET and
                    (observe or s["fleet"] is True) and s["policy"] == "signed",
                    1200, consecutive=2)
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
            check(before["crashes"] == first["crashes"] and
                  before["boots"] == first["boots"] + (i if case == "power" else 0),
                  "Unexpected reboot between cycles")
            check(before["backup"] == first["backup"], "Backup changed during run")
            started = lab.now
            # Both clocks report integer seconds. Allow one second for rounding.
            latest_boot = started - before["uptime"] + 1 if case == "failover" else None
            with lab.interrupt(case):
                if case=="power":
                    lab.sleep(5)
                    try:
                        lab.state()
                    except (ssl.SSLError, PermissionError):
                        raise
                    except OSError:
                        pass
                    else:
                        raise Failure("Router still powered")
                else:
                    wait(lab, lambda s: healthy(s) and s["version"] == TARGET and s["mode"]==first["backup"],
                         240, latest_boot=latest_boot)
                delays.append(lab.now-started)
            last = wait(lab, lambda s: healthy(s) and s["mode"]=="eth",
                        3900 if case=="failover" else 240, latest_boot=latest_boot)
            check(last["version"] == TARGET and last["backup"] == first["backup"],
                  "Unexpected firmware or configuration change")
            check(last["crashes"] == first["crashes"] and
                  last["boots"] == before["boots"] + int(case == "power"),
                  "Unexpected reboot or crash")
            elapsed=lab.now-started
            if case=="power":
                check(last["uptime"]<=elapsed+5 and before["uptime"]+elapsed-last["uptime"]>=5,
                      "No restart observed")
            lab.sleep(30)
            settled = lab.state()
            check(healthy(settled) and settled["mode"] == "eth" and settled["version"] == TARGET
                  and settled["backup"] == first["backup"] and settled["boots"] == last["boots"]
                  and settled["crashes"] == first["crashes"], "Unstable recovery after cycle")
            progress(dict(report, cycles=i+1, interrupt=delays[-1], recovery=elapsed))
        report.update(cycles=cycles, longest_interrupt=max(delays))
    return dict(report, seconds=lab.now-start, passed=True)


def main(argv=None):
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("case",choices=(*CASES,"all"))
    parser.add_argument("--live",action="store_true",help="Operate dedicated lab hardware")
    parser.add_argument("--confirm",choices=CASES)
    parser.add_argument("--observe-ota", action="store_true",
                        help="Monitor a manual signed OTA from the panel without requesting an install")
    parser.add_argument("--ip")
    parser.add_argument("--ca")
    parser.add_argument("--pin",type=int)
    parser.add_argument("--cycles",type=int,default=100)
    parser.add_argument("--report", type=Path, help="Create a new JSONL log with progress and final result")
    args=parser.parse_args(argv)
    if not args.live and any(v is not None for v in (args.ip, args.ca, args.pin, args.confirm)):
        parser.error("Lab options require --live and --confirm CASE")
    if args.live and (not args.ip or not args.ca or args.confirm != args.case):
        parser.error("Use --ip, --ca and --confirm CASE for hardware tests")
    if args.pin is not None and args.case not in ("power", "failover"):
        parser.error("--pin applies only to power or failover")
    if args.observe_ota and (not args.live or args.case not in UPGRADES):
        parser.error("--observe-ota requires a single live upgrade case")
    if args.live and args.case=="all":
        parser.error("Use a single live scenario with the appropriate wiring")
    # Reserve the output file before contacting the board or energizing a relay.
    with (args.report.open("x", encoding="utf-8") if args.report else contextlib.nullcontext()) as log:
        def emit(data):
            if args.live:
                data = dict(data, utc=datetime.now(timezone.utc).isoformat(timespec="seconds"))
            line = json.dumps(data)
            if log:
                print(line, file=log, flush=True)
            if args.live or "passed" in data:
                print(line, flush=True)

        for case in CASES if args.case == "all" else (args.case,):
            try:
                lab = (live(case, args.ip, args.ca, args.pin, args.confirm) if args.live else
                       Simulation(UPGRADES.get(case, TARGET)))
                result = run(lab, case, args.cycles, emit, observe=args.observe_ota)
            except (Failure, OSError, ValueError, KeyError, ImportError, TypeError, KeyboardInterrupt) as exc:
                emit(dict(case=case, target=TARGET, passed=False, simulation=not args.live,
                          error=str(exc) if isinstance(exc, Failure) else type(exc).__name__))
                raise
            emit(result)


if __name__=="__main__":
    try:
        main()
    except FileExistsError:
        sys.exit("Report already exists. Choose a new filename.")
    except Failure as exc:
        sys.exit(str(exc))
    except (OSError, ValueError, KeyError, ImportError, TypeError) as exc:
        sys.exit("Lab check failed: "+type(exc).__name__)
