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
from router import CheckFailed, Router, endpoint, mac, report, request, require, secret, sensors


class Notices:
    """Persist transitions and an outbox atomically. No chat commands are queued."""

    def __init__(self, db, targets):
        self.targets = targets
        self.lock = threading.Lock()
        self.db = sqlite3.connect(db, check_same_thread=False)
        self.db.executescript("""
            CREATE TABLE IF NOT EXISTS previous (
                router TEXT, metric TEXT, value TEXT, PRIMARY KEY (router, metric)
            );
            CREATE TABLE IF NOT EXISTS queue (
                target TEXT, due INTEGER, expires INTEGER, message TEXT
            );
        """)

    def observe(self, router, state, now):
        day = now.date()
        with self.lock, self.db:
            def changed(metric, value, first):
                if value is None:
                    return False
                prev = self.db.execute("SELECT value FROM previous WHERE router=? AND metric=?",
                                       (router.name, metric)).fetchone()
                if prev and prev[0] == str(value):
                    return False
                self.db.execute("INSERT OR REPLACE INTO previous VALUES (?,?,?)",
                                (router.name, metric, str(value)))
                return first or prev is not None

            def enqueue(message):
                text = f"{router.name} · {now:%d.%m %H:%M}\n{message}"
                stamp = int(now.timestamp())
                self.db.executemany("INSERT INTO queue VALUES (?,?,?,?)",
                                    [(target, stamp, stamp + 86400, text) for target in self.targets])

            if router.events:
                if changed("online", state["online"], not state["online"]):
                    enqueue("Роутер снова доступен" if state["online"] else "Нет ответа от роутера")
                if changed("mains", state.get("mains"), state.get("mains") is False):
                    enqueue("Питание от сети восстановлено" if state["mains"] else "Отключено основное питание")
                if changed("internet", state.get("internet"), state.get("internet") is False):
                    enqueue("Интернет доступен" if state["internet"] else "Интернет недоступен")
                if changed("lowBattery", state.get("lowBattery"), True) and state["lowBattery"]:
                    enqueue("Низкий заряд ИБП")
                if changed("warning", state.get("warning"), True) and state["warning"]:
                    enqueue("Мобильный трафик приближается к лимиту")
                if changed("mode", state.get("mode"), False):
                    enqueue("Смена WAN · " + state["mode"])
                if changed("blocked", state.get("blocked"), state.get("blocked") is True):
                    enqueue("Мобильная связь заблокирована" if state["blocked"] else "Мобильная связь разрешена")
            if (router.daily and now.strftime("%H:%M") >= router.daily
                    and changed("daily", day, True)):
                enqueue("Ежедневный отчёт\n" + report(state, day - dt.timedelta(days=1)))
            if router.expiry:
                days = (router.expiry - day).days
                if 0 < days <= router.lead and changed("sim", router.expiry, True):
                    enqueue(f"Оплата SIM действует до {router.expiry:%d.%m.%Y}. Осталось дней · {days}")
                if days <= 0 and changed("expired", router.expiry, True):
                    enqueue(f"Срок оплаты SIM истёк {router.expiry:%d.%m.%Y}. Проверьте баланс и обновите дату.")

    def deliver(self, now):
        with self.lock, self.db:
            self.db.execute("DELETE FROM queue WHERE expires<=?", (now,))
            rows = self.db.execute("SELECT rowid,target,message FROM queue WHERE due<=? ORDER BY rowid LIMIT 32",
                                   (now,)).fetchall()
        for key, target, text in rows:
            try:
                if target in self.targets:
                    self.targets[target](text)
            except Exception as error:
                logging.warning("Notification deferred (%s)", type(error).__name__)
                with self.lock, self.db:
                    self.db.execute("UPDATE queue SET due=? WHERE rowid=?", (now+90, key))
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
    for transport in (Telegram, VK):
        if transport.name not in options:
            continue
        cfg = options[transport.name]
        bot = Bot(transport(cfg), cfg, routers)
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
            return self.reply(200, {name: r.state for name, r in self.server.routers.items()})
        return self.reply(404, {})

    def do_POST(self):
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
            if name=="ops":
                options["interval"]=interval
            elif name=="iot":
                options.setdefault("max_age",max(180,3*interval,3*options.get("interval",60)))
            extensions[name]=__import__(name).Extension(options,routers,config_path.with_suffix(f".{name}.sqlite3"),targets)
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
        notices = Notices(config_path.with_suffix(".sqlite3"), targets) if targets else None
        for router in routers.values():
            threading.Thread(target=poll, args=(router, notices, interval, tuple(extensions.values())), daemon=True).start()
        for worker in bots + ([notices] if notices else []):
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
