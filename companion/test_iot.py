"""Local Companion observations, rules and private history."""
import json
import os
from pathlib import Path
import tempfile
import tomllib
import unittest
from unittest.mock import patch

from iot import Extension

NOW = 1800000000
RULE = dict(op="add", key="car.chargePct", cmp="<", limit=10, action="log", cooldown=120, confirmed=True)


class Local(unittest.TestCase):
    def setUp(self):
        tmp = self.enterContext(tempfile.TemporaryDirectory())
        self.db = Path(tmp)/"iot.sqlite3"
        self.routers = {"car": object(), "home": object()}
        self.clock = self.enterContext(patch("time.time", return_value=NOW))
        self.messages = []

    def start(self, **cfg):
        self.iot = Extension(cfg, self.routers, self.db, {"test": self.messages.append})
        self.iot.start()
        self.addCleanup(self.iot.close)
        return self.iot

    def snapshot(self, **hw):
        self.iot.observe("car", {"online": True, "limit": 4, "mobile": 1048576},
                         {"hardware": hw, "sensors": {"rtuValue": hw.get("rtu"), "lat": 12.34567, "lon": 65.4321,
                                                     "secret": "private"}})
        self.iot.samples.join()
        self.iot.effects.join()
        return self.iot.handle("state", None)

    def test_dry_run_and_invalid_options(self):
        example = Path(__file__).with_name("iot.example.toml")
        cfg = tomllib.loads(example.read_text(encoding="utf-8"))["iot"]
        Extension(cfg, self.routers, self.db, {})
        self.assertFalse(self.db.exists())
        for config in [{"gps": ["unknown"]}, {"gps": "car"}, {"gps": ["car", "car"]},
                       {"discovery": ["car.lat"]}, {"notify": True},
                       {"meters": {"gas": {"source": "car.lat", "unit": "m³"}}},
                       {"meters": {"gas": {"source": "car.rtuValue", "unit": "=csv"}}},
                       {"modbus": {"home": {"host": "127.0.0.1", "register": 1}}}]:
            with self.subTest(config=config), self.assertRaises(ValueError):
                Extension(config, self.routers, self.db, {})

    def test_projection_and_offline(self):
        self.start()
        view = self.snapshot(chargePct=63, mains=False, humidityPct=120, mv=float('inf'))
        self.assertEqual(view["sensors"]["car.chargePct"]["value"], 63)
        self.assertEqual(view["sensors"]["car.remainingMiB"]["value"], 3)
        self.assertEqual(view["sensors"]["car.mains"]["value"], 0)
        self.assertNotIn("car.humidityPct", view["sensors"])
        self.assertNotIn("car.mv", view["sensors"])
        self.assertNotIn("12.34567", json.dumps(view))
        self.assertNotIn("private", json.dumps(view))
        self.iot.observe("car", {"online": False}, {"hardware": {"chargePct": 0}})
        self.iot.samples.join()
        self.assertEqual(self.iot.handle("state", None)["sensors"], {})

    def test_gps_recording_and_erasure(self):
        self.start(gps=["car"])
        self.snapshot()
        self.assertEqual(self.iot.handle("track/car", None)["points"], [])
        self.iot.handle("gps", {"name":"car", "op":"start", "confirmed":True})
        self.snapshot()
        self.iot.observe("car", {"online": True}, {"sensors": {"lat": 123, "lon": 45}})
        self.iot.samples.join()
        self.assertEqual(self.iot.handle("track/car", None)["points"], [[NOW, 12.34567, 65.4321]])
        with self.assertRaises(ValueError):
            self.iot.handle("track/home", None)
        with self.assertRaises(ValueError):
            self.iot.handle("gps", {"name":"car", "op":"clear", "confirmed":False})
        self.iot.handle("gps", {"name":"car", "op":"clear", "confirmed":True})
        self.assertEqual(self.iot.handle("track/car", None)["points"], [])
        self.assertFalse(self.iot.handle("state", None)["gps"]["car"]["recording"])

    def test_rule_crossing_cooldown_and_cancellation(self):
        self.start(notify=True)
        with self.assertRaises(ValueError):
            self.iot.handle("rules", dict(RULE, confirmed=False))
        for change in [dict(key="car.lat"), dict(action="on:printer"), dict(cmp="!="),
                       dict(limit=float("nan")), dict(cooldown=0)]:
            with self.subTest(change=change), self.assertRaises(ValueError):
                self.iot.handle("rules", dict(RULE, **change))
        ident = self.iot.handle("rules", dict(RULE, action="notify"))["id"]
        for step, value in enumerate([8, 10, 9, 6, 11, 8, 10, 9]):
            self.clock.return_value = NOW + 30*step
            self.snapshot(chargePct=value)
        self.assertEqual(len(self.messages), 2)
        self.assertIn("car.chargePct", self.messages[0])
        self.assertNotIn("12.34567", repr(self.messages))
        self.iot.handle("rules", {"op":"pause", "id":ident, "confirmed":True})
        self.snapshot(chargePct=12)
        self.clock.return_value += 3600
        self.snapshot(chargePct=9)
        self.assertEqual(len(self.messages), 2)
        self.iot.handle("rules", {"op":"delete", "id":ident, "confirmed":True})
        self.assertEqual(self.iot.handle("state", None)["rules"], [])

    def test_missing_sample_disarms_and_rules_survive_restart(self):
        self.start()
        self.iot.handle("rules", RULE)
        self.iot.close()
        self.start()
        for value in (12, None, 8):
            self.assertEqual(self.snapshot(chargePct=value)["events"], [])
        self.snapshot(chargePct=11)
        self.assertEqual(self.snapshot(chargePct=9)["events"][0]["action"], "log")

    def test_meter_resets_persist_and_export(self):
        cfg = {"water":{"source":"car.rtuValue","unit":"m³","scale":0.01}}
        self.start(meters=cfg)
        for value in [100, 145, 3]:
            self.snapshot(rtu=value)
            self.clock.return_value += 60
        self.iot.close()
        self.start(meters=cfg)
        meter = self.snapshot(rtu=10)["meters"]["water"]
        self.assertEqual(meter["rows"][0]["value"], .1)
        self.assertAlmostEqual(meter["rows"][0]["delta"], .07)
        self.assertTrue(meter["rows"][1]["reset"])
        self.assertIsNone(meter["rows"][1]["delta"])
        csv, kind = self.iot.handle("meter/water", None)
        self.assertEqual(kind, "text/csv")
        self.assertEqual(len(csv.splitlines()), 5)
        self.assertIn("m³", csv.decode("utf8"))

    @patch.dict(os.environ, {"MQTT_PASS": "q"*32})
    def test_ha_discovery_allowlist(self):
        cfg = dict(mqtt={"password_env":"MQTT_PASS"}, discovery=["car.chargePct"])
        with patch("iot.Broker.run"), patch("iot.Broker.publish") as publish:
            self.start(**cfg)
            self.snapshot(chargePct=7, mains=True)
            payloads = {call.args[0]:call.args[1] for call in publish.call_args_list}
            discovery = json.loads(payloads["homeassistant/sensor/rb_car_chargePct/config"])
            self.assertEqual(payloads[discovery["state_topic"]], "7")
            self.assertEqual(discovery["unit_of_measurement"], "%")
            self.assertNotIn("mains", repr(payloads))
            self.assertNotIn("12.34567", repr(payloads))
            self.snapshot()
            self.assertIn((discovery["state_topic"], ""), [c.args for c in publish.call_args_list])

    def test_offline_tiles_boundaries(self):
        tiles = self.db.parent / "map"
        path = tiles / "2/3/1.png"
        path.parent.mkdir(parents=True)
        path.write_bytes(b"\x89PNG\r\n\x1a\nabc")
        self.start(gps=["car"], tiles=str(tiles))
        self.assertEqual(self.iot.handle("tile/2/3/1", None), (path.read_bytes(), "image/png"))
        for request in ("tile/2/4/0", "tile/../../2/3/1", "tile/2/3/2"):
            with self.assertRaises(ValueError):
                self.iot.handle(request, None)

    def test_relay_requires_explicit_enable_and_target(self):
        with patch("iot.Plug.read", return_value={"powerW": 13}), patch("iot.Plug.switch") as switch:
            self.start(tasmota={"lamp":{"host":"127.0.0.1", "relay":True},
                                "other":{"host":"127.0.0.1"}})
            for cfg in [{"name":"other","on":True,"confirmed":True},
                        {"name":"lamp","on":"OFF","confirmed":True},
                        {"name":"lamp","on":True,"confirmed":False}]:
                with self.assertRaises(ValueError):
                    self.iot.handle("switch",cfg)
            switch.assert_not_called()
            self.iot.handle("rules", dict(RULE, action="off:lamp"))
            self.snapshot(chargePct=22)
            self.snapshot(chargePct=8)
            switch.assert_called_once_with(False)
            self.iot.handle("switch", {"name":"lamp","on":True,"confirmed":True})
            self.assertEqual(self.iot.handle("state",None)["events"][0]["action"],"on:lamp")

    def test_automatic_track_starts_with_trigger_fix(self):
        self.start(gps=["car"])
        self.iot.handle("rules",dict(RULE,key="car.speedKmh",cmp=">",limit=5,action="start:car"))
        for speed in [0,7,9]:
            self.iot.observe("car", {"online": True}, {"sensors": {"lat": 12,"lon": 34,"speedKmh": speed}})
            self.iot.samples.join()
            self.clock.return_value += 60
        self.assertEqual(self.iot.handle("track/car",None)["points"],
                         [[NOW+60,12,34], [NOW+120,12,34]])

    def test_stale_data_cannot_fire_or_remain_visible(self):
        self.start()
        self.iot.handle("rules",RULE)
        self.snapshot(chargePct=55)
        self.clock.return_value += 1800
        self.assertEqual(self.iot.handle("state",None)["sensors"],{})
        self.assertEqual(self.snapshot(chargePct=2)["events"],[])

    def test_notification_failure_does_not_suppress_other_destinations(self):
        self.start(notify=True)
        def blocked(_):
            raise TimeoutError
        self.iot.targets = {"failed":blocked,"other":self.messages.append}
        self.iot.handle("rules",dict(RULE,action="notify"))
        self.snapshot(chargePct=20)
        view = self.snapshot(chargePct=7)
        self.assertEqual(len(self.messages),1)
        self.assertEqual(view["events"][0]["result"],"error")

    @patch.dict(os.environ, {"MQTT_PASS": "q"*32})
    def test_listeners_start_and_close_on_loopback(self):
        import socket
        from test_iot_net import frame, string
        with socket.create_server(("127.0.0.1",0)) as tcp, socket.socket(type=socket.SOCK_DGRAM) as udp:
            udp.bind(("127.0.0.1",0))
            mqtt_port, ntp_port = tcp.getsockname()[1], udp.getsockname()[1]
        self.start(mqtt={"password_env":"MQTT_PASS","port":mqtt_port},ntp={"port":ntp_port},
                   discovery=["car.chargePct"])
        with socket.create_connection(("127.0.0.1",mqtt_port),timeout=2) as conn:
            conn.sendall(bytes([16,12,0,4])+b"MQTT"+bytes([4,2,0,10,0,0]))
            self.assertEqual(conn.recv(4,socket.MSG_WAITALL), bytes([32,2,0,5]))
        with socket.create_connection(("127.0.0.1",mqtt_port),timeout=2) as conn:
            def read(size):
                return conn.recv(size, socket.MSG_WAITALL)
            conn.sendall(frame(16, string(b"MQTT")+bytes([4,194,0,60])+string(b"HA")+
                               string(b"routerbox")+string(b"q"*32)))
            self.assertEqual(read(4), bytes([32,2,0,0]))
            conn.sendall(frame(130, bytes([0,1])+string(b"#")+bytes(1)))
            self.assertEqual(read(5), bytes([144,3,0,1,0]))
            self.snapshot(chargePct=49)
            self.assertEqual(read(1), b"0")
            size, high = read(2)
            self.assertGreaterEqual(size,128)
            payload = read(size-128+high*128)
            prefix = string(b"homeassistant/sensor/rb_car_chargePct/config")
            self.assertTrue(payload.startswith(prefix))
            self.assertEqual(json.loads(payload[len(prefix):])["unique_id"],"rb_car_chargePct")
            self.assertEqual(read(2)[0],48)
            state = string(b"routerbox/car/chargePct/state")+b"49"
            self.assertEqual(read(len(state)),state)
        with socket.socket(type=socket.SOCK_DGRAM) as client:
            client.settimeout(2)
            client.sendto(b"\x23"+bytes(47),("127.0.0.1",ntp_port))
            self.assertEqual(client.recv(48)[0],0x24)
        self.iot.close()
        self.assertFalse(any(worker.is_alive() for worker in self.iot.workers))

    @patch.dict(os.environ, {"MQTT_PASS": "q"*32})
    def test_retained_state_is_cleared_on_poll_timeout(self):
        import threading
        cleared = threading.Event()
        def observe(topic, value):
            if topic == "routerbox/car/chargePct/state" and value == "":
                cleared.set()
        with patch("iot.Broker.run"), patch("iot.Broker.publish",side_effect=observe):
            self.start(mqtt={"password_env":"MQTT_PASS"}, discovery=["car.chargePct"])
            self.snapshot(chargePct=54)
            self.clock.return_value += 300
            self.assertTrue(cleared.wait(2))

    def test_panel_requires_admin_for_locations_and_control(self):
        import http.client
        import http.server
        import threading
        from service import Panel
        self.start(gps=["car"])
        self.iot.handle("gps", {"name":"car","op":"start","confirmed":True})
        self.snapshot()
        with http.server.ThreadingHTTPServer(("127.0.0.1",0),Panel) as server:
            server.extensions = {"iot":self.iot}
            server.admin = "A"*32
            server.ha = "H"*32
            worker = threading.Thread(target=server.serve_forever,daemon=True)
            worker.start()
            try:
                for token, method, path, code in [(None,"GET","state",401), (server.ha,"GET","track/car",401),
                                                   (server.ha,"POST","rules",401), (server.admin,"GET","track/car",200),
                                                   (server.admin,"GET","state",200)]:
                    conn = http.client.HTTPConnection("127.0.0.1",server.server_port,timeout=3)
                    headers = {"Authorization":"Bearer "+token} if token else {}
                    conn.request(method, "/iot/"+path,headers=headers)
                    reply = conn.getresponse()
                    self.assertEqual(reply.status, code)
                    self.assertEqual(b'12.34567' in reply.read(),code==200 and path=="track/car")
                    conn.close()
            finally:
                server.shutdown()
                worker.join()

    def test_route_breaks_across_pauses_and_missing_fixes(self):
        self.start(gps=["car"])
        for op in ("start", "stop", "start"):
            self.iot.handle("gps", {"name":"car", "op":op, "confirmed":True})
            self.snapshot()
            self.clock.return_value += 60
        self.iot.observe("car", {"online":False},{})
        self.iot.samples.join()
        self.snapshot()
        track = self.iot.handle("track/car",None)
        self.assertEqual(len(track["points"]),3)
        self.assertEqual(track["breaks"],[1,2])
