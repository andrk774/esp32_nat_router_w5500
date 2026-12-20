'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { chromium } = require('playwright');
const html = fs.readFileSync(path.join(__dirname, '../components/http_server/pages/router.html'), 'utf8');
async function check(browser, width, english) {
    const page = await browser.newPage({ viewport: { width, height: 860 } });
    try {
        page.setDefaultTimeout(3000);
        const errors = [];
        let accept = false;
        page.on('pageerror', e => errors.push(e.message));
        page.on('dialog', d => accept ? d.accept() : d.dismiss());
        await page.route('**/*', r => r.abort());
        await page.setContent(html.match(/<style[^>]*>[\s\S]*?<\/style>/)[0] +
            '<details open class="tool card"><fieldset><div class="stack" id="box"></div></fieldset></details>');
        await page.evaluate(en => {
            window.sent = [];
            window.RB = { add(name, ru, title, mount, sample) {
                window.sample = sample;
                window.refresh = mount(document.getElementById('box'), {
                    tr: (ru, title) => en ? title : ru,
                    send: (op, data) => sent.push({op, ...data})
                });
                refresh(sample);
            }};
        }, english);
        const load = async name => {
            await page.addScriptTag({path:path.join(__dirname, '../web/features/'+name+'.js')});
            assert.deepEqual(errors, []);
            const overflow = await page.evaluate(() => [...document.querySelectorAll('#box, #box *')].filter(el => {
                const r = el.getBoundingClientRect();
                return r.width && (r.right > innerWidth + 1 || r.left < -1 ||
                    !['INPUT','SELECT'].includes(el.tagName) && el.scrollWidth > el.clientWidth + 1);
            }).map(el => el.outerHTML.slice(0, 90)));
            assert.deepEqual(overflow, []);
        };
        await load('hardware');
        await page.click('[data-pin="17"]');
        assert.match(await page.textContent('[data-pin-info]'), /SDA/);
        assert.match(await page.textContent('[data-state="ina"]'), /Wh/);
        await page.check('[name=tft]');
        await page.click('.primary');
        assert.equal(await page.evaluate(() => sent.length), 0);
        await page.uncheck('[name=tft]');
        await page.fill('[name=sagMv]', '4600');
        await page.click('.primary');
        assert.equal(await page.evaluate(() => sent[0].sagMv), 4600);
        assert.match(await page.textContent('[data-state=co2]'), /ppm/);
        await page.check('[name=eink]');
        await page.click('.primary');
        assert.equal(await page.evaluate(() => sent.length), 1); // GPS, RTU, case
        await page.uncheck('[name=eink]');
        await page.check('[name=shed]');
        await page.click('.primary');
        assert.equal(await page.evaluate(() => sent.length), 1); // relays
        await page.uncheck('[name=relays]');
        await page.check('[name=pwm]');
        await page.check('[name=otaGuard]');
        await page.fill('[name=sagMv]', '0');
        await page.click('.primary');
        assert.equal(await page.evaluate(() => sent.length), 1);
        await page.fill('[name=sagMv]', '4800');
        accept = true;
        await page.click('.primary');
        assert.ok(await page.evaluate(() => {
            const v=sent.pop();
            return v.shed && v.pwm && v.otaGuard && v.co2 && v.co2Limit===1200;
        }));
        accept = false;
        await load('sensors');
        await page.check('[name=leak]');
        await page.click('.primary');
        assert.equal(await page.evaluate(() => sent.length), 1); // busy
        await page.evaluate(() => refresh({...sample, leakBusy:false, leak:true, leakReady:true, wet:true}));
        assert.match(await page.textContent('[data-sensor=leak]'), /Протечка|Leak/);
        await page.click('.primary');
        assert.ok(await page.evaluate(() => sent.pop().leak));
        assert.match(await page.textContent('[data-sensor=gps]'), /[0-9]+\.[0-9]{4}/);
        await page.check('[name=shareGps]');
        await page.click('.primary');
        assert.equal(await page.evaluate(() => sent.length), 1);
        accept = true;
        await page.click('.primary');
        assert.ok(await page.evaluate(() => sent[1].shareGps && sent[1].gps));
        await page.uncheck('[name=gps]');
        await page.click('.primary');
        assert.ok(await page.evaluate(() => !sent[2].shareGps && !sent[2].gps));
        await page.fill('[name=espMac]', 'ff:ff:ff:ff:ff:ff');
        await page.click('.primary');
        assert.equal(await page.evaluate(() => sent.length), 3);
        await page.evaluate(() => refresh({...sample, lat:undefined, lon:undefined, bleC:undefined}));
        assert.doesNotMatch(await page.textContent('[data-sensor=gps]'), /[0-9]+\.[0-9]{4}/);
        assert.match(await page.textContent('[data-sensor=ds]'),/28AA010203040506/);
        assert.match(await page.textContent('[data-sensor=ds]'),/−?4.25/);
        await page.fill('[name=espMac]','');
        await page.uncheck('[name=leak]');
        await page.check('[name=pms]');
        await page.check('[name=gps]');
        await page.click('.primary');
        assert.equal(await page.evaluate(() => sent.length),3);
        await page.uncheck('[name=gps]');
        await page.click('.primary');
        assert.ok(await page.evaluate(()=>sent[3].ds && sent[3].pms && !sent[3].gps));
        await page.evaluate(()=>refresh({...sample,gps:false,pms:true,pmsReady:true,pm1:2,pm25:7,pm10:10,dsOverflow:true}));
        assert.match(await page.textContent('[data-sensor=pms]'),/PM2.5.*7/);
        assert.match(await page.textContent('[data-sensor=ds]'),/4/);
        await page.evaluate(()=>refresh({...sample,gps:false,pms:true,pmsReady:true,probes:[]}));
        assert.doesNotMatch(await page.textContent('[data-sensor=pms]'),/PM2.5/);
        assert.deepEqual(errors, []);
    } finally { await page.close(); }
}
(async () => {
    const browser = await chromium.launch({executablePath: process.env.CHROMIUM_PATH ||
        (fs.existsSync('/usr/bin/chromium') ? '/usr/bin/chromium' : undefined)});
    try {
        await check(browser, 320, false);
        await check(browser, 960, true);
        console.log('Sensor settings, GPS opt-in and pin diagram passed');
    } finally { await browser.close(); }
})().catch(e => { console.error(e); process.exitCode = 1; });
