// In-memory panel, no network requests or real GPIO commands.
'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { chromium } = require('playwright');
const html = fs.readFileSync(path.join(__dirname, '../components/http_server/pages/router.html'), 'utf8');
const script = path.join(__dirname, '../web/features/hardware.js');

async function check(browser, width, english) {
    const page = await browser.newPage({ viewport: { width, height: 840 } });
    page.setDefaultTimeout(4000);
    const errors = [], dialogs = [];
    let accept = true;
    page.on('pageerror', e => errors.push(e.message));
    page.on('dialog', d => {
        dialogs.push(d.message());
        return accept ? d.accept() : d.dismiss();
    });
    await page.route('**/*', r => r.abort());
    await page.setContent(html.match(/<style[^>]*>[\s\S]*?<\/style>/)[0] +
        '<details open class="tool card"><fieldset><div class="stack" id="box"></div></fieldset></details>');
    await page.evaluate(en => {
        window.sent = [];
        window.RB = { add(name, ru, title, mount, sample) {
            window.sample = sample;
            window.refreshHardware = mount(document.getElementById('box'), {
                tr: (ru, title) => en ? title : ru,
                send: (op, data) => sent.push({op, ...data})
            });
            refreshHardware(sample);
        }};
    }, english);
    await page.addScriptTag({path: script});
    assert.deepEqual(errors, []);
    assert.match(await page.textContent('[data-state=bme]'), /27.6 °C · 52.3 %/);
    assert.match(await page.textContent('[data-state=gauge]'), /87 % · 4040 mV/);
    const overflow = await page.evaluate(() => [...document.querySelectorAll('#box, #box *')].filter(el => {
        const r = el.getBoundingClientRect();
        return r.width && (r.right > innerWidth + 1 || r.left < -1 ||
            el.tagName !== 'INPUT' && el.scrollWidth > el.clientWidth + 1);
    }).map(el => el.outerHTML.slice(0, 90)));
    assert.deepEqual(overflow, []);
    await page.fill('[name=pulse]', '301');
    await page.click('[data-start="2"]');
    assert.equal(dialogs.length, 0);
    await page.fill('[name=pulse]', '17');
    accept = false;
    await page.click('[data-start="2"]');
    assert.equal(await page.evaluate(() => sent.length), 0);
    accept = true;
    await page.click('[data-start="2"]');
    await page.evaluate(() => refreshHardware({...sample, left2: 15, saving: true, car: true}));
    assert.ok(await page.isDisabled('[data-start="2"]'));
    await page.click('[data-stop="2"]');
    assert.deepEqual(await page.evaluate(() => sent), [
        {op:'relay',relay:2,seconds:17}, {op:'relay',relay:2,seconds:0}
    ]);
    for (const name of ['buttons','bme','ups']) {
        await page.click('[name='+name+']');
        await page.click('.primary');
        await page.click('[name='+name+']');
        assert.equal(await page.evaluate(() => sent.length), 2);
    }
    await page.fill('[name=fanC]', '44');
    await page.fill('[name=retention]', '7');
    await page.evaluate(() => {
        document.querySelector('[name=color0]').value = '#020304';
        refreshHardware({...sample, chargePct: 14, chargeLow: true});
    });
    accept = false;
    await page.click('.primary');
    assert.equal(await page.evaluate(() => sent.length), 2);
    accept = true;
    await page.click('.primary');
    const save = await page.evaluate(() => sent[2]);
    assert.equal(save.op, 'save');
    assert.equal(save.retention, 7);
    assert.equal(save.fanC, 44);
    assert.equal(save.colors[0], 0x020304);
    assert.ok(save.bme && save.relays && save.ups && !save.buttons);
    assert.ok(!Object.hasOwn(save,'pulse'));
    assert.ok(save.tfCheck && save.aging && save.batteryId===1 && !save.tach && save.ppr===2);
    assert.match(await page.textContent('[data-state=tfCheck]'),/MiB|МиБ/);
    assert.match(await page.textContent('[data-state=aging]'),/28.50/);
    await page.check('[name=tach]');
    await page.click('.primary');
    assert.equal(await page.evaluate(()=>sent.length),3); // case contact
    await page.evaluate(()=>refreshHardware({...sample,pinUse:{...sample.pinUse,contact:false},
        tach:true,tachReady:true,fanRpm:0,fanStall:true,sdHealth:'mirror'}));
    assert.match(await page.textContent('[data-state=tach]'),/⚠/);
    assert.match(await page.textContent('[data-state=tfCheck]'),/FAT/);
    await page.fill('[name=ppr]','4');
    await page.click('.primary');
    assert.ok(await page.evaluate(()=>sent[3].ppr===4 && sent[3].tach));
    await page.uncheck('[name=tf]');
    await page.click('.primary');
    assert.equal(await page.evaluate(()=>sent.length),4);
    await page.check('[name=tf]');
    await page.fill('[name=capacityWh]','0');
    await page.click('.primary');
    assert.equal(await page.evaluate(()=>sent.length),4);
    await page.evaluate(()=>refreshHardware({...sample,tach:true,tachReady:true,fanRpm:1350}));
    assert.match(await page.textContent('[data-state=tach]'),/1350/);
    assert.deepEqual(errors, []);
    await page.close();
}
(async () => {
    const system = fs.existsSync('/usr/bin/chromium') ? '/usr/bin/chromium' : undefined;
    const browser = await chromium.launch({executablePath: process.env.CHROMIUM_PATH || system});
    try {
        await check(browser, 320, false);
        await check(browser, 960, true);
        console.log('Hardware panel checks passed');
    } finally {
        await browser.close();
    }
})().catch(e => { console.error(e); process.exitCode = 1; });
