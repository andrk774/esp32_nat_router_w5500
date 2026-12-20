"""Offline Stable review for one universal S3 build, board and mobile backup."""

import argparse
from datetime import datetime, timedelta, timezone
from html import escape
import json
from pathlib import Path
import re
import sys

from bench import CASES, MOBILE, PREVIOUS, TARGET, UPGRADES
from compatibility import BOARDS, MODULES, Failure, check, read_file, unique


AUTOMATIC = {
    "preflight": "Ethernet, WAN и политика подписей",
    "compatibility": "Включённые модули и GPIO",
    **{case: f"OTA с {source} и сверка настроек" for case, source in UPGRADES.items()},
    "failover": "100 переключений WAN",
    "power": "100 отключений питания",
    "soak": "Семь суток без перезапусков",
}
MANUAL = {
    "image": "Сверен установленный образ и SHA-256 комплекта",
    "usb": "Установка по USB, восстановление копии и откат настроек",
    "ethernet": "W5500, DHCP, DNS и интернет у клиента",
    "modem": "Запуск с модемом, USB и восстановление SIM",
    "traffic": "Трафик клиента при переходе на резерв и обратно",
    "settings": "Правила, учётные записи и доступ клиентов после OTA и питания",
    "rollback": "Возврат на рабочий образ после обрыва OTA",
    "load": "Нагрузка, температура, память и доступность панели",
    "devices": "Проверены заявленные периферийные устройства",
    "android": "Приложение на телефоне",
    "services": "Companion, Linux и подключённые службы",
}
LABELS = {"pass": "Пройдено", "missing": "Нет данных", "short": "Не завершено", "fail": "Сбой",
          "simulation": "Симуляция", "invalid": "Проверить журнал", "mixed": "Разные прогоны"}
ERRORS = (Failure, ValueError, TypeError, KeyError, IndexError, OverflowError, RecursionError, OSError)


def require(ok):
    check(ok, "Invalid evidence")


def number(value, low=0, high=2**32):
    return type(value) is int and low <= value <= high


def digest(value, size=64):
    return type(value) is str and re.fullmatch("[0-9a-f]{%d}" % size, value)


def timestamp(value):
    require(type(value) is str and len(value) <= 32)
    stamp = datetime.fromisoformat(value)
    require(stamp.utcoffset() == timedelta() and stamp <= datetime.now(timezone.utc))
    return stamp.timestamp()


def document(path):
    obj = json.loads(read_file(path, 16384), object_pairs_hook=unique)
    require(type(obj) is dict)
    return obj


def week(rows):
    """Recheck every checkpoint, including cumulative values and the final summary."""
    require(len(rows) == 169)
    first, final = rows[0], rows[-1]
    oldest = first["uptime_start"]
    require(number(oldest) and number(first["boots"], 1) and number(first["crashes"]))
    minimum, gap, switches = 2**32, 0, 0
    for hour, row in enumerate(rows[:-1], 1):
        require("passed" not in row and number(row["samples"], hour * 60 + 1, hour * 60 + 1))
        require(number(row["observed"], hour * 3600, hour * 3600 + 30)
                and number(row["uptime"]) and abs(row["uptime"] - oldest - row["observed"]) < 45)
        require(number(row["max_gap"], max(60, gap), 90)
                and number(row["hour_min"], 12288) and number(row["switches"], switches, hour*60))
        gap, switches = row["max_gap"], row["switches"]
        minimum = min(minimum, row["hour_min"])
        require(number(row["min_ram"], minimum, minimum))
        for field in ("boots", "crashes", "uptime_start", "initial_ram"):
            require(type(row[field]) is type(first[field]) and row[field] == first[field])
        for field in ("median_ram", "initial_ram"):
            require(type(row[field]) in (int, float) and minimum <= row[field] <= 2**32)
        if row.get("simulation") is False:
            actual = timestamp(row["utc"]) - timestamp(first["started_utc"])
            require(abs(actual - row["observed"]) <= 90)
    for field in ("samples", "observed", "uptime", "uptime_start", "boots", "crashes", "switches",
                  "max_gap", "min_ram", "hour_min", "median_ram", "initial_ram"):
        require(type(final[field]) is type(rows[-2][field]) and final[field] == rows[-2][field])
    require(number(final["seconds"], final["observed"], final["observed"] + 90)
            and type(final["delta_ram"]) in (int, float)
            and final["delta_ram"] == final["median_ram"] - final["initial_ram"] >= -16384)


def evaluate(case, rows, target=TARGET):
    """Classify a single file. Only validated live evidence counts."""
    final = rows[-1]
    if any(row.get("simulation") is True for row in rows):
        return "simulation"
    if any(row.get("passed") is False for row in rows):
        return "fail"
    required = 169 if case == "soak" else 101 if case in ("power", "failover") else 2 if case in UPGRADES else 1
    if "passed" not in final or len(rows) < required:
        return "short"
    require(len(rows) == required and final["passed"] is True)
    require(final["target"] == target and final["board"] in BOARDS and digest(final["sha256"]))
    require(final["mode"] == "eth" and final["backup"] in MOBILE)
    require(final["start_version"] == UPGRADES.get(case, target) or
            (case == "compatibility" and final["start_version"] in UPGRADES.values()))
    start = previous = timestamp(final["started_utc"])
    for index, row in enumerate(rows, 1):
        require(row["case"] == case and row["simulation"] is False)
        require(all(row[key] == final[key] for key in
                    ("target", "start_version", "board", "sha256", "backup", "mode", "started_utc")))
        now = timestamp(row["utc"])
        require(now >= previous)
        if row is not final:
            require("passed" not in row)
            if case in ("power", "failover"):
                require(number(row["cycles"], index, index) and number(row["interrupt"], 5, 240)
                        and number(row["recovery"], row["interrupt"] + 5, row["interrupt"] + 3900)
                        and now - previous >= row["recovery"] + 28)
        previous = now
    require(number(final["seconds"]) and abs(final["seconds"] - (previous - start)) <= 90)
    if case == "preflight":
        require(final["policy"] == "signed" and number(final["boots"], 1) and number(final["heap_free"], 12288))
    elif case == "soak":
        week(rows)
    elif case in ("power", "failover"):
        require(number(final["cycles"], 100, 100) and number(final["longest_interrupt"])
                and final["longest_interrupt"] == max(row["interrupt"] for row in rows[:-1]))
    else:
        for row in rows:
            modules = row["modules"]
            require(row["compatible"] is True and type(modules) is list and len(modules) <= len(MODULES)
                    and {"eth", final["backup"]} <= set(modules) <= set(MODULES)
                    and modules == sorted(set(modules)) == final["modules"])
        if case in UPGRADES:
            method = final["method"]
            require(method in ("observe", "fleet") and rows[0]["method"] == method and
                    rows[0]["waiting_for"] == ("manual_signed_upload" if method == "observe" else "fleet_install"))
            require(final["policy"] == rows[0]["policy"] == "signed" and final["version"] == target
                    and final["integrity"] is True and number(final["confirmations"], 2, 2) and final["seconds"] >= 10
                    and type(final["settings"]) is dict and final["settings"]["changed"] == []
                    and number(final["settings"]["compared"], 2, 7))
    return "pass"


def build_status(path):
    if not path:
        return "missing", None
    try:
        data = document(path)
        require(type(data["schema"]) is int and data["schema"] == 1 and data["version"] == TARGET
                and digest(data["sha256"]) and digest(data["commit"], 40) and data.get("simulation", False) is False)
        passed = (data["identical"] is True and data["sha256"] == data["reference_sha256"]
                  and data["commit"] == data["reference_commit"] and data["same_source"] is True
                  and data["changed"] == [])
        return ("pass" if passed else "fail"), data["sha256"]
    except ERRORS:
        return "invalid", None


def identity(row):
    require(row["board"] in BOARDS and row["backup"] in MOBILE and digest(row["sha256"]))
    return row["board"], row["backup"], row["sha256"]


def checklist(path):
    def all_as(state):
        return {name: state for name in MANUAL}, None
    if not path:
        return all_as("missing")
    try:
        data = document(path)
        if data.get("simulation") is True:
            return all_as("simulation")
        require(data["simulation"] is False and data["target"] == TARGET and type(data["checks"]) is dict)
        timestamp(data["utc"])
        states = {}
        for name in MANUAL:
            value = data["checks"].get(name)
            states[name] = "pass" if value is True else "fail" if value is False else "missing"
        return states, identity(data)
    except ERRORS:
        return all_as("invalid")


def load_rows(path):
    data = read_file(path, 262144)
    require(data.endswith(b"\n") and data.count(b"\n") <= 400)
    rows = [json.loads(line, object_pairs_hook=unique) for line in data.splitlines()]
    require(rows and all(type(row) is dict for row in rows))
    return rows


def assess(directory, build=None, manual=None):
    require(directory.is_dir())
    statuses = {name: "missing" for name in AUTOMATIC}
    build_state, sha = build_status(build)
    checks, rig = checklist(manual)
    rigs = {rig} if rig else set()
    seen = set()
    invalid = False
    for index, path in enumerate(directory.glob("*.jsonl")):
        if index >= 32:
            invalid = True
            break
        case = None
        try:
            rows = load_rows(path)
            if all(row.get("simulation") is True for row in rows):
                # The virtual "all" command writes multiple cases to the same file.
                names = {row["case"] for row in rows}
                require(names <= set(CASES))
                for name in names:
                    statuses[name] = "mixed" if name in seen else "simulation"
                seen.update(names)
                continue
            name = rows[0]["case"]
            require(name in CASES and all(row["case"] == name for row in rows))
            case = name
            state = evaluate(case, rows)
            if state == "pass":
                rigs.add(identity(rows[-1]))
        except ERRORS:
            if case is None:
                invalid = True
                continue
            state = "invalid"
        statuses[case] = "mixed" if case in seen else state
        seen.add(case)
    rig = next(iter(rigs)) if len(rigs) == 1 else None
    if len(rigs) > 1 or (rig and sha and rig[2] != sha):
        for items in (statuses, checks):
            for name, state in items.items():
                if state == "pass":
                    items[name] = "mixed"
    if invalid:
        statuses["input"] = "invalid"
    all_states = [build_state, *statuses.values(), *checks.values()]
    return dict(target=TARGET, ready=all(s == "pass" for s in all_states), build=build_state,
                automatic=statuses, manual=checks, board=rig[0] if rig else None,
                backup=rig[1] if rig else None, sha256=sha or (rig[2] if rig else None))


STYLE = """
:root{color-scheme:light;background:#f1f5f8;color:#142843;font:16px/1.45 system-ui,sans-serif}
body{max-width:990px;margin:auto;padding:clamp(14px,4vw,46px)}
header,section{border-radius:16px;padding:20px clamp(14px,3vw,28px);margin-bottom:16px}
header{background:#102d46;color:#eef9fc}
section{background:white;border:1px solid #dbe4eb}
h1{font-size:clamp(24px,4vw,36px);line-height:1.17;margin:.4em 0}
h2{font-size:19px;margin:0 0 12px}
small,code{overflow-wrap:anywhere}
header small{color:#97e6db;letter-spacing:.08em}
p{margin:.65em 0}
ul{list-style:none;padding:0;margin:0}
li{display:flex;align-items:center;justify-content:space-between;gap:10px;padding:.52em 0}
li+li,tr+tr{border-top:1px solid #e0e9ef}
b{font-size:14px;max-width:50%;text-align:center;border-radius:8px;padding:4px 10px;background:#eef3f7;color:#485a6a}
.pass{background:#d3f6eb;color:#05634e}
.fail,.invalid,.mixed{background:#ffe5df;color:#922e23}
.short,.simulation{background:#fff1ce;color:#805200}
progress{width:100%;height:13px;accent-color:#1fc4aa}
table{border-collapse:collapse;width:100%;text-align:right}
td,th{padding:.52em .3em;font-size:clamp(12px,2.6vw,16px)}
td:first-child,th:first-child{text-align:left}
@media screen and (min-width:960px){.columns{display:grid;grid-template-columns:1fr 1fr;gap:16px}}
@media print{header,section{background:white;color:#142843;padding:8px}header small{color:#05634e}li{break-inside:avoid}body{font-size:12px}}
"""


def page(title, heading, intro, body):
    return f"""<!doctype html><html lang="ru"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'">
<title>{title} · RouterBox S3</title><style>{STYLE}</style>
<body><header><small>ROUTERBOX S3 · {title}</small><h1>{heading}</h1>{intro}</header>
<main>{body}</main></body></html>"""


def quantity(value):
    return f"{value:,}".replace(",", " ")


def week_html(rows):
    final = rows[-1]
    target = final.get("target")
    require(target in (TARGET, PREVIOUS))
    try:
        state = evaluate("soak", rows, target)
    except ERRORS:
        state = "invalid"
    if state == "invalid" and final.get("passed") is True and "sha256" not in final:
        state = "short"
    checkpoints = [r for r in rows if "passed" not in r]
    header = f"<p>{target} · {len(checkpoints)} / 168 ч</p>"
    if final.get("simulation") is False:
        header += f'<p>{escape(final["started_utc"])} — {escape(final["utc"])} · UTC</p>'
    if digest(final.get("sha256")):
        header += f'<code>{final["sha256"]}</code>'
    body = ""
    if final.get("passed") is False:
        reason = {
            "Low initial RAM": "Недостаточно свободной RAM до старта.",
            "Low RAM during soak": "Свободная RAM опустилась ниже 12 КиБ.",
            "Gap in soak observations": "Нарушен интервал наблюдений.",
            "Short run or internal RAM decline": "Недостаточная длительность или снижение медианы RAM.",
            "Restart, crash or loss of connectivity during soak":
                "Проверка времени работы, версии, счётчиков или соединения не пройдена.",
            "KeyboardInterrupt": "Остановлено оператором.",
        }.get(final.get("error"), "Проверка прервана. Проверьте журнал стенда.")
        body = f"<section><h2>Прогон прерван</h2><p>{reason}</p></section>"
    if checkpoints:
        row = checkpoints[-1]
        change = row["median_ram"] - row["initial_ram"]
        body += f"""<section><h2>Последний полный час · накопленные показатели</h2>
<p>Наблюдение {quantity(row['observed'])} с · {quantity(row['samples'])} показаний · интервал до {row['max_gap']} с</p>
<p>Минимум RAM {row['min_ram']/1024:.1f} КиБ · изменение медианы {change/1024:+.1f} КиБ</p>
<p>Смен WAN {row['switches']} · прирост времени работы {quantity(row['uptime']-row['uptime_start'])} с</p></section>"""
        body += "<section><h2>По суткам</h2><table><tr><th>Сутки</th><th>Часы</th><th>Мин. КиБ</th><th>Смены WAN</th></tr>"
        switches = 0
        for index in range(0, len(checkpoints), 24):
            day = checkpoints[index:index+24]
            minimum = min(r["hour_min"] for r in day)
            count = day[-1]["switches"] - switches
            switches += count
            body += f"<tr><td>{index//24 + 1}</td><td>{len(day)}/24</td><td>{minimum/1024:.1f}</td><td>{count}</td></tr>"
        body += "</table></section>"
    body += """<section><h2>Условия зачёта</h2><p>604 800 с, 10 081 показание, интервал до 90 с.
Без перезапусков, новых аварий или потери проверенного WAN. Минимум RAM 12 КиБ,
снижение медианы до 16 КиБ между первым и последним часом.</p>
<p>Проверки выполняются раз в минуту. Симуляция, пропуски и отсутствие привязки к образу
исключают зачёт. При сбое проверьте последнюю строку JSONL.</p></section>"""
    return page("Семь суток", LABELS[state], header, body)


def stable_html(result):
    def section(title, labels, states):
        items = "".join(f'<li>{labels[key]}<b class="{state}">{LABELS[state]}</b></li>'
                        for key, state in states.items())
        return f"<section><h2>{title}</h2><ul>{items}</ul></section>"

    states = [result["build"], *result["automatic"].values(), *result["manual"].values()]
    completed = states.count("pass")
    title = "Готово к рассмотрению" if result["ready"] else "Выпуск пока не готов"
    intro = f'<p>{TARGET} · пройдено {completed} из {len(states)}</p><progress value="{completed}" max="{len(states)}"></progress>'
    if result["board"]:
        intro += f'<p>Плата {result["board"]} · резерв {result["backup"].upper()}</p>'
    if result["sha256"]:
        intro += f'<code>SHA-256 · {result["sha256"]}</code>'
    body = section("Сборка", {"build": "Совпадают коммит и BIN локальной сборки и CI"}, {"build": result["build"]})
    body += '<div class="columns">' + section("Испытания на стенде", {**AUTOMATIC, "input": "Лишний или повреждённый файл"},
                    result["automatic"])
    body += section("Протокол оператора", MANUAL, result["manual"]) + "</div>"
    body += """<p>По одному полному журналу на сценарий. Симуляции, прерванные серии и смешанные
комплекты исключают зачёт. Для другой платы или модема подготовьте отдельный протокол.
Решение о публикации принимает ответственный за выпуск.</p>"""
    return page("Готовность к Stable", title, intro, body)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="One board and one test series, one JSONL per case")
    parser.add_argument("--build", type=Path)
    parser.add_argument("--manual", type=Path)
    output = parser.add_mutually_exclusive_group(required=True)
    output.add_argument("--output", type=Path, help="Create an offline HTML dashboard")
    output.add_argument("--template", type=Path, help="Create a blank manual checklist")
    args = parser.parse_args(argv)
    result = assess(args.directory, args.build, args.manual)
    if args.template:
        data = {key: result[key] for key in ("target", "board", "backup", "sha256")}
        data.update(simulation=True, utc=None, checks=dict.fromkeys(MANUAL))
        with args.template.open("x", encoding="utf-8") as stream:
            print(json.dumps(data, indent=2), file=stream)
        return 0
    with args.output.open("x", encoding="utf-8") as stream:
        stream.write(stable_html(result))
    print(json.dumps(result))
    return 0 if result["ready"] else 1


if __name__ == "__main__":
    try:
        sys.exit(main())
    except ERRORS as exc:
        sys.exit("Cannot create review: " + type(exc).__name__)
