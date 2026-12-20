// Serve only the five generated demo assets at a nested path, like GitHub Pages.
// This browser never talks to real devices, external APIs or the serial port.
'use strict';
const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const http = require('node:http');
const path = require('node:path');
const {once} = require('node:events');
const dir = path.resolve(process.argv[2]);
const base = '/esp32_nat_router_w5500/';
const files = new Map([
  ['index.html','text/html; charset=utf-8'],
  ['router.webmanifest','application/manifest+json'],
  ['icon-192.png','image/png'],['icon-512.png','image/png'],
  ['router-sw.js','text/javascript'],
]);
const server = http.createServer((req, res) => {
  const file = req.url.slice(base.length) || 'index.html';
  if (!req.url.startsWith(base) || !files.has(file)) return res.writeHead(404).end();
  res.setHeader('Content-Type',files.get(file));
  res.end(fs.readFileSync(path.join(dir,file)));
});

(async () => {
  const browser = await chromium.launch({executablePath:process.env.CHROMIUM_PATH || '/usr/bin/chromium'});
  try {
    server.listen(0,'127.0.0.1');
    await once(server,'listening');
    const site = 'http://127.0.0.1:'+server.address().port+base;
    const page = await browser.newPage({viewport:{width:390,height:844},locale:'ru-RU'});
    page.setDefaultTimeout(11000);
    const errors = [];
    page.on('pageerror', e=>errors.push(e.message));
    page.on('request', r=>{if(!r.url().startsWith(site) || r.method()!=='GET') errors.push(r.url());});
    const tab = name => page.locator('nav a[href="#'+name+'"]').click();
    await page.goto(site);
    await page.waitForSelector('#demo');
    await page.waitForSelector('#ratePlot polyline');
    await page.waitForFunction(()=>!!navigator.serviceWorker.controller);
    const cache = await page.evaluate(async () => {
      const keys = await caches.keys();
      const data = await (await caches.open(keys[0])).keys();
      return data.map(d=>d.url);
    });
    assert.deepEqual(cache.sort(), [site, ...[...files.keys()].filter(f=>!f.endsWith('.js')).map(f=>site+f)].sort());
    assert.ok(await page.locator('#share').isDisabled());
    assert.equal(await page.locator('#demo a[href="./install/"]').count(),1);
    await tab('network');
    assert.equal(await page.locator('input[type=password]:visible').count(),0);
    await page.locator('#scan').click();
    await page.waitForFunction(()=>document.querySelector('#scanStatus').textContent.includes('11'));
    await page.locator('[name=mobileLimit]').fill('50');
    await page.locator('#networkForm .primary').click();
    await page.waitForFunction(async()=> (await (await fetch('/router/status')).json()).settings.mobileLimit===50);
    await tab('system');
    await page.locator('#setup').click();
    await page.locator('[name=apSsid]').fill('Test Home');
    await page.locator('#wizardNext').click();
    await page.locator('#wizardSave').click();
    await page.waitForSelector('#wizard',{state:'hidden'});
    await tab('overview');
    await page.waitForFunction(()=>document.querySelector('#ssid').textContent==='Test Home');
    await page.click('#widgets summary');
    const resources=page.locator('[data-widget="resources"]');
    await resources.uncheck();
    assert.ok(await page.locator('.resources').isHidden());
    await page.context().setOffline(true);
    await page.reload();
    await page.waitForSelector('#ratePlot polyline');
    assert.equal(await page.locator('#ssid').textContent(),'RouterBox Home');
    await page.click('#widgets summary');
    assert.ok(!(await resources.isChecked()) && await page.locator('.resources').isHidden());
    await resources.check();
    assert.ok(await page.locator('.resources').isVisible());
    await tab('tools');
    await page.waitForSelector('[data-module="system"]');
    assert.equal(await page.locator('.tool').count(),16);
    await page.reload();
    await page.waitForSelector('[data-module="system"]');
    assert.equal(await page.locator('.tool').count(),16);
    assert.equal(await page.locator('[data-module="update"] fieldset:disabled').count(),1);
    await tab('clients');
    await page.locator('#connected .entry:nth-child(2)').click();
    await page.locator('[name=daily]').fill('480');
    await page.locator('#policyForm .primary').click();
    await page.waitForSelector('#editor',{state:'hidden'});
    await page.locator('#refresh').click();
    await page.waitForSelector('#refresh:enabled');
    await page.locator('#connected .entry:nth-child(2)').click();
    assert.equal(await page.locator('[name=daily]').inputValue(),'480');
    assert.deepEqual(errors,[]);
    console.log('Standalone demo, offline reload, client policies, setup, scan and local-only requests passed');
  } finally {
    await browser.close();
    server.close();
  }
})().catch(error=>{ console.error(error); process.exitCode=1; });
