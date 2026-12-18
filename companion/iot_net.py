"""Opt-in LAN protocols for RouterBox Companion. No name lookups or redirects."""
import asyncio
import http.client
from ipaddress import IPv4Address, IPv4Network
import json
import logging
import re
import secrets
import socket
import ssl
import struct
import threading
import time
from urllib.parse import urlencode

from router import numeric, require, secret


LAN = tuple(map(IPv4Network, ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16", "127.0.0.0/8")))


def integer(n, minimum, maximum):
    require(type(n) is int and minimum <= n <= maximum, "Invalid IoT integer")
    return n


def local(host):
    require(isinstance(host, str) and any(IPv4Address(host) in block for block in LAN),
            "Private IPv4 address required")
    return host


def settings(cfg, keys):
    require(type(cfg) is dict and cfg.keys() <= set(keys.split()), "Unknown IoT option")


def exact(sock, size):
    buf = bytearray()
    while len(buf) < size:
        data = sock.recv(size - len(buf))
        require(data, "Truncated response")
        buf.extend(data)
    return bytes(buf)


class Modbus:
    """Single read-only holding/input register or two-word value."""
    def __init__(self, cfg):
        settings(cfg, "host port unit function register format scale")
        self.host = local(cfg["host"])
        self.port = integer(cfg.get("port", 502), 1, 65535)
        self.unit = integer(cfg.get("unit", 1), 1, 247)
        self.function = integer(cfg.get("function", 3), 3, 4)
        self.fmt = "!" + {"u16": "H", "s16": "h", "u32": "I", "s32": "i", "float": "f"}[cfg.get("format", "u16")]
        self.size = struct.calcsize(self.fmt)
        self.register = integer(cfg["register"], 0, 65536 - self.size//2)
        self.scale = numeric(cfg.get("scale", 1))
        require(self.scale and abs(self.scale) <= 1e9)

    def read(self):
        tx = secrets.randbits(16)
        with socket.create_connection((self.host, self.port), timeout=3) as sock:
            sock.sendall(struct.pack("!HHHBBHH", tx, 0, 6, self.unit, self.function, self.register, self.size//2))
            require(exact(sock, 9) == struct.pack("!HHHBBB", tx, 0, 3+self.size, self.unit, self.function, self.size))
            value, = struct.unpack(self.fmt, exact(sock, self.size))
            require(numeric(value*self.scale) is not None)
            return {"value": value*self.scale}


class Plug:
    """Tasmota Status 10 and explicitly authorized absolute relay state only."""
    def __init__(self, cfg):
        settings(cfg, "host port tls ca_file password_env allow_plaintext relay")
        self.host = local(cfg["host"])
        tls = cfg.get("tls", True)
        self.relay = cfg.get("relay", False)
        require(type(tls) is bool and type(self.relay) is bool)
        require(tls or IPv4Address(self.host).is_loopback or cfg.get("allow_plaintext") is True,
                "Tasmota requires HTTPS or explicit plaintext opt-in")
        require(tls or ("password_env" not in cfg and "ca_file" not in cfg), "HTTPS required for credentials")
        self.password = secret(cfg["password_env"], 12) if "password_env" in cfg else None
        self.port = integer(cfg.get("port", 443 if tls else 80), 1, 65535)
        self.tls = ssl.create_default_context(cafile=cfg.get("ca_file")) if tls else None

    def _command(self, command):
        args = {"cmnd": command}
        if self.password:
            args.update(user="admin", password=self.password)
        if self.tls:
            conn = http.client.HTTPSConnection(self.host, self.port, context=self.tls, timeout=3)
        else:
            conn = http.client.HTTPConnection(self.host, self.port, timeout=3)
        try:
            conn.request("GET", "/cm?" + urlencode(args))
            response = conn.getresponse()
            require(response.status == 200)
            data = response.read(16385)
            require(len(data) <= 16384)
            return json.loads(data)
        finally:
            conn.close()

    def read(self):
        energy = self._command("Status 10").get("StatusSNS", {}).get("ENERGY", {})
        values = {field: energy[key] for key, field in (("Total", "kWh"), ("Power", "powerW"),
                  ("Current", "currentA"), ("Voltage", "voltageV")) if numeric(energy.get(key)) is not None}
        if self.relay:
            power = self._command("Power").get("POWER")
            if power in ("ON", "OFF"):
                values["relayOn"] = int(power == "ON")
        return values

    def switch(self, on):
        require(self.relay and type(on) is bool)
        state = "ON" if on else "OFF"
        require(self._command("Power " + state)["POWER"] == state)


def timestamp(now):
    return struct.pack("!II", (int(now) + 2208988800) & 0xffffffff, int((now % 1) * 2**32))


class Clock:
    """Small unicast SNTP server for a single trusted subnet with a host reference clock."""
    def __init__(self, cfg):
        settings(cfg, "host port clients")
        self.host = local(cfg.get("host", "127.0.0.1"))
        self.port = integer(cfg.get("port", 123), 1, 65535)
        self.clients = IPv4Network(cfg.get("clients", "127.0.0.0/8"))
        require(any(self.clients.subnet_of(block) and IPv4Address(self.host) in block for block in LAN),
                "Set a local NTP client subnet")
        self.recent = {}
        self.ready = threading.Event()
        self.done = threading.Event()

    def response(self, data, client, now):
        if (len(data) != 48 or data[0] & 63 not in (27, 35) or IPv4Address(client) not in self.clients
                or not 1704067200 <= now < 4102444800):
            return None
        tick = time.monotonic()
        self.recent = {ip: at for ip, at in self.recent.items() if tick - at < 1}
        if client in self.recent or len(self.recent) >= 64:
            return None
        self.recent[client] = tick
        stamp = timestamp(now)
        return (bytes([(data[0] & 56) + 4, 10, 6, 236]) + struct.pack("!II", 0, 6554) + b"LOCL"
                + stamp + data[40:48] + stamp + timestamp(time.time()))

    def run(self):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
            sock.bind((self.host, self.port))
            sock.settimeout(.2)
            self.ready.set()
            while not self.done.is_set():
                try:
                    data, peer = sock.recvfrom(49)
                except TimeoutError:
                    continue
                response = self.response(data, peer[0], time.time())
                if response:
                    try:
                        sock.sendto(response, peer)
                    except OSError:
                        logging.warning("SNTP reply failed")

    def close(self):
        self.done.set()


def matches(pattern, topic):
    """MQTT level filters."""
    if topic.startswith("$") and not pattern.startswith("$"):
        return False
    levels = topic.split("/")
    for i, token in enumerate(pattern.split("/")):
        if token == "#":
            return True
        if i >= len(levels) or token not in ("+", levels[i]):
            return False
    return i + 1 == len(levels)


def send(writer, header, payload=b""):
    n = len(payload)
    buf = bytearray([header])
    while n >= 128:
        buf.append(128 + n % 128)
        n //= 128
    buf.append(n)
    if writer.transport.get_write_buffer_size() > 262144:
        writer.close()
    elif not writer.is_closing():
        writer.write(buf + payload)


async def receive(reader):
    header = (await reader.readexactly(1))[0]
    n = (await reader.readexactly(1))[0]
    if n >= 128:
        n -= 128
        n += (await reader.readexactly(1))[0] * 128
    require(n <= 8192)
    return header, Packet(await reader.readexactly(n))


class Packet:
    """Bounded MQTT length-prefixed fields."""
    def __init__(self, body):
        self.body = body

    def take(self, n):
        require(len(self.body) >= n)
        chunk, self.body = self.body[:n], self.body[n:]
        return chunk

    def number(self):
        return int.from_bytes(self.take(2), "big")

    def string(self):
        value = self.take(self.number()).decode()
        require(value.isprintable())
        return value

    def topic(self, subscription=False):
        topic = self.string()
        require(0 < len(topic.encode()) <= 256 and topic.count("/") <= 16)
        if subscription:
            parts = topic.split("/")
            require(all(("+" not in p or p == "+") and ("#" not in p or p == "#" and i == len(parts)-1)
                        for i, p in enumerate(parts)))
        else:
            # State and Discovery belong exclusively to Companion.
            require("+" not in topic and "#" not in topic and
                    (topic.split("/")[0] not in ("homeassistant", "routerbox") or topic == "homeassistant/status"))
        return topic


class Broker:
    """In-memory MQTT 3.1.1 subset. One trusted client group, no offline sessions."""
    def __init__(self, cfg):
        settings(cfg, "host port user password_env cert key")
        self.host = local(cfg.get("host", "127.0.0.1"))
        self.user = cfg.get("user", "routerbox")
        require(re.fullmatch("[A-Za-z0-9_-]{1,32}", self.user))
        self.password = secret(cfg["password_env"]).encode()
        self.tls = None
        if "cert" in cfg or "key" in cfg:
            self.tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            self.tls.minimum_version = ssl.TLSVersion.TLSv1_2
            self.tls.load_cert_chain(cfg["cert"], cfg["key"])
        require(self.tls or IPv4Address(self.host).is_loopback, "MQTT on LAN requires a certificate and key")
        self.port = integer(cfg.get("port", 8883 if self.tls else 1883), 1024, 65535)
        self.clients = {}
        self.pending = 0
        self.retained = {}
        self.user_topics = set()
        self.loop = None
        self.ready = threading.Event()
        self.done = None

    def publish(self, topic, value, retain=True):
        """Schedule from the single sampler thread. All mutable broker state stays in asyncio."""
        if self.loop and self.loop.is_running():
            self.loop.call_soon_threadsafe(self._publish, topic, value.encode(), retain)
            return True
        return False

    def _publish(self, topic, value, retain=False, external=False):
        name = topic.encode()
        payload = struct.pack("!H", len(name)) + name + value
        if retain:
            if value:
                if external:
                    require(topic in self.user_topics or len(self.user_topics) < 128)
                    self.user_topics.add(topic)
                self.retained[topic] = payload
            else:
                self.user_topics.discard(topic)
                self.retained.pop(topic, None)
        for writer, filters in self.clients.values():
            if any(matches(pattern, topic) for pattern in filters):
                send(writer, 48, payload)

    def _subscribe(self, writer, filters, data, remove):
        ident = data.take(2)
        require(ident != bytes(2) and data.body)
        topics = []
        while data.body:
            topic = data.topic(subscription=True)
            topics.append(topic)
            require(len(topics) <= 128)
            if remove:
                filters.discard(topic)
            else:
                require(data.take(1)[0] <= 2)
                filters.add(topic)
                require(len(filters) <= 128)
        if remove:
            send(writer, 176, ident)
        else:
            send(writer, 144, ident + bytes(len(topics)))
            for topic, payload in self.retained.items():
                if any(matches(pattern, topic) for pattern in topics):
                    send(writer, 49, payload)

    async def client(self, reader, writer):
        self.pending += 1
        name, will = None, None
        try:
            require(self.pending <= 24)
            header, data = await asyncio.wait_for(receive(reader), 8)
            require(header == 16 and data.string() == "MQTT" and data.take(1) == b"\x04")
            flags, keepalive = data.take(1)[0], data.number()
            require(not flags & 1 and ((flags & 4 and flags & 24 <= 8) or not flags & 60))
            ident = data.string()
            require(len(ident) <= 128 and (ident or flags & 2))
            if not ident:
                ident = secrets.token_hex(16)
            if flags & 4:
                last = (data.topic(), data.take(data.number()), bool(flags & 32), True)
            if (flags & 192 != 192 or data.string() != self.user or
                    not secrets.compare_digest(data.take(data.number()), self.password)):
                send(writer, 32, b"\x00\x05")
                return
            require(not data.body and ident not in self.clients)
            filters = set()
            self.clients[ident] = writer, filters
            name = ident
            if flags & 4:
                will = last
            send(writer, 32, bytes(2))
            seen, epoch = 0, time.monotonic()
            while True:
                await asyncio.wait_for(writer.drain(), 5)
                header, data = await asyncio.wait_for(receive(reader), min(keepalive * 1.5 or 900, 900))
                if time.monotonic() - epoch >= 1:
                    seen, epoch = 0, time.monotonic()
                seen += 1
                require(seen <= 128)
                if header in (48, 49, 50, 51, 58, 59):
                    topic = data.topic()
                    if header & 2:
                        message_id = data.take(2)
                        require(message_id != bytes(2))
                    self._publish(topic, data.body, bool(header & 1), True)
                    if header & 2:
                        send(writer, 64, message_id)
                elif header in (130, 162):
                    self._subscribe(writer, filters, data, header == 162)
                elif header == 192 and not data.body:
                    send(writer, 208)
                elif header == 224 and not data.body:
                    will = None
                    break
                else:
                    break
        except (ValueError, OSError, EOFError, TimeoutError):
            pass
        finally:
            self.pending -= 1
            writer.close()
            if name:
                del self.clients[name]
                if will:
                    try:
                        self._publish(*will)
                    except ValueError:
                        logging.warning("MQTT will dropped at retained topic limit")

    async def _listen(self):
        server = await asyncio.start_server(self.client, self.host, self.port, ssl=self.tls,
                                            limit=16384, backlog=24)
        self.loop = asyncio.get_running_loop()
        self.done = asyncio.Event()
        async with server:
            self.ready.set()
            await self.done.wait()

    def run(self):
        asyncio.run(self._listen())

    def close(self):
        if self.loop and self.loop.is_running():
            self.loop.call_soon_threadsafe(self.done.set)
