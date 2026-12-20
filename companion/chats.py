"""Opt-in Telegram Bot API and VK groups long polling. One consumer per token."""
import datetime as dt
import json
import logging
import re
import secrets
import threading
import time
from urllib.parse import urlencode

from router import chart, diagnosis, endpoint, flag, mac, report, request, require, secret, totals, weekly_report


MENU = {
    "Статистика": "status", "График": "chart", "Клиенты": "clients", "WAN": "wan",
    "Модем": "modem", "Баланс": "balance", "Настройки": "settings", "Журнал": "log",
    "Проверить связь": "check", "Перезапуск модема": "reset", "Перезагрузка": "reboot",
    "Снять лимит": "allow", "Копия": "backup", "Роутеры": "routers",
    "Почему нет интернета?": "why", "За неделю": "weekly"
}
FOLLOWUP = {"Только у меня": "mine", "На всех устройствах": "all"}
FAMILY = "Запросы детей"
DECISIONS = {"Разрешить": True, "Отклонить": False}
WARN = {
    "reboot": "Перезагрузить роутер? Связь прервётся.",
    "reset": "Перезапустить модем? Связь может прерваться.",
    "allow": "Снять лимит до перезагрузки или нового расчётного периода? Возможны расходы.",
    "backup": "Отправить зашифрованную копию с секретами через мессенджер? Файл останется у сервиса.",
    "block": "Заблокировать доступ в интернет для", "unblock": "Разблокировать доступ для"
}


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
        return weekly_report(s, day, router.zone)
    if not s["online"]:
        return "Роутер недоступен."
    if command == "status":
        return report(s)
    if command == "wan":
        return (f"Основной {s['primary']} · резерв {s['backup']} · активный {s['mode']}\n"
                f"Интернет {flag(s['internet'])} · мобильная связь заблокирована {flag(s['blocked'])}")
    if command == "clients":
        lines = ["Клиенты Wi-Fi · /block MAC или /unblock MAC"]
        for addr, client in s["clients"].items():
            info = totals(client) if client["connected"] else "вне сети"
            lines.append(addr + " · " + info + (" · блок" if client["blocked"] else ""))
        return "\n".join(lines)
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

    def __init__(self, transport, config, routers):
        self.transport, self.routers = transport, routers
        def allowlist(ids):
            require(isinstance(ids, list) and all(type(u) is int and 0 < u < 2**52 for u in ids),
                    "Invalid private chat allowlist")
            return set(ids)

        self.users = allowlist(config.get("users", []))
        self.notify = allowlist(config.get("notify", []))
        self.backups = allowlist(config.get("backups", []))
        parents = config.get("parents", {})
        require(isinstance(parents, dict) and parents.keys() <= routers.keys(), "Invalid parents mapping")
        self.parents = {name: allowlist(ids) for name, ids in parents.items()}
        self.guardians = set().union(*self.parents.values())
        require((self.users or self.guardians) and self.backups <= self.users and self.notify <= self.users,
                "Invalid notification or backup recipients")
        self.since = int(time.time())
        self.selected, self.pending, self.last = {}, {}, {}
        self.prompts = {}
        self.prompt_lock = threading.Lock()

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
        if (type(user) is not int or (user not in self.users and user not in self.guardians)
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
        if user in self.guardians:
            if cmd in DECISIONS:
                return self.answer(user, arg, DECISIONS[cmd])
            if cmd == "family" or text == FAMILY or user not in self.users:
                return self.announce(user)
        if cmd == "use":
            selection = self.selected[user] = arg if arg in self.routers else None
            cmd = "status"
        if not selection or cmd == "routers":
            return self.transport.send(user, "Выберите роутер командой /use имя\n" + "\n".join(self.routers),
                                       [["/use " + name] for name in list(self.routers)[:8]])
        router = self.routers[selection]
        prefix = selection + " · "
        labels = [k for k, v in MENU.items() if v != "backup" or (router.password and user in self.backups)]
        if user in self.guardians:
            labels.append(FAMILY)
        rows = [labels[i:i+2] for i in range(0, len(labels), 2)]
        file = None
        try:
            if cmd == "ok":
                require(pending and time.monotonic() < pending[0] and pending[1] == selection
                        and secrets.compare_digest(arg, pending[2]))
                _, _, _, action, addr = pending
                if action == "backup":
                    require(user in self.backups and router.password)
                    file = (selection + ".enc.json", router.execute(action), "application/json")
                    result = "Зашифрованная копия"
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
