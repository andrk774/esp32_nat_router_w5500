"""Wire tests on isolated loopback sockets. No devices or DNS required."""
import asyncio
import http.server
import json
import os
import socket
import struct
import threading
import unittest
from unittest.mock import patch

import iot_net as net


class Services(unittest.TestCase):
    def test_local_only(self):
        for address in ('0.0.0.0', '8.8.8.8', 'example.net', '169.254.169.254', '::1'):
            with self.subTest(address=address), self.assertRaises(ValueError):
                net.Clock({'host': address})
        with self.assertRaises(ValueError):
            net.Clock({'host': '192.168.1.6'})  # require explicit client subnet
        with self.assertRaises(ValueError):
            net.Clock({'host': '192.168.1.6', 'clients': '0.0.0.0/0'})
        with self.assertRaises(ValueError):
            net.Modbus({'host': '10.0.1.5', 'function': 6, 'register': 9})
        with self.assertRaises(ValueError):
            net.Plug({'host': '10.0.1.5', 'tls': False})
        with self.assertRaises(ValueError):
            net.Plug({'host': '127.0.0.1', 'relay': 'yes'})

    def test_ntp(self):
        clock = net.Clock({'host': '10.0.1.5', 'clients': '10.0.1.0/24'})
        query = b'\x23' + bytes(39) + b'abcdefgh'
        for request, host, stamp in [(query, '127.0.0.1', 1800000000), (query, '10.0.1.2', 0),
                                     (query[:40], '10.0.1.2', 1800000000),
                                     (b'\x24'+query[1:], '10.0.1.2', 1800000000)]:
            self.assertIsNone(clock.response(request, host, stamp))
        reply = clock.response(query, '10.0.1.2', 1800000000.5)
        self.assertEqual(len(reply), 48)
        self.assertEqual(reply[0], 0x24)
        self.assertEqual(reply[24:32], b'abcdefgh')
        self.assertEqual(struct.unpack_from('!II', reply, 32), (4008988800, 2147483648))
        self.assertIsNone(clock.response(query, '10.0.1.2', 1800000000.55))

    def test_modbus_big_endian_and_mismatched_reply(self):
        with socket.create_server(('127.0.0.1', 0)) as server:
            server.settimeout(3)
            calls = []
            def mock_device():
                for unit in [7, 8]:
                    sock, _ = server.accept()
                    with sock:
                        req = sock.recv(12, socket.MSG_WAITALL)
                        calls.append(req[2:])
                        sock.sendall(req[:2] + bytes([0,0,0,7,unit,4,4,0,1,0,2]))
            worker = threading.Thread(target=mock_device, daemon=True)
            worker.start()
            client = net.Modbus({'host': '127.0.0.1', 'port': server.getsockname()[1],
                                 'unit': 7, 'function': 4, 'register': 6, 'format': 'u32', 'scale': .5})
            self.assertEqual(client.read(), {'value': 32769})
            with self.assertRaises(ValueError):
                client.read()
            worker.join(3)
            self.assertEqual(calls, [bytes([0,0,0,6,7,4,0,6,0,2])] * 2)

    def test_tasmota_fixed_commands(self):
        calls = []
        class Mock(http.server.BaseHTTPRequestHandler):
            def log_message(self, *_):
                pass

            def do_GET(self):
                calls.append(self.path)
                self.send_response(200)
                self.end_headers()
                self.wfile.write(json.dumps({'StatusSNS': {'ENERGY': {'Power': 110, 'Total': 5.01,
                                                                         'Current': 'invalid'}},
                                             'POWER': 'OFF'}).encode())

        with http.server.HTTPServer(('127.0.0.1', 0), Mock) as server:
            thread = threading.Thread(target=server.serve_forever, daemon=True)
            thread.start()
            try:
                cfg = {'host': '127.0.0.1', 'port': server.server_port, 'tls': False}
                with self.assertRaises(ValueError):
                    net.Plug(cfg).switch(False)
                device = net.Plug(dict(cfg, relay=True))
                self.assertEqual(device.read(), {'powerW': 110, 'kWh': 5.01, 'relayOn': 0})
                device.switch(False)
                with self.assertRaises(ValueError):
                    device.switch('Restart')
                self.assertEqual(calls, ['/cm?cmnd=Status+10', '/cm?cmnd=Power', '/cm?cmnd=Power+OFF'])
            finally:
                server.shutdown()
                thread.join()


def string(value):
    return struct.pack('!H', len(value)) + value


def frame(code, data):
    assert len(data) < 128
    return bytes([code, len(data)]) + data


@patch.dict(os.environ, {'MQTT_SECRET': 'A'*36})
class MQTT(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        with patch.dict(os.environ, MQTT_SECRET='A'*36):
            self.broker = net.Broker({'password_env': 'MQTT_SECRET'})
        self.server = await asyncio.start_server(self.broker.client, '127.0.0.1', 0)
        self.port = self.server.sockets[0].getsockname()[1]
        self.connections = []

    async def asyncTearDown(self):
        for conn in self.connections:
            conn.close()
            await conn.wait_closed()
        self.server.close()
        await self.server.wait_closed()

    async def connect(self, valid=True):
        reader, writer = await asyncio.open_connection('127.0.0.1', self.port)
        self.connections.append(writer)
        writer.write(frame(16, string(b'MQTT') + bytes([4,194,0,20]) +
                           string(str(len(self.connections)).encode()) + string(b'routerbox') +
                           string(b'A'*36 if valid else b'B'*36)))
        self.assertEqual(await asyncio.wait_for(reader.readexactly(4), 2), bytes([32,2,0,0 if valid else 5]))
        return reader, writer

    async def test_auth_and_protected_namespaces(self):
        with self.assertRaises(ValueError):
            net.Broker({'host': '192.168.1.4', 'password_env': 'MQTT_SECRET'})
        reader, _ = await self.connect(False)
        self.assertEqual(await asyncio.wait_for(reader.read(), 2), b'')
        for topic in [b'routerbox/car/LOCK', b'homeassistant/sensor/x/config', b'local/#']:
            reader, writer = await self.connect()
            writer.write(frame(49, string(topic) + b'ignore'))
            self.assertEqual(await asyncio.wait_for(reader.read(), 2), b'')

    async def test_full_discovery_and_state_filters(self):
        reader, writer = await self.connect()
        topics = [b'homeassistant/#'] + [f'routerbox/home/s{i}/state'.encode() for i in range(64)]
        for i, topic in enumerate(topics, 1):
            ident = struct.pack('!H', i)
            writer.write(frame(130, ident + string(topic) + b'\x00'))
            self.assertEqual(await asyncio.wait_for(reader.readexactly(5), 2), frame(144, ident+b'\x00'))

    async def test_retain_qos_and_subscriptions(self):
        topic = string(b'office/light')
        reader, writer = await self.connect()
        writer.write(frame(51, topic + b'\x00\x03on'))
        self.assertEqual(await asyncio.wait_for(reader.readexactly(4), 2), bytes([64,2,0,3]))
        other, subscriber = await self.connect()
        subscriber.write(frame(130, b'\x00\x01' + string(b'+/light') + b'\x01'))
        retained = frame(49, topic + b'on')
        self.assertEqual(await asyncio.wait_for(other.readexactly(5+len(retained)), 2),
                         bytes([144,3,0,1,0]) + retained)
        writer.write(frame(48, topic + b'off'))
        self.assertEqual(await asyncio.wait_for(other.readexactly(19), 2), frame(48, topic + b'off'))
        subscriber.write(frame(162, b'\x00\x04' + string(b'+/light')))
        self.assertEqual(await asyncio.wait_for(other.readexactly(4), 2), bytes([176,2,0,4]))
        writer.write(frame(48, topic + b'again') + b'\xc0\x00')
        self.assertEqual(await asyncio.wait_for(reader.readexactly(2), 2), b'\xd0\x00')
        subscriber.write(b'\xc0\x00')
        self.assertEqual(await asyncio.wait_for(other.readexactly(2), 2), b'\xd0\x00')
