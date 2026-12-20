"""No network, bot accounts or live routers. Exercise the companion end to end with fixtures."""
import datetime as dt
import json
from pathlib import Path
import sqlite3
import tempfile
import unittest
from unittest.mock import Mock, patch
from urllib.parse import parse_qs
from zoneinfo import ZoneInfo

from chats import Bot
from router import Router, project, weekly_report
from service import Notices, integrations
from test_companion import Base, EXTRA, RC, STATUS, TG, TS, VKCFG

REQUEST = dict(id="0123456789abcdef", minutes=30, profile=3, left=400)
FAMILY = dict(EXTRA, family=dict(requests=[REQUEST]))
NOW = dt.datetime.fromtimestamp(TS, dt.timezone.utc)


class Requests(Base):
    def setUp(self):
        super().setUp()
        self.api = self.device.api = Mock()
        self.clock = self.enterContext(patch("time.monotonic", return_value=1000))
        self.number = 0
        self.bot = Bot(Mock(), dict(TG, parents={"home": [64, 65]}), self.routers)

    def poll(self, extra=FAMILY):
        self.api.side_effect = [STATUS, extra]
        self.device.poll()
        self.api.reset_mock(side_effect=True)

    def say(self, text, user=64, bot=None):
        self.number += 1
        (bot or self.bot).receive(user, self.number, dict(date=TS, text=text))

    def test_roles(self):
        for parents in ([], {"missing": [64]}, {"home": [True]}, {"home": [-1]}):
            with self.assertRaises(ValueError):
                Bot(Mock(), dict(TG, parents=parents), self.routers)
        bot = Bot(Mock(), dict(users=[], parents={"home": [64]}), self.routers)
        self.poll()
        self.say("/start", bot=bot)
        self.assertIn("профиль 3", bot.transport.send.call_args.args[1])
        with patch.object(self.device, "execute") as execute:
            for cmd in ("/balance", "/check", "/allow", "/reboot", "/clients", "/status", "/backup"):
                self.say(cmd)
            execute.assert_not_called()
            self.assertFalse(self.bot.pending)
            self.assertNotIn("02:03:04", str(self.bot.transport.send.call_args_list))

    def test_auto_push_one_shot_and_scope(self):
        bots, targets = integrations(dict(telegram=dict(TG, parents={"home": [64]}),
                                          vk=dict(VKCFG, parents={"home": [64]})), self.routers)
        self.assertEqual(set(targets), {"telegram/43", "vk/43"})
        self.poll()
        self.assertNotIn(REQUEST["id"], json.dumps([self.device.state, self.device.extra]))
        for bot in bots:
            bot.transport.send = Mock()
            bot.announce()
            bot.announce()
            bot.transport.send.assert_called_once()
            user, text, rows = bot.transport.send.call_args.args
            self.assertEqual(user, 64)
            self.assertIn("+30", text)
            self.assertIn("профиль 3", text)
            self.assertNotIn(REQUEST["id"], text + str(rows))
        code = bots[0].transport.send.call_args.args[2][0][0]
        code2 = bots[1].transport.send.call_args.args[2][0][0]
        self.say(code, bot=bots[1])
        self.say(code, user=42, bot=bots[0])
        self.api.assert_not_called()
        self.api.side_effect = [FAMILY, {"ok": True}]
        self.say(code, bot=bots[0])
        self.say(code, bot=bots[0])
        self.say(code2, bot=bots[1])
        self.assertEqual(self.api.call_count, 2)
        self.api.assert_called_with("/router/extra", dict(module="family", op="answer",
                                                         id=REQUEST["id"], approve=True))

    def test_private_keyboards_and_router_binding(self):
        second = Router("work", RC)
        self.routers[second.name] = second
        second.api = Mock(side_effect=[STATUS, FAMILY])
        second.poll()
        self.poll()
        bots, _ = integrations(dict(telegram=dict(TG, parents={"home": [42]}),
                                    vk=dict(VKCFG, parents={"work": [42]})), self.routers)
        with patch("chats.request", side_effect=[{"ok": True}, {"response": 1}]) as req:
            for bot in bots:
                bot.announce()
        self.assertEqual(req.call_count, 2)
        telegram = req.call_args_list[0].kwargs["data"]
        vk = parse_qs(req.call_args_list[1].args[1].decode())
        self.assertTrue(telegram["protect_content"])
        self.assertEqual(telegram["chat_id"], 42)
        self.assertEqual(vk["peer_id"], ["42"])
        self.assertIn("home", telegram["text"])
        self.assertIn("work", vk["message"][0])
        button = json.loads(vk["keyboard"][0])["buttons"][1][0]["action"]["label"]
        bots[1].transport.send = Mock()
        second.api.reset_mock(side_effect=True)
        second.api.side_effect = [FAMILY, {"ok": True}]
        self.say("/use home", 42, bots[1])
        self.say(button, 42, bots[1])
        self.api.assert_not_called()
        second.api.assert_called_with("/router/extra", dict(module="family", op="answer",
                                                            id=REQUEST["id"], approve=False))

    def test_decline_and_ambiguous_delivery(self):
        self.poll()
        self.say("/family")
        decline = self.bot.transport.send.call_args.args[2][1][0]
        self.say(decline, 65)
        self.api.assert_not_called()
        self.api.side_effect = [FAMILY, TimeoutError()]
        self.say(decline)
        self.say(decline)
        self.assertEqual(self.api.call_count, 2)
        self.api.assert_called_with("/router/extra", dict(module="family", op="answer",
                                                         id=REQUEST["id"], approve=False))
        self.poll()
        self.bot.transport.send.reset_mock()
        self.bot.announce()
        self.bot.transport.send.assert_not_called()

    def test_revalidate_permission_and_expiry(self):
        self.poll()
        self.say("/family")
        code = self.bot.transport.send.call_args.args[2][0][0]
        self.api.side_effect = [EXTRA]
        self.say(code)
        self.api.assert_called_once_with("/router/extra")
        self.bot.transport.send.reset_mock()
        self.bot.announce()
        self.bot.transport.send.assert_not_called()
        self.poll(dict(EXTRA, family=dict(requests=[dict(REQUEST, id="ab"*8)])))
        self.say("/family")
        code = self.bot.transport.send.call_args.args[2][0][0]
        self.clock.return_value += 400
        self.say(code)
        self.api.assert_not_called()

    def test_malformed_telemetry(self):
        for invalid in (dict(minutes=31), dict(id="BROKEN"), dict(profile=True),
                        dict(profile=9), dict(left=601), dict(left=0), dict(left=1.0)):
            self.poll(dict(EXTRA, family=dict(requests=[dict(REQUEST, **invalid)])))
            self.bot.announce()
        self.bot.transport.send.assert_not_called()


class Advice(Base):
    def setUp(self):
        super().setUp()
        self.bot = Bot(Mock(), TG, self.routers)
        self.number = 0

    def say(self, text):
        self.number += 1
        self.bot.receive(42, self.number, dict(date=TS, text=text))
        return self.bot.transport.send.call_args.args[1]

    def test_interactive(self):
        with patch.object(self.device, "execute") as execute:
            self.assertIn("устройств", self.say("Почему нет интернета?"))
            self.assertIn("Wi-Fi", self.say("Только у меня"))
            self.assertIn("DNS", self.say("На всех устройствах"))
            for case, phrase in [
                    ({"online": False}, "питание"),
                    (dict(self.state, internet=None), "провер"),
                    (dict(self.state, internet=False, mode="ppp", blocked=True), "лимит"),
                    (dict(self.state, internet=False, mode="ppp", roamingBlocked=True), "роуминг"),
                    (dict(self.state, internet=False, quality=[dict(mode="eth", up=False)]), "кабель"),
                    (dict(self.state, internet=True, outages=[dict(reason="dns", active=True)]), "DNS")]:
                self.device.state = case
                self.assertIn(phrase, self.say("/why"))
            execute.assert_not_called()

    def test_weekly_history_and_advice(self):
        days = [{"date": int((NOW.date()-dt.timedelta(days=i)).strftime("%Y%m%d")),
                 "rx": 1048576, "tx": 524288} for i in range(7, 0, -1)]
        days.append({"date": int(NOW.strftime("%Y%m%d")), "rx": 900000000, "tx": 42})
        self.device.state = project(dict(STATUS, traffic=dict(STATUS["traffic"], daily=days),
                                         outages=[dict(start=TS-86400, reason="dns", seconds=96),
                                                  dict(start=TS-10, reason="link", seconds=5)]), EXTRA)
        text = self.say("/weekly")
        for phrase in ("7/7", "7.0", "3.5", "96 с", "DNS", "Рекомендации"):
            self.assertIn(phrase, text)
        self.assertNotIn("PRIVATE", text)
        self.assertNotIn("101 с", text)
        self.device.state = {"online": False}
        self.assertIn("недоступен", self.say("/weekly"))

    def test_weekly_schedule(self):
        with self.assertRaises(ValueError):
            Router("work", dict(RC, weekly_at="25:00"))
        device = Router("work", dict(RC, weekly_at="08:00"))
        out = []
        notices = Notices(":memory:", {"local": out.append})
        self.addCleanup(notices.db.close)
        monday = (NOW + dt.timedelta(days=7-NOW.weekday())).replace(hour=8, minute=0)
        notices.observe(device, self.state, monday - dt.timedelta(minutes=1))
        notices.observe(device, {"online": False}, monday)
        notices.deliver(int(monday.timestamp()))
        self.assertFalse(out)
        for delta in (1, 2, 24):
            notices.observe(device, self.state, monday + dt.timedelta(hours=delta))
        notices.deliver(int(monday.timestamp()) + 7200)
        self.assertEqual(len(out), 1)
        self.assertIn("Рекомендации", out[0])

    def test_local_dates_and_incomplete_coverage(self):
        zone = ZoneInfo("Europe/Berlin")
        end = dt.datetime(2026, 3, 30, tzinfo=zone)
        start = end - dt.timedelta(days=7)
        outages = [dict(start=start.timestamp()-20, seconds=50, reason="link"),
                   dict(start=end.timestamp()-20, seconds=50, reason="internet"),
                   dict(start=end.timestamp(), seconds=0, reason="switch")]
        text = weekly_report(dict(self.state, outages=outages, warning=True), end.date(), zone)
        for expected in ("0/7", "50 с", "смен WAN 0", "SIM", "неполная"):
            self.assertIn(expected, text)


class Delivery(Base):
    def setUp(self):
        super().setUp()
        self.device.events = True
        self.path = Path(self.enterContext(tempfile.TemporaryDirectory())) / "queue.sqlite3"
        self.out = []

    def queue(self, **targets):
        notices = Notices(self.path, targets or {"local": self.out.append})
        self.addCleanup(notices.db.close)
        return notices

    def test_durable_groups(self):
        queue = self.queue()
        for i in range(8):
            queue.observe(self.device, dict(self.state, internet=bool(i % 2)), NOW+dt.timedelta(seconds=i))
            queue.deliver(TS+i)
        self.assertEqual(len(self.out), 2)
        queue.db.close()
        queue = self.queue()
        queue.deliver(TS+599)
        self.assertEqual(len(self.out), 2)
        queue.deliver(TS+600)
        self.assertEqual(len(self.out), 3)
        self.assertIn("Интернет доступен", self.out[-1])
        self.assertIn("6", self.out[-1])
        queue.observe(self.device, dict(self.state, internet=False), NOW+dt.timedelta(seconds=601))
        queue.deliver(TS+601)
        self.assertEqual(len(self.out), 4)

    def test_unknown_probe_and_physical_failure(self):
        queue = self.queue()
        queue.observe(self.device, dict(self.state, internet=None), NOW)
        queue.deliver(TS)
        self.assertFalse(self.out)
        down = dict(self.state, internet=None, quality=[dict(mode="eth", up=False)])
        queue.observe(self.device, down, NOW+dt.timedelta(seconds=1))
        queue.observe(self.device, down, NOW+dt.timedelta(seconds=2))
        queue.deliver(TS+2)
        self.assertEqual(len(self.out), 1)
        self.assertIn("Интернет недоступен", self.out[0])

    def test_short_battery_warnings(self):
        queue = self.queue()
        for i in range(4):
            queue.observe(self.device, dict(self.state, lowBattery=(i % 2 == 0)), NOW+dt.timedelta(seconds=i))
        queue.deliver(TS+4)
        self.assertEqual(len(self.out), 2)
        queue.deliver(TS+600)
        self.assertIn("Заряд ИБП восстановлен", self.out[-1])
        self.assertIn("изменений · 2", self.out[-1])

    def test_reconnect_and_later_fault(self):
        broken = Mock(side_effect=OSError())
        q = self.queue(local=broken)
        q.observe(self.device, dict(self.state, internet=False), NOW)
        with self.assertLogs(level="WARNING"):
            q.deliver(TS)
        q.targets["local"] = self.out.append
        q.observe(self.device, self.state, NOW+dt.timedelta(seconds=10))
        q.deliver(TS+10)
        self.assertEqual(len(self.out), 2)
        self.assertIn("Отложено", self.out[0])
        q.observe(self.device, dict(self.state, internet=False), NOW+dt.timedelta(seconds=700))
        q.observe(self.device, self.state, NOW+dt.timedelta(seconds=1400))
        q.observe(self.device, dict(self.state, internet=False), NOW+dt.timedelta(seconds=1410))
        q.deliver(TS+1410)
        self.assertEqual(len(self.out), 5)

    def test_disabled_recipients_and_no_secrets(self):
        queue = self.queue()
        queue.observe(self.device, self.state, NOW)
        queue.observe(self.device, project(dict(STATUS, mode="PRIVATE"), FAMILY), NOW)
        queue.observe(self.device, dict(self.state, internet=False), NOW)
        dump = str(list(queue.db.iterdump()))
        self.assertNotIn("PRIVATE", dump)
        self.assertNotIn(REQUEST["id"], dump)
        queue.db.close()
        self.device.events = False
        queue = Notices(self.path, {"local": self.out.append}, self.routers)
        self.addCleanup(queue.db.close)
        queue.deliver(TS+1200)
        self.assertFalse(self.out)

    def test_upgrade_retry_order_expiry_and_redaction(self):
        db = sqlite3.connect(self.path)
        db.execute("CREATE TABLE queue (target TEXT, due INTEGER, expires INTEGER, message TEXT)")
        db.execute("INSERT INTO queue VALUES (?,?,?,?)", ("old", TS, TS+60, "legacy"))
        db.commit()
        db.close()
        broken = Mock(side_effect=OSError("PRIVATE"))
        q = self.queue(slow=broken, ready=self.out.append)
        q.observe(self.device, dict(self.state, internet=False), NOW)
        q.observe(self.device, self.state, NOW+dt.timedelta(seconds=1))
        with self.assertLogs(level="WARNING") as lines:
            q.deliver(TS+1)
        self.assertNotIn("PRIVATE", str(lines.output))
        self.assertNotIn("PRIVATE", str(list(q.db.iterdump())))
        self.assertEqual(len(self.out), 2)
        broken.assert_called_once()
        q.db.close()
        slow = []
        q = self.queue(slow=slow.append, ready=self.out.append)
        q.deliver(TS+90)
        self.assertFalse(slow)
        q.deliver(TS+91)
        self.assertEqual(len(slow), 2)
        self.assertIn("Отложено", slow[0])
        self.assertIn("недоступен", slow[0])
        self.assertIn("доступен", slow[1])
        q.observe(self.device, dict(self.state, mains=False), NOW+dt.timedelta(seconds=92))
        q.deliver(TS+92+86400)
        self.assertEqual(len(slow), 2)
        self.assertEqual(q.db.execute("SELECT COUNT(*) FROM queue").fetchone()[0], 0)


if __name__ == "__main__":
    unittest.main()
