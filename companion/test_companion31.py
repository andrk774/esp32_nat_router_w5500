"""Offline fixtures for private chat controls, on-call duty and planned work."""
import datetime as dt
import json
from pathlib import Path
import sqlite3
import tempfile
import unittest
from unittest.mock import Mock, patch
from urllib.parse import parse_qs

from ops import Extension
from service import Notices, integrations, start
from test_companion import Base, CLIENT, ENV, TG, TS, VKCFG
from test_ops import record


class BotFeatures(Base):
    def setUp(self):
        super().setUp()
        self.device.events = True
        self.path = Path(self.enterContext(tempfile.TemporaryDirectory())) / "queue.sqlite3"
        self.number = 0

    def connect(self, **cfg):
        self.bots, targets = integrations(cfg, self.routers)
        for bot in self.bots:
            bot.transport.send = Mock()
        self.q = Notices(self.path, targets, self.routers, self.bots)
        self.addCleanup(self.q.db.close)

    def say(self, text, user=42, index=0):
        self.number += 1
        bot = self.bots[index]
        bot.receive(user, self.number, dict(date=TS, text=text))
        return bot.transport.send.call_args.args

    def observe(self, stamp, **state):
        self.q.observe(self.device, dict(self.state, **state),
                       dt.datetime.fromtimestamp(stamp, self.device.zone))
        if self.q.incidents:
            self.q.incidents.deliver(stamp)
        self.q.deliver(stamp)

    def test_private_role_menus(self):
        bots, _ = integrations(dict(telegram=TG, vk=VKCFG), self.routers)
        with patch("chats.request", side_effect=[{"ok": True}, {"response": 1}]) as req:
            for bot in bots:
                bot.receive(42, 1, dict(date=TS, text="/menu"))
        telegram = req.call_args_list[0].kwargs["data"]["reply_markup"]["keyboard"]
        vk = parse_qs(req.call_args_list[1].args[1].decode())
        labels = [[b["action"]["label"] for b in row] for row in json.loads(vk["keyboard"][0])["buttons"]]
        self.assertEqual(labels, telegram)
        self.assertIn("Управление", str(labels))
        self.connect(telegram=TG)
        self.assertNotIn("Копия", str(self.say("Управление", 43)[2]))
        self.assertIn("Копия", str(self.say("Управление")[2]))
        buttons = self.say("Клиенты")[2]
        self.assertIn("/block " + CLIENT, str(buttons))
        self.assertIn("/ok ", str(self.say(buttons[0][0])[2]))
        self.say("Меню")
        self.assertFalse(self.bots[0].pending)
        self.routers.update({f"office{i}": self.device for i in range(31)})
        self.assertIn("/routers 2", str(self.say("Роутеры")[2]))
        self.assertIn("/use office30", str(self.say("/routers 4")[2]))

    def test_combined_roles_fit_vk_keyboard(self):
        self.routers.update({f"office{i}": self.device for i in range(31)})
        self.connect(vk=dict(VKCFG, parents={"home": [42]}),
                     incidents=dict(on_call={"home": ["vk/42"]}))
        rows = self.say("/start")[2]
        self.assertLessEqual(len(rows), 10)
        self.assertIn("Инциденты", str(rows))
        self.assertIn("Запросы детей", str(rows))

    def test_support_only_after_confirmation(self):
        self.connect(telegram=TG)
        self.state.update(version="PRIVATE", quality=[dict(mode="PRIVATE", latency="PRIVATE")],
                          outages=[dict(reason="PRIVATE", seconds=123)], modem=dict(rsrp="PRIVATE"))
        warning = self.say("Для поддержки")
        self.assertIsNone(warning[3])
        confirm = warning[2][0][0]
        self.assertIsNone(self.say(confirm, 43)[3])
        self.say(confirm)
        message = self.bots[0].transport.send.call_args_list[-2].args
        self.assertEqual(message[3][0], "diagnostics.json")
        report = json.loads(message[3][1])
        self.assertEqual(report["mode"], "eth")
        self.assertEqual(report["rssi"], -92)
        for secret in ("PRIVATE", "home", CLIENT, *ENV.values()):
            self.assertNotIn(secret, str(message))
        self.assertIsNone(self.say(confirm)[3])

    def test_quiet_time_preserves_critical_and_queued_order(self):
        cfg = dict(TG, quiet_hours="22:00-08:00", quiet_timezone="Europe/Moscow")
        self.connect(telegram=cfg, vk=VKCFG)
        stamp = int(dt.datetime(2026, 12, 30, 19, tzinfo=dt.timezone.utc).timestamp())
        self.observe(stamp, warning=True)
        self.observe(stamp+1, warning=True, internet=False)
        self.observe(stamp+2, warning=False, internet=True)
        tg, vk = [b.transport.send for b in self.bots]
        self.assertEqual(tg.call_count, 2)
        self.assertEqual(vk.call_count, 4)
        self.assertIn("недоступен", tg.call_args_list[0].args[1])
        self.q.db.close()
        self.connect(telegram=cfg, vk=VKCFG)
        send = self.bots[0].transport.send
        self.q.deliver(stamp+35999)
        send.assert_not_called()
        self.q.deliver(stamp+36000)
        self.assertEqual(send.call_count, 2)
        self.assertIn("Отложено", send.call_args_list[0].args[1])
        self.assertIn("снято", send.call_args_list[-1].args[1])

    def test_invalid_config(self):
        for times in ("00:00-00:00", 123, "24:00-17:00"):
            with self.assertRaises(ValueError):
                integrations(dict(telegram=dict(TG, quiet_hours=times)), self.routers)
        for duty in (["unknown/1"], ["vk/12"], ["telegram/0"], ["telegram/1"]*2, [], "telegram/1"):
            with self.assertRaises(ValueError):
                integrations(dict(telegram=TG, incidents=dict(on_call={"home": duty})), self.routers)
        with self.assertRaises(ValueError):
            integrations(dict(vk=VKCFG, incidents=dict(on_call={"home": ["vk/2000000001"]})), self.routers)
        with self.assertRaises(ValueError):
            integrations(dict(vk=dict(VKCFG, users=[42, 43, 2000000001])), self.routers)

    def test_previous_queue_unknown_priority_and_quiet_boundary(self):
        with sqlite3.connect(self.path) as db:
            db.execute("""CREATE TABLE queue(target TEXT, due INTEGER, expires INTEGER,
                           message TEXT, attempts INTEGER, router TEXT, kind TEXT)""")
            for kind in ("events", "daily"):
                db.execute("INSERT INTO queue VALUES(?,?,?,?,?,?,?)",
                           ("telegram/43", TS, TS+86400, kind, 0, "home", kind))
        db.close()
        self.device.daily = "12:00"
        self.connect(telegram=dict(TG, quiet_hours="11:00-13:00"))
        self.q.deliver(TS)
        self.bots[0].transport.send.assert_called_once_with(43, "events")
        self.q.deliver(TS+3600)
        self.assertIn("daily", self.bots[0].transport.send.call_args.args[1])

    def test_check_staff_only_configuration(self):
        path = self.path.with_suffix(".toml")
        path.write_text("""[panel]
token_env="RB_PANEL"
[routers.home]
url="https://home.invalid"
token_env="RB_HOME"
events=true
[telegram]
token_env="TG"
[incidents]
on_call={home=["telegram/51"]}
[ops]
maintenance=true
""")
        with patch("builtins.print"):
            start(path, check=True)
        self.assertFalse(list(path.parent.glob("*.sqlite3")))

    def duty(self):
        self.connect(telegram=dict(token_env="TG", quiet_hours="01:00-23:00"),
                     vk=dict(token_env="VK", group_id=100),
                     incidents=dict(on_call={"home": ["telegram/51", "vk/51"]}, escalate_after=60))

    def test_on_call_and_ack_same_id_different_chats(self):
        self.duty()
        self.observe(TS, internet=False)
        first, second = [b.transport.send for b in self.bots]
        first.assert_called_once()
        button = first.call_args.args[2][0][0]
        self.assertIn("Принять ", button)
        self.assertNotIn("Принято", self.say(button, 51, 1)[1])
        with patch.object(self.device, "execute") as execute:
            self.assertNotIn(CLIENT, str(self.say("/clients", 51)))
            self.say("/support", 51)
            self.say("/reboot", 51)
            execute.assert_not_called()
            self.assertFalse(self.bots[0].pending)
        second.reset_mock()
        self.q.incidents.deliver(TS+59)
        second.assert_not_called()
        self.q.db.close()
        self.duty()
        self.observe(TS+60, internet=False)
        second = self.bots[1].transport.send
        second.assert_called_once()
        self.assertIn("Принято", self.say(second.call_args.args[2][0][0], 51, 1)[1])
        self.assertNotIn("Принято", self.say(button, 51)[1])
        self.q.db.close()
        self.duty()
        self.observe(TS+150, internet=False)
        for bot in self.bots:
            bot.transport.send.assert_not_called()
        self.observe(TS+151)
        self.observe(TS+152, internet=False)
        new = self.bots[0].transport.send.call_args.args[2][0][0]
        self.assertNotEqual(new, button)
        self.assertNotIn("Принято", self.say(button, 51)[1])

    def test_ack_or_recovery_stops_escalation(self):
        self.duty()
        self.observe(TS, mains=False, lowBattery=True)
        first, second = [b.transport.send for b in self.bots]
        self.assertEqual(first.call_count, 2)
        alarm = next(c.args for c in first.call_args_list if "питание" in c.args[1])
        self.assertIn("Принято", self.say(alarm[2][0][0], 51)[1])
        self.observe(TS+30, mains=False, lowBattery=False)
        self.q.incidents.deliver(TS+100)
        second.assert_not_called()

    def test_failed_first_send_still_escalates(self):
        self.duty()
        self.bots[0].transport.send.side_effect = TimeoutError("PRIVATE")
        with self.assertLogs(level="WARNING") as messages:
            self.observe(TS, internet=False)
        self.assertNotIn("PRIVATE", str(messages.output))
        self.q.incidents.deliver(TS+60)
        self.bots[1].transport.send.assert_called_once()

    def test_change_of_staff_and_revalidation_after_restart(self):
        self.duty()
        self.observe(TS, internet=False)
        old = self.bots[0].transport.send.call_args.args[2][0][0]
        self.q.db.close()
        self.duty()
        self.q.incidents.deliver(TS+61)
        self.bots[1].transport.send.assert_not_called()
        self.assertNotIn("Принято", self.say(old, 51)[1])
        self.q.db.close()
        self.connect(telegram=dict(token_env="TG"),
                     incidents=dict(on_call={"home": ["telegram/52", "telegram/51"]}))
        self.observe(TS+62, internet=False)
        self.assertEqual(self.bots[0].transport.send.call_args.args[0], 52)
        self.assertNotIn("Принято", self.say(old, 52)[1])


class PlannedWork(Base):
    def setUp(self):
        super().setUp()
        self.db = Path(self.enterContext(tempfile.TemporaryDirectory())) / "ops.db"
        self.cfg = dict(interval=60, maintenance=True)
        self.ops = Extension(self.cfg, self.routers, self.db, {})
        self.path = "maintenance/home"
        self.window = dict(start=TS+10, end=TS+70, mode="eth", note="Test", confirm=True)

    def test_maintenance_excludes_union_only_traffic_remains(self):
        for i in (0, 30):
            self.ops.handle(self.path, dict(self.window, start=TS+10+i, end=TS+70+i))
        ops = Extension(self.cfg, self.routers, self.db, {})
        self.assertEqual(len(ops.handle(self.path, None)), 2)
        for seconds in [0, 60, 120]:
            state = record(100+seconds, seconds, seconds > 0)
            state["quality"].append(dict(mode="ppp", up=False))
            ops.observe("home", state, {}, TS+seconds)
        report = ops.summary("home", TS, TS+3600)
        for row in (report, report["versions"][0], report["history"][0], report["weekdays"][0],
                    report["providers"][0]):
            self.assertEqual((row["seen"], row["down"], row["excluded"]), (30, 10, 90))
        self.assertEqual(report["providers"][1]["down"], 120)
        self.assertEqual(report["clients"][0]["bytes"], 120)

    def test_cancel_and_validation(self):
        off = Extension(dict(interval=60), self.routers, self.db, {})
        with self.assertRaises(ValueError):
            off.handle(self.path, self.window)
        for bad in (dict(confirm=False), dict(start=TS-1), dict(end=TS), dict(mode="bad"),
                    dict(start=True), dict(note="x"*101)):
            with self.assertRaises(ValueError):
                self.ops.handle(self.path, dict(self.window, **bad))
        self.ops.handle(self.path, self.window)
        ident = self.ops.handle(self.path, None)[0]["id"]
        self.ops.handle(self.path, dict(cancel=ident, confirm=True))
        self.ops.observe("home", record(100, 0, False), {}, TS)
        self.ops.observe("home", record(), {}, TS+60)
        self.assertEqual(self.ops.summary("home", TS, TS+3600)["down"], 60)

    def test_early_finish_and_weekly_report(self):
        self.ops.handle(self.path, dict(self.window, mode="all"))
        ident = self.ops.handle(self.path, None)[0]["id"]
        with patch("time.time", return_value=TS+40):
            self.ops.handle(self.path, dict(cancel=ident, confirm=True))
        self.ops.observe("home", record(100, 0, False), {}, TS)
        self.ops.observe("home", record(), {}, TS+60)
        self.assertEqual(self.ops.summary("home", TS, TS+3600)["down"], 30)
        day = dt.datetime.fromtimestamp(TS+86400, self.device.zone).date()
        state = dict(self.state, outages=[dict(start=TS, seconds=60, reason="link"),
                                         dict(start=TS+10, seconds=20, reason="dns")])
        text = self.device.weekly_text(state, day)
        self.assertIn("сбоев 1 (30 с)", text)
        self.assertIn("Исключены", text)
        self.assertNotIn("DNS", text)

    def test_previous_ops_database_and_hour_split(self):
        with sqlite3.connect(self.db) as db:
            db.executescript("""
                CREATE TABLE hours(name TEXT,bucket INTEGER,day INTEGER,mode TEXT,version TEXT,
                    seen INTEGER,down INTEGER,ms REAL,n INTEGER,PRIMARY KEY(name,bucket,mode,version));
                CREATE TABLE providers(name TEXT,bucket INTEGER,mode TEXT,seen INTEGER,down INTEGER,
                    ms REAL,n INTEGER,PRIMARY KEY(name,bucket,mode));
            """)
            db.execute("INSERT INTO hours VALUES(?,?,?,?,?,?,?,?,?)",
                       ("home", TS, 3, "eth", "3.0", 60, 30, 0, 0))
        db.close()
        self.ops.handle(self.path, dict(self.window, start=TS+3590, end=TS+3610))
        self.ops.observe("home", record(100, 0, False), {}, TS+3570)
        self.ops.observe("home", record(), {}, TS+3630)
        report = self.ops.summary("home", TS, TS+7200)
        self.assertEqual((report["seen"], report["down"], report["excluded"]), (100, 70, 20))
        self.assertEqual([(r["down"], r["excluded"]) for r in report["history"]], [(50, 10), (20, 10)])
        self.assertEqual(report["providers"][0]["down"], 70)


if __name__ == "__main__":
    unittest.main()
