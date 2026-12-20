"""Local-only RouterBox management and opt-in integrations. Python 3.11+."""
import argparse
import datetime as dt
import hashlib
import http.server
import json
import logging
import os
from pathlib import Path
import re
import secrets
import sqlite3
import ssl
import threading
import time
import tomllib

from chats import Bot, Telegram, VK
from incidents import CRITICAL, Incidents, diagnosis_report, diagnostic_report
from router import CheckFailed, Router, endpoint, internet, mac, report, request, require, secret, sensors

URGENT = set(CRITICAL) | {"diagnostic", "powerOn"}


class Notices:
    """Persist transitions and an outbox atomically. No chat commands are queued."""

    def __init__(self, db, targets, routers=None, bots=()):
        self.targets = targets
        self.lock = threading.Lock()
        self.db = sqlite3.connect(db, check_same_thread=False)
        self.incidents = bots[0].incidents if bots else None
        if self.incidents:
            self.incidents.bind(self.db, self.lock, bots)
        self.quiet = {f"{bot.transport.name}/{user}": bot for bot in bots if bot.hours
                      for user in bot.notify}
        self.muted = set()
        self.cleanup = 0
        self.db.create_function("muted", 1, self.muted.__contains__)
        self.db.executescript("""
            CREATE TABLE IF NOT EXISTS previous (
                router TEXT, metric TEXT, value TEXT, PRIMARY KEY (router, metric)
            );
            CREATE TABLE IF NOT EXISTS queue (
                target TEXT, due INTEGER, expires INTEGER, message TEXT
            );
            CREATE INDEX IF NOT EXISTS queue_target ON queue(target);
            CREATE TABLE IF NOT EXISTS bursts (
                target TEXT, router TEXT, metric TEXT, until INTEGER,
                recovery INTEGER, changes INTEGER, latest TEXT,
                PRIMARY KEY (target,router,metric)
            );
            CREATE TABLE IF NOT EXISTS reports (
                id INTEGER PRIMARY KEY, router TEXT, metric TEXT, opened INTEGER,
                closed INTEGER, text TEXT, snapshot TEXT
            );
            CREATE INDEX IF NOT EXISTS reports_router ON reports(router,id);
        """)
        # Migrate the existing 2.8/2.9 outbox in place, including unsent notices.
        columns = {row[1] for row in self.db.execute("PRAGMA table_info(queue)")}
        with self.db:
            for field in ("attempts INTEGER DEFAULT 0", "router TEXT", "kind TEXT",
                          "critical INTEGER DEFAULT 0"):
                if field.split()[0] not in columns:
                    self.db.execute("ALTER TABLE queue ADD COLUMN " + field)
            if "critical" not in columns:
                # Legacy event rows lack metric IDs. Never silence a possible outage.
                self.db.execute("UPDATE queue SET critical=1 WHERE kind='events' OR kind IS NULL")
            for table in ("queue", "bursts"):
                for (target,) in self.db.execute("SELECT DISTINCT target FROM " + table).fetchall():
                    if target not in targets:
                        self.db.execute("DELETE FROM " + table + " WHERE target=?", (target,))
            if routers is not None:
                for name, kind in self.db.execute("SELECT DISTINCT router,kind FROM queue").fetchall():
                    if name and (name not in routers or not getattr(routers[name], kind, None)):
                        self.db.execute("DELETE FROM queue WHERE router=? AND kind=?", (name, kind))
                for (name,) in self.db.execute("SELECT DISTINCT router FROM bursts").fetchall():
                    if name not in routers or not routers[name].events:
                        self.db.execute("DELETE FROM bursts WHERE router=?", (name,))

    def archive(self, name, metric, stamp, text, snapshot=None):
        self.db.execute("""INSERT INTO reports(router,metric,opened,text,snapshot)
                           VALUES(?,?,?,?,?)""",
                        (name, metric, stamp, text, json.dumps(snapshot) if snapshot else None))
        self.db.execute("""DELETE FROM reports WHERE id IN (
            SELECT id FROM reports WHERE router=? ORDER BY id DESC LIMIT -1 OFFSET 100)""", (name,))

    def history(self, name):
        with self.lock:
            rows = self.db.execute("""SELECT metric,opened,closed,text,snapshot FROM reports
                WHERE router=? ORDER BY id DESC""", (name,))
            return [dict(metric=metric, opened=opened, closed=closed, text=text,
                         snapshot=json.loads(snapshot) if snapshot else None)
                    for metric, opened, closed, text, snapshot in rows]

    def diagnostic(self, router, snapshot):
        text = diagnostic_report(snapshot)
        stamp = int(time.time())
        now = dt.datetime.fromtimestamp(stamp, router.zone)
        with self.lock, self.db:
            self.archive(router.name, "diagnostic", stamp, text, snapshot)
            if router.events:
                self.close_bursts(stamp)
                for target in self.targets:
                    self.event(target, router.name, "diagnostic", stamp,
                               f"{router.name} · {now:%d.%m %H:%M}\n{text}", False)

    def power_on(self, router):
        # Boot count is stored by the firmware in NVS. A first observation,
        # reset counter or an ordinary loss of contact is not a power cycle.
        health = router.extra.get("health")
        if not isinstance(health, dict):
            return False
        boots, reasons = health.get("boots"), health.get("resets")
        if not (type(boots) is int and 1 <= boots < 2**32 and isinstance(reasons, list)
                and reasons and type(reasons[0]) is int):
            return False
        row = self.db.execute("SELECT value FROM previous WHERE router=? AND metric='boots'",
                              (router.name,)).fetchone()
        if row and int(row[0]) == boots:
            return False
        self.db.execute("INSERT OR REPLACE INTO previous VALUES (?,'boots',?)", (router.name, str(boots)))
        return row is not None and boots > int(row[0]) and reasons[0] == 1  # ESP_RST_POWERON

    def enqueue(self, target, name, kind, stamp, text, critical=False):
        self.db.execute("""INSERT INTO queue(target,due,expires,message,router,kind,critical)
                           VALUES (?,?,?,?,?,?,?)""",
                        (target, stamp, stamp + 86400, text, name, kind, critical))

    def close_bursts(self, stamp):
        rows = self.db.execute("""SELECT target,router,until,changes,latest,metric FROM bursts
                                  WHERE until<=? AND changes>0 ORDER BY until""", (stamp,)).fetchall()
        for target, name, due, count, text, metric in rows:
            self.enqueue(target, name, "events", due, text + f"\nЗа 10 мин ещё изменений · {count}",
                         metric in URGENT)
        self.db.execute("DELETE FROM bursts WHERE until<=?", (stamp,))

    def event(self, target, name, metric, stamp, text, recovered):
        # Keep the first outage and its first recovery immediate. Coalesce
        # further transitions for that metric only, ending at a fixed deadline.
        key = (target, name, metric)
        row = self.db.execute("SELECT recovery FROM bursts WHERE target=? AND router=? AND metric=?",
                              key).fetchone()
        if row is None:
            if not recovered:
                self.db.execute("INSERT INTO bursts VALUES (?,?,?,?,0,0,'')", (*key, stamp + 600))
        elif recovered and not row[0]:
            self.db.execute("UPDATE bursts SET recovery=1 WHERE target=? AND router=? AND metric=?", key)
        else:
            self.db.execute("""UPDATE bursts SET changes=changes+1,latest=?
                               WHERE target=? AND router=? AND metric=?""", (text, *key))
            return
        if recovered and metric in ("online", "internet"):
            # A recovery is a chance to retry early. The server's own route to
            # the messenger may be different, so normal retries are independent.
            self.db.execute("UPDATE queue SET due=? WHERE target=? AND attempts>0 AND due>?",
                            (stamp, target, stamp))
        self.enqueue(target, name, "events", stamp, text, metric in URGENT)

    def observe(self, router, state, now):
        day = now.date()
        stamp = int(now.timestamp())
        with self.lock, self.db:
            self.close_bursts(stamp)

            def changed(metric, value, first):
                if value is None:
                    return False
                if self.incidents and metric in CRITICAL:
                    self.incidents.observe(router.name, metric, first, stamp)
                prev = self.db.execute("SELECT value FROM previous WHERE router=? AND metric=?",
                                       (router.name, metric)).fetchone()
                if prev and prev[0] == str(value):
                    return False
                self.db.execute("INSERT OR REPLACE INTO previous VALUES (?,?,?)",
                                (router.name, metric, str(value)))
                return first or prev is not None

            def enqueue(message, kind, recovered=False):
                if kind in CRITICAL:
                    if recovered:
                        row = self.db.execute("""SELECT id,opened FROM reports
                            WHERE router=? AND metric=? AND closed IS NULL""", (router.name, kind)).fetchone()
                        if row:
                            self.db.execute("UPDATE reports SET closed=? WHERE id=?", (stamp, row[0]))
                            if stamp >= row[1]:
                                message += f"\nОт обнаружения до восстановления · {stamp-row[1]} с"
                    else:
                        message = diagnosis_report(kind, state)
                        self.archive(router.name, kind, stamp, message)
                text = f"{router.name} · {now:%d.%m %H:%M}\n{message}"
                for target in self.targets:
                    if kind in ("daily", "weekly", "expiry"):
                        self.enqueue(target, router.name, kind, stamp, text)
                    else:
                        self.event(target, router.name, kind, stamp, text, recovered)

            if router.events:
                if changed("online", state["online"], not state["online"]):
                    enqueue("Роутер снова доступен" if state["online"] else CRITICAL["online"],
                            "online", state["online"])
                boot = state["online"] and self.power_on(router)
                if changed("mains", state.get("mains"), state.get("mains") is False):
                    enqueue("Питание от сети восстановлено" if state["mains"] else CRITICAL["mains"],
                            "mains", state["mains"])
                elif boot and state.get("mains") is not False:
                    enqueue("Питание роутера восстановлено · новый запуск POWERON. "
                            "Проверьте стабильность питания.", "powerOn")
                available = internet(state)
                if changed("internet", available, available is False):
                    enqueue("Интернет доступен" if available else CRITICAL["internet"], "internet", available)
                if changed("lowBattery", state.get("lowBattery"), state.get("lowBattery") is True):
                    enqueue(CRITICAL["lowBattery"] if state["lowBattery"] else "Заряд ИБП восстановлен",
                            "lowBattery", not state["lowBattery"])
                if changed("warning", state.get("warning"), state.get("warning") is True):
                    enqueue("Мобильный трафик приближается к лимиту" if state["warning"]
                            else "Предупреждение о мобильном трафике снято", "warning", not state["warning"])
                if changed("mode", state.get("mode"), False):
                    enqueue("Смена WAN · " + state["mode"], "mode")
                if changed("blocked", state.get("blocked"), state.get("blocked") is True):
                    enqueue("Мобильная связь заблокирована" if state["blocked"] else "Мобильная связь разрешена",
                            "blocked", not state["blocked"])
            if (router.daily and now.strftime("%H:%M") >= router.daily
                    and changed("daily", day, True)):
                enqueue("Ежедневный отчёт\n" + report(state, day - dt.timedelta(days=1)), "daily")
            if (router.weekly and state["online"] and day.weekday() == 0
                    and now.strftime("%H:%M") >= router.weekly and changed("weekly", day, True)):
                enqueue(router.weekly_text(state, day), "weekly")
            if router.expiry:
                days = (router.expiry - day).days
                if 0 < days <= router.lead and changed("sim", router.expiry, True):
                    enqueue(f"Оплата SIM действует до {router.expiry:%d.%m.%Y}. Осталось дней · {days}", "expiry")
                if days <= 0 and changed("expired", router.expiry, True):
                    enqueue(f"Срок оплаты SIM истёк {router.expiry:%d.%m.%Y}. Проверьте баланс и обновите дату.",
                            "expiry")

    def deliver(self, now):
        with self.lock, self.db:
            self.close_bursts(now)
            self.db.execute("DELETE FROM queue WHERE expires<=?", (now,))
            if now >= self.cleanup:
                self.db.execute("DELETE FROM reports WHERE opened<=?", (now - 30*86400,))
                self.cleanup = now + 3600
        # A failed destination must not receive 'restored' ahead of 'down'.
        # During quiet hours bypass ordinary rows but keep critical events ordered.
        started = time.monotonic()
        minute = None
        for _ in range(32):
            stamp = now + int(time.monotonic() - started)
            with self.lock:
                if self.quiet and minute != stamp // 60:
                    minute = stamp // 60
                    self.muted.clear()
                    self.muted.update(key for key, bot in self.quiet.items() if bot.muted(stamp))
                row = self.db.execute("""SELECT rowid,target,message,attempts,expires FROM queue
                    WHERE rowid IN (SELECT MIN(rowid) FROM queue WHERE critical OR NOT muted(target)
                                    GROUP BY target)
                    AND due<=? ORDER BY rowid LIMIT 1""", (stamp,)).fetchone()
            if not row:
                break
            key, target, text, attempts, expires = row
            try:
                if target in self.targets and stamp < expires:
                    if attempts or stamp - (expires - 86400) >= 90:
                        text = "Отложено · " + text
                    self.targets[target](text)
            except Exception as error:
                logging.warning("Notification deferred (%s)", type(error).__name__)
                with self.lock, self.db:
                    self.db.execute("UPDATE queue SET due=?,attempts=attempts+1 WHERE rowid=?",
                                    (stamp + min(900, 90 * 2**min(attempts, 4)), key))
            else:
                with self.lock, self.db:
                    self.db.execute("DELETE FROM queue WHERE rowid=?", (key,))

    def run(self):
        while True:
            try:
                self.deliver(int(time.time()))
            except sqlite3.Error:
                logging.warning("Cannot access notification queue")
            time.sleep(5)


def poll(router, notices, interval, extensions=()):
    while True:
        try:
            router.poll()
        except Exception as error:
            reason = str(error) if isinstance(error, CheckFailed) else type(error).__name__
            logging.warning("%s offline (%s)", router.name, reason)
        for ext in extensions:
            try:
                ext.observe(router.name,router.state,router.extra)
            except Exception as error:
                logging.warning("%s observation failed (%s)",router.name,type(error).__name__)
        if notices:
            try:
                notices.observe(router, router.state, dt.datetime.now(router.zone))
            except Exception as error:
                logging.warning("%s scheduling failed (%s)", router.name, type(error).__name__)
        time.sleep(interval)


def integrations(options, routers):
    bots, targets = [], {}
    incidents = Incidents(options, routers) if "incidents" in options else None
    for transport in (Telegram, VK):
        if transport.name not in options:
            continue
        cfg = options[transport.name]
        bot = Bot(transport(cfg), cfg, routers, incidents, options.get("panel", {}).get("interval", 60))
        bots.append(bot)
        for user in bot.notify:
            ident = f"{transport.name}/{user}"
            targets[ident] = lambda text, b=bot, u=user: b.transport.send(u, text)
    if "ntfy" in options:
        cfg = options["ntfy"]
        url = cfg["url"]
        parts = endpoint(url, local=True)
        require(re.fullmatch("/[A-Za-z0-9_-]{1,64}", parts.path) and not parts.query, "Invalid ntfy topic")
        token = secret(cfg["token_env"], 12) if "token_env" in cfg else None
        tls = ssl.create_default_context(cafile=cfg.get("ca_file"))
        targets[hashlib.sha256(url.encode()).hexdigest()] = lambda text: request(
            url, text.encode(), media="text/plain; charset=utf-8", token=token, tls=tls)
    return bots, targets


ASSETS = {"/": ("index.html", "text/html"), "/panel.js": ("panel.js", "text/javascript"),
          "/panel.css": ("panel.css", "text/css")}


EXTENSIONS = ("ops","iot")
for stem in EXTENSIONS:
    for ext,mime in (("html","text/html"),("css","text/css"),("js","text/javascript")):
        name = f"{stem}.{ext}"
        if Path(__file__).with_name(name).is_file():
            ASSETS["/"+name]=(name,mime)


class Panel(http.server.BaseHTTPRequestHandler):
    def setup(self):
        super().setup()
        self.connection.settimeout(10)

    def log_message(self, *args):
        pass

    def reply(self, status, data, mime="application/json"):
        if not isinstance(data, bytes):
            data = json.dumps(data).encode()
        self.send_response(status)
        self.send_header("Content-Type", mime if mime == "application/pdf" else mime + "; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Security-Policy", "default-src 'self'; base-uri 'none'; frame-ancestors 'none'; form-action 'none'")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Referrer-Policy", "no-referrer")
        self.end_headers()
        self.wfile.write(data)

    def parse_request(self):
        if not super().parse_request():
            return False
        port = self.server.server_port
        if self.headers.get("Host") not in (f"127.0.0.1:{port}", f"localhost:{port}"):
            self.reply(403, {})
            return False
        return True

    def authorized(self, token):
        auth = self.headers.get("Authorization", "")
        return token and auth.isascii() and secrets.compare_digest(auth, "Bearer " + token)

    def extension(self, post):
        name, _, suffix = self.path[1:].partition("/")
        if name not in EXTENSIONS and self.path!="/metrics":
            return False
        metrics = self.path=="/metrics"
        if metrics:
            name,suffix="ops","metrics"
        key = getattr(self.server,"metrics",None) if metrics else self.server.admin
        if not self.authorized(key):
            self.reply(401,{})
            return True
        extension = getattr(self.server,"extensions",{}).get(name)
        if extension is None:
            self.reply(404,{})
            return True
        try:
            data = None
            if post:
                n=int(self.headers["Content-Length"])
                require(not metrics and 1<=n<=4096 and self.headers.get_content_type()=="application/json")
                data=json.loads(self.rfile.read(n))
                require(type(data) is dict)
            result=extension.handle(suffix,data)
        except (KeyError, ValueError, TypeError, AttributeError, OverflowError, RecursionError):
            self.reply(400,{})
        except Exception as exc:
            logging.warning("Extension failed (%s)",type(exc).__name__)
            self.reply(409,{})
        else:
            if isinstance(result,tuple):
                self.reply(200,*result)
            else:
                self.reply(200,result)
        return True

    def do_GET(self):
        if self.extension(False):
            return
        if self.path=="/monitor":
            if not self.authorized(getattr(self.server,"monitor",None)):
                return self.reply(401,{})
            return self.reply(200,{name:sensors(r.state) for name,r in self.server.routers.items()})
        if self.path=="/extensions" and self.authorized(self.server.admin):
            return self.reply(200,list(getattr(self.server,"extensions",{})))
        if self.path in ASSETS:
            name, mime = ASSETS[self.path]
            return self.reply(200, Path(__file__).with_name(name).read_bytes(), mime)
        if self.path.startswith("/sensors/"):
            if not self.authorized(self.server.ha):
                return self.reply(401, {})
            router = self.server.routers.get(self.path[len("/sensors/"):])
            if router:
                return self.reply(200, sensors(router.state))
        elif self.path == "/routers":
            if not self.authorized(self.server.admin):
                return self.reply(401, {})
            return self.reply(200, {name: dict(r.state, reports=r.events or bool(r.diagnostics_token))
                                    for name, r in self.server.routers.items()})
        elif self.path.startswith("/reports/"):
            if not self.authorized(self.server.admin):
                return self.reply(401, {})
            name = self.path[len("/reports/"):]
            notices = getattr(self.server, "notices", None)
            if name in self.server.routers and notices:
                return self.reply(200, notices.history(name))
        return self.reply(404, {})

    def diagnostic(self):
        # The uploader has a separate, write-only key. The device cannot select a router in JSON.
        notices = getattr(self.server, "notices", None)
        router = next((r for r in self.server.routers.values() if self.authorized(r.diagnostics_token)), None)
        if not notices or not router:
            return self.reply(401, {})

        def unique(pairs):
            result = dict(pairs)
            require(len(pairs) == len(result))
            return result

        try:
            n = int(self.headers["Content-Length"])
            require(1 <= n <= 1024 and self.headers.get_content_type() == "application/json"
                    and not self.headers.get("Transfer-Encoding")
                    and len(self.headers.get_all("Content-Length")) == 1)
            body = self.rfile.read(n)
            require(len(body) == n)
            notices.diagnostic(router, json.loads(body.decode("utf-8"), object_pairs_hook=unique))
        except (ValueError, TypeError, RecursionError):
            return self.reply(400, {})
        except sqlite3.Error:
            return self.reply(503, {})
        self.reply(200, {"ok": True})

    def do_POST(self):
        if self.path == "/v1/diagnostics":
            return self.diagnostic()
        if self.extension(True):
            return
        if self.path != "/action" or not self.authorized(self.server.admin):
            return self.reply(401, {})
        try:
            n = int(self.headers["Content-Length"])
            require(1 <= n <= 256 and self.headers.get_content_type() == "application/json")
            data = json.loads(self.rfile.read(n))
            router = self.server.routers[data["router"]]
            command = data["command"]
            require(command in ("check", "block", "unblock", "reboot", "reset"))
            address = mac(data["address"]) if command in ("block", "unblock") else None
            require(command == "check" or data.get("confirmed") is True)
        except (KeyError, ValueError, TypeError, AttributeError):
            return self.reply(400, {})
        try:
            router.execute(command, address)
        except Exception:
            return self.reply(409, {})
        self.reply(200, {"ok": True})


def start(config_path, check=False):
    cfg = tomllib.loads(config_path.read_text(encoding="utf-8"))
    routers = {name: Router(name, rc) for name, rc in cfg["routers"].items()}
    panel = cfg["panel"]
    port, interval = panel.get("port", 8787), panel.get("interval", 60)
    require(1024 <= port <= 65535 and 15 <= interval <= 600 and 1 <= len(routers) <= 32,
            "Invalid port, interval or router count")
    admin = secret(panel["token_env"])
    ha = secret(panel["ha_token_env"]) if "ha_token_env" in panel else None
    keys = [admin, *([ha] if ha else []), *(r.token for r in routers.values()),
            *(r.diagnostics_token for r in routers.values() if r.diagnostics_token),
            *(r.password for r in routers.values() if r.password)]
    keys.extend(secret(cfg[k]["token_env"], 12) for k in ("ntfy", "telegram", "vk")
                if "token_env" in cfg.get(k, {}))
    monitor = secret(panel["monitor_token_env"]) if "monitor_token_env" in panel else None
    if monitor:
        keys.append(monitor)
    metrics = secret(panel["metrics_token_env"]) if "metrics_token_env" in panel else None
    if metrics:
        require("ops" in cfg, "metrics_token_env requires [ops]")
        keys.append(metrics)
    require(len(set(keys)) == len(keys), "Use unique tokens and passwords")
    bots, targets = integrations(cfg, routers)
    extensions = {}
    for name in EXTENSIONS:
        if name in cfg:
            options=dict(cfg[name])
            kwargs = {}
            if name=="ops":
                options["interval"]=interval
                kwargs["telegram"] = next((b for b in bots if b.transport.name == "telegram"), None)
            elif name=="iot":
                options.setdefault("max_age",max(180,3*interval,3*options.get("interval",60)))
            extensions[name]=__import__(name).Extension(options,routers,config_path.with_suffix(f".{name}.sqlite3"),
                                                        targets, **kwargs)
    for ext in extensions.values():
        keys.extend(getattr(ext,"secrets",()))
    require(len(set(keys)) == len(keys), "Use unique tokens and passwords")
    if check:
        print(f"Configuration OK · {len(routers)} routers · {len(bots)} bots · {len(targets)} destinations")
        return
    with http.server.ThreadingHTTPServer(("127.0.0.1", port), Panel) as server:
        server.admin, server.ha, server.routers = admin, ha, routers
        server.extensions, server.metrics, server.monitor = extensions, metrics, monitor
        for ext in extensions.values():
            ext.start()
        monitor_events = any(r.events or r.diagnostics_token for r in routers.values())
        notices = (Notices(config_path.with_suffix(".sqlite3"), targets, routers, bots)
                   if targets or monitor_events or "incidents" in cfg else None)
        server.notices = notices
        for router in routers.values():
            threading.Thread(target=poll, args=(router, notices, interval, tuple(extensions.values())), daemon=True).start()
        workers = [*bots]
        if notices:
            workers.append(notices)
            if notices.incidents:
                workers.append(notices.incidents)
        for worker in workers:
            threading.Thread(target=worker.run, daemon=True).start()
        print(f"RouterBox · http://127.0.0.1:{port}/", flush=True)
        server.serve_forever()


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("config", type=Path)
    parser.add_argument("--check", action="store_true", help="validate configuration without network calls")
    args = parser.parse_args()
    os.umask(0o077)
    try:
        start(args.config, args.check)
    except KeyboardInterrupt:
        pass
    except CheckFailed as error:
        raise SystemExit(str(error)) from None
    except FileNotFoundError as error:
        raise SystemExit(f"Missing configuration or CA file · {error.filename}") from None
    except Exception as error:
        raise SystemExit(f"Cannot start ({type(error).__name__}). Check configuration, environment and port.") from None
