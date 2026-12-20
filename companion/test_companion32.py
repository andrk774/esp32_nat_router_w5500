"""Local Companion 3.2 checks. Only loopback HTTP and simulated device/bot transports."""
import datetime as dt
import http.client
import json
import os
from pathlib import Path
import tempfile
import threading
from http.server import ThreadingHTTPServer
from unittest.mock import patch

from ops import Extension
from router import Router
from service import Notices, Panel, integrations, start
from test_companion import Base, CLIENT, ENV, RC, TG, TS, VKCFG
from test_ops import record


SNAPSHOT = dict(schema=1, reason="ram", uptime=1300, heap=1200, largest=317, stalled=0,
                txErrors=0, lossPerHour=11000, eta=-1, usbFailures=0, cycles=2, reset=3)


class Monitoring(Base):
    def setUp(self):
        super().setUp()
        self.path = Path(self.enterContext(tempfile.TemporaryDirectory())) / "config.sqlite3"
        self.out = []
        self.device.events = True
        self.open_queue()

    def open_queue(self):
        self.q = Notices(self.path, {"test": self.out.append}, self.routers)
        self.addCleanup(self.q.db.close)

    def observe(self, offset, **state):
        self.q.observe(self.device, dict(self.state, **state),
                       dt.datetime.fromtimestamp(TS+offset, dt.timezone.utc))
        self.q.deliver(TS+offset)

    def test_power_on_after_restart_has_a_durable_baseline(self):
        self.device.extra = {"health": {"boots": 20, "resets": [1]}}
        self.observe(0, mains=None)
        self.assertFalse(self.out)
        self.q.observe(self.device, {"online": False}, dt.datetime.fromtimestamp(TS+1, dt.timezone.utc))
        self.q.db.close()
        self.open_queue()
        for i, (boots, reason) in enumerate(((21, 1), (21, 1), (22, 3), (1, 1), (2, True))):
            self.device.extra = {"health": {"boots": boots, "resets": [reason]}}
            self.observe(i+2, mains=None)
        power = [text for text in self.out if "Питание роутера восстановлено" in text]
        self.assertEqual(len(power), 1)
        self.assertIn("POWERON", power[0])

    def test_mains_recovery_takes_precedence_over_boot(self):
        self.device.extra = {"health": {"boots": 2, "resets": [1]}}
        self.observe(0, mains=False)
        self.observe(40, mains=None)
        self.device.extra = {"health": {"boots": 3, "resets": [1]}}
        self.observe(60, mains=True)
        self.assertEqual(len(self.out), 2)
        self.assertIn("Питание от сети восстановлено", self.out[-1])
        self.assertIn("60 с", self.out[-1])

    def test_incident_report_preserves_cause_across_restart_and_no_secrets(self):
        for i in (0, 5):
            self.observe(i, internet=False, outages=[dict(active=True, reason="dns")])
        self.assertEqual(len(self.out), 1)
        for phrase in ("Вероятная причина", "DNS", "Проверьте"):
            self.assertIn(phrase, self.out[0])
        self.q.db.close()
        self.open_queue()
        self.observe(120, internet=None)
        self.assertEqual(len(self.out), 1)
        self.observe(150)
        self.assertIn("150 с", self.out[-1])
        report, = self.q.history("home")
        self.assertEqual((report["opened"], report["closed"]), (TS, TS+150))
        self.assertIn("DNS", report["text"])
        for private in (CLIENT, "PRIVATE", *ENV.values()):
            self.assertNotIn(private, str(report))

    def test_critical_classification(self):
        for i, (state, hint) in enumerate([
                (dict(internet=False, mode="ppp", blocked=True), "лимит"),
                (dict(internet=False, mode="ppp", roamingBlocked=True), "роуминг"),
                (dict(internet=False, quality=[dict(mode="eth", up=False)]), "кабель"),
                (dict(online=False, internet=None), "HTTPS"),
                (dict(mains=False), "ИБП"), (dict(lowBattery=True), "аккумулятор")]):
            self.out.clear()
            self.observe(1200*i, **state)
            self.assertTrue(any("Вероятная причина" in text and hint in text for text in self.out), self.out)
            self.observe(1200*i+60, lowBattery=False)


class Intake(Base):
    def setUp(self):
        super().setUp()
        self.path = Path(self.enterContext(tempfile.TemporaryDirectory())) / "config.sqlite3"
        self.key = os.environ["RB_DIAG"] = "D"*24
        self.device = self.routers["home"] = Router("home", dict(
            RC, diagnostics_token_env="RB_DIAG", events=True))
        self.routers["work"] = Router("work", RC)
        self.out = []
        self.server = server = ThreadingHTTPServer(("127.0.0.1", 0), Panel)
        server.admin, server.ha, server.routers = ENV["RB_PANEL"], ENV["RB_HA"], self.routers
        self.open_queue()
        threading.Thread(target=server.serve_forever, args=(0.01,), daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)

    def open_queue(self):
        self.server.notices = Notices(self.path, {"test": self.out.append}, self.routers)
        self.addCleanup(self.server.notices.db.close)

    def call(self, path="/v1/diagnostics", data=SNAPSHOT, key=None, mime="application/json"):
        conn = http.client.HTTPConnection("127.0.0.1", self.server.server_port, timeout=3)
        headers = {"Content-Type": mime, "Authorization": "Bearer " + (self.key if key is None else key)}
        try:
            body = data if isinstance(data, bytes) else json.dumps(data)
            conn.request("GET" if data is None else "POST", path, body if data is not None else None, headers)
            response = conn.getresponse()
            return response.status, json.loads(response.read())
        finally:
            conn.close()

    def test_authenticated_snapshot_commits_before_response_and_survives_restart(self):
        self.assertEqual(self.call(), (200, {"ok": True}))
        self.server.notices.db.close()
        self.open_queue()
        status, rows = self.call("/reports/home", None, ENV["RB_PANEL"])
        self.assertEqual(status, 200)
        report, = rows
        self.assertEqual(report["snapshot"], SNAPSHOT)
        self.assertEqual(report["opened"], TS)
        self.assertEqual(self.call("/reports/work", None, ENV["RB_PANEL"]), (200, []))
        self.server.notices.deliver(TS)
        self.assertEqual(len(self.out), 1)
        self.assertIn("памят", self.out[0])
        self.assertIn("Проверьте", self.out[0])
        self.assertNotIn(self.key, str(list(self.server.notices.db.iterdump())))

    def test_only_dedicated_write_token_and_strict_schema(self):
        for token in ("", ENV["RB_PANEL"], ENV["RB_HOME"], ENV["RB_HA"], "invalid"):
            self.assertEqual(self.call(key=token)[0], 401)
        for path in ("/routers", "/reports/home", "/sensors/home"):
            self.assertEqual(self.call(path, None)[0], 401)
        self.assertEqual(self.call("/action", dict(router="home", command="check"))[0], 401)
        for bad in (dict(schema=True), dict(reason="secret"), dict(heap=True), dict(eta=-2), dict(eta=2**31),
                    dict(stalled=2**32), dict(reset=1.2), dict(unknown="private"), dict(router="work")):
            self.assertEqual(self.call(data=dict(SNAPSHOT, **bad))[0], 400)
        for bad in ({}, [SNAPSHOT], b"x"*1025, b'{"heap":32,'+json.dumps(SNAPSHOT).encode()[1:]):
            self.assertEqual(self.call(data=bad)[0], 400)
        self.assertEqual(self.call(mime="text/plain")[0], 400)
        self.assertEqual(self.call("/reports/home", None, ENV["RB_PANEL"]), (200, []))

    def test_reset_cause_is_specific_and_retention_expires(self):
        for code, hint in ((6, "watchdog"), (9, "напряжения")):
            self.assertEqual(self.call(data=dict(SNAPSHOT, reason="reset", reset=code))[0], 200)
            report = self.server.notices.history("home")[0]
            self.assertIn(hint, report["text"])
        self.server.notices.deliver(TS + 30*86400)
        self.assertEqual(self.server.notices.history("home"), [])

    def test_commit_failure_cannot_signal_success_or_enqueue(self):
        self.server.notices.db.execute("PRAGMA query_only=1")
        self.assertEqual(self.call()[0], 503)
        self.server.notices.db.execute("PRAGMA query_only=0")
        self.server.notices.deliver(TS)
        self.assertFalse(self.out)
        self.assertEqual(self.server.notices.history("home"), [])

    def test_panel_cannot_override_telegram_approval(self):
        (bot,), _ = integrations(dict(telegram=TG), self.routers)
        args = dict(fleet=True, interval=60, telegram_approver=42)
        ops = Extension(args, self.routers, self.path.with_suffix(".ops"), {}, telegram=bot)
        self.server.extensions = {"ops": ops}
        ops.observe("home", record(), dict(update=dict(policy="signed", fleet=True, busy=False)), TS)
        body = dict(routers=["home"], tag="v3.2.0-rc1", confirm=True, approved=True)
        self.assertEqual(self.call("/ops/deploy", body)[0], 401)
        with patch("chats.request", return_value={"ok": True}) as request:
            status, job = self.call("/ops/deploy", body, ENV["RB_PANEL"])
        self.assertEqual((status, job["phase"]), (200, "approval"))
        data = request.call_args.kwargs["data"]
        self.assertEqual((data["chat_id"], data["protect_content"]), (42, True))
        approve = data["reply_markup"]["keyboard"][0][0]
        message = {"chat": {"id": 42, "type": "private"}, "from": {"id": 42, "is_bot": False},
                   "date": TS, "message_id": 56, "text": approve}
        attempts = [dict(message, forward_origin={}), dict(message, edit_date=TS),
                    dict(message, chat={"id": 42, "type": "group"}), message]
        responses = dict(ok=True, result=[dict(update_id=i, message=m) for i, m in enumerate(attempts)])
        with patch("chats.request", return_value=responses):
            updates = list(bot.transport.updates())
            self.assertEqual(updates, [(42, 56, message)])
            bot.receive(*updates[0])
        self.assertEqual(ops.status()["phase"], "ready")

    def test_snapshots_bounded_without_messenger_or_event_opt_in(self):
        self.device.events = False
        for i in range(102):
            snapshot = dict(SNAPSHOT, reason=("watchdog","ram","stall","panic","reset","ap")[i%6], uptime=i)
            self.assertEqual(self.call(data=snapshot)[0], 200)
        rows = self.call("/reports/home", None, ENV["RB_PANEL"])[1]
        self.assertEqual(len(rows), 100)
        self.assertEqual(rows[0]["snapshot"]["uptime"], 101)
        self.server.notices.deliver(TS)
        self.assertFalse(self.out)

    def test_token_unique_and_strict(self):
        path = self.path.with_suffix(".toml")
        path.write_text("""[panel]
token_env="RB_PANEL"
[routers.home]
url="https://home.invalid"
token_env="RB_HOME"
diagnostics_token_env="RB_DIAG"
""")
        with patch("builtins.print"):
            start(path, check=True)
        for value in (ENV["RB_PANEL"], ENV["RB_HOME"], "x"*23, "!"*32, "y"*97):
            with patch.dict(os.environ, RB_DIAG=value), self.assertRaises(ValueError):
                start(path, check=True)


class Fleet(Base):
    def setUp(self):
        super().setUp()
        self.device.events = True
        self.work = self.routers["work"] = Router("work", RC)
        options = dict(telegram=dict(TG, parents={"home": [53]}), vk=VKCFG,
                       incidents=dict(on_call={"home": ["telegram/52"]}))
        (self.tg, self.vk), _ = integrations(options, self.routers)
        self.messages = []
        self.number = 0
        for bot in (self.tg, self.vk):
            bot.transport.send = self.capture

    def capture(self, user, text, rows=None, file=None):
        self.messages.append((user, text, rows, file))

    def say(self, text, user=42, bot=None, date=TS):
        self.number += 1
        (bot or self.tg).receive(user, self.number, dict(date=date, text=text))

    def test_all_routers_without_selection_and_no_cross_role_leak(self):
        self.routers.update({f"very-long-router-name-{i:02d}": self.device for i in range(30)})
        for bot in (self.tg, self.vk):
            self.say("/fleet", bot=bot)
            text = self.messages[-1][1]
            self.assertIn("31/32", text)
            self.assertIn("work · нет ответа", text)
            self.assertIn("home · eth", text)
            self.assertIn("very-long-router-name-29", text)
            self.assertLess(len(text), 3800)
            self.assertNotIn(CLIENT, text)
            self.assertFalse(bot.selected)
        self.messages.clear()
        for user in (52, 53, 54):
            self.say("/fleet", user=user)
        self.assertNotIn("very-long-router", str(self.messages))

    def test_stale_and_unknown_internet_distinguished(self):
        self.work.state = dict(self.state, at=TS-9999)
        self.device.state = dict(self.state, internet=None)
        self.say("Все роутеры")
        text = self.messages[-1][1]
        self.assertIn("work · устарели данные", text)
        self.assertIn("интернет —", text)

    def check_config(self, approver, users="[42]", fleet="true", messenger="telegram"):
        path = Path(self.enterContext(tempfile.TemporaryDirectory())) / "cfg.toml"
        path.write_text(f"""[panel]
token_env="RB_PANEL"
[routers.home]
url="https://home.invalid"
token_env="RB_HOME"
[{messenger}]
token_env="{'TG' if messenger == 'telegram' else 'VK'}"
users={users}
group_id=100
[ops]
fleet={fleet}
telegram_approver={approver}
""")
        with patch("builtins.print"):
            start(path, check=True)
        self.assertFalse(list(path.parent.glob("*.sqlite3")))

    def test_config_requires_telegram_admin_and_fleet(self):
        self.check_config(42)
        for params in (dict(approver=52), dict(approver="true", users="[1]"),
                       dict(approver=42, fleet="false"), dict(approver=42, messenger="vk")):
            with self.assertRaises(ValueError):
                self.check_config(**params)

    def prepare(self):
        self.clock = self.enterContext(patch("time.monotonic", return_value=100))
        self.path = Path(self.enterContext(tempfile.TemporaryDirectory())) / "ops.sqlite3"
        self.args = dict(fleet=True, interval=60, telegram_approver=42)
        self.ops = Extension(self.args, self.routers, self.path, {}, telegram=self.tg)
        self.installs = []
        self.extra = dict(update=dict(policy="signed", fleet=True, busy=False, stage="idle"))
        for name, router in self.routers.items():
            self.ops.observe(name, record(), self.extra, TS)
            def submit(path, body, target=name):
                self.installs.append((target, path, body))
                return {"ok": True}
            router.api = submit
        self.command = dict(routers=["work", "home"], tag="v3.2.0-rc1", confirm=True)

    def deploy(self):
        job = self.ops.handle("deploy", self.command)
        self.assertEqual(job["phase"], "approval")
        user, text, rows, _ = self.messages[-1]
        self.assertEqual(user, 42)
        self.assertIn("v3.2.0-rc1", text)
        self.assertIn("work → home", text)
        self.assertNotIn(rows[0][0].split()[-1], str(self.ops.handle("status", None)))
        return rows[0][0], rows[1][0]

    def test_private_owner_approval_binds_one_signed_install_to_original_targets(self):
        self.prepare()
        approve, _ = self.deploy()
        self.command["routers"].reverse()
        self.ops.status()["routers"].reverse()
        with self.assertRaises(ValueError):
            self.ops.handle("deploy", self.command)
        for params in (dict(user=43), dict(user=52), dict(user=53),
                       dict(bot=self.vk), dict(date=TS-61)):
            self.say(approve, **params)
        self.say("/approve bad")
        self.ops.step(TS)
        self.assertFalse(self.installs)
        self.assertEqual(self.ops.status()["phase"], "approval")
        self.say(approve)
        self.ops.step(TS)
        self.say(approve)
        self.ops.step(TS+1)
        self.assertEqual(self.installs, [("work", "/router/extra", dict(
            module="update", op="install", tag="v3.2.0-rc1", allowUnsigned=False))])

    def test_expiry_rejection_stop_and_replay_across_jobs(self):
        self.prepare()
        first, _ = self.deploy()
        self.clock.return_value += 120
        self.say(first)
        self.assertEqual(self.ops.status()["phase"], "expired")
        second, decline = self.deploy()
        self.say(first)
        self.say(decline)
        self.assertEqual(self.ops.status()["phase"], "rejected")
        self.say(second)
        third, _ = self.deploy()
        self.ops.handle("stop", dict(confirm=True))
        self.say(third)
        self.assertEqual(self.ops.status()["phase"], "stopped")
        self.ops.step(TS)
        self.assertFalse(self.installs)

    def test_wall_clock_expires_pending_approval_after_host_sleep(self):
        self.prepare()
        approve, _ = self.deploy()
        with patch("time.time", return_value=TS+121):
            self.say(approve, date=TS+121)
            self.assertEqual(self.ops.status()["phase"], "expired")

    def test_revalidate_all_targets_and_delivery_failure(self):
        self.prepare()
        with patch.object(self.tg.transport, "send", side_effect=TimeoutError()):
            with self.assertRaises(TimeoutError):
                self.ops.handle("deploy", self.command)
        self.assertEqual(self.ops.status()["phase"], "stopped")
        approve, _ = self.deploy()
        self.ops.observe("home", record(), dict(update=dict(self.extra["update"], policy="open")), TS)
        self.say(approve)
        self.assertEqual(self.ops.status()["phase"], "stopped")
        self.ops.observe("home", record(), self.extra, TS)
        self.say(approve)
        self.ops.step(TS)
        self.assertFalse(self.installs)
