// node tests/tools27.cjs [screenshot-directory] · Node 18+, Playwright and Chromium.
// Every request is intercepted. No device, serial port or remote service is used.
'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { chromium } = require('playwright');
const { fixture } = require('./dashboard.cjs');

const origin = 'http://router.test';
const modules = ['system', 'modem', 'network', 'routes', 'telegram', 'hardware', 'update'];
const html = fs.readFileSync(path.join(__dirname, '../components/http_server/pages/router.html'));
const script = modules.map(name =>
    fs.readFileSync(path.join(__dirname, '../web/features', name + '.js'), 'utf8')).join('\n');
const version = '2.7.0-rc1';

function extraFixture() {
    return {
        system: {
            preference: -1, speed: 6520, reset: 1, freeHeap: 120000, minHeap: 85000,
            signal: Array.from({ length: 96 }, (_, i) => Math.round(-73 + Math.sin(i / 7) * 12 + Math.cos(i / 3) * 5)),
            events: [{ mac: '02:12:34:56:78:92', joined: true, age: 340 }],
        },
        modem: { at: true, ec25: true, rsrp: -91, rsrq: -11, sinr: 12.2, used: 2, slots: 50,
            preset: 1, bands: '0x7FFFFFFFFFFFFFFF', busy: false },
        network: { provider: 4, categories: 7, tlsReady: true, parental: 17, answered: 942, errors: 0 },
        routes: { active: 1, vpns: ['Office', 'Home', '', ''], up: true, clients: [],
            preferred: 1, automatic: true, networks: [{ ssid: 'Phone' }, { ssid: 'Hotel', open: true }] },
        telegram: { enabled: true, alerts: true, count: 1, state: 'online' },
        hardware: { rtc: true, clockOk: true, ina: true, shunt: 10, mv: 5010, ma: 740 },
        update: { version, policy: 'open', stage: 'idle', backup: false },
    };
}

async function checkLayout(page, width, language) {
    const issues = await page.evaluate(() => {
        const bad = [];
        if (document.documentElement.scrollWidth > innerWidth) bad.push('document');
        for (const el of document.querySelectorAll('header, nav, nav a, #toolsList, #toolsList *')) {
            if (!el.clientWidth) continue;
            const rect = el.getBoundingClientRect();
            if (rect.left < -1 || rect.right > innerWidth + 1 ||
                (el.tagName !== 'INPUT' && el.scrollWidth > el.clientWidth + 1))
                bad.push(el.outerHTML.slice(0, 80));
        }
        return bad;
    });
    assert.deepEqual(issues, [], 'Horizontal overflow at ' + width + 'px in ' + language);
}

async function verify(browser, width, height) {
    const page = await browser.newPage({
        viewport: { width, height }, locale: 'ru-RU', isMobile: width < 600, hasTouch: width < 600,
    });
    page.setDefaultTimeout(6000);
    const state = { ...fixture(), version };
    const extra = extraFixture();
    const errors = [], posts = [];
    let scriptLoads = 0, reads = 0, denied = false;
    page.on('pageerror', e => errors.push(e.message));
    page.on('dialog', dialog => dialog.accept());
    await page.route('**/*', route => {
        const req = route.request();
        switch (req.url()) {
            case origin + '/router':
                return route.fulfill({ contentType: 'text/html; charset=utf-8', body: html });
            case origin + '/router.webmanifest':
                return route.fulfill({ json: { name: 'RouterBox S3' } });
            case origin + '/router/status':
                return route.fulfill({ json: state });
            case origin + '/router-tools.js':
                scriptLoads++;
                return route.fulfill({ contentType: 'text/javascript; charset=utf-8', body: script });
            case origin + '/router/extra': {
                if (req.method() === 'GET') {
                    reads++;
                    if (denied) return route.fulfill({ status: 403 });
                    return route.fulfill({ json: extra });
                }
                assert.equal(req.method(), 'POST');
                const body = req.postDataJSON();
                posts.push(body);
                if (body.op === 'restart') return route.fulfill({ json: { ok: true, reboot: true } });
                if (body.op === 'restore') return route.fulfill({ json: {
                    ok: true, reboot: true, apIp: '192.168.7.1', port: 8080,
                } });
                if (body.op === 'sms') return route.fulfill({ json: { ok: true, ticket: 123 } });
                if (body.op === 'result') return route.fulfill({ json: {
                    ok: true, success: true, slot: 2, from: 'Test', text: 'private-message <b>test</b>',
                } });
                return route.fulfill({ json: { ok: true } });
            }
            default:
                errors.push('Unexpected request ' + req.url());
                return route.abort();
        }
    });

    const tab = async name => {
        await page.click('nav a[href="#' + name + '"]');
        await page.waitForSelector('[data-page="' + name + '"]');
        assert.equal(await page.getAttribute('nav [aria-current]', 'href'), '#' + name);
    };
    const refresh = async () => {
        await page.click('#refresh');
        await page.waitForSelector('#refresh:enabled');
    };
    const send = async (selector, expected) => {
        await Promise.all([
            page.waitForResponse(r => r.url() === origin + '/router/extra' && r.request().method() === 'POST'),
            page.click(selector),
        ]);
        await page.waitForSelector('#refresh:enabled');
        assert.deepEqual(posts.at(-1), expected);
    };

    await page.goto(origin + '/router');
    await page.waitForSelector('#ratePlot polyline');
    for (const name of ['overview', 'clients', 'network', 'system']) {
        await tab(name);
        await checkLayout(page, width, 'ru');
    }
    assert.equal(scriptLoads + reads, 0);
    await tab('tools');
    await page.waitForSelector('.mapNode');
    assert.equal(scriptLoads, 1);
    assert.equal(await page.textContent('#title'), 'Инструменты');
    assert.deepEqual(await page.locator('.tool').evaluateAll(els => els.map(e => e.dataset.module)), modules);
    await page.click('[data-module=modem] > summary');
    await page.selectOption('[name=carrier]', 'internet');
    if (width === 1366 && process.argv[2]) {
        await page.evaluate(() => window.scrollTo(0, 0));
        await page.screenshot({ path: path.join(process.argv[2], 'desktop-tools.png') });
    }
    for (const lang of ['ru', 'en']) {
        if (lang === 'en') {
            await page.click('.lang [lang=en]');
            await page.waitForSelector('summary:text("My network")');
            assert.equal(await page.textContent('#title'), 'Tools');
        }
        await page.locator('#toolsList details:not([open]) > summary').evaluateAll(els => els.forEach(e => e.click()));
        assert.equal(await page.locator('.tool[open] fieldset:visible').count(), modules.length);
        for (const title of await page.locator('.tool > summary').allTextContents())
            assert.match(title, lang === 'en' ? /^[^А-Яа-яЁё]+$/ : /[А-Яа-яЁё]/);
        await checkLayout(page, width, lang);
        assert.ok(await page.locator('#toolsNote').isHidden());
    }

    // A status poll must update telemetry without discarding edits in any card.
    const mac = state.clients[1].mac;
    await page.locator('.mapNode').nth(1).click();
    await page.fill('[name=rate]', '345');
    await page.selectOption('[data-module=modem] [name=preset]', '2');
    await page.selectOption('[name=age]', '31');
    await page.selectOption('[name=device]', mac);
    await page.fill('[name=admins]', '101, 102');
    await page.fill('[name=shunt]', '12');
    await page.fill('[name=tag]', 'v2.7.0-rc2');
    extra.system.speed = 7270;
    await refresh();
    await page.waitForSelector('[data-rate]:text("7.27")');
    for (const [name, value] of Object.entries({
        priority: mac, rate: '345', age: '31', clients: mac, admins: '101, 102', shunt: '12', tag: 'v2.7.0-rc2',
    })) assert.equal(await page.inputValue('#toolsList [name=' + name + ']'), value, name);
    assert.equal(await page.inputValue('[data-module=modem] [name=preset]'), '2');
    assert.equal(await page.locator('[data-bit]:checked').count(), 5);
    assert.deepEqual(posts, []);

    if (width === 1366) {
        await send('[data-switch]', { module: 'system', op: 'switch' });
        await page.fill('[name=slot]', '2');
        await send('[data-id=sms]', { module: 'modem', op: 'sms', slot: 2 });
        await page.waitForSelector('[data-id=clear]');
        assert.deepEqual(posts.at(-1), { module: 'modem', op: 'result', ticket: 123 });
        assert.match(await page.textContent('[data-id=reply]'), /private-message <b>test<\/b>/);
        assert.equal(await page.locator('[data-id=reply] b').count(), 0);

        // Exercise the actual browser download with sensitive fields present in memory.
        state.settings.telegramToken = extra.system.privateValue = 'TEST-PRIVATE-SENTINEL';
        state.quality[0].unlisted = state.outages[0].unlisted = 'TEST-PRIVATE-SENTINEL';
        extra.system.speed = 8110;
        await refresh();
        await page.waitForSelector('[data-rate]:text("8.11")');
        const [download] = await Promise.all([page.waitForEvent('download'), page.click('[data-export]')]);
        assert.equal(download.suggestedFilename(), 'RouterBox-diagnostics.json');
        const json = fs.readFileSync(await download.path(), 'utf8');
        const report = JSON.parse(json);
        assert.equal(report.version, version);
        assert.equal(report.clients, state.clients.length);
        assert.equal(report.minHeap, extra.system.minHeap);
        assert.equal(report.links.length, state.quality.length);
        assert.equal(report.events.length, state.outages.length);
        for (const value of ['TEST-PRIVATE-SENTINEL', 'private-message', state.ssid, state.settings.wifiSsid,
            state.ip, mac, state.clients[0].name, extra.system.events[0].mac]) assert.ok(!json.includes(value));
        await page.click('[data-id=clear]');
        assert.equal(await page.textContent('[data-id=reply]'), '');

        await page.fill('#toolsList [name=mac]', mac);
        await send('[data-wake]', { module: 'network', op: 'wake', mac });
        await send('[name=vpnSelect]', { module: 'routes', op: 'vpnSelect', slot: 1, clients: [mac] });
        const beforeInvalid = posts.length;
        await page.fill('[name=admins]', '101, 101');
        await page.click('[data-module=telegram] .primary');
        assert.equal(await page.locator('[name=admins]').evaluate(el => el.checkValidity()), false);
        assert.equal(posts.length, beforeInvalid);
        await page.fill('[name=admins]', '101, 102');
        await send('[data-module=telegram] .primary', { module: 'telegram', op: 'save', enabled: true, admins: '101,102' });
        assert.equal(await page.inputValue('[name=admins]'), '');
        await send('[data-module=hardware] .primary', { module: 'hardware', op: 'save', rtc: true, ina: true,
            ups: false, tf: false, tft: false, buttons: false, power: false, shunt: 12 });
        assert.ok(await page.isDisabled('[data-restore]'));
        Object.assign(extra.update, { powerOk: false, stage: 'powerError' });
        await refresh();
        await page.waitForSelector('[data-install]:disabled');
        assert.ok(await page.isVisible('[data-ota-power]'));
        assert.match(await page.textContent('[data-stage]'), /power/i);
        Object.assign(extra.update, { powerOk: true, stage: 'retry', busy: true, retries: 2, progress: 42 });
        await refresh();
        await page.waitForSelector('[data-stage]:text("42%")');
        assert.ok(await page.isHidden('[data-ota-power]'));
        assert.match(await page.textContent('[data-stage]'), /retry.*2/i);
        Object.assign(extra.update, { stage: 'idle', busy: false, retries: 0 });
        await refresh();
        await send('[data-install]', { module: 'update', op: 'install', tag: 'v2.7.0-rc2', allowUnsigned: true });
    }

    for (const changes of [
        { trial: { pending: true, remaining: 100 } },
        { trial: { pending: false }, ota: 'pending' },
        { ota: 'confirmed', updating: true },
    ]) {
        Object.assign(state, changes);
        await refresh();
        assert.equal(await page.locator('.tool fieldset:disabled').count(), modules.length);
        assert.equal(await page.locator('.tool button:enabled').count(), 0);
    }
    state.updating = false;
    state.adminSet = false;
    await refresh();
    await page.waitForSelector('#toolsNote:text("administrator password")');
    assert.equal(await page.locator('.tool').count(), 0);
    const requested = reads;
    await page.reload();
    await page.waitForSelector('#toolsNote:text("administrator password")');
    assert.equal(scriptLoads, 1);
    assert.equal(reads, requested);
    state.adminSet = true;
    await refresh();
    await page.waitForSelector('[data-test]:enabled');
    assert.equal(scriptLoads, 2);
    denied = true;
    await refresh();
    await page.waitForSelector('#connection');
    await page.waitForSelector('.tool', { state: 'detached' });
    assert.equal(await page.getAttribute('#connection a', 'href'), '/?auth_required=1');
    if (width === 1366) {
        denied = false;
        state.apIp = new URL(origin).hostname;
        extra.update.backup = true;
        await page.reload();
        await page.click('[data-module=system] [data-restart]');
        await page.waitForSelector('#connection');
        assert.match(await page.textContent('#connection span'), /Restarting/);
        assert.doesNotMatch(await page.textContent('#connection span'), /confirm/i);
        await page.reload();
        await page.click('[data-module=update] > summary');
        await page.click('[data-restore]');
        await page.waitForSelector('#connection');
        assert.match(await page.textContent('#connection span'), /restored password.*3 minutes/);
        assert.equal(await page.getAttribute('#connection a', 'href'), 'http://192.168.7.1:8080/router');
    }
    assert.deepEqual(errors, []);
    await page.close();
    console.log('Router tools passed at ' + width + 'px');
}

async function main() {
    const system = fs.existsSync('/usr/bin/chromium') ? '/usr/bin/chromium' : undefined;
    const browser = await chromium.launch({ executablePath: process.env.CHROMIUM_PATH || system });
    try {
        for (const [width, height] of [[1366, 1290], [320, 640], [390, 844], [880, 1040]])
            await verify(browser, width, height);
    } finally {
        await browser.close();
    }
}
main().catch(error => {
    console.error(error);
    process.exitCode = 1;
});
