"""Optional local reporting and serial, signed-only OTA rollouts."""
import datetime as dt
import io
import logging
import os
import re
import secrets
import sqlite3
import threading
import time
from contextlib import closing

from PIL import Image, ImageDraw, ImageFont

from router import MOBILE, excluded_seconds, internet, require, numeric

DAY=86400
SUCCESS=("valid","confirmed")
RUNNING=("ready","waiting")
ACTIVE=("approval", *RUNNING)
APPROVAL_SECONDS = 120


def version(tag):
    m=re.fullmatch(r"(\d{1,5})\.(\d{1,5})\.(\d{1,5})(?:-rc(\d{1,5}))?",tag)
    require(m and all(int(x)<=65535 for x in m.groups() if x))
    return tuple(int(x) if x else 65536 for x in m.groups())


def clients_delta(old,new):
    if new["uptime"]<=old["uptime"]:
        return {}
    totals={}
    for mac,item in new["clients"].items():
        before=old["clients"].get(mac,{})
        if not item.get("connected") or not before.get("connected"):
            continue
        if all(type(row.get(k)) is int and row[k]>=0 for row in (item,before) for k in ("rx","tx")):
            if all(item[k]>=before[k] for k in ("rx","tx")):
                totals[mac]=sum(item[k]-before[k] for k in ("rx","tx"))
    return totals


def monthly_bounds(month,zone):
    require(re.fullmatch(r"20\d\d-(?:0[1-9]|1[012])",month))
    start=dt.datetime.strptime(month,"%Y-%m").replace(tzinfo=zone)
    return int(start.timestamp()),int((start+dt.timedelta(days=32)).replace(day=1).timestamp())


def report_pdf(name,month,view):
    # Use a single raster page. No browser, remote font or PDF rendering service.
    page=Image.new("RGB",(1240,1754),"#f1f6f6")
    draw=ImageDraw.Draw(page)
    def line(y,text,size=28,color="#163237"):
        try:
            font=ImageFont.truetype("DejaVuSans.ttf",size)
        except OSError:
            font=ImageFont.load_default(size=size)
        draw.text((69,y),text,font=font,fill=color)
    draw.rectangle((0,0,1240,226),fill="#006e60")
    line(48,"RouterBox  /  "+name,52,"white")
    line(134,month+"   Monthly report",34,"white")
    y=280
    line(y,"Observed %.1f h    Downtime %.1f min    Availability %s" %
         (view["seen"]/3600,view["down"]/60,availability(view)))
    for title,key,field in [("Uplinks","providers","mode"),("Firmware","versions","version"),
                            ("Top devices","clients","mac")]:
        y+=72
        line(y,title,36,"#007960")
        for item in view[key][:6]:
            y+=49
            if key=="clients":
                line(y,"%s      %.2f MiB"%(item[field],item["bytes"]/1048576))
            else:
                line(y,"%s      %s      %.1f min down      %s ms"%
                     (item[field],availability(item),item["down"]/60,item["latency"] if item["latency"] is not None else "-"))
    line(1612,"Planned work excluded    %.1f min" % (view["excluded"]/60),24,"#536b73")
    line(1650,"Unobserved periods excluded. Traffic is based on sampled client counters.",24,"#536b73")
    buf=io.BytesIO()
    page.save(buf,"PDF",resolution=150)
    return buf.getvalue()


def availability(row):
    return ("%.2f%%"%(100*(1-row["down"]/row["seen"]))) if row["seen"] else "n/a"


class Extension:
    def __init__(self,cfg,routers,db,targets,telegram=None):
        self.routers,self.db,self.targets=routers,db,targets
        self.interval=cfg["interval"]
        self.max_gap=self.interval*2+10
        self.fleet=cfg.get("fleet",False)
        self.auto=cfg.get("monthly_pdf",False)
        self.notify=cfg.get("alerts",False)
        self.maintenance=cfg.get("maintenance",False)
        self.minimum=cfg.get("spike_mib",100)
        self.isps=cfg.get("providers",{})
        require(all(type(x) is bool for x in (self.fleet,self.auto,self.notify,self.maintenance)))
        require(type(self.minimum) is int and 1<=self.minimum<=100000)
        require(isinstance(self.isps,dict) and all(n in routers and type(p) is dict and
                all(isinstance(text,str) and re.fullmatch("[a-zA-Z0-9._ -]{1,24}",text) for text in p.values())
                for n,p in self.isps.items()))
        self.lock=threading.RLock()
        self.last={}
        self.job={"phase":"idle"}
        self.code = None
        self.approver = cfg.get("telegram_approver")
        if "telegram_approver" in cfg:
            require(self.fleet and telegram and telegram.transport.name == "telegram"
                    and type(self.approver) is int and self.approver in telegram.users,
                    "telegram_approver requires fleet and a private Telegram administrator")
            self.telegram = telegram
            telegram.rollouts = self
        self.initialized=False
        self.month={}
        self.next_cleanup=0
        if self.maintenance:
            for router in routers.values():
                router.maintenance=self.all_links

    def connect(self):
        cx=sqlite3.connect(self.db,timeout=5)
        if not self.initialized:
            cx.executescript("""
                CREATE TABLE IF NOT EXISTS hours(
                    name TEXT,bucket INTEGER,day INTEGER,mode TEXT,version TEXT,
                    seen INTEGER,down INTEGER,ms REAL,n INTEGER,
                    PRIMARY KEY(name,bucket,mode,version));
                CREATE TABLE IF NOT EXISTS providers(
                    name TEXT,bucket INTEGER,mode TEXT,seen INTEGER,down INTEGER,ms REAL,n INTEGER,
                    PRIMARY KEY(name,bucket,mode));
                INSERT INTO providers(name,bucket,mode,seen,down,ms,n)
                    SELECT name,bucket,mode,SUM(seen),SUM(down),SUM(ms),SUM(n) FROM hours
                    WHERE mode NOT IN ('off','—') AND NOT EXISTS(SELECT 1 FROM providers)
                    GROUP BY name,bucket,mode;
                CREATE TABLE IF NOT EXISTS clients(
                    name TEXT,bucket INTEGER,mac TEXT,total INTEGER,
                    PRIMARY KEY(name,bucket,mac));
                CREATE TABLE IF NOT EXISTS warn(
                    name TEXT,bucket INTEGER,total INTEGER,detected INTEGER,PRIMARY KEY(name,bucket));
                CREATE TABLE IF NOT EXISTS maintenance(
                    id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT, start INTEGER, end INTEGER,
                    mode TEXT, note TEXT, cancelled INTEGER);
                CREATE INDEX IF NOT EXISTS maintenance_router ON maintenance(name,start);
            """)
            for table in ("hours","providers"):
                if "planned" not in {row[1] for row in cx.execute("PRAGMA table_info("+table+")")}:
                    cx.execute("ALTER TABLE "+table+" ADD COLUMN planned INTEGER DEFAULT 0")
            if "detected" not in {row[1] for row in cx.execute("PRAGMA table_info(warn)")}:
                cx.execute("ALTER TABLE warn ADD COLUMN detected INTEGER")
            self.initialized=True
        return closing(cx)

    def work_log(self,name,data):
        require(self.maintenance and name in self.routers)
        with self.lock,self.connect() as cx,cx:
            cx.row_factory=sqlite3.Row
            if data is not None:
                require(data.get("confirm") is True)
                now=int(time.time())
                if "cancel" in data:
                    require(type(data["cancel"]) is int and 0<data["cancel"]<2**63)
                    change=cx.execute("""UPDATE maintenance SET cancelled=? WHERE name=?
                        AND id=? AND cancelled IS NULL AND end>?""",(now,name,data["cancel"],now))
                    require(change.rowcount==1)
                else:
                    start,end,mode=data["start"],data["end"],data["mode"]
                    note=data.get("note","")
                    require(type(start) is int and type(end) is int and now<=start<=now+365*DAY
                            and start<end<=start+31*DAY and mode in ("all","eth","wifi",*MOBILE)
                            and isinstance(note,str) and len(note)<=100 and note.isprintable())
                    require(cx.execute("SELECT COUNT(*) FROM maintenance WHERE name=?",(name,)).fetchone()[0]<256)
                    cx.execute("""INSERT INTO maintenance(name,start,end,mode,note)
                                  VALUES(?,?,?,?,?)""",(name,start,end,mode,note.strip()))
            return [dict(row) for row in cx.execute("""SELECT id,start,end,mode,note,cancelled
                FROM maintenance WHERE name=? ORDER BY start DESC""",(name,))]

    def all_links(self,name):
        # The native outage log does not identify the failed uplink.
        with self.lock,self.connect() as cx:
            return cx.execute("""SELECT start,MIN(end,COALESCE(cancelled,end)) FROM maintenance
                WHERE name=? AND mode='all' ORDER BY start""",(name,)).fetchall()

    def start(self):
        if self.fleet or self.auto or self.notify:
            threading.Thread(target=self.worker,daemon=True).start()

    def worker(self):
        sent={}
        while True:
            try:
                if self.fleet:
                    self.step()
                for name,r in self.routers.items():
                    if self.auto:
                        self.monthly(name,dt.datetime.now(r.zone))
                    if self.notify:
                        with self.lock,self.connect() as cx:
                            alerts=cx.execute("""SELECT bucket FROM warn
                                WHERE name=? AND bucket>? AND detected>? ORDER BY bucket""",
                                (name,sent.get(name,0),time.time()-3600)).fetchall()
                        for (bucket,) in alerts:
                            sent[name]=bucket
                            for fn in self.targets.values():
                                try:
                                    fn(f"{name} · Необычный рост трафика за час")
                                except Exception:
                                    logging.warning("Traffic alert delivery failed")
            except Exception as exc:
                logging.warning("Operations worker failed (%s)",type(exc).__name__)
            time.sleep(5)

    def monthly(self,name,now):
        current=now.strftime("%Y-%m")
        if self.month.get(name)==current:
            return
        previous=(now.replace(day=1)-dt.timedelta(days=1)).strftime("%Y-%m")
        start,end=monthly_bounds(previous,now.tzinfo)
        # The first poll after midnight closes the last interval of the month.
        with self.lock:
            last=self.last.get(name)
            if now.timestamp()<end+self.max_gap and not (last and last[0]>=end and last[1]["online"]):
                return
        view=self.summary(name,start,end)
        if view["seen"] or view["excluded"]:
            dest=self.db.with_name(self.db.stem+"-"+name+"-"+previous+".pdf")
            tmp=dest.with_suffix(".pdf.tmp")
            tmp.write_bytes(report_pdf(name,previous,view))
            os.replace(tmp,dest)
            for old in dest.parent.glob(self.db.stem+"-"+name+"-????-??.pdf"):
                if old.stat().st_mtime<time.time()-400*DAY:
                    old.unlink()
        self.month[name]=current

    def observe(self,name,state,extra,now=None):
        now=int(time.time() if now is None else now)
        update=extra.get("update",{})
        if not isinstance(update,dict):
            update={}
        health=extra.get("health",{})
        with self.lock:
            previous=self.last.get(name)
            self.last[name]=(now,state,update,health)
            self.confirm(name,now,state,update)
            if not previous or not state["online"] or not previous[1]["online"]:
                return
            then,old=previous[:2]
            if not 0<now-then<=self.max_gap:
                return
            # Left-hold last observation until the next successful poll. Split
            # at hour boundaries so a month change never drops a whole interval.
            zone=self.routers[name].zone
            link=old["mode"]
            labels=self.isps.get(name,{})
            mode=labels.get(link,link)
            delta=clients_delta(old,state)
            result=internet(old)
            seen=int(result is not None)
            down=int(result is False)
            quality={q["mode"]:q for q in old.get("quality",[])}
            ms=quality.get(link,{}).get("latency")
            # Standby links have no Internet verdict. Physical loss is known
            # even when the selected uplink still carries traffic.
            providers={k:(False,None) for k,q in quality.items()
                       if q.get("up") is False and k not in ("off","—")}
            if link not in ("off","—") and seen and link not in providers:
                providers[link]=(result,ms)
            with self.connect() as cx,cx:
                if now>=self.next_cleanup:
                    for table in ("hours","providers","clients","warn"):
                        cx.execute("DELETE FROM "+table+" WHERE bucket<?",(now-400*DAY,))
                    cx.execute("DELETE FROM maintenance WHERE end<?",(now-400*DAY,))
                    self.next_cleanup=now+DAY
                windows=cx.execute("""SELECT start,MIN(end,COALESCE(cancelled,end)),mode FROM maintenance
                    WHERE name=? AND start<? AND end>? ORDER BY start""",
                    (name,now,then)).fetchall() if self.maintenance else []

                def excluded(key,start,end):
                    return excluded_seconds(start,end,((a,b) for a,b,k in windows if k in ("all",key)))

                pos=then
                while pos<now:
                    local=dt.datetime.fromtimestamp(pos,zone)
                    bucket=int(local.replace(minute=0,second=0,microsecond=0).timestamp())
                    end=min(now,bucket+3600)
                    seconds=end-pos
                    if seconds<=0:
                        break
                    active=old["primary"] if link=="off" else link
                    planned=excluded(active,pos,end)
                    net=seconds-planned
                    cx.execute("""INSERT INTO hours VALUES (?,?,?,?,?,?,?,?,?,?)
                        ON CONFLICT DO UPDATE SET seen=seen+excluded.seen,down=down+excluded.down,
                        ms=ms+excluded.ms,n=n+excluded.n,planned=planned+excluded.planned""",
                        (name,bucket,local.weekday(),mode,old["version"],seen*net,down*net,
                         (ms or 0)*net,net if ms is not None else 0,seen*planned))
                    for key,(ok,latency) in providers.items():
                        planned=excluded(key,pos,end)
                        net=seconds-planned
                        cx.execute("""INSERT INTO providers VALUES (?,?,?,?,?,?,?,?)
                            ON CONFLICT DO UPDATE SET seen=seen+excluded.seen,down=down+excluded.down,
                            ms=ms+excluded.ms,n=n+excluded.n,planned=planned+excluded.planned""",
                            (name,bucket,labels.get(key,key),net,0 if ok else net,
                             (latency or 0)*net,net if latency is not None else 0,planned))
                    for mac,count in delta.items():
                        part=count*(end-then)//(now-then)-count*(pos-then)//(now-then)
                        if part:
                            cx.execute("""INSERT INTO clients VALUES (?,?,?,?)
                                ON CONFLICT DO UPDATE SET total=total+excluded.total""",(name,bucket,mac,part))
                    self.check_spike(cx,name,bucket,now)
                    pos=end

    def check_spike(self,cx,name,bucket,now):
        amount=cx.execute("SELECT SUM(total) FROM clients WHERE name=? AND bucket=?",(name,bucket)).fetchone()[0]
        if amount and amount>=self.minimum*1048576:
            mean,count=cx.execute("""SELECT AVG(t),COUNT(*) FROM
                (SELECT SUM(total) t FROM clients WHERE name=? AND bucket>=? AND bucket<? GROUP BY bucket)""",
                (name,bucket-7*DAY,bucket)).fetchone()
            if count>=6 and amount>3*mean:
                cx.execute("""INSERT INTO warn VALUES(?,?,?,?)
                    ON CONFLICT DO UPDATE SET total=excluded.total""",(name,bucket,amount,now))

    def summary(self,name,start,end):
        require(name in self.routers)
        params=(name,start,end)
        where=" WHERE name=? AND bucket>=? AND bucket<?"
        with self.lock,self.connect() as cx:
            cx.row_factory=sqlite3.Row
            def rows(query):
                return [dict(row) for row in cx.execute(query,params)]
            view=rows("""SELECT COALESCE(SUM(seen),0) seen,COALESCE(SUM(down),0) down,
                         COALESCE(SUM(planned),0) excluded FROM hours"""+where)[0]
            for group,key in (("mode","providers"),("day","weekdays"),("version","versions"),("bucket","history")):
                table="providers" if key=="providers" else "hours"
                view[key]=rows(f"""SELECT {group},SUM(seen) seen,SUM(down) down,SUM(planned) excluded,
                    ROUND(SUM(ms)/NULLIF(SUM(n),0),1) latency FROM {table}"""+where+
                    f" GROUP BY {group} ORDER BY {group}")
            view["clients"]=rows("SELECT mac,SUM(total) bytes FROM clients"+where+
                                 " GROUP BY mac ORDER BY bytes DESC LIMIT 20")
            view["alerts"]=rows("SELECT bucket,total FROM warn"+where+" ORDER BY bucket DESC LIMIT 40")
            return view

    def metrics(self):
        out=[]
        with self.lock:
            for name,r in self.routers.items():
                state=r.state
                values={"online":int(state["online"]),"uptime_seconds":state.get("uptime"),
                        "internet":int(value) if (value:=internet(state)) is not None else None,
                        "clients":state.get("count"),"mobile_bytes":state.get("mobile"),
                        "charge_percent":state.get("charge"),"rssi_dbm":state.get("rssi")}
                if name in self.last and state["online"]:
                    for k in ("heapFree","natUsed","jitter","loadMs","baselineMs"):
                        sample=numeric(self.last[name][3].get(k))
                        if sample is not None and sample>=0:
                            values[k]=sample
                for key,v in values.items():
                    if numeric(v) is not None:
                        out.append(f'routerbox_{key}{{router="{name}"}} {v}')
        return "\n".join(out)+"\n"

    def status(self):
        with self.lock:
            self.expire_approval()
            job = self.job.copy()
            if "routers" in job:
                job["routers"] = job["routers"].copy()
            return job

    def expire_approval(self):
        # Suspend can pause the monotonic clock. A backwards wall-clock jump also cancels consent.
        if self.job["phase"] == "approval" and (time.monotonic() >= self.expires
                or not 0 <= time.time() - self.requested < APPROVAL_SECONDS):
            self.job["phase"] = "expired"
            self.code = None

    def request_approval(self):
        # Called under the rollout lock. Keep the one-use code out of the panel and SQLite.
        self.job["phase"] = "approval"
        self.requested = time.time()
        self.expires = time.monotonic() + APPROVAL_SECONDS
        self.code = secrets.token_hex(16)
        text = (f"Установить подписанное обновление {self.job['tag']} по очереди?\n"
                + " → ".join(self.job["routers"])
                + f"\nСвязь прервётся. Подтвердите кнопкой /approve или отклоните /reject за {APPROVAL_SECONDS} с.")
        try:
            self.telegram.transport.send(self.approver, text,
                                         [["/approve " + self.code], ["/reject " + self.code]])
        except Exception:
            self.code = None
            self.job["phase"] = "stopped"
            raise

    def decide(self, user, code, approve):
        with self.lock:
            self.expire_approval()
            if (self.job["phase"] != "approval" or user != self.approver or user not in self.telegram.users
                    or not code.isascii() or not secrets.compare_digest(code, self.code)):
                return "Подтверждение недействительно."
            self.code = None
            if not approve:
                self.job["phase"] = "rejected"
                return "Обновление отклонено."
            # A new poll can invalidate even a later target during the approval window.
            self.job["phase"] = "stopped"
            try:
                for name in self.job["routers"]:
                    self.ready(name, self.job["tag"], time.time())
            except (ValueError, TypeError):
                return "Условия обновления изменились. Проверьте все роутеры в панели."
            self.job["phase"] = "ready"
            return "Обновление подтверждено. Следите за ходом в панели."

    def ready(self,name,tag,now):
        require(name in self.last and name in self.routers)
        stamp,state,info,_=self.last[name]
        require(0<=now-stamp<=self.max_gap and state["online"] and state["internet"] is True)
        require(state.get("ota") in SUCCESS and info.get("fleet") is True and info.get("policy")=="signed")
        require(info.get("busy") is False and version(state["version"])<version(tag[1:]))

    def confirm(self,name,stamp,state,info):
        # Process every new poll, including failed polls between worker ticks.
        job=self.job
        if job["phase"]!="waiting" or name!=job["routers"][job["index"]] or stamp<=job["sample"]:
            return
        if stamp-job["sample"]>self.max_gap:
            job["passed"]=0
        job["sample"]=stamp
        if (stamp>job["deadline"] or str(info.get("stage","")).endswith("Error")
                or state.get("ota") in ("rolled back","rolling back","rolled_back")):
            job["phase"]="stopped"
        elif (state.get("online") is True and state.get("version")==job["tag"][1:]
              and state.get("ota") in SUCCESS and state.get("internet") is True
              and info.get("busy") is False and info.get("policy")=="signed"
              and info.get("fleet") is True and info.get("stage")=="idle"):
            job["passed"]+=1
        else:
            job["passed"]=0

    def step(self,now=None):
        clock=time.time if now is None else lambda: now
        with self.lock:
            self.expire_approval()
            job=self.job
            if job["phase"] not in RUNNING:
                return
            name=job["routers"][job["index"]]
            if job["phase"]=="waiting":
                now=int(clock())
                if now>job["deadline"]:
                    job["phase"]="stopped"
                elif job["passed"]>=2 and 0<=now-job["sample"]<=self.max_gap:
                    job["index"]+=1
                    job["phase"]="done" if job["index"]==len(job["routers"]) else "ready"
                return
            try:
                self.ready(name,job["tag"],int(clock()))
                router=self.routers[name]
                # Hold the rollout lock across submission. On an ambiguous
                # response never retry an install or move to the next device.
                with router.lock:
                    result=router.api("/router/extra",dict(module="update",op="install",tag=job["tag"],allowUnsigned=False))
                    require(result.get("ok") is True)
                    # Exclude any poll queued while waiting for the router lock.
                    submitted=int(clock())
                    job.update(phase="waiting",since=submitted,deadline=submitted+max(1200,4*self.interval),
                               passed=0,sample=submitted)
            except Exception:
                job["phase"]="stopped"

    def handle(self,path,data):
        fields=path.split("/")
        if len(fields)==2 and fields[0]=="maintenance":
            return self.work_log(fields[1],data)
        if data is None:
            if path=="metrics":
                return self.metrics().encode(),"text/plain; version=0.0.4"
            if path=="status":
                return dict(names=list(self.routers),fleet=self.fleet,maintenance=self.maintenance,
                            approval=self.approver is not None,job=self.status())
            if len(fields)==3 and fields[0] in ("pdf","report"):
                kind,name,month=fields
                zone=self.routers[name].zone
                if month=="year" and kind=="report":
                    now=int(time.time())
                    return self.summary(name,now-365*DAY,now+1)
                view=self.summary(name,*monthly_bounds(month,zone))
                if kind=="pdf":
                    return report_pdf(name,month,view),"application/pdf"
                return view
            raise ValueError()
        with self.lock:
            require(self.fleet and data.get("confirm") is True)
            self.expire_approval()
            if path=="stop":
                if self.job["phase"] in ACTIVE:
                    self.job["phase"]="stopped"
                    self.code = None
                return self.status()
            require(path=="deploy" and self.job["phase"] not in ACTIVE)
            tag,names=data["tag"],data["routers"]
            require(isinstance(tag,str) and tag.isascii() and tag.startswith("v") and isinstance(names,list)
                    and 1<=len(names)<=32 and all(isinstance(n,str) for n in names)
                    and len(set(names))==len(names))
            for name in names:
                self.ready(name,tag,time.time())
            self.job=dict(phase="ready",tag=tag,routers=names.copy(),index=0)
            if self.approver is not None:
                self.request_approval()
            return self.status()
