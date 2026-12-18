import datetime as dt
import tempfile
import threading
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

from ops import Extension
from test_companion import CLIENT, STATUS, EXTRA
from router import project

T = int(dt.datetime(2026,10,10,10,tzinfo=dt.timezone.utc).timestamp())


def record(uptime=100, amount=100, connected=True):
    return project(dict(STATUS,ota="valid",uptime=uptime,internet=connected,mode="eth",
                        quality=[{"mode":"eth","up":True,"latency":24,"failedChecks":0}],
                        clients=[dict(mac=CLIENT,rx=amount,tx=100)]),EXTRA)


class Operations(unittest.TestCase):
    def setUp(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.routers={k:SimpleNamespace(lock=threading.Lock(),zone=dt.timezone.utc,state=record(),api=Mock(return_value={"ok":True}))
                      for k in ["north","south"]}
        self.ops=Extension({"fleet":True,"interval":60},self.routers,Path(tmp.name)/'ops.db',{})
        self.extra={"update":{"fleet":True,"policy":"signed","stage":"idle","busy":False}}
        self.command=dict(tag="v2.9.0-rc1",routers=["north","south"],confirm=True)

    def test_accounting(self):
        for elapsed, up, rx, wan in [(0,100,20,True),(60,160,3020,False),(120,220,6000,True),
                                     (180,1,12000,True),(3600,3400,14000,True)]:
            self.ops.observe("north",record(up,rx,wan),self.extra,now=T+elapsed)
        view=self.ops.summary("north",T,T+4000)
        self.assertEqual(view["seen"],180)
        self.assertEqual(view["down"],60)
        self.assertEqual(view["clients"][0]["bytes"],5980)
        self.assertEqual(view["providers"][0]["mode"],"eth")
        self.assertEqual(view["versions"][0]["latency"],24)
        self.assertEqual(view["weekdays"][0]["day"],5)
        self.assertTrue(self.ops.handle("pdf/north/2026-10",None)[0].startswith(b"%PDF"))
        self.assertIn('routerbox_uptime_seconds{router="north"} 100',self.ops.metrics())
        self.assertNotIn(CLIENT,self.ops.metrics())

    def test_unplugged_and_failover(self):
        self.ops.isps={"north":{"eth":"Cable","ppp":"Mobile"}}
        primary={"mode":"eth","up":False,"latency":23}
        backup={"mode":"ppp","up":False}
        for i,(mode,internet,quality) in enumerate([
                ("off",None,[primary,backup]),
                ("ppp",True,[primary,dict(backup,up=True,latency=45)]),
                ("eth",None,[dict(primary,up=True),dict(backup,up=True)]),
                ("off",None,[]),
                ("off",None,[{"mode":"eth"}]),
                ("eth",False,[dict(primary,up=True),dict(backup,up=True)]),
                ("eth",True,[dict(primary,up=True)])]):
            state=project(dict(STATUS,mode=mode,internet=internet,quality=quality),EXTRA)
            self.ops.observe("north",state,self.extra,now=T+60*i)
            self.routers["north"].state=state
            if i==0:
                self.assertIn('routerbox_internet{router="north"} 0',self.ops.metrics())
            elif internet is None:
                self.assertNotIn('routerbox_internet{router="north"}',self.ops.metrics())
        view=self.ops.summary("north",T,T+3600)
        self.assertEqual((view["seen"],view["down"]),(180,120))
        for key in ("history","weekdays","versions"):
            self.assertEqual((view[key][0]["seen"],view[key][0]["down"]),(180,120))
        self.assertEqual({p["mode"]:(p["seen"],p["down"]) for p in view["providers"]},
                         {"Cable":(180,180),"Mobile":(120,60)})

    def test_monthly_pdf_waits_for_interval(self):
        midnight=dt.datetime(2026,11,1,tzinfo=dt.timezone.utc)
        boundary=int(midnight.timestamp())
        with patch("ops.report_pdf",return_value=b"pdf") as pdf:
            for name in self.routers:
                for offset in (-90,-30):
                    self.ops.observe(name,record(),self.extra,now=boundary+offset)
                self.ops.monthly(name,midnight)
            pdf.assert_not_called()
            self.ops.observe("north",record(),self.extra,now=boundary+30)
            self.ops.monthly("north",midnight+dt.timedelta(seconds=31))
            self.assertEqual(pdf.call_args.args[1],"2026-10")
            self.assertEqual(pdf.call_args.args[2]["seen"],90)
            self.ops.observe("south",{"online":False},{},now=boundary+30)
            self.ops.monthly("south",midnight+dt.timedelta(seconds=31))
            self.assertEqual(pdf.call_count,1)
            for name in self.routers:
                self.ops.monthly(name,midnight+dt.timedelta(seconds=131))
            self.assertEqual(pdf.call_count,2)
            self.assertEqual(pdf.call_args.args[2]["seen"],60)

    def test_spike_detected_after_hour_end(self):
        notify=Mock()
        self.ops.targets={"local":notify}
        self.ops.notify=True
        self.ops.minimum=1
        for i in range(7,1,-1):
            self.ops.observe("north",record(100,0),self.extra,now=T-i*3600)
            self.ops.observe("north",record(160,1000),self.extra,now=T-i*3600+60)
        self.ops.observe("north",record(200,0),self.extra,now=T-50)
        self.ops.observe("north",record(260,6*1048576),self.extra,now=T+10)
        self.assertEqual(self.ops.summary("north",T-3600,T+3600)["alerts"],
                         [{"bucket":T-3600,"total":5*1048576}])
        with patch("ops.time.time",return_value=T+15),patch("ops.time.sleep",side_effect=[None,StopIteration]):
            with self.assertRaises(StopIteration):
                self.ops.worker()
        notify.assert_called_once()

    def test_ota(self):
        with patch('ops.time.time',return_value=T):
            for name,router in self.routers.items():
                self.ops.observe(name,router.state,self.extra,now=T)
            self.ops.handle("deploy",self.command)
            self.ops.step(T)
            self.routers["north"].api.assert_called_once_with("/router/extra",dict(
                module="update",op="install",tag="v2.9.0-rc1",allowUnsigned=False))
            self.routers["south"].api.assert_not_called()
            self.ops.observe("north",dict(record(),version="2.9.0-rc1",ota="confirmed"),self.extra,now=T+60)
            self.ops.step(T+60)
            self.routers["south"].api.assert_not_called()
            self.ops.observe("north",dict(record(),version="2.9.0-rc1",ota="confirmed"),self.extra,now=T+120)
            self.ops.step(T+120)
            self.ops.step(T+121)
            self.routers["south"].api.assert_called_once()
            self.ops.step(T+1600)
            self.assertEqual(self.ops.status()['phase'],'stopped')
            self.ops.step(T+1700)
            self.routers["south"].api.assert_called_once()

    def test_preflight(self):
        for n,r in self.routers.items():
            self.ops.observe(n,r.state,self.extra)
        with self.assertRaises(ValueError): self.ops.handle("deploy",dict(self.command,confirm=False))
        with self.assertRaises(ValueError): self.ops.handle("deploy",dict(self.command,tag="v2.8.0-rc1"))
        self.ops.observe("south",record(),{"update":{"policy":"open","fleet":True}})
        with self.assertRaises(ValueError): self.ops.handle("deploy",self.command)
        self.routers["north"].api.assert_not_called()

    def submit(self,extra=None):
        for n,r in self.routers.items():
            self.ops.observe(n,r.state,extra or self.extra,now=T)
        with patch("ops.time.time",return_value=T):
            self.ops.handle("deploy",self.command)
        self.ops.step(T)

    def test_confirmations_must_be_consecutive_and_explicit(self):
        self.submit()
        good=dict(record(),version="2.9.0-rc1",ota="confirmed")
        incomplete=dict(self.extra["update"])
        del incomplete["busy"]
        failures=[(good,{}),(good,{"update":incomplete}),(good,{"update":None}),
                  (dict(good,ota="pending"),self.extra),(record(),self.extra),
                  ({"online":False},{}),(dict(good,internet=None),self.extra)]
        for values in (dict(busy=True),dict(stage="reboot"),dict(fleet=False),dict(policy="open")):
            failures.append((good,{"update":dict(self.extra["update"],**values)}))
        for i,(state,extra) in enumerate(failures):
            with self.subTest(i=i):
                now=T+20*i+10
                self.ops.observe("north",good,self.extra,now=now)
                self.ops.step(now)
                self.assertEqual(self.ops.status()["passed"],1)
                self.ops.observe("north",state,extra,now=now+10)
                self.ops.step(now+10)
                self.assertEqual(self.ops.status()["passed"],0)
                self.assertEqual(self.ops.status()["phase"],"waiting")
        self.routers["south"].api.assert_not_called()

    def test_only_new_errors_stop_rollout(self):
        error={"update":dict(self.extra["update"],stage="transferError")}
        self.submit(error)
        self.ops.step(T+5)
        self.assertEqual(self.ops.status()["phase"],"waiting")
        self.ops.observe("north",record(),error,now=T+60)
        self.ops.step(T+60)
        self.assertEqual(self.ops.status()["phase"],"stopped")

    def test_poll_queued_before_install_response(self):
        for name,router in self.routers.items():
            self.ops.observe(name,router.state,self.extra,now=T)
        with patch("ops.time.time",return_value=T) as clock:
            self.ops.handle("deploy",self.command)
            def install(*args):
                clock.return_value=T+10
                return {"ok":True}
            self.routers["north"].api.side_effect=install
            self.ops.step()
        error={"update":dict(self.extra["update"],stage="installError")}
        self.ops.observe("north",record(),error,now=T+5)
        self.ops.step(T+15)
        self.assertEqual(self.ops.status()["phase"],"waiting")

    def test_ota_poll_gap_and_intermediate_failure(self):
        self.submit()
        good=dict(record(),version="2.9.0-rc1",ota="confirmed")
        self.ops.observe("north",good,self.extra,now=T+60)
        self.ops.observe("north",good,self.extra,now=T+240)
        self.ops.step(T+240)
        self.assertEqual(self.ops.status()["passed"],1)
        self.ops.observe("north",good,{},now=T+300)
        self.ops.observe("north",good,self.extra,now=T+360)
        self.ops.step(T+360)
        self.assertEqual(self.ops.status()["passed"],1)
        self.assertEqual(self.ops.status()["phase"],"waiting")

    def test_unexpected_reboot(self):
        self.submit()
        self.ops.observe("north",dict(record(),ota="rolled back"),self.extra,now=T+60)
        self.ops.step(T+60)
        self.assertEqual(self.ops.status()['phase'],'stopped')
        self.routers["south"].api.assert_not_called()
