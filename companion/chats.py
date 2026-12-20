"""Opt-in Telegram Bot API and VK groups long polling. One consumer per token."""
import datetime as dt
import json
import logging
import re
import secrets
import threading
import time
from urllib.parse import urlencode
from zoneinfo import ZoneInfo

from incidents import ACCEPT, INBOX, private_id
from router import chart, diagnosis, endpoint, flag, internet, mac, report, request, require, secret, support_file, totals


MENU = {
    "Статистика": "status", "График": "chart", "Клиенты": "clients", "WAN": "wan",
    "Модем": "modem", "Баланс": "balance", "Настройки": "settings", "Журнал": "log",
    "Проверить связь": "check", "Перезапуск модема": "reset", "Перезагрузка": "reboot",
    "Снять лимит": "allow", "Копия": "backup", "Роутеры": "routers", "Все роутеры": "fleet",
    "Почему нет интернета?": "why", "За неделю": "weekly", "Для поддержки": "support",
    "Сеть": "network", "Отчёты": "reports", "Управление": "actions", INBOX: "incidents"
}
SECTIONS = {
    "network": [["WAN", "Модем"], ["Клиенты", "Настройки"], ["Проверить связь", "Баланс"]],
    "reports": [["График", "За неделю"], ["Журнал", "Для поддержки"]],
    "actions": [["Перезапуск модема", "Перезагрузка"], ["Снять лимит"]]
}
FOLLOWUP = {"Только у меня": "mine", "На всех устройствах": "all"}
FAMILY = "Запросы детей"
DECISIONS = {"Разрешить": True, "Отклонить": False}
WARN = {
    "reboot": "Перезагрузить роутер? Связь прервётся.",
    "reset": "Перезапустить модем? Связь может прерваться.",
    "allow": "Снять лимит до перезагрузки или нового расчётного периода? Возможны расходы.",
    "backup": "Отправить зашифрованную копию с секретами через мессенджер? Файл останется у сервиса.",
    "support": ("Создать обезличенный JSON с версией, состоянием каналов, сигналом, питанием и "
                "числом сбоев? Файл поступит только в этот чат. Проверьте его перед передачей."),
    "block": "Заблокировать доступ в интернет для", "unblock": "Разблокировать доступ для"
}


def pages(items, command, arg):
    page = int(arg) if re.fullmatch("[1-9][0-9]{0,2}", arg) else 1
    offset = 8 * (page - 1)
    if offset >= len(items):
        page, offset = 1, 0
    links = []
    if page > 1:
        links.append(f"/{command} {page-1}")
    if offset + 8 < len(items):
        links.append(f"/{command} {page+1}")
    shown = items[offset:offset+8]
    return shown, [[label] for label in shown] + ([links] if links else []) + [["Меню"]]


def multipart(data, field, filename, content, media):
    boundary = secrets.token_hex(20)
    parts = []
    for k, v in data.items():
        parts.append(f'--{boundary}\r\nContent-Disposition: form-data; name="{k}"\r\n\r\n{v}\r\n'.encode())
    parts.append((f'--{boundary}\r\nContent-Disposition: form-data; name="{field}"; '
                  f'filename="{filename}"\r\nContent-Type: {media}\r\n\r\n').encode())
    parts += [content, f"\r\n--{boundary}--\r\n".encode()]
    return {"data": b"".join(parts), "media": "multipart/form-data; boundary=" + boundary}


def vk_service(url, upload=False):
    host = endpoint(url).hostname
    domains = (".vk.com", ".vk.ru") + ((".userapi.com", ".vkuserphoto.ru") if upload else ())
    require(host.endswith(domains))
    return url


class VK:
    name = "vk"

    def __init__(self, cfg):
        self.token = secret(cfg["token_env"])
        self.group = cfg["group_id"]
        require(type(self.group) is int and self.group > 0, "Expected VK group ID")
        self.poll = None

    def api(self, method, **kwargs):
        data = urlencode(dict(kwargs, access_token=self.token, v="5.199")).encode()
        return request("https://api.vk.com/method/" + method, data,
                       media="application/x-www-form-urlencoded")["response"]

    def updates(self):
        if not self.poll:
            self.poll = self.api("groups.getLongPollServer", group_id=self.group)
        server = self.poll
        query = urlencode(dict(act="a_check", key=server["key"], ts=server["ts"], wait=20))
        result = request(vk_service(server["server"]) + "?" + query, timeout=30)
        if result.get("failed") in (2, 3):
            self.poll = None
            return
        server["ts"] = result["ts"]
        for update in result.get("updates", []):
            if update.get("type") != "message_new" or update.get("group_id") != self.group:
                continue
            msg = update.get("object", {}).get("message", {})
            if (not msg.get("out") and msg.get("peer_id") == msg.get("from_id")
                    and not msg.get("fwd_messages") and not msg.get("reply_message")
                    and not msg.get("update_time") and not msg.get("attachments")):
                yield msg.get("from_id"), msg.get("conversation_message_id"), msg

    def send(self, user, text, rows=None, file=None):
        data = dict(peer_id=user, random_id=secrets.randbelow(2147483646)+1, message=text[:3800])
        if rows:
            buttons = [[{"action": {"type": "text", "label": label}} for label in row] for row in rows]
            data["keyboard"] = json.dumps({"one_time": False, "buttons": buttons}, ensure_ascii=False)
        if file:
            name, content, media = file
            photo = media == "image/png"
            service = "photos" if photo else "docs"
            url = self.api(service + ".getMessagesUploadServer", peer_id=user)["upload_url"]
            response = request(vk_service(url, upload=True),
                               **multipart({}, "photo" if photo else "file", name, content, media))
            if photo:
                item = self.api("photos.saveMessagesPhoto", photo=response["photo"],
                                server=response["server"], hash=response["hash"])[0]
            else:
                item = self.api("docs.save", file=response["file"], title=name)["doc"]
            kind = "photo" if photo else "doc"
            data["attachment"] = f"{kind}{int(item['owner_id'])}_{int(item['id'])}"
            if item.get("access_key"):
                require(re.fullmatch("[a-zA-Z0-9_-]+", item["access_key"]))
                data["attachment"] += "_" + item["access_key"]
        self.api("messages.send", **data)


class Telegram:
    name = "telegram"

    def __init__(self, cfg):
        token = secret(cfg["token_env"])
        require(re.fullmatch("[0-9]+:[A-Za-z0-9_-]+", token), "Invalid Telegram token")
        self.url = "https://api.telegram.org/bot" + token + "/"
        self.offset = -1  # discard backlog on startup

    def updates(self):
        data = dict(offset=self.offset, timeout=20, limit=1 if self.offset < 0 else 20,
                    allowed_updates=["message"])
        result = request(self.url + "getUpdates", data, timeout=30)
        require(result.get("ok"))
        for update in result["result"]:
            self.offset = update["update_id"] + 1
            msg = update.get("message", {})
            who, chat = msg.get("from", {}), msg.get("chat", {})
            if (chat.get("type") == "private" and chat.get("id") == who.get("id")
                    and who.get("is_bot") is False and not msg.get("edit_date")
                    and not any(k.startswith("forward_") or k in ("sender_chat", "via_bot", "business_connection_id")
                                for k in msg)):
                yield who["id"], msg.get("message_id"), msg

    def send(self, user, text, rows=None, file=None):
        data = {"chat_id": user, "protect_content": True}
        if rows:
            data["reply_markup"] = {"keyboard": rows, "resize_keyboard": True}
        if file:
            name, content, media = file
            photo = media == "image/png"
            method = "sendPhoto" if photo else "sendDocument"
            args = multipart({"chat_id": user, "caption": text[:1000], "protect_content": str(photo).lower()},
                             "photo" if photo else "document", name, content, media)
        else:
            method = "sendMessage"
            args = {"data": dict(data, text=text[:3800])}
        require(request(self.url + method, **args).get("ok"))


def describe(command, router):
    s = router.state
    if command == "weekly":
        day = dt.datetime.fromtimestamp(time.time(), router.zone).date()
        return router.weekly_text(s, day)
    if not s["online"]:
        return "Роутер недоступен."
    if command == "status":
        return report(s)
    if command == "wan":
        return (f"Основной {s['primary']} · резерв {s['backup']} · активный {s['mode']}\n"
                f"Интернет {flag(s['internet'])} · мобильная связь заблокирована {flag(s['blocked'])}")
    if command == "settings":
        cfg = s["settings"]
        return (f"Автовосстановление {flag(cfg['watchdog'])} · фильтр DNS {flag(cfg['adblock'])}\n"
                f"Умный выбор WAN {flag(cfg['smart'])} · лимит {s['limit']} МиБ")
    if command == "modem":
        return "\n".join(f"{k.upper()} {v} " + ("дБм" if k in ("rssi", "rsrp") else "дБ")
                         for k, v in dict(s["modem"], rssi=s["rssi"]).items() if v is not None) or "Нет сигнала."
    if command == "log":
        entries = []
        for event in s["outages"]:
            at = dt.datetime.fromtimestamp(event["start"] or 0, router.zone)
            entries.append(f"{at:%d.%m %H:%M} · {event['reason']} · {event['seconds']} с")
        return "\n".join(entries) or "Журнал пуст."
    return "Выберите действие в меню. Для смены роутера отправьте /use имя."


class Bot:
    """Private administrator contexts and independent parent grants per router."""

    def __init__(self, transport, config, routers, incidents=None, interval=60):
        self.transport, self.routers = transport, routers
        self.max_age = 2*interval + 30
        self.rollouts = None
        self.incidents = incidents
        self.staff = incidents.staff[transport.name] if incidents else set()
        self.hours = None
        if "quiet_hours" in config:
            value = config["quiet_hours"]
            clock = r"(?:[01][0-9]|2[0-3]):[0-5][0-9]"
            require(isinstance(value, str) and re.fullmatch(clock + "-" + clock, value)
                    and value[:5] != value[6:], "Invalid quiet_hours")
            self.hours = value.split("-")
            self.zone = ZoneInfo(config.get("quiet_timezone", "UTC"))

        def allowlist(ids):
            require(isinstance(ids, list) and all(private_id(transport.name, u) for u in ids),
                    "Invalid private chat allowlist")
            return set(ids)

        self.users = allowlist(config.get("users", []))
        self.notify = allowlist(config.get("notify", []))
        self.backups = allowlist(config.get("backups", []))
        parents = config.get("parents", {})
        require(isinstance(parents, dict) and parents.keys() <= routers.keys(), "Invalid parents mapping")
        self.parents = {name: allowlist(ids) for name, ids in parents.items()}
        self.guardians = set().union(*self.parents.values())
        require((self.users or self.guardians or self.staff)
                and self.backups <= self.users and self.notify <= self.users,
                "Invalid notification or backup recipients")
        self.since = int(time.time())
        self.selected, self.pending, self.last = {}, {}, {}
        self.prompts = {}
        self.prompt_lock = threading.Lock()

    def muted(self, stamp):
        if not self.hours:
            return False
        start, end = self.hours
        at = dt.datetime.fromtimestamp(stamp, self.zone).strftime("%H:%M")
        return start <= at < end if start < end else at >= start or at < end

    def menu(self, user, selected=True):
        rows = []
        if selected and user in self.users:
            rows.extend([["Статистика", "Сеть"], ["Отчёты", "Управление"],
                         ["Почему нет интернета?"], ["Роутеры", "Все роутеры"]])
        roles = [label for label, group in ((FAMILY, self.guardians), (INBOX, self.staff)) if user in group]
        if roles:
            rows.append(roles)
        return rows

    def overview(self):
        now = time.time()
        lines, online = [], 0
        for name, router in self.routers.items():
            state = router.state
            if not state["online"]:
                status = "нет ответа"
            elif not 0 <= now - state["at"] <= self.max_age:
                status = "устарели данные"
            else:
                online += 1
                status = (f"{state['mode']} · интернет {flag(internet(state))} · "
                          f"питание от сети {flag(state['mains'])}")
            lines.append(name + " · " + status)
        return f"Доступны {online}/{len(lines)}\n" + "\n".join(lines)

    def announce(self, recipient=None):
        """Push once per parent, or redisplay their own active requests on /family."""
        found = False
        unavailable = []
        with self.prompt_lock:
            now = time.monotonic()
            self.prompts = {k: p for k, p in self.prompts.items() if p[2] > now}
        for name, parents in self.parents.items():
            if recipient is not None and recipient not in parents:
                continue
            requests = self.routers[name].family
            if requests is None:
                unavailable.append(name)
                continue
            for key, (profile, expires) in requests.items():
                for user in (parents if recipient is None else [recipient]):
                    ident = user, name, key
                    with self.prompt_lock:
                        prompt = self.prompts.get(ident)
                        if prompt and (recipient is None or prompt[1] != profile):
                            continue
                        code, _, end = prompt or (secrets.token_hex(8), profile, expires)
                        left = int(min(end, expires) - time.monotonic())
                        if left < 1:
                            continue
                        self.prompts[ident] = (code, profile, end)
                    # Bind each reply to a particular prompt. Raw request IDs
                    # stay on the server, even with multiple pending requests.
                    rows = [[decision + " " + code] for decision in DECISIONS] + [[FAMILY]]
                    text = (f"{name} · профиль {profile} просит +30 минут. Осталось до {left} с.\n"
                            f"Код кнопок · {code}. Проверьте профиль перед ответом.")
                    try:
                        self.transport.send(user, text, rows)
                        found = True
                    except Exception as error:
                        logging.warning("Parent notification failed (%s)", type(error).__name__)
                        with self.prompt_lock:
                            self.prompts.pop(ident, None)
        if recipient is not None and not found:
            text = ("Проверьте связь и разрешение на запросы детей · " + ", ".join(unavailable)
                    if unavailable else "Нет активных запросов детей.")
            self.transport.send(recipient, text, [[FAMILY], ["Меню"]])

    def answer(self, user, code, approve):
        with self.prompt_lock:
            ident = next((k for k, p in self.prompts.items() if k[0] == user and p[0] == code), None)
            if ident:
                _, profile, deadline = self.prompts.pop(ident)
        if not ident:
            return self.transport.send(user, "Кнопка недействительна. Обновите список запросов.", [[FAMILY]])
        _, name, key = ident
        try:
            require(user in self.parents[name])
            self.routers[name].answer(key, profile, deadline, approve)
            result = "Разрешено +30 минут." if approve else "Запрос отклонён."
        except Exception:
            result = "Ответ не подтверждён. Проверьте запрос в панели роутера."
        self.transport.send(user, f"{name} · профиль {profile} · {result}", [[FAMILY], ["Меню"]])

    def watch_family(self):
        while True:
            self.announce()
            time.sleep(15)

    def receive(self, user, message_id, msg):
        date, text = msg.get("date"), msg.get("text")
        if (type(user) is not int or (user not in self.users and user not in self.guardians and user not in self.staff)
                or type(date) is not int
                or type(message_id) is not int or message_id <= self.last.get(user, 0)
                or date < self.since or not 0 <= time.time()-date <= 60
                or not isinstance(text, str) or not 0 < len(text.strip()) <= 128):
            return
        self.last[user] = message_id
        selection = self.selected.get(user, next(iter(self.routers)) if len(self.routers) == 1 else None)
        text = text.strip()
        pending = self.pending.pop(user, None)
        cmd, _, arg = MENU.get(text, FOLLOWUP.get(text, text.removeprefix("/"))).partition(" ")
        if user in self.staff and cmd in ("incidents", "ack", ACCEPT):
            contact = f"{self.transport.name}/{user}"
            reply, rows = self.incidents.reply(contact, None if cmd == "incidents" else arg)
            return self.transport.send(user, reply, rows)
        if user in self.guardians:
            if cmd in DECISIONS:
                return self.answer(user, arg, DECISIONS[cmd])
            if cmd == "family" or text == FAMILY or (user not in self.users and user not in self.staff):
                return self.announce(user)
        if user not in self.users:
            return self.transport.send(user, "Выберите раздел.", self.menu(user))
        if cmd == "fleet":
            return self.transport.send(user, self.overview(), self.menu(user))
        if self.rollouts and cmd in ("approve", "reject"):
            result = self.rollouts.decide(user, arg, cmd == "approve")
            return self.transport.send(user, result, self.menu(user))
        if cmd == "use":
            selection = self.selected[user] = arg if arg in self.routers else None
            cmd = "status"
        if not selection or cmd == "routers":
            _, choices = pages(["/use " + name for name in self.routers], "routers", arg)
            return self.transport.send(user, "Выберите роутер или отправьте /use имя. Общий статус · /fleet",
                                       choices if selection else choices[:-1] + self.menu(user, False))
        rows = self.menu(user)
        router = self.routers[selection]
        prefix = selection + " · "
        file = None
        try:
            if cmd in SECTIONS:
                rows = SECTIONS[cmd].copy()
                if cmd == "actions" and router.password and user in self.backups:
                    rows.append(["Копия"])
                rows.append(["Меню"])
                result = "Выберите действие."
            elif cmd == "clients" and router.state["online"]:
                clients = router.state["clients"]
                buttons = [("/unblock " if item["blocked"] else "/block ") + addr
                           for addr, item in clients.items()]
                shown, rows = pages(buttons, cmd, arg)
                lines = ["Клиенты Wi-Fi · /block для блокировки, /unblock для снятия"]
                for button in shown:
                    addr = button.split()[1]
                    client = clients[addr]
                    info = totals(client) if client["connected"] else "вне сети"
                    lines.append(addr + " · " + info + (" · блок" if client["blocked"] else ""))
                result = "\n".join(lines) if shown else "Нет клиентов."
            elif cmd == "ok":
                require(pending and time.monotonic() < pending[0] and pending[1] == selection
                        and secrets.compare_digest(arg, pending[2]))
                _, _, _, action, addr = pending
                if action == "backup":
                    require(user in self.backups and router.password)
                    file = (selection + ".enc.json", router.execute(action), "application/json")
                    result = "Зашифрованная копия"
                elif action == "support":
                    file = ("diagnostics.json", support_file(router.state), "application/json")
                    prefix = ""
                    result = "Диагностика RouterBox"
                else:
                    result = router.execute(action, addr)
            elif cmd in WARN:
                addr = None
                if cmd in ("block", "unblock"):
                    addr = mac(arg)
                    require(addr in router.state.get("clients", {}))
                if cmd == "backup":
                    require(user in self.backups and router.password)
                if cmd == "allow":
                    require(router.state.get("blocked") and not router.state.get("roamingBlocked"))
                code = secrets.token_hex(5)
                self.pending[user] = (time.monotonic()+45, selection, code, cmd, addr)
                rows = [["/ok " + code], ["Отмена"]]
                result = WARN[cmd] + (" " + addr if addr else "") + "\nПодтвердите в течение 45 с."
            elif cmd in ("why", "mine", "all"):
                result = diagnosis(router.state, cmd)
                rows = [list(FOLLOWUP), ["Проверить связь", "WAN"], ["Почему нет интернета?", "Меню"]]
            elif cmd == "chart":
                file = ("traffic.png", chart(router.state["daily"]), "image/png")
                result = "Трафик за последние дни"
            elif cmd in ("balance", "check"):
                result = router.execute(cmd)
            else:
                result = describe(cmd, router)
        except Exception:
            result = "Команда недоступна. Проверьте параметры, подтверждение и состояние роутера."
        self.transport.send(user, prefix + result, rows, file)
        if file and cmd == "ok":
            self.transport.send(user, prefix + "Меню", rows)

    def run(self):
        if self.guardians:
            threading.Thread(target=self.watch_family, daemon=True).start()
        while True:
            try:
                for update in self.transport.updates():
                    self.receive(*update)
            except Exception as error:
                # Never log URLs (bot and long poll secrets) or response bodies.
                logging.warning("%s poll/send error (%s)", self.transport.name, type(error).__name__)
                time.sleep(10)
