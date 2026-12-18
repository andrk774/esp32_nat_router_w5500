"""Local deterministic tests. No real router, messenger or notification service."""
import base64
import datetime as dt
import http.client
import io
import json
import os
from pathlib import Path
import tempfile
import threading
import tomllib
import unittest
from unittest.mock import Mock, patch

from PIL import Image

from chats import Bot, Telegram, VK, vk_service
from router import Router, chart, encrypted_file, project, request, sensors
from service import Notices, Panel, integrations, start
from http.server import ThreadingHTTPServer

TS = 1798718400
CLIENT = "02:03:04:05:06:07"
ENV = {"RB_HOME": "a" * 64, "RB_PANEL": "b" * 64, "RB_HA": "c" * 64,
       "RB_PASS": "d" * 50, "TG": "1:" + "t" * 40, "VK": "v" * 64}
RC = dict(url="https://home.invalid", token_env="RB_HOME", backup_pass_env="RB_PASS")
TG = dict(token_env="TG", users=[42, 43], backups=[42], notify=[43])
VKCFG = dict(TG, token_env="VK", group_id=100)
STATUS = {
    "version": "2.8.0-rc1", "uptime": 3600, "mode": "eth", "internet": True,
    "settings": {"apn": "PRIVATE", "telegramToken": "PRIVATE", "watchdog": True,
                 "mode": "eth", "backup": "ppp", "mobileLimit": 512},
    "clients": [{"mac": CLIENT, "name": "PRIVATE", "rx": 5, "tx": 4}],
    "policies": [{"mac": "02:77:33:44:55:66", "blocked": True}],
    "rssi": -92, "outages": [{"start": TS-1800, "seconds": 97, "reason": "dns"}],
    "traffic": {"day": {"rx": 1234567, "tx": 12345}, "mobileBytes": 1000,
                "daily": [{"date": 20261230, "rx": 5000000, "tx": 550000},
                          {"date": 20261231, "rx": 2000000, "tx": 1000000}]}
}
EXTRA = {"modem": {"rsrp": -94, "sms": "PRIVATE"}, "hardware": {"mains": True}}
ENVELOPE = {"enc": 1, "s": "a"*32, "n": "9"*48, "c": base64.b64encode(b"e"*80).decode()}


class Base(unittest.TestCase):
    def setUp(self):
        self.enterContext(patch.dict(os.environ, ENV))
        self.enterContext(patch("time.time", return_value=TS))
        self.enterContext(patch("http.client.HTTPSConnection.connect", side_effect=AssertionError))
        self.device = Router("home", RC)
        self.state = self.device.state = project(STATUS, EXTRA)
        self.routers = {"home": self.device}


class Device(Base):
    def test_filters(self):
        self.assertNotIn("PRIVATE", json.dumps(self.state))
        sanitized = sensors(self.state)
        self.assertNotIn(CLIENT, json.dumps(sanitized))
        self.assertEqual(sanitized["rx_today"], 1234567)
        self.assertEqual(sanitized["count"], 1)
        self.assertTrue(sanitized["mains"])
        self.assertEqual(sensors({"online": False}), {"online": False})
        self.assertIsNone(project(STATUS, {})["mains"])

    def test_api(self):
        with patch("router.request", side_effect=[STATUS, EXTRA, {"ok": True},
                                                 {"ok": True}, ENVELOPE]) as call:
            self.device.poll()
            self.device.execute("block", CLIENT)
            self.device.execute("unblock", CLIENT)
            self.assertEqual(json.loads(self.device.execute("backup")), ENVELOPE)
        for req in call.call_args_list:
            self.assertTrue(req.args[0].startswith(RC["url"]))
            self.assertTrue(req.kwargs["tls"].check_hostname)
            self.assertEqual(req.kwargs["token"], ENV["RB_HOME"])
        for req, expected in zip(call.call_args_list[2:4], [True, False]):
            self.assertEqual(req.args[1], {"action": "policy", "mac": CLIENT, "blocked": expected})
        self.assertEqual(call.call_args.args, (RC["url"] + "/api/config-export", {"pass": ENV["RB_PASS"]}))
        with self.assertRaises(ValueError):
            self.device.execute("block", "02:00:00:00:00:00")

    def test_control_contract(self):
        expected = [
            ("check", "/router/action", {"action": "diagnose"}),
            ("reset", "/router/action", {"action": "restartModem"}),
            ("reboot", "/router/extra", {"module": "system", "op": "restart"}),
        ]
        with patch.object(self.device, "api", return_value={"ok": True}) as api:
            for cmd, path, body in expected:
                self.device.execute(cmd)
                api.assert_called_with(path, body)
            with self.assertRaises(ValueError):
                self.device.execute("unblock", CLIENT)
        blocked = {"mobileBlocked": True, "roamingBlocked": True}
        with patch.object(self.device, "api", return_value=blocked) as api:
            with self.assertRaises(ValueError):
                self.device.execute("allow")
            api.assert_called_once_with("/router/status")
        with patch.object(self.device, "api", side_effect=[dict(blocked, roamingBlocked=False),
                                                          {"ok": True}]) as api:
            self.device.execute("allow")
            api.assert_called_with("/router/extra", {"module": "system", "op": "allowOnce"})

    def test_crypto_boundary(self):
        for obj in ({}, {"password": "PRIVATE"}, dict(ENVELOPE, enc=True),
                    dict(ENVELOPE, n=""), dict(ENVELOPE, leak="text"), dict(ENVELOPE, c="!")):
            with self.assertRaises(ValueError):
                encrypted_file(obj)
        with self.assertRaises(ValueError):
            Router("home", dict(RC, url="http://home.invalid"))
        with self.assertRaises(ValueError):
            Router("home", dict(RC, backup_pass_env="RB_HOME"))

    def test_no_redirect(self):
        with patch("http.client.HTTPSConnection") as conn:
            conn.return_value.getresponse.return_value.status = 302
            with self.assertRaises(ValueError):
                request("https://home.invalid/status", token="test")
            conn.return_value.request.assert_called_once()
            conn.return_value.close.assert_called_once()

    def test_configuration(self):
        with tempfile.TemporaryDirectory() as path:
            temp = Path(path)/"test.toml"
            temp.write_text('[panel]\ntoken_env="RB_PANEL"\n[routers.home]\n'
                            'url="https://home.invalid"\ntoken_env="RB_HOME"')
            with patch("builtins.print"):
                start(temp, check=True)
            self.assertFalse(temp.with_suffix(".sqlite3").exists())
            temp.write_text(temp.read_text().replace('[panel]', '[panel]\nha_token_env="RB_PANEL"'))
            with self.assertRaises(ValueError):
                start(temp, check=True)
        sample = tomllib.loads(Path(__file__).with_name("config.example.toml").read_text())
        self.assertEqual(integrations(sample, self.routers), ([], {}))

    def test_chart(self):
        with Image.open(io.BytesIO(chart(self.state["daily"]))) as png:
            self.assertEqual((png.format, png.size), ("PNG", (840, 440)))
            self.assertIn((72, 220, 202), dict((rgb, count) for count, rgb in png.getcolors(65536)))
        with self.assertRaises(ValueError):
            chart([])


class Chats(Base):
    def setUp(self):
        super().setUp()
        self.transport = Mock()
        self.bot = Bot(self.transport, TG, self.routers)
        self.number = 0

    def say(self, text, user=42, date=TS):
        self.number += 1
        self.bot.receive(user, self.number, dict(date=date, text=text))

    def confirm(self):
        return self.transport.send.call_args.args[2][0][0]

    def test_private_only(self):
        tg = Telegram(TG)
        msg = {"from": {"id": 42, "is_bot": False}, "chat": {"id": 42, "type": "private"},
               "date": TS, "text": "WAN", "message_id": 11}
        messages = [dict(msg, chat={"id": 42, "type": "group"}), dict(msg, forward_origin={}),
                    dict(msg, chat={"id": 43, "type": "private"}), dict(msg, via_bot={}),
                    dict(msg, **{"from": {"id": 42, "is_bot": True}}), msg]
        with patch("chats.request", return_value={"ok": True, "result": [
                dict(message=m, update_id=i) for i, m in enumerate(messages)]}):
            self.assertEqual(list(tg.updates()), [(42, 11, msg)])
            self.assertEqual(tg.offset, len(messages))
        self.say("/start", 55)
        self.say("/start", date=TS-61)
        self.say("/start", date=TS+10)
        self.transport.send.assert_not_called()
        self.say("WAN")
        self.bot.receive(42, self.number, {"date": TS, "text": "WAN"})
        self.transport.send.assert_called_once()

    def test_vk_long_poll(self):
        vk = VK(VKCFG)
        msg = dict(from_id=42, peer_id=42, date=TS, text="WAN", conversation_message_id=3)
        records = [dict(msg, out=1), dict(msg, peer_id=20000001), dict(msg, fwd_messages=[{}]),
                   dict(msg, reply_message={"id": 1}), msg]
        updates = [dict(type="message_new", group_id=100, object={"message": m}) for m in records]
        result = {"response": dict(server="https://lp.vk.com/1", key="k", ts="70")}
        with patch("chats.request", side_effect=[result, dict(ts="75", updates=updates)]):
            self.assertEqual(list(vk.updates()), [(42, 3, msg)])
            self.assertEqual(vk.poll["ts"], "75")
        for url in ("http://lp.vk.com", "https://vk.com.invalid", "https://invalidvk.com"):
            with self.assertRaises(ValueError):
                vk_service(url, True)

    def test_confirmation(self):
        with patch.object(self.device, "execute") as execute:
            self.say("/block " + CLIENT)
            code = self.confirm()
            self.say(code, user=43)
            execute.assert_not_called()
            self.say(code)
            self.say(code)
            execute.assert_called_once_with("block", CLIENT)
            self.say("/reboot")
            code = self.confirm()
            self.say("Отмена")
            self.say(code)
            self.say("/reset")
            with patch("time.monotonic", return_value=10**12):
                self.say(self.confirm())
            self.assertEqual(execute.call_count, 1)

    def test_backup(self):
        with patch.object(self.device, "api", return_value=ENVELOPE) as api:
            self.say("/backup", user=43)
            self.assertNotIn(43, self.bot.pending)
            self.say("/backup")
            api.assert_not_called()
            self.say(self.confirm())
            api.assert_called_once()
            file = self.transport.send.call_args_list[-2].args[3]
            self.assertEqual(json.loads(file[1]), ENVELOPE)
            self.assertNotIn(ENV["RB_PASS"], str(self.transport.send.call_args_list))
        with self.assertRaises(ValueError):
            Bot(self.transport, dict(TG, backups=[99]), self.routers)

    def test_selection_and_menus(self):
        self.routers["work"] = Router("work", RC)
        self.say("/reboot")
        self.assertFalse(self.bot.pending)
        self.say("/use home")
        self.say("/reboot")
        code = self.confirm()
        self.say("/use work")
        self.say(code)
        self.assertFalse(self.bot.pending)
        self.say("/use home")
        for cmd in ("Статистика", "Модем", "Настройки", "Клиенты", "Журнал", "WAN", "График"):
            self.say(cmd)
            self.assertNotIn("Команда недоступна", self.transport.send.call_args.args[1])
        self.assertEqual(self.transport.send.call_args.args[3][2], "image/png")

    def test_attachments(self):
        for photo in (False, True):
            file = ("chart.png", b"CONTENT", "image/png") if photo else ("backup.json", b"CONTENT", "application/json")
            with patch("chats.request", return_value={"ok": True}) as req:
                Telegram(TG).send(42, "file", file=file)
                self.assertIn(b"CONTENT", req.call_args.kwargs["data"])
                self.assertTrue(req.call_args.args[0].endswith("sendPhoto" if photo else "sendDocument"))
            obj = dict(owner_id=1, id=12)
            responses = [{"response": {"upload_url": "https://upload.vk.com/api"}},
                         {"photo": "img", "server": 1, "hash": "hash"} if photo else {"file": "doc"},
                         {"response": [obj] if photo else {"doc": obj}}, {"response": 1}]
            with patch("chats.request", side_effect=responses) as req:
                VK(VKCFG).send(42, "file", file=file)
                payload = req.call_args_list[1].kwargs["data"]
                self.assertIn(b"CONTENT", payload)
                self.assertNotIn(ENV["VK"].encode(), payload)
                self.assertIn(b"attachment=photo1_12" if photo else b"attachment=doc1_12",
                              req.call_args.args[1])
                self.assertIn(b"peer_id=42", req.call_args.args[1])

    def test_private_balance(self):
        with patch.object(self.device, "api", side_effect=[
                {"ok": True, "pending": True}, {"ok": True, "amount": "-17,5 RUB"},
                {"ok": True, "amount": "PRIVATE"}]):
            self.assertIn("30", self.device.execute("balance"))
            self.assertIn("-17,5 RUB", self.device.execute("balance"))
            with self.assertRaises(ValueError):
                self.device.execute("balance")


class NoticesTest(Base):
    def test_schedule(self):
        now = dt.datetime.fromtimestamp(TS, dt.timezone.utc)
        self.device.daily = "08:00"
        self.device.events = True
        self.device.expiry = now.date()+dt.timedelta(days=1)
        received = []
        with tempfile.TemporaryDirectory() as folder:
            db = Path(folder) / "queue.sqlite3"
            queue = Notices(db, {"local": received.append})
            queue.observe(self.device, self.state, now)
            queue.db.close()
            queue = Notices(db, {"local": received.append})
            queue.observe(self.device, self.state, now)
            for v in (None, False, False, None, True):
                queue.observe(self.device, dict(self.state, mains=v), now)
            queue.deliver(TS)
            self.assertEqual(len(received), 4)
            self.assertIn("Ежедневный отчёт", received[0])
            self.assertIn("SIM", received[1])
            self.assertIn("Отключено", received[2])
            self.assertIn("восстановлено", received[3])
            queue.observe(self.device, self.state, now+dt.timedelta(days=1))
            queue.deliver(TS+86400)
            self.assertEqual(len(received), 6)
            self.assertIn("истёк", received[-1])
            queue.db.close()

    def test_power_unknown(self):
        now = dt.datetime.fromtimestamp(TS, dt.timezone.utc)
        self.device.events = True
        output = []
        notices = Notices(":memory:", {"test": output.append})
        for extra in ({}, {"hardware": {"battery": -1}}, {"hardware": {"battery": 3}}):
            notices.observe(self.device, project(STATUS, extra), now)
        notices.deliver(TS)
        notices.db.close()
        self.assertEqual(len(output), 1)
        self.assertIn("Низкий заряд ИБП", output[0])

    def test_ntfy(self):
        opts = {"ntfy": {"url": "http://127.0.0.1:8080/home"}}
        bots, targets = integrations(opts, self.routers)
        self.assertEqual(bots, [])
        queue = Notices(":memory:", targets)
        now = dt.datetime.fromtimestamp(TS, dt.timezone.utc)
        with patch("service.request", side_effect=[OSError("test"), {}]) as req:
            queue.observe(self.device, self.state, now)
            queue.deliver(TS)
            req.assert_not_called()
            self.device.events = True
            queue.observe(self.device, dict(self.state, mains=False), now)
            with self.assertLogs(level="WARNING"):
                queue.deliver(TS)
            queue.deliver(TS+89)
            req.assert_called_once()
            queue.deliver(TS+90)
            self.assertEqual(req.call_count, 2)
            self.assertIn("питание", req.call_args.args[1].decode())
        queue.db.close()


class PanelTest(Base):
    def setUp(self):
        super().setUp()
        server = ThreadingHTTPServer(("127.0.0.1", 0), Panel)
        server.admin, server.ha, server.routers = ENV["RB_PANEL"], ENV["RB_HA"], self.routers
        thread = threading.Thread(target=server.serve_forever, args=(0.01,), daemon=True)
        thread.start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        self.port = server.server_port

    def get(self, path, key, body=None):
        conn = http.client.HTTPConnection("127.0.0.1", self.port)
        try:
            headers = {"Authorization": "Bearer " + key, "Content-Type": "application/json"}
            conn.request("POST" if body else "GET", path, json.dumps(body) if body else None, headers)
            response = conn.getresponse()
            self.assertEqual(response.getheader("Cache-Control"), "no-store")
            return response.status, response.read()
        finally:
            conn.close()

    def test_permissions(self):
        panel, ha = ENV["RB_PANEL"], ENV["RB_HA"]
        for path in ("/", "/panel.js", "/panel.css"):
            self.assertEqual(self.get(path, "")[0], 200)
        self.assertEqual(self.get("/routers", "")[0], 401)
        self.assertEqual(self.get("/routers", ha)[0], 401)
        self.assertEqual(self.get("/sensors/home", panel)[0], 401)
        status, payload = self.get("/sensors/home", ha)
        self.assertEqual(status, 200)
        self.assertNotIn(CLIENT.encode(), payload)
        self.assertIn(CLIENT.encode(), self.get("/routers", panel)[1])
        with patch.object(self.device, "execute") as execute:
            body = {"command": "block", "address": CLIENT, "router": "home"}
            self.assertEqual(self.get("/action", ha, body)[0], 401)
            self.assertEqual(self.get("/action", panel, body)[0], 400)
            body["confirmed"] = True
            self.assertEqual(self.get("/action", panel, dict(body, command="backup"))[0], 400)
            self.assertEqual(self.get("/action", panel, body)[0], 200)
            execute.assert_called_once_with("block", CLIENT)


if __name__ == "__main__":
    unittest.main()
