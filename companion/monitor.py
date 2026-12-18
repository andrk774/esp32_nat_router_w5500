"""Read-only desktop Monitor. Only the local Companion or a local tunnel."""
from collections import defaultdict, deque
import json
import os
import queue
import threading
import time
from urllib.request import Request, build_opener, HTTPRedirectHandler, ProxyHandler


class LocalOnly(HTTPRedirectHandler):
    def redirect_request(self, *args):
        return None


def snapshot(port, key):
    if not (1024 <= port <= 65535 and key.isascii() and key.isprintable() and len(key)>=32):
        raise ValueError("Invalid port or token")
    req = Request(f"http://127.0.0.1:{port}/monitor", headers={"Authorization": "Bearer "+key})
    with build_opener(ProxyHandler({}), LocalOnly()).open(req, timeout=5) as response:
        data = json.loads(response.read(131073))
    if not isinstance(data, dict) or len(data)>32 or not all(isinstance(v,dict) for v in data.values()):
        raise ValueError("Invalid response")
    return data


def number(value, scale=1):
    return round(value / scale, 1) if type(value) in (int,float) and abs(value) <= 2**64 else None


def display(name, state):
    def fmt(key, unit="", scale=1):
        val = number(state.get(key),scale)
        return "—" if val is None else f"{val:g}"+unit
    if not state.get("online"):
        return (name,"Недоступен","—","—","—","—","—")
    status = {False:"Нет интернета",True:"В сети"}.get(state.get("internet"),"Нет замера")
    return (name,status,state.get("mode") or "—",fmt("count"),fmt("rssi"," дБм"),
            fmt("mobile"," МиБ",1048576),fmt("charge","%"))


def chart_points(samples,width,height):
    peak = max([s for s in samples if s is not None]+[1])
    lines,segment = [],[]
    for i,value in enumerate(samples):
        if value is None:
            segment=[]
            continue
        if not segment:
            lines.append(segment)
        segment.append((10+i*(width-20)/max(len(samples)-1,1),height-10-value*(height-20)/peak))
    return lines


def run():
    import tkinter as tk
    from tkinter import ttk
    root=tk.Tk()
    root.title("RouterBox Monitor")
    root.geometry("960x540")
    root.minsize(690,390)
    card=ttk.Frame(root,padding=18)
    card.pack(fill="both",expand=True)
    ttk.Label(card,text="RouterBox   /   Monitor",font=("TkDefaultFont",17,"bold")).pack(anchor="w")
    form=ttk.Frame(card,padding=(0,14))
    form.pack(fill="x")
    key=tk.StringVar(value=os.getenv("RB_MONITOR",""))
    port=tk.StringVar(value="8787")
    for label,var,width,mask in [("Токен",key,30,"•"),("Порт",port,7,"")]:
        ttk.Label(form,text=label).pack(side="left")
        ttk.Entry(form,textvariable=var,width=width,show=mask).pack(side="left",padx=(6,16))
    names=("Роутер","Состояние","Канал","Клиенты","Сигнал","Модем за цикл","Заряд")
    table=ttk.Treeview(card,columns=names,show="headings",selectmode="browse",height=8)
    for name in names:
        table.heading(name,text=name)
        table.column(name,width=106 if name!="Состояние" else 146,minwidth=75)
    table.pack(fill="both",expand=True)
    note=ttk.Label(card,text="Используйте отдельный токен наблюдения Companion")
    note.pack(anchor="w",pady=8)
    chart=tk.Canvas(card,bg="#102d39",height=126,highlightthickness=0)
    chart.pack(fill="x")
    history=defaultdict(lambda:deque(maxlen=60))
    q=queue.SimpleQueue()
    def plot(*args):
        chart.delete("all")
        if not table.selection():
            return
        name=table.selection()[0]
        seq=list(history[name])
        peak=max([v for v in seq if v is not None]+[0])
        chart.create_text(12,15,text=f"{name}     Клиенты · до 60 опросов · пик {peak:g}",anchor="w",fill="white")
        for line in chart_points(seq,chart.winfo_width(),chart.winfo_height()-26):
            points=[(x,y+26) for x,y in line]
            if len(line)>1:
                chart.create_line(points,fill="#68ecd1",width=2)
            for x,y in points:
                chart.create_oval(x-2,y-2,x+2,y+2,fill="#68ecd1",outline="")
    def fetch(p,k):
        try:
            q.put(snapshot(int(p),k))
        except Exception:
            q.put(None)
    def show():
        try:
            data=q.get_nowait()
        except queue.Empty:
            root.after(100,show)
            return
        refresh.configure(state="normal")
        selection=table.selection()
        table.delete(*table.get_children())
        if data is None:
            note.configure(text="Нет данных. Проверьте Companion, токен и локальный порт.")
            for samples in history.values():
                samples.append(None)
        else:
            note.configure(text="Обновлено в "+time.strftime("%H:%M:%S")+"   ·   опрос каждые 30 секунд")
            for name,state in data.items():
                history[name].append(number(state.get("count")) if state.get("online") else None)
                table.insert("","end",iid=name,values=display(name,state))
            if data:
                table.selection_set(selection[0] if selection and selection[0] in data else next(iter(data)))
        plot()
        refresh.timer=root.after(30000,update)
    def update():
        if refresh.timer:
            root.after_cancel(refresh.timer)
            refresh.timer=None
        if not key.get():
            return
        refresh.configure(state="disabled")
        threading.Thread(target=fetch,args=(port.get(),key.get()),daemon=True).start()
        show()
    refresh=ttk.Button(form,text="Обновить",command=update)
    refresh.timer=None
    refresh.pack(side="left")
    table.bind("<<TreeviewSelect>>",plot)
    chart.bind("<Configure>",plot)
    if key.get():
        update()
    root.mainloop()


if __name__ == "__main__":
    run()
