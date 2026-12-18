"""Local sensors, rules, private tracks and utility meters for RouterBox Companion."""
from collections import deque
import csv
import io
import json
import logging
import operator
from pathlib import Path
from queue import Empty, Full, Queue
import re
import sqlite3
import threading
import time

from iot_net import Broker, Clock, Modbus, Plug, integer, settings
from router import numeric, require


# Only project known numbers. In particular, never pass raw GPS data to the database or MQTT.
HARDWARE = {
    "ambientC": "°C", "humidityPct": "%", "mv": "mV", "ma": "mA", "powerW": "W",
    "batteryMv": "mV", "chargePct": "%", "wh": "Wh", "runtimeMin": "min",
    "mains": "", "sag": "", "sagCount": "",
}
SENSORS = {
    "caseOpen": "", "espC": "°C", "espHumidityPct": "%", "espBatteryPct": "%",
    "bleC": "°C", "bleHumidityPct": "%", "bleBatteryPct": "%", "rtuValue": "",
}
ROUTER = {**HARDWARE, **SENSORS, "rssi": "dBm", "internet": "", "remainingMiB": "MiB"}
ENERGY = {"kWh": "kWh", "powerW": "W", "currentA": "A", "voltageV": "V"}
FLAGS = {"caseOpen", "mains", "sag", "internet"}
COMPARE = {"<": operator.lt, ">": operator.gt, "=": operator.eq}


def valid(value, key):
    if key in FLAGS:
        return int(value) if type(value) is bool else None
    if numeric(value) is None:
        return None
    if key.endswith("Pct") and not 0 <= value <= 100:
        return None
    if key == "speedKmh" and not 0 <= value <= 1000:
        return None
    return value


def project(state, extra, gps):
    values, point = {}, None
    if state.get("online") is True:
        sensors = extra.get("sensors", {})
        sections = [(HARDWARE, extra.get("hardware", {})), (SENSORS, sensors),
                    (("internet", "rssi"), state)]
        if gps:
            sections.append((("speedKmh",), sensors))
            lat, lon = numeric(sensors.get("lat")), numeric(sensors.get("lon"))
            if lat is not None and lon is not None and abs(lat) <= 90 and abs(lon) <= 180:
                point = lat, lon
        for keys, data in sections:
            for key in keys:
                value = valid(data.get(key), key)
                if value is not None:
                    values[key] = value
        limit, used = numeric(state.get("limit")), numeric(state.get("mobile"))
        if limit is not None and limit > 0 and used is not None and used >= 0:
            values["remainingMiB"] = max(0, limit - used / 1048576)
    return values, point


def identifier(name):
    require(isinstance(name, str) and re.fullmatch("[a-z][a-z0-9_-]{0,23}", name), "Invalid IoT name")
    return name


def name_list(entries, catalog):
    require(isinstance(entries, list) and all(isinstance(k, str) and k in catalog for k in entries)
            and len(set(entries)) == len(entries), "Unknown or duplicate IoT source")
    return set(entries)


class Meter:
    """Track cumulative readings. A decrease starts a new baseline without inferring usage."""
    def __init__(self, name, cfg, catalog):
        settings(cfg, "source scale unit")
        self.source = cfg["source"]
        self.unit = cfg["unit"]
        self.scale = numeric(cfg.get("scale", 1))
        require(self.source in catalog and self.unit in ("m³", "L", "Wh", "kWh", "GJ", "count")
                and self.scale and 0 < self.scale <= 1e9, "Invalid IoT meter")
        self.series = json.dumps([name, self.source, self.unit, self.scale])

    def add(self, db, now, raw):
        value = numeric(raw * self.scale)
        if value is None or value < 0:
            return
        prev = db.execute("SELECT value FROM readings WHERE series=? ORDER BY id DESC LIMIT 1",
                          (self.series,)).fetchone()
        reset = bool(prev and value < prev[0])
        delta = value - prev[0] if prev and not reset else None
        db.execute("INSERT INTO readings(series,at,value,delta,reset) VALUES(?,?,?,?,?)",
                   (self.series, now, value, delta, reset))
        db.execute("DELETE FROM readings WHERE id <= (SELECT max(id)-100000 FROM readings)")

    def view(self, db):
        rows = db.execute("SELECT at,value,delta,reset FROM readings WHERE series=? ORDER BY id DESC LIMIT 48",
                          (self.series,))
        return {"source": self.source, "unit": self.unit, "rows": [dict(r) for r in rows]}

    def export(self, db):
        out = io.StringIO()
        writer = csv.writer(out)
        writer.writerow(["unix", "value", "delta", "reset", "unit"])
        for row in db.execute("SELECT at,value,delta,reset FROM readings WHERE series=? ORDER BY id",
                              (self.series,)):
            writer.writerow([*row, self.unit])
        return out.getvalue().encode(), "text/csv"


class Extension:
    def __init__(self, cfg, routers, db, targets):
        settings(cfg, "gps tiles attribution notify mqtt ntp discovery meters modbus tasmota interval max_age")
        self.path = db
        self.interval = integer(cfg.get("interval", 60), 15, 600)
        self.max_age = integer(cfg.get("max_age", max(180, 3*self.interval)), self.interval, 3600)
        self.track = {name: deque(maxlen=2048) for name in name_list(cfg.get("gps", []), routers)}
        self.recording = set()
        self.gaps = set()
        self.tiles = None
        self.attribution = cfg.get("attribution", "")
        require(type(self.attribution) is str and len(self.attribution) <= 200)
        if "tiles" in cfg:
            self.tiles = Path(cfg["tiles"]).resolve()
            require(self.track and self.tiles.is_dir(), "Set GPS and an existing XYZ tile directory")
        self.targets = {}
        self.actions = ["log"]
        require(type(cfg.get("notify", False)) is bool)
        if cfg.get("notify"):
            require(targets, "IoT notification targets required")
            self.targets = targets
            self.actions.append("notify")
        self.catalog = {}
        self.sources = {}
        self.devices = {}
        self.relay = {}
        self.secrets = []
        for name in routers:
            self._source(name, dict(ROUTER, speedKmh="km/h") if name in self.track else ROUTER)
        for name in sorted(self.track):
            self.actions.extend(("start:"+name, "stop:"+name))
        for table, factory, keys in [("modbus", Modbus, {"value": ""}), ("tasmota", Plug, ENERGY)]:
            for name, entry in cfg.get(table, {}).items():
                require(len(self.devices) < 16)
                device = self.devices[name] = factory(entry)
                self._source(name, dict(keys, relayOn="") if entry.get("relay") else keys)
                if isinstance(device, Plug):
                    if device.password:
                        self.secrets.append(device.password)
                    if device.relay:
                        self.relay[name] = threading.Lock()
                        self.actions.extend(("on:"+name, "off:"+name))
        self.meters = {identifier(name): Meter(name, entry, self.catalog)
                       for name, entry in cfg.get("meters", {}).items()}
        require(len(self.meters) <= 16)
        self.broker = Broker(cfg["mqtt"]) if "mqtt" in cfg else None
        self.clock = Clock(cfg["ntp"]) if "ntp" in cfg else None
        self.discovery = name_list(cfg.get("discovery", []), self.catalog)
        require(not self.discovery or (self.broker and len(self.discovery) <= 64
                                      and not any(k.endswith(".speedKmh") for k in self.discovery)),
                "Discovery requires MQTT and non-location sensors")
        if self.broker:
            self.actions.append("mqtt")
            self.secrets.append(self.broker.password.decode())
        self.services = {}
        self.samples = Queue(maxsize=96)
        self.effects = Queue(maxsize=32)
        self.done = threading.Event()
        self.workers = []
        self.lock = threading.RLock()
        self.readings = {}
        self.latched = {}
        self.db = None

    def _source(self, name, fields):
        require(identifier(name) not in self.sources, "Duplicate IoT device name")
        self.sources[name] = [f"{name}.{field}" for field in fields]
        self.catalog.update({f"{name}.{field}": unit for field, unit in fields.items()})

    def start(self):
        self.db = sqlite3.connect(self.path, check_same_thread=False)
        self.db.row_factory = sqlite3.Row
        self.db.executescript("""
            CREATE TABLE IF NOT EXISTS readings(
                id INTEGER PRIMARY KEY,series TEXT,at INTEGER,value REAL,delta REAL,reset INTEGER);
            CREATE INDEX IF NOT EXISTS readings_by_source ON readings(series,id);
            CREATE TABLE IF NOT EXISTS rules(
                id INTEGER PRIMARY KEY AUTOINCREMENT,key TEXT,cmp TEXT,threshold REAL,
                action TEXT,cooldown INTEGER,enabled INTEGER,last INTEGER);
            CREATE TABLE IF NOT EXISTS events(
                id INTEGER PRIMARY KEY,at INTEGER,key TEXT,value REAL,action TEXT,result TEXT);
        """)
        with self.db:
            for row in self.db.execute("SELECT * FROM rules"):
                if row["key"] not in self.catalog or row["action"] not in self.actions:
                    self.db.execute("UPDATE rules SET enabled=0 WHERE id=?", (row["id"],))
        for label, service in (("mqtt", self.broker), ("ntp", self.clock)):
            if service:
                self.services[label] = True
                self._spawn(self._serve, label, service)
                service.ready.wait(timeout=2)
        self._spawn(self._consume, self.samples, self._sample)
        self._spawn(self._consume, self.effects, self._effect)
        for name, device in self.devices.items():
            self._spawn(self._poll, name, device)

    def _spawn(self, task, *args):
        worker = threading.Thread(target=task, args=args, daemon=True)
        worker.start()
        self.workers.append(worker)

    def close(self):
        if self.done.is_set():
            return
        self.done.set()
        for service in (self.broker, self.clock):
            if service:
                service.close()
        for worker in self.workers:
            worker.join(timeout=.5)
        with self.lock:
            if self.db:
                self.db.close()

    def _serve(self, label, service):
        try:
            service.run()
        except Exception as exc:
            logging.warning("IoT %s unavailable (%s)", label, type(exc).__name__)
        finally:
            with self.lock:
                self.services[label] = False
            service.ready.set()

    def _poll(self, name, device):
        while not self.done.is_set():
            try:
                readings = device.read()
            except Exception as exc:
                logging.warning("IoT %s offline (%s)", name, type(exc).__name__)
                readings = {}
            self._queue(name, readings)
            self.done.wait(self.interval)

    def observe(self, name, state, extra):
        self._queue(name, *project(state, extra, name in self.track))

    def _queue(self, name, values, point=None):
        try:
            self.samples.put_nowait((name, values, point, int(time.time())))
        except Full:
            logging.warning("IoT input queue full")

    def _consume(self, source, process):
        while not self.done.is_set():
            try:
                item = source.get(timeout=.2)
            except Empty:
                if source is self.samples and self.discovery:
                    with self.lock:
                        now = int(time.time())
                        for key in self.discovery:
                            entry = self.readings.get(key)
                            if entry and not 0 <= now-entry["at"] <= self.max_age:
                                del self.readings[key]
                                self._discover(key, None)
                continue
            try:
                process(*item)
            except Exception as exc:
                logging.warning("IoT processing error (%s)", type(exc).__name__)
            finally:
                source.task_done()

    def _sample(self, name, values, point, now):
        with self.lock, self.db:
            if not 0 <= time.time() - now <= self.max_age:
                values, point = {}, None
            recording = name in self.recording
            changed = {}
            continuous = set()
            for key in self.sources[name]:
                field = key.split(".")[1]
                value = values.get(field)
                last = self.readings.pop(key, None)
                if value is not None:
                    changed[key] = value
                    if last and 0 <= now-last["at"] <= self.max_age:
                        continuous.add(key)
                    self.readings[key] = {"at": now, "value": value, "unit": self.catalog[key]}
                if key in self.discovery:
                    self._discover(key, value)
            for meter in self.meters.values():
                if meter.source in changed:
                    meter.add(self.db, now, changed[meter.source])
            for rule in self.db.execute("SELECT * FROM rules WHERE enabled=1"):
                key, ident = rule["key"], rule["id"]
                if key not in self.sources[name]:
                    continue
                value = changed.get(key)
                previous = self.latched.get(ident) if key in continuous else None
                active = value is not None and COMPARE[rule["cmp"]](value, rule["threshold"])
                self.latched[ident] = active if value is not None else None
                # Require an observed false-to-true transition after start, gaps and edits.
                if not active or previous is not False or now-rule["last"] < rule["cooldown"]:
                    continue
                self.db.execute("UPDATE rules SET last=? WHERE id=?", (now, ident))
                action = rule["action"]
                if action == "log":
                    self._log(now, key, value, action, "ok")
                elif action.startswith(("start:", "stop:")):
                    op, target = action.split(":")
                    self._record(op, target)
                    self._log(now, key, value, action, "ok")
                else:
                    try:
                        self.effects.put_nowait((ident, now, key, value, action))
                    except Full:
                        self._log(now, key, value, action, "dropped")
            if point and (recording or name in self.recording):
                points = self.track[name]
                gap = name in self.gaps or (points and not 0 <= now-points[-1][0] <= self.max_age)
                points.append((now, *point, bool(gap)))
                self.gaps.discard(name)
            elif name in self.track:
                self.gaps.add(name)

    def _effect(self, ident, now, key, value, action):
        with self.lock:
            row = self.db.execute("SELECT enabled,last FROM rules WHERE id=?", (ident,)).fetchone()
            fresh = (row and row["enabled"] and row["last"] == now and self.latched.get(ident)
                     and 0 <= time.time()-now <= min(60, self.max_age))
        result = "skipped"
        if fresh:
            result = "ok"
            try:
                if action == "notify":
                    for send in self.targets.values():
                        try:
                            send(f"RouterBox · {key} = {value} {self.catalog[key]}")
                        except Exception:
                            result = "error"
                elif action == "mqtt":
                    payload = json.dumps(dict(key=key, value=value, at=now))
                    require(self.broker.publish("routerbox/events", payload, False))
                else:
                    op, name = action.split(":")
                    self._switch(name, op == "on")
            except Exception:
                result = "error"
        with self.lock:
            if not self.done.is_set():
                with self.db:
                    self._log(now, key, value, action, result)

    def _switch(self, name, on):
        require(name in self.relay and type(on) is bool)
        lock = self.relay[name]
        require(lock.acquire(blocking=False), "Relay busy")
        try:
            self.devices[name].switch(on)
        finally:
            lock.release()

    def _log(self, now, key, value, action, result):
        self.db.execute("INSERT INTO events(at,key,value,action,result) VALUES(?,?,?,?,?)",
                        (now, key, value, action, result))
        self.db.execute("DELETE FROM events WHERE id <= (SELECT max(id)-256 FROM events)")

    def _discover(self, key, value):
        name, field = key.split(".")
        topic = f"routerbox/{name}/{field}/state"
        if value is not None:
            uid = f"rb_{name}_{field}"
            device = {"identifiers": ["rb_"+name], "name": name}
            info = {"name": field, "unique_id": uid, "state_topic": topic, "device": device,
                    "expire_after": self.max_age}
            if self.catalog[key]:
                info["unit_of_measurement"] = self.catalog[key]
            self.broker.publish(f"homeassistant/sensor/{uid}/config", json.dumps(info))
        self.broker.publish(topic, str(value) if value is not None else "")

    def _record(self, op, name):
        require(name in self.track and op in ("start", "stop", "clear"))
        if op == "start":
            if name not in self.recording:
                self.gaps.add(name)
            self.recording.add(name)
        else:
            self.recording.discard(name)
            if op == "clear":
                self.track[name].clear()

    def _rules(self, data):
        if data.get("op") == "add":
            require(self.db.execute("SELECT count(*) FROM rules").fetchone()[0] < 32)
            require(data.get("key") in self.catalog and data.get("cmp") in COMPARE and
                    data.get("action") in self.actions and numeric(data.get("limit")) is not None)
            integer(data.get("cooldown"), 60, 86400)
            row = self.db.execute("INSERT INTO rules(key,cmp,threshold,action,cooldown,enabled,last) "
                                  "VALUES(:key,:cmp,:limit,:action,:cooldown,1,0)", data)
            return {"id": row.lastrowid}
        ident = integer(data.get("id"), 1, 2**63-1)
        rule = self.db.execute("SELECT * FROM rules WHERE id=?", (ident,)).fetchone()
        require(rule and data.get("op") in ("delete", "pause", "resume"))
        self.latched.pop(ident, None)
        if data["op"] == "delete":
            self.db.execute("DELETE FROM rules WHERE id=?", (ident,))
        else:
            enabled = data["op"] == "resume"
            require(not enabled or rule["key"] in self.catalog and rule["action"] in self.actions)
            self.db.execute("UPDATE rules SET enabled=? WHERE id=?", (enabled, ident))
        return {"ok": True}

    def _state(self):
        now = int(time.time())
        return {
            "sensors": {k: r for k, r in self.readings.items() if 0 <= now-r["at"] <= self.max_age},
            "catalog": self.catalog, "actions": self.actions, "services": self.services.copy(),
            "rules": [dict(r) for r in self.db.execute("SELECT * FROM rules ORDER BY id")],
            "events": [dict(r) for r in self.db.execute("SELECT * FROM events ORDER BY id DESC LIMIT 32")],
            "meters": {k: m.view(self.db) for k, m in self.meters.items()},
            "gps": {k: {"count": len(v), "recording": k in self.recording} for k, v in self.track.items()},
            "tiles": self.tiles is not None, "attribution": self.attribution,
        }

    def _tile(self, suffix):
        match = re.fullmatch(r"tile/([0-9]{1,2})/([0-9]{1,7})/([0-9]{1,7})", suffix)
        require(match and self.tiles)
        z, x, y = map(int, match.groups())
        require(z <= 20 and x < 2**z and y < 2**z)
        path = (self.tiles / str(z) / str(x) / f"{y}.png").resolve()
        require(path.is_relative_to(self.tiles) and path.is_file())
        with path.open("rb") as tile:
            blob = tile.read(524289)
        require(len(blob) <= 524288 and blob.startswith(b"\x89PNG\r\n\x1a\n"))
        return blob, "image/png"

    def handle(self, suffix, data):
        if data is None:
            kind, _, name = suffix.partition("/")
            if kind == "tile":
                return self._tile(suffix)
            with self.lock:
                if suffix == "state":
                    return self._state()
                if kind == "track" and name in self.track:
                    points = self.track[name]
                    return {"points": [list(p[:3]) for p in points],
                            "breaks": [i for i, p in enumerate(points) if i and p[3]]}
                if kind == "meter" and name in self.meters:
                    return self.meters[name].export(self.db)
        elif isinstance(data, dict) and data.get("confirmed") is True:
            if suffix == "switch":
                name, on = data.get("name"), data.get("on")
                require(name in self.relay and type(on) is bool)
                result = "error"
                try:
                    self._switch(name, on)
                    result = "ok"
                finally:
                    with self.lock, self.db:
                        self._log(int(time.time()), name, int(on), ("on:" if on else "off:")+name, result)
                return {"ok": True}
            with self.lock, self.db:
                if suffix == "rules":
                    return self._rules(data)
                if suffix == "gps":
                    self._record(data.get("op"), data.get("name"))
                    return {"ok": True}
        raise ValueError("Invalid IoT request")
