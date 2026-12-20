"""Private staff grants and escalation for Companion's critical observations."""
import hashlib
import logging
import re
import secrets
import sqlite3
import time

from router import require

CRITICAL = {
    "online": "Нет ответа от роутера",
    "internet": "Интернет недоступен",
    "mains": "Отключено основное питание",
    "lowBattery": "Низкий заряд ИБП",
}
INBOX = "Инциденты"
ACCEPT = "Принять"


def private_id(channel, number):
    # VK reserves peer IDs starting at two billion for group conversations.
    limit = 2_000_000_000 if channel == "vk" else 2**52
    return type(number) is int and 0 < number < limit


class Incidents:
    """One chain per router, shared by both messengers. IDs are channel-specific."""

    def __init__(self, options, routers):
        config = options["incidents"]
        self.routes = config.get("on_call")
        self.delay = config.get("escalate_after", 300)
        require(type(self.delay) is int and 60 <= self.delay <= 86400, "Invalid escalate_after")
        require(isinstance(self.routes, dict) and self.routes, "Expected incidents.on_call")
        self.staff = {"telegram": set(), "vk": set()}
        self.signatures = {}
        for name, route in self.routes.items():
            require(name in routers and routers[name].events and isinstance(route, list)
                    and 1 <= len(route) <= 16, "On-call routers need events and 1–16 contacts")
            for contact in route:
                require(isinstance(contact, str) and re.fullmatch(r"(telegram|vk)/[1-9][0-9]{0,15}", contact),
                        "Expected messenger/private_id")
                channel, number = contact.split("/")
                require(channel in options and private_id(channel, int(number)), "Invalid staff contact")
                self.staff[channel].add(int(number))
            require(len(set(route)) == len(route), "Duplicate staff contact")
            self.signatures[name] = hashlib.sha256(",".join(route).encode()).hexdigest()

    def bind(self, db, lock, bots):
        self.db, self.lock = db, lock
        self.transports = {bot.transport.name: bot.transport for bot in bots}
        self.fresh = set()
        self.cleanup = 0
        db.executescript("""
            CREATE TABLE IF NOT EXISTS incidents(
                code TEXT PRIMARY KEY, router TEXT, metric TEXT, route TEXT,
                opened INTEGER, position INTEGER, deadline INTEGER, retry INTEGER,
                ack_by TEXT, ack_at INTEGER, closed INTEGER);
            CREATE UNIQUE INDEX IF NOT EXISTS active_incidents ON incidents(router,metric)
                WHERE closed IS NULL;
            CREATE INDEX IF NOT EXISTS incident_history ON incidents(closed);
        """)
        with db:
            # A changed grant invalidates every old button for that router.
            for name, signature in db.execute(
                    "SELECT DISTINCT router,route FROM incidents WHERE closed IS NULL").fetchall():
                if signature != self.signatures.get(name):
                    db.execute("DELETE FROM incidents WHERE router=? AND closed IS NULL", (name,))

    def observe(self, name, metric, failed, stamp):
        """Run in the same transaction as the observed state and notification queue."""
        if name not in self.routes or failed is None:
            return
        self.fresh.add((name, metric))
        if failed:
            self.db.execute("""INSERT OR IGNORE INTO incidents
                (code,router,metric,route,opened,position,retry) VALUES (?,?,?,?,?,0,?)""",
                (secrets.token_hex(8), name, metric, self.signatures[name], stamp, stamp))
        else:
            self.db.execute("""UPDATE incidents SET closed=?
                WHERE router=? AND metric=? AND closed IS NULL""", (stamp, name, metric))

    def active(self):
        return self.db.execute("""SELECT code,router,metric,position,ack_by FROM incidents
            WHERE closed IS NULL ORDER BY opened,code""").fetchall()

    def reply(self, contact, code=None):
        """Check assignment and claim once under the same lock used by escalation."""
        buttons = []
        lines = []
        with self.lock, self.db:
            for key, name, metric, pos, owner in self.active():
                if (name, metric) not in self.fresh or contact not in self.routes[name][:pos+1]:
                    continue
                description = name + " · " + CRITICAL[metric]
                if code is not None:
                    if key == code and not owner:
                        self.db.execute("UPDATE incidents SET ack_by=?,ack_at=? WHERE code=?",
                                        (contact, int(time.time()), key))
                        return "Принято в работу · " + description, [[INBOX], ["Меню"]]
                    continue
                if not owner and len(buttons) < 8:
                    lines.append(description + " · " + key)
                    buttons.append([ACCEPT + " " + key])
                elif owner and len(lines) < 16:
                    lines.append(description + (" · у вас" if contact == owner else " · у коллеги"))
        if code is not None:
            return "Кнопка недействительна. Обновите список.", [[INBOX], ["Меню"]]
        return "\n".join(lines) or "Нет назначенных инцидентов.", buttons + [[INBOX], ["Меню"]]

    def deliver(self, now):
        with self.lock, self.db:
            if now >= self.cleanup:
                self.db.execute("DELETE FROM incidents WHERE closed<=?", (now - 30*86400,))
                self.db.execute("""DELETE FROM incidents WHERE rowid IN (
                    SELECT rowid FROM incidents WHERE closed IS NOT NULL ORDER BY closed DESC
                    LIMIT -1 OFFSET 10000)""")
                self.cleanup = now + 3600
            due = self.db.execute("""SELECT code,router,metric,position,deadline FROM incidents
                WHERE closed IS NULL AND ack_by IS NULL AND (retry<=? OR deadline<=?)
                ORDER BY COALESCE(retry,deadline),opened""", (now, now)).fetchall()
        started = time.monotonic()
        for code, name, metric, pos, deadline in due:
            with self.lock, self.db:
                # Wait for a fresh observation after restart. A recovery or an
                # acknowledgment during another send cancels this dispatch.
                if (name, metric) not in self.fresh:
                    continue
                stamp = now + int(time.monotonic() - started)
                route = self.routes[name]
                if deadline is None or deadline <= stamp:
                    pos += int(deadline is not None)
                    deadline = stamp + self.delay if pos+1 < len(route) else None
                changed = self.db.execute("""UPDATE incidents SET position=?,deadline=?,retry=?
                    WHERE code=? AND closed IS NULL AND ack_by IS NULL""",
                    (pos, deadline, stamp+90, code))
                if not changed.rowcount:
                    continue
            channel, number = route[pos].split("/")
            title = "Эскалация" if pos else "Инцидент"
            text = f"{title} · {name} · {CRITICAL[metric]}\nКод · {code}"
            try:
                self.transports[channel].send(int(number), text, [[ACCEPT + " " + code], [INBOX]])
            except Exception as error:
                logging.warning("Incident delivery deferred (%s)", type(error).__name__)
            else:
                with self.lock, self.db:
                    self.db.execute("UPDATE incidents SET retry=NULL WHERE code=?", (code,))
            if time.monotonic() - started >= 30:
                break

    def run(self):
        # Independent of bulk reports and the ordinary notification queue.
        while True:
            try:
                self.deliver(int(time.time()))
            except sqlite3.Error:
                logging.warning("Cannot access incident queue")
            time.sleep(5)
