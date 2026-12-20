#!/usr/bin/env python3
"""Read an inventory and print a private HTML dashboard. Only poll contacts routers."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone
from html import escape
import os
from pathlib import Path
import stat
import subprocess
import sys
import tomllib

if sys.flags.isolated:
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from routerbox_features import require, table
from routerbox_monitor import OID, decode, identifier, management


def inventory(data):
    table(data, ("router",))
    routers = data["router"]
    require(isinstance(routers, list) and 1 <= len(routers) <= 128, "Expected 1–128 routers")
    names, addresses = set(), set()
    for item in routers:
        table(item, ("name", "facility", "address", "user"))
        site = item["facility"]
        require(isinstance(site, str) and site == site.strip() and 1 <= len(site) <= 64 and site.isprintable(),
                "Expected a printable facility name")
        name = identifier(item["name"])
        identifier(item["user"])
        address = management(item["address"])
        require(name not in names and address not in addresses, "Duplicate router name or address")
        names.add(name)
        addresses.add(address)
    return routers


def poll(item, profiles):
    # Net-SNMP reads passphrases from a private profile, never from arguments or the inventory.
    profile = profiles / item["name"]
    try:
        require(":" not in str(profile), "Expected a single profile directory")
        for path, kind in ((profile, stat.S_ISDIR), (profile / "snmp.conf", stat.S_ISREG)):
            info = path.lstat()
            require(kind(info.st_mode) and info.st_uid == os.geteuid() and not info.st_mode & 0o077,
                    "Use owner-only profiles")
        command = ["/usr/bin/snmpget", "-v3", "-l", "authPriv", "-a", "SHA-256", "-x", "AES",
                   "-u", item["user"], "-r", "0", "-t", "2", "-Oqv", "udp:" + item["address"], OID]
        result = subprocess.run(command, timeout=5, check=True, text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.DEVNULL, env={"SNMPCONFPATH": str(profile), "MIBS": ""})
        return decode(result.stdout.strip().removeprefix('"').removesuffix('"'))
    except (OSError, subprocess.SubprocessError, ValueError):
        return None


TEXT = {
    "ru": ("Филиалы", "Предпросмотр", "Состояние", "Шлюз", "Время работы", "Роутер",
           "В норме", "Часть WAN недоступна", "Нет WAN", "Нет связи", "Остановлен или нет данных", "Да", "Нет",
           "мин", "Всего роутеров", "Требуют внимания", "Объектов"),
    "en": ("Branches", "Preview", "Status", "Gateway", "Uptime", "Router",
           "Healthy", "Degraded", "No WAN", "Unreachable", "Stopped or stale", "Yes", "No",
           "min", "Routers", "Needs attention", "Facilities")
}

STYLE = """
:root{font:16px/1.5 system-ui,sans-serif;color:#183549;background:#f1f5f7}
body{max-width:68rem;margin:auto;padding:2rem 4%}
header,.summary{display:flex;align-items:center;gap:1rem;flex-wrap:wrap}
header{justify-content:space-between;border-bottom:1px solid #cddce2}
h1{font-size:1.6rem;margin:.75rem 0}
summary{font-weight:650;font-size:1.2rem;margin:1.8rem 0 .6rem;overflow-wrap:anywhere;cursor:pointer}
summary small{font-weight:500;color:#506776;margin-left:.4rem}
header small,th{color:#506776;font-size:.85rem} th{text-align:left;background:#f9fbfc}
.summary{margin:1.5rem 0}.summary div{flex:1;padding:.8rem 1.2rem;background:#15384b;color:#fff;border-radius:.6rem}
b{display:block;font-size:1.6rem}
section{overflow:auto;border:1px solid #d8e3e7;border-radius:.6rem;background:white}
table{border-collapse:collapse;width:100%;font-variant-numeric:tabular-nums;table-layout:fixed}
td,th{padding:.85rem;border-bottom:1px solid #e8eff2;overflow-wrap:anywhere}
thead th:nth-child(2){width:27%}
span{border-radius:1rem;padding:.25rem .6rem;font-size:.86rem;font-weight:600}
.ok{background:#d8f6e9;color:#125642}.warn{background:#fff0c9;color:#744808}
.bad{background:#ffe5e3;color:#8c2d27}.muted{background:#e7eef1;color:#375369}
@media(max-width:44rem){
 body{padding-top:1rem}header{gap:0;padding-bottom:.6rem}
 .summary{gap:.4rem;font-size:.8rem}.summary div{padding:.8rem .65rem;align-self:stretch;display:grid}
 b{align-self:end}
 thead{position:absolute;clip-path:inset(100%)}tbody{display:block}
 tr{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));padding:.8rem;gap:.6rem}
 tr+tr{border-top:1px solid #d8e3e7}td,th{padding:0;border:0;background:white;font-size:.95rem}
 th[scope=row]{color:#183549;align-self:center}td:nth-child(2){grid-column:span 2;text-align:right}
 td[data-label]:before{display:block;content:attr(data-label);font-size:.75rem;color:#506776}
}
"""


def render(routers, profiles, lang):
    (title, preview, status, gateway, uptime, router, healthy, degraded, offline, missing,
     stopped, yes, no, minutes, total, attention, facilities) = TEXT[lang]
    sites = {}
    problems = 0
    if profiles is None:
        results = [None] * len(routers)
    else:
        with ThreadPoolExecutor(max_workers=8) as workers:
            results = list(workers.map(lambda item: poll(item, profiles), routers))
    for item, state in zip(routers, results):
        wan = vip = elapsed = "—"
        if profiles is None:
            label, color = preview, "muted"
        elif state is None:
            label, color = missing, "bad"
        elif not state["running"]:
            label, color = stopped, "bad"
        else:
            active, count = state["active"], state["total"]
            wan = f"{active} / {count}"
            vip = yes if state["gateway"] else no
            elapsed = f"{state['uptime'] // 60} {minutes}"
            if not active:
                label, color = offline, "bad"
            elif active < count:
                label, color = degraded, "warn"
            else:
                label, color = healthy, "ok"
        problems += color in ("warn", "bad")
        row = (f'<tr><th scope="row">{escape(item["name"])}</th><td><span class="{color}">{label}</span></td>'
               f'<td data-label="WAN">{wan}</td><td data-label="{gateway}">{vip}</td>'
               f'<td data-label="{uptime}">{elapsed}</td></tr>')
        sites.setdefault(item["facility"], []).append(row)
    now = datetime.now(timezone.utc).strftime("%Y-%m-%d %H:%M UTC")
    parts = [f'<!doctype html><html lang="{lang}"><head><meta charset="utf-8">',
             '<meta name="viewport" content="width=device-width, initial-scale=1">',
             f"<title>RouterBox · {title}</title><style>{STYLE}</style></head><body>",
             f"<header><h1>RouterBox · {title}</h1><small>{now}</small></header>",
             f'<div class="summary"><div>{facilities}<b>{len(sites)}</b></div>',
             f"<div>{total}<b>{len(routers)}</b></div>",
             f"<div>{attention}<b>{problems if profiles else '—'}</b></div></div>"]
    for name, rows in sorted(sites.items()):
        parts.append(f'<details open><summary>{escape(name)} <small>({len(rows)})</small></summary>')
        parts.append(f'<section><table aria-label="{escape(name)}"><thead><tr>')
        parts.extend(f'<th scope="col">{key}</th>' for key in (router, status, "WAN", gateway, uptime))
        parts.extend(["</tr></thead><tbody>", *rows, "</tbody></table></section></details>"])
    return "\n".join(parts + ["</body></html>"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("check", "preview", "poll"))
    parser.add_argument("inventory", type=Path)
    parser.add_argument("--profiles", type=Path)
    parser.add_argument("--lang", choices=TEXT, default="ru")
    args = parser.parse_args()
    require(bool(args.profiles) == (args.action == "poll"), "Supply --profiles only for poll")
    with args.inventory.open("rb") as source:
        routers = inventory(tomllib.load(source))
    if args.action == "check":
        print("Routers", len(routers))
    else:
        print(render(routers, args.profiles, args.lang))


if __name__ == "__main__":
    try:
        main()
    except (tomllib.TOMLDecodeError, UnicodeError):
        sys.exit("Invalid TOML or encoding")
    except (ValueError, OSError) as error:
        sys.exit(str(error))
