#pragma once

/* Server-rendered status remains usable without scripts or Internet access. */
static const char status_head[] =
    "<!doctype html><html><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
    "<meta http-equiv=refresh content=30><title>RouterBox S3 · Network</title><style>"
    ":root{color-scheme:light dark;--bg:#f3f6f3;--card:#fff;--ink:#142c27;--dim:#53675e;"
    "--edge:#e4ebe7;--ok:#126247;--bad:#aa472a}"
    "@media(prefers-color-scheme:dark){:root{--bg:#10201d;--card:#182d28;--ink:#f2fff9;--dim:#b1c9c0;"
    "--edge:#30463f;--ok:#80e4b6;--bad:#ffae8c}}"
    "body{font:16px/1.5 system-ui,sans-serif;color:var(--ink);background:var(--bg);margin:0}"
    "main{max-width:420px;margin:8vh auto;padding:20px}"
    "article{border-radius:20px;background:var(--card);border:1px solid var(--edge);padding:8px 22px}"
    "h1{font-size:1.65rem;margin:8px 0 22px}header{letter-spacing:.12em;font-size:.8rem;font-weight:700}"
    "div{display:flex;justify-content:space-between;gap:8px;padding:13px 0;flex-wrap:wrap}"
    "div+div{border-top:1px solid var(--edge)}b{font-variant-numeric:tabular-nums}a,.ok,header{color:var(--ok)}"
    ".bad{color:var(--bad)}p,.unknown{color:var(--dim);font-size:.9rem}</style>"
    "<main><header>ROUTERBOX S3</header><h1>";
