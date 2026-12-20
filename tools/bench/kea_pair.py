"""Opt-in Kea 2.6.3 integration check. Loopback HTTPS only, no DHCP interfaces."""
from ipaddress import IPv4Interface
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "linux"))
from routerbox_features import Failover

HEADER = ("address,hwaddr,client_id,valid_lifetime,expire,subnet_id,fqdn_fwd,"
          "fqdn_rev,hostname,state,user_context,pool_id\n")
LEASE = "192.168.75.44,02:00:00:00:00:44,"


def certificate(directory, *args):
    subprocess.run(["openssl", *args], check=True, cwd=directory, stdout=subprocess.DEVNULL,
                   stderr=subprocess.PIPE)


def configure(directory, node, endpoints):
    path = directory / str(node)
    path.mkdir(mode=0o700)
    (path / "ext").write_text(f"subjectAltName=IP:127.0.0.{node}\n"
                              "extendedKeyUsage=serverAuth,clientAuth\nbasicConstraints=CA:FALSE\n")
    certificate(path, "req", "-new", "-newkey", "rsa:2048", "-nodes", "-subj", f"/CN=rb{node}",
                "-keyout", "node.key", "-out", "node.csr")
    certificate(path, "x509", "-req", "-in", "node.csr", "-CA", "../ca.pem", "-CAkey", "../ca.key",
                "-set_serial", str(node), "-days", "1", "-extfile", "ext", "-out", "node.pem")

    vip = IPv4Interface("192.168.75.1/24")
    pair = Failover(node, 51, vip.ip + node, vip.ip + (3 - node), True)
    config = json.loads(pair.kea("eth1", vip))
    dhcp = config["Dhcp4"]
    dhcp["interfaces-config"]["interfaces"] = []
    params = dhcp["hooks-libraries"][1]["parameters"]["high-availability"][0]
    params.update({"trust-anchor": str(directory / "ca.pem"), "key-file": str(path / "node.key"),
                   "cert-file": str(path / "node.pem")})
    for peer, endpoint in zip(params["peers"], endpoints, strict=True):
        peer["url"] = endpoint
    (path / "kea.conf").write_text(json.dumps(config, indent=2))
    # Only the standby starts with the synthetic lease. Require a copy at the primary.
    row = f"{LEASE},43200,{int(time.time()) + 43000},1,0,0,,0,,0\n"
    (path / "kea-leases4.csv").write_text(HEADER + (row if node == 2 else ""))
    return path


def endpoint(node):
    with socket.socket() as sock:
        sock.bind((f"127.0.0.{node}", 0))
        host, port = sock.getsockname()
        return f"https://{host}:{port}/"


def run(directory):
    certificate(directory, "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-subj",
                "/CN=Local test CA", "-days", "1", "-keyout", "ca.key", "-out", "ca.pem")
    endpoints = [endpoint(i) for i in (1, 2)]
    paths = [configure(directory, i, endpoints) for i in (1, 2)]
    processes = []
    try:
        for path in paths:
            env = dict(os.environ, KEA_LOCKFILE_DIR=str(path), KEA_PIDFILE_DIR=str(path),
                       KEA_DHCP_DATA_DIR=str(path), KEA_LOG_FILE_DIR=str(path),
                       KEA_LOGGER_DESTINATION="stdout", KEA_LOGGER_SEVERITY="INFO")
            with (path / "output.log").open("w") as log:
                processes.append(subprocess.Popen(
                    ["kea-dhcp4", "-p", "2967", "-c", str(path / "kea.conf")], cwd=path,
                    env=env, stdout=log, stderr=subprocess.STDOUT))
        deadline = time.monotonic() + 75
        while time.monotonic() < deadline:
            time.sleep(0.5)
            if any(p.poll() is not None for p in processes):
                raise RuntimeError("Kea exited before synchronizing")
            logs = [(path / "output.log").read_text() for path in paths]
            if all("to HOT-STANDBY state" in log and "HA_SYNC_SUCCESSFUL" in log for log in logs):
                break
        else:
            raise RuntimeError("Kea did not reach HOT-STANDBY")
        if LEASE not in (paths[0] / "kea-leases4.csv").read_text():
            raise RuntimeError("Standby lease missing from the primary")
        print("Kea HOT-STANDBY and TLS lease sync passed on loopback")
    except Exception:
        for path in paths:
            log = path / "output.log"
            if log.exists():
                print(log.read_text()[-1800:], file=sys.stderr)
        raise
    finally:
        for p in processes:
            if p.poll() is None:
                p.terminate()
        for p in processes:
            try:
                p.wait(timeout=5)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="routerbox-kea-") as tmp:
        run(Path(tmp).resolve())
