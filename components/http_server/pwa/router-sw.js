// tools/demo.cjs sets DEMO only on the public, simulated dashboard.
const DEMO = false;
const base = self.registration.scope;
const prefix = 'routerbox:' + base + ':';
const cacheName = prefix + '3.1.0-rc2';
const absolute = path => new URL(path, base).href;
const assets = ['icon-192.png','icon-512.png','router.webmanifest'].map(absolute);
if (DEMO) assets.push(absolute('./'), absolute('index.html'));

self.addEventListener('install', event => {
  event.waitUntil((async () => {
    const cache = await caches.open(cacheName);
    await cache.addAll(assets.map(url => new Request(url, {cache:'reload'})));
    await self.skipWaiting();
  })());
});
self.addEventListener('activate', event => {
  event.waitUntil((async () => {
    for (const key of await caches.keys()) {
      if (key.startsWith(prefix) && key !== cacheName) await caches.delete(key);
    }
    await self.clients.claim();
  })());
});
self.addEventListener('fetch', event => {
  const req = event.request;
  if (req.method !== 'GET') return;
  // Navigation via #clients or #system still requests the same document.
  const url = new URL(req.url);
  url.hash = '';
  if (assets.includes(url.href)) {
    event.respondWith((async () => {
      const cache = await caches.open(cacheName);
      try {
        const response = await fetch(req);
        if (response.ok && !response.redirected) await cache.put(url.href,response.clone());
        return response;
      } catch (err) {
        const saved = await cache.match(url.href);
        if (saved) return saved;
        throw err;
      }
    })());
  } else if (!DEMO && req.mode === 'navigate' && url.href === absolute('router')) {
    // Never store authenticated HTML, status, passwords, QR, backups or firmware.
    event.respondWith(fetch(req).catch(() => new Response(
      '<!doctype html><html lang="ru"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">'+
      '<title>RouterBox S3</title><body style="font:18px system-ui;margin:10%;color:#163633"><h1>RouterBox S3</h1>'+
      '<p>Роутер недоступен. Подключитесь к его сети Wi-Fi.</p><p lang="en">Connect to your router’s Wi-Fi network.</p>'+
      '<a href="./router">Повторить / Retry</a>',{headers:{'Content-Type':'text/html; charset=UTF-8','Cache-Control':'no-store'}})));
  }
});
