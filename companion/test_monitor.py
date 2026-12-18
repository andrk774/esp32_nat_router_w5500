import json
import threading
import unittest
from types import SimpleNamespace
from http.server import ThreadingHTTPServer
from urllib.error import HTTPError
from unittest.mock import Mock

from monitor import snapshot, display, chart_points
from service import Panel
from test_companion import STATUS, EXTRA, CLIENT
from router import project


class Monitoring(unittest.TestCase):
    def test_loopback(self):
        state=project(dict(STATUS, clients=[dict(mac=CLIENT,rx=10,tx=17)]),EXTRA)
        server=ThreadingHTTPServer(("127.0.0.1",0),Panel)
        server.admin,server.monitor="a"*40,"m"*40
        server.routers={"home":SimpleNamespace(state=state,extra={"sensors":{"gps":"PRIVATE"}})}
        thread=threading.Thread(target=server.serve_forever,args=(.01,),daemon=True)
        thread.start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        self.assertRaises(HTTPError,snapshot,server.server_port,server.admin)
        view=snapshot(server.server_port,server.monitor)
        self.assertEqual(view["home"]["count"],1)
        self.assertNotIn(CLIENT,json.dumps(view))
        self.assertNotIn("PRIVATE",json.dumps(view))
        self.assertNotIn("clients",view["home"])
        server.routers["home"].state={"online":False}
        self.assertEqual(snapshot(server.server_port,server.monitor),{"home":{"online":False}})
        self.assertEqual(display("home",{"online":False})[1],"Недоступен")
        server.metrics="s"*40
        ext=Mock()
        ext.handle.return_value=(b'routerbox_online{router="home"} 1\n',"text/plain")
        server.extensions={"ops":ext}
        import http.client
        client=http.client.HTTPConnection("127.0.0.1",server.server_port)
        for key, route, expected in [(server.monitor,"/metrics",401),(server.metrics,"/routers",401),
                                      (server.metrics,"/metrics",200),(server.monitor,"/routers",401)]:
            client.request("GET",route,headers={"Authorization":"Bearer "+key})
            resp=client.getresponse()
            self.assertEqual(resp.status,expected)
            resp.read()
        client.close()
        ext.handle.assert_called_once_with("metrics",None)

    def test_points(self):
        self.assertEqual(chart_points([],300,80),[])
        self.assertEqual(len(chart_points([12,32,None,11],300,80)),2)
        self.assertIn("Нет интернета",display("north",dict(online=True,internet=False)))
