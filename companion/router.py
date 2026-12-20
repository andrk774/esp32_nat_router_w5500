"""RouterBox companion. The device API and public projection live here."""
import base64
import datetime as dt
import http.client
import io
import json
import os
import re
import ssl
import threading
import time
from urllib.parse import urlsplit
from zoneinfo import ZoneInfo

from PIL import Image, ImageDraw, ImageFont


class CheckFailed(ValueError):
    """Validation messages contain only labels and local configuration keys."""


def require(condition, message="Invalid response"):
    if not condition:
        raise CheckFailed(message)


def secret(key, minimum=32):
    require(isinstance(key, str) and re.fullmatch("[A-Za-z_][A-Za-z0-9_]*", key),
            "Expected an environment variable name")
    value = os.environ.get(key, "")
    require(value.isascii() and value.isprintable() and value.strip() == value and len(value) >= minimum,
            "Missing or invalid environment variable " + key)
    return value


def endpoint(url, local=False):
    parts = urlsplit(url)
    require(parts.hostname and not parts.username and not parts.password and not parts.fragment
            and (parts.scheme == "https" or
                 (local and parts.scheme == "http" and parts.hostname in ("127.0.0.1", "::1"))),
            "HTTPS endpoint required")
    return parts


def request(url, data=None, *, media="application/json", token=None, tls=None, timeout=12):
    """Direct connections only. Never forward an authorization header on redirects."""
    parts = endpoint(url, local=True)
    if parts.scheme == "https":
        conn = http.client.HTTPSConnection(parts.hostname, parts.port, timeout=timeout, context=tls)
    else:
        conn = http.client.HTTPConnection(parts.hostname, parts.port, timeout=timeout)
    try:
        headers = {"Content-Type": media}
        if token:
            headers["Authorization"] = "Bearer " + token
        path = parts.path or "/"
        if parts.query:
            path += "?" + parts.query
        body = json.dumps(data).encode() if isinstance(data, dict) else data
        conn.request("POST" if body is not None else "GET", path, body, headers)
        response = conn.getresponse()
        require(200 <= response.status < 300, f"HTTP {response.status}")
        raw = response.read(1048577)
        require(len(raw) <= 1048576)
        return json.loads(raw)
    finally:
        conn.close()


def encrypted_file(obj):
    # Only the native XChaCha20-Poly1305 envelope may leave the host.
    require(set(obj) == {"enc", "s", "n", "c"} and type(obj["enc"]) is int and obj["enc"] == 1
            and re.fullmatch("[0-9a-f]{32}", obj["s"]) and re.fullmatch("[0-9a-f]{48}", obj["n"])
            and len(base64.b64decode(obj["c"], validate=True)) > 16)
    data = json.dumps(obj, separators=(",", ":")).encode()
    require(len(data) <= 8 * 65536 + 256)
    return data


def numeric(value):
    return value if type(value) in (float, int) and abs(value) <= 2**64 else None


def mac(value):
    require(re.fullmatch(r"[0-9a-fA-F]{2}(:[0-9a-fA-F]{2}){5}", value))
    return value.upper()


def label(value):
    return value if isinstance(value, str) and re.fullmatch("[a-zA-Z0-9._-]{1,32}", value) else "—"


MOBILE = ("ppp", "rndis", "ecm")


def wan(value):
    return value if value in ("off", "eth", "wifi", *MOBILE) else "—"


def internet(state):
    """A failed physical link has no probe result. Unknown probes alone are inconclusive."""
    result = state.get("internet")
    if type(result) is bool:
        return result
    quality = state.get("quality", [])
    if quality and all(q.get("up") is False for q in quality):
        return False
    return None


def usage(value):
    return {key: numeric(value.get(key)) for key in ("rx", "tx")}


def project(s, extra):
    # Explicit projection. Never return raw status, settings or modem responses.
    require(type(s.get("uptime")) is int and "internet" in s and "traffic" in s)
    hw, modem = extra.get("hardware", {}), extra.get("modem", {})
    cfg, traffic = s.get("settings", {}), s["traffic"]
    clients = {mac(c["mac"]): {"connected": True, **usage(c), "blocked": False}
               for c in s.get("clients", [])}
    for rule in s.get("policies", []):
        address = mac(rule["mac"])
        if rule.get("blocked") is True:
            clients.setdefault(address, {"connected": False})["blocked"] = True
    internet, mains = s["internet"], hw.get("mains")
    battery = hw.get("battery")
    return {
        "ota": s.get("ota") if s.get("ota") in ("valid","pending","confirmed","rolled back","rolling back") else None,
        "quality": [{**{k:numeric(item.get(k)) for k in ("latency","failedChecks","loss","stability")},
                     "mode": wan(item.get("mode")), "up": item.get("up") if type(item.get("up")) is bool else None}
                    for item in s.get("quality", [])[:2]],
        "at": int(time.time()), "online": True, "version": label(s.get("version")),
        "uptime": s["uptime"], "mode": wan(s.get("mode")),
        "internet": internet if type(internet) is bool else None,
        "mains": mains if type(mains) is bool else None,
        "charge": numeric(hw.get("chargePct")), "rssi": numeric(s.get("rssi")),
        "lowBattery": bool(battery & 2) if type(battery) is int and 0 <= battery <= 3 else None,
        "warning": traffic.get("mobileWarning") is True,
        "modem": {k: numeric(modem.get(k)) for k in ("rsrp", "rsrq", "sinr")},
        "clients": clients, "count": len(s.get("clients", [])),
        "primary": wan(cfg.get("mode")), "backup": wan(cfg.get("backup")),
        "settings": {k: cfg.get(k) is True for k in ("adblock", "watchdog", "smart")},
        "limit": numeric(cfg.get("mobileLimit")), "blocked": s.get("mobileBlocked") is True,
        "day": usage(traffic.get("day", {})), "month": usage(traffic.get("month", {})),
        "roamingBlocked": s.get("roamingBlocked") is True,
        "mobile": numeric(traffic.get("cycleMobile", traffic.get("mobileBytes"))),
        "daily": [{"date": d["date"], **usage(d)} for d in traffic.get("daily", [])[-8:]
                  if type(d.get("date")) is int and 20000101 <= d["date"] <= 20991231],
        "outages": [{"start": numeric(o["start"]), "seconds": numeric(o["seconds"]),
                     "active": o.get("active") is True,
                     "reason": label(o["reason"])} for o in s.get("outages", [])[:12]]
    }


def sensors(s):
    if not s.get("online"):
        return {"online": False}
    values = {k: s[k] for k in ("online", "at", "uptime", "internet", "mains", "charge",
                                 "mode", "rssi", "count", "mobile", "blocked", "lowBattery",
                                 "roamingBlocked")}
    values.update(s["modem"], rx_today=s["day"]["rx"], tx_today=s["day"]["tx"])
    return values


def support_file(state):
    """Build an anonymous attachment from fixed categories and bounded measurements only."""
    require(state.get("online") is True)

    def measure(value, low, high):
        return round(value) if numeric(value) is not None and low <= value <= high else None

    def flag(value):
        return value if type(value) is bool else None

    data = {key: flag(state.get(key)) for key in
            ("internet", "mains", "lowBattery", "warning", "blocked", "roamingBlocked")}
    data.update({key: wan(state.get(key)) for key in ("mode", "primary", "backup")})
    version = state.get("version")
    if isinstance(version, str) and re.fullmatch(r"[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}(-rc[0-9]{1,3})?", version):
        data["firmware"] = version
    data["rssi"] = measure(state.get("rssi"), -160, 0)
    data["modem"] = {key: measure(state.get("modem", {}).get(key), -160, 50)
                     for key in ("rsrp", "rsrq", "sinr")}
    data["links"] = [{"mode": wan(link.get("mode")), "up": flag(link.get("up")),
                      "latency_ms": measure(link.get("latency"), 0, 60000),
                      "loss": measure(link.get("loss"), 0, 100)}
                     for link in state.get("quality", [])[:2]]
    data["recent_events"] = {reason: sum(row.get("reason") == reason for row in state.get("outages", [])[:12])
                             for reason in ("link", "internet", "dns", "switch")}
    return json.dumps(data, indent=2).encode()


ACTIONS = {
    "check": ("action", {"action": "diagnose"}),
    "reset": ("action", {"action": "restartModem"}),
    "reboot": ("extra", {"module": "system", "op": "restart"}),
    "allow": ("extra", {"module": "system", "op": "allowOnce"}),
    "balance": ("extra", {"module": "modem", "op": "balanceOnly"}),
}


def family_requests(extra, started):
    """Fail closed on malformed, missing or ambiguous requests."""
    family = extra.get("family")
    rows = family.get("requests") if isinstance(family, dict) else None
    if not isinstance(rows, list) or len(rows) > 8:
        return None
    requests = {}
    profiles = set()
    for row in rows:
        if not isinstance(row, dict):
            return None
        key, profile, left = row.get("id"), row.get("profile"), row.get("left")
        if not (isinstance(key, str) and re.fullmatch("[0-9a-f]{16}", key) and key not in requests
                and type(profile) is int and 1 <= profile <= 8 and profile not in profiles
                and type(row.get("minutes")) is int and row["minutes"] == 30
                and type(left) is int and 1 <= left <= 600):
            return None
        requests[key] = (profile, started + left)
        profiles.add(profile)
    return requests


class Router:
    def __init__(self, name, config):
        self.name = name
        self.url = config["url"].rstrip("/")
        url = endpoint(self.url)
        require(re.fullmatch("[a-z][a-z0-9_-]{0,23}", name) and not url.path and not url.query,
                "Invalid router name or URL")
        self.token = secret(config["token_env"])
        require(re.fullmatch("[a-f0-9]{64}", self.token), "Expected a device token")
        self.diagnostics_token = None
        if "diagnostics_token_env" in config:
            self.diagnostics_token = secret(config["diagnostics_token_env"], 24)
            require(re.fullmatch(r"[a-zA-Z0-9_-]{24,96}", self.diagnostics_token),
                    "Invalid diagnostics token")
        self.tls = ssl.create_default_context(cafile=config.get("ca_file"))
        self.password = secret(config["backup_pass_env"]) if "backup_pass_env" in config else None
        require(not self.password or (len(self.password) <= 127 and self.password != self.token),
                "Choose a separate backup password of 32-127 ASCII characters")
        self.zone = ZoneInfo(config.get("timezone", "UTC"))
        self.daily = config.get("daily_at")
        self.weekly = config.get("weekly_at")
        for key in ("daily_at", "weekly_at"):
            if key in config:
                require(isinstance(config[key], str) and
                        re.fullmatch("([01][0-9]|2[0-3]):[0-5][0-9]", config[key]), "Invalid " + key)
        expiry = config.get("sim_expires")
        self.expiry = dt.date.fromisoformat(expiry) if expiry else None
        self.lead = config.get("sim_days", 3)
        self.events = config.get("events", False)
        require(type(self.lead) is int and 0 <= self.lead <= 365 and type(self.events) is bool,
                "Invalid sim_days or events")
        self.state = {"online": False}
        self.extra = {}
        self.family = None
        self.answered = {}
        self.maintenance = None
        self.lock = threading.Lock()

    def weekly_text(self, state, day):
        windows = self.maintenance(self.name) if self.maintenance else ()
        return weekly_report(state, day, self.zone, windows)

    def api(self, path, data=None):
        return request(self.url + path, data, tls=self.tls, token=self.token, timeout=15)

    def poll(self):
        with self.lock:
            try:
                state = self.api("/router/status")
                started = time.monotonic()
                extra = self.api("/router/extra")
                self.state = project(state, extra)
                self.extra = {k: v for k, v in extra.items() if k != "family"}
                self.answered = {k: end for k, end in self.answered.items() if end > started}
                requests = family_requests(extra, started)
                self.family = None if requests is None else {
                    k: v for k, v in requests.items() if k not in self.answered}
            except Exception:
                self.extra = {}
                self.family = None
                self.state = {"online": False}
                raise
            return self.state

    def answer(self, key, profile, deadline, approve):
        # Both bot transports share this lock. Revalidate the device grant,
        # ID, profile and remaining time immediately before a single submission.
        with self.lock:
            started = time.monotonic()
            require(type(approve) is bool and started < deadline and self.family and key in self.family)
            current, expires = self.family[key]
            require(profile == current and started < expires)
            self.family = None
            fresh = family_requests(self.api("/router/extra"), started)
            if fresh is not None:
                self.family = {k: v for k, v in fresh.items() if k not in self.answered}
            require(fresh and key in fresh and fresh[key][0] == profile and
                    time.monotonic() < min(deadline, expires, fresh[key][1]))
            # A missing HTTP reply is ambiguous. Never replay an attempted answer.
            self.answered[key] = started + 600
            self.family = {k: v for k, v in self.family.items() if k != key}
            result = self.api("/router/extra", dict(module="family", op="answer", id=key, approve=approve))
            require(result.get("ok") is True)

    def execute(self, cmd, address=None):
        with self.lock:
            if cmd == "backup":
                require(self.password)
                return encrypted_file(self.api("/api/config-export", {"pass": self.password}))
            if cmd in ("block", "unblock"):
                address = mac(address)
                client = self.state.get("clients", {}).get(address)
                require(client and client["blocked"] == (cmd == "unblock"))
                route, body = "action", {"action": "policy", "mac": address, "blocked": cmd == "block"}
            else:
                route, body = ACTIONS[cmd]
            if cmd == "allow":
                current = self.api("/router/status")
                require(current.get("mobileBlocked") is True and current.get("roamingBlocked") is False)
            result = self.api("/router/" + route, body)
            require(result.get("ok") is True)
            if cmd in ("block", "unblock"):
                # Publish one consistent snapshot to HTTP readers while waiting for the next poll.
                clients = self.state["clients"].copy()
                if cmd == "unblock" and not clients[address]["connected"]:
                    del clients[address]
                else:
                    clients[address] = dict(clients[address], blocked=cmd == "block")
                self.state = dict(self.state, clients=clients)
            if cmd == "balance":
                if result.get("pending") is True:
                    return "Запрос отправлен. Проверьте баланс через 30 с."
                require(re.fullmatch(r"-?[0-9]{1,7}([.,][0-9]{1,2})? RUB", result["amount"]))
                return "Баланс · " + result["amount"]
            return "Команда принята."


def mib(n):
    return "—" if n is None else f"{n / 1048576:.1f}"


def totals(row):
    return f"↓ {mib(row.get('rx'))}  ↑ {mib(row.get('tx'))} МиБ"


def flag(v):
    return {True: "да", False: "нет", None: "—"}[v]


def report(s, yesterday=None):
    if not s["online"]:
        return "Роутер недоступен."
    lines = [f"WAN {s['mode']} · интернет {flag(s['internet'])}",
             f"Питание от сети {flag(s['mains'])} · Wi-Fi {s['count']} кл.",
             f"В работе {s['uptime']//60} мин · RSSI {s['rssi'] if s['rssi'] is not None else '—'} дБм"]
    if yesterday:
        row = next((d for d in s["daily"] if str(d["date"]) == yesterday.strftime("%Y%m%d")), {})
        lines.append(f"{yesterday:%d.%m}  {totals(row)}")
    lines.extend([f"Сегодня  {totals(s['day'])}", f"Месяц  {totals(s['month'])}",
                  f"SIM за расчётный период {mib(s['mobile'])} МиБ"])
    return "\n".join(lines)


def weak_signal(state):
    rsrp = state["modem"]["rsrp"]
    return rsrp is not None and -160 <= rsrp <= -110


def diagnosis(s, scope="why"):
    if not s["online"]:
        return ("Роутер не отвечает. Проверьте питание, связь сервера с локальной сетью "
                "и доступ Companion по HTTPS. Состояние интернета неизвестно.")
    mode = s["mode"]
    link = next((q for q in s["quality"] if q["mode"] == mode), {})
    mobile = mode in MOBILE or (mode == "off" and s["primary"] in MOBILE)
    lines = [f"WAN {mode} · интернет {flag(s['internet'])}"]
    if s["mains"] is False:
        lines.append("Нет основного питания. Проверьте ИБП и питание оборудования провайдера.")
    if mobile and s["roamingBlocked"]:
        lines.append("Запрещён роуминг. Проверьте регистрацию SIM в домашней сети и условия тарифа.")
    elif mobile and s["blocked"]:
        lines.append("Исчерпан мобильный лимит. Сверьте расход и дату обновления пакета SIM.")
    elif link.get("up") is False or mode == "off":
        lines.append("Нет подключения WAN. " + ("Проверьте модем и SIM." if mobile else
                     "Проверьте сеть Wi-Fi провайдера." if "wifi" in (mode, s["primary"]) else
                     "Проверьте кабель Ethernet и питание терминала провайдера."))
    elif any(e.get("active") and e["reason"] == "dns" for e in s["outages"]):
        lines.append("В журнале активен сбой DNS. Сверьте адреса DNS и повторите проверку связи.")
    elif s["internet"] is False:
        lines.append("Внешняя проверка не прошла. Проверьте оплату услуг и сообщения об аварии у провайдера.")
    elif s["internet"] is None:
        lines.append("Нет результата проверки. Запустите проверку связи и дождитесь следующего опроса.")
    else:
        lines.append("Роутер видит интернет. Проверьте доступ к нескольким сайтам.")
    if mobile and weak_signal(s):
        lines.append("Слабый сигнал LTE. Проверьте антенну и расположение модема.")
    if scope == "why":
        lines.append("На каких устройствах пропала связь?")
    elif scope == "mine":
        lines.append("Переподключите Wi-Fi. Проверьте адрес DHCP, блокировки, квоту и расписание этого устройства.")
    else:
        lines.append("Проверьте доступ к панели по Wi-Fi. Если панель открывается, сравните WAN и DNS в диагностике.")
    return "\n".join(lines)


def excluded_seconds(start, end, windows):
    """Count the union of sorted, half-open windows clipped to an interval."""
    total = 0
    for left, right in windows:
        if left >= end:
            break
        total += max(0, min(right, end) - max(start, left))
        start = max(start, right)
    return total


def weekly_report(s, day, zone, windows=()):
    """Seven complete local dates. The router log is finite, so do not infer availability."""
    if not s["online"]:
        return "Роутер недоступен."
    start = day - dt.timedelta(days=7)
    lower, upper = (dt.datetime.combine(d, dt.time.min, zone).timestamp() for d in (start, day))
    dates = {int((start + dt.timedelta(days=i)).strftime("%Y%m%d")) for i in range(7)}
    rows = {r["date"]: r for r in s["daily"] if r["date"] in dates and
            all(r[k] is not None and r[k] >= 0 for k in ("rx", "tx"))}
    traffic = totals({k: sum(r[k] for r in rows.values()) for k in ("rx", "tx")}) if rows else "Нет данных"
    failures = []
    excluded = 0
    switches = 0
    for event in s["outages"]:
        at, seconds = event["start"], event["seconds"]
        if not at or at >= upper:
            continue
        if event["reason"] == "switch":
            switches += int(at >= lower)
        elif seconds is not None and seconds >= 0 and at + seconds >= lower:
            left, right = max(lower, at), min(upper, at + seconds)
            planned = excluded_seconds(left, right, windows)
            excluded += planned
            overlap = max(0, right - left - planned)
            if overlap or (not seconds and at >= lower and not excluded_seconds(at, at+1, windows)):
                failures.append((event["reason"], int(overlap)))
    duration = sum(seconds for _, seconds in failures)
    lines = [f"Отчёт за неделю · {start:%d.%m}–{day - dt.timedelta(days=1):%d.%m.%Y}",
             f"Трафик · дней с данными {len(rows)}/7 · {traffic}",
             f"Последние записи журнала · сбоев {len(failures)} ({duration} с), смен WAN {switches}"]
    if excluded:
        lines.append(f"Исключены плановые работы на всех каналах · {int(excluded)} с")
    lines.append("Рекомендации")
    tips = []
    if len(rows) < 7:
        tips.append("Проверьте часы и часовой пояс роутера. История трафика неполная.")
    if any(reason == "dns" for reason, _ in failures):
        tips.append("В журнале есть сбой DNS. Проверьте доступность настроенных DNS-серверов.")
    if failures or switches:
        tips.append("Проверьте резервный канал." if s["backup"] not in ("off", "—") else
                    "Проверьте линию с провайдером и возможность резервного подключения.")
    if weak_signal(s):
        tips.append("Сейчас слабый сигнал LTE. Проверьте антенну и размещение модема.")
    if s["warning"] or s["blocked"]:
        tips.append("Сверьте расход SIM с лимитом тарифа до начала следующего периода.")
    if s["lowBattery"] or s["mains"] is False:
        tips.append("Проверьте питание и заряд ИБП.")
    return "\n".join(lines + ["• " + tip for tip in (tips or ["Проверьте актуальность резервной копии."])])


def chart(rows):
    """Render the router's last seven recorded days at a shared scale."""
    require(rows)
    rows = rows[-7:]
    image = Image.new("RGB", (840, 440), "#101e31")
    draw = ImageDraw.Draw(image)
    title = ImageFont.load_default(size=28)
    small = ImageFont.load_default(size=18)
    colors = ("#48dcca", "#f7bb67")
    draw.text((28, 24), "RouterBox   /   Traffic in MiB", "#f5fbff", font=title)
    draw.text((570, 32), "Download", colors[0], font=small)
    draw.text((705, 32), "Upload", colors[1], font=small)
    maximum = max(1, max((d[k] or 0) / 1048576 for d in rows for k in ("rx", "tx")))
    for i in range(5):
        y = 378 - i * 71
        draw.line((105, y, 810, y), "#304158")
        draw.text((95, y), f"{maximum * i / 4:,.1f}", "#b9c5d6", font=small, anchor="rm")
    for i, row in enumerate(rows):
        x = int(105 + (i + .5) * 705 / len(rows))
        date = str(row["date"])
        draw.text((x, 402), date[6:] + "." + date[4:6], "#dfeeff", font=small, anchor="mm")
        for k, left, color in (("rx", x-27, colors[0]), ("tx", x+2, colors[1])):
            value = row[k]
            if value and value > 0:
                h = max(2, round(284 * value / 1048576 / maximum))
                draw.rectangle((left, 378-h, left+24, 378), color)
    stream = io.BytesIO()
    image.save(stream, format="PNG")
    return stream.getvalue()
