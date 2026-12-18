// Optional browser smoke test. Requires Node 18+, playwright and Chromium.
// Run node tests/dashboard.cjs [screenshot-directory]. CHROMIUM_PATH can
// select a system browser. Every HTTP request is intercepted by Playwright.
'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { chromium } = require('playwright');

const html = fs.readFileSync(path.join(__dirname, '../components/http_server/pages/router.html'));
const screenshots = process.argv[2];
if (screenshots) fs.mkdirSync(screenshots, { recursive: true });

function sample(_, i) {
    const peak = (center, width = 1) => Math.exp(-(((i - center) / width) ** 2));
    const traffic = 0.4 + 0.75 * peak(6, 2) + 1.1 * peak(12, 2) + 0.5 * peak(16, 2)
        + 1.3 * peak(24, 5) + 0.6 * peak(28, 1.5) + 0.7 * peak(37, 3) + 0.4 * peak(42, 3)
        + 1.6 * peak(48, 3) + 1.2 * peak(55, 4) + 0.8 * peak(60, 2);
    return {
        cpu: Math.round(17 + 10 * traffic + 4 * Math.sin(i * 34) + 4 * Math.cos(i * 9)),
        ram: Math.round(54 + 4 * traffic + 2 * Math.sin(i / 1.5)),
        rx: Math.round(345000 * traffic + 83000 * Math.sin(i * 4 + 2) ** 8),
        tx: Math.round(122000 * (0.5 + 0.2 * Math.sin(i * 3) + 0.2 * Math.sin(i / 3)
            + 0.8 * peak(11) + 0.7 * peak(20, 2) + peak(26, 4) + peak(33, 2)
            + 0.6 * peak(39, 3) + 1.2 * peak(52, 4) + 0.5 * peak(57, 4))),
    };
}

function fixture() {
    const history = Array.from({ length: 60 }, sample);
    const { cpu, ram } = history.at(-1);
    return {
        version: '2.6.0-rc1', uptime: 194213, ssid: 'Home Network', apIp: '192.168.4.1',
        mode: 'eth', ip: '192.168.1.42', gateway: '192.168.1.1', dns: '1.1.1.1',
        connected: true, gatewayOk: true, dnsOk: true, internet: true,
        history, cpu, ram, free: 3820568, rx: 3267548433, tx: 375467345,
        operator: 'МегаФон', rssi: -67, network: 'LTE', ota: 'confirmed', blockedDns: 874, clock: true,
        clients: ['MacBook Air', 'Android TV', 'iPhone 15', 'ESP32'].map((name, i) => ({
            name, mac: '00:12:34:56:78:9' + i, ip: '192.168.4.' + (i + 2),
            rx: Math.round(423654567 / (i + 1)), tx: Math.round(88385121 / (i + 1)),
        })),
        policies: [
            { mac: '00:12:34:56:78:91', down: 2100, up: 1000, daily: 1200, monthly: 0,
              dayBytes: 67012345, monthBytes: 849123789, days: 0, start: 0, end: 0, blocked: false },
            { mac: '00:12:34:56:78:97', down: 0, up: 0, daily: 0, monthly: 0,
              dayBytes: 6000, monthBytes: 91000, days: 31, start: 1230, end: 1380, blocked: true },
        ],
        temperature: 48.5, adminSet: true, wizard: false, telegramState: 'waiting',
        trial: { pending: false, remaining: 0, reverted: false },
        update: { busy: false, error: false, version: '', url: '', available: false },
        quality: [
            { mode: 'eth', latency: 18, loss: 0, stability: 100, samples: 12, up: true },
            { mode: 'ppp', latency: 92, loss: 8, stability: 96, samples: 12, up: true },
        ],
        outages: [
            { start: 1742724503, seconds: 0, reason: 'switch', active: false },
            { start: 1742724480, seconds: 23, reason: 'dns', active: false },
        ],
        traffic: {
            day: { rx: 1073741824, tx: 536870912 },
            week: { rx: 6442450944, tx: 2147483648 },
            month: { rx: 21474836480, tx: 6442450944 },
            daily: Array.from({ length: 23 }, (_, i) => ({
                date: 20250301 + i, rx: (i % 5 + 1) * 367001600, tx: (i % 3 + 1) * 149946368,
            })),
            mobileBytes: 3145728000, mobileWarning: false,
        },
        wifiScan: { busy: false, error: false, channel: 0, networks: [] },
        settings: {
            mode: 'eth', backup: 'ppp', apn: 'internet', watchdog: true, wifiSsid: 'Office',
            wifiOpen: false, guest: false, guestSsid: 'Guest Wi-Fi', guestMinutes: 60,
            adblock: true, domains: 'ads.example.org', tz: 'MSK-3', smart: true,
            rebootTime: '', mobileLimit: 5120, telegramEnabled: true, telegramConfigured: true,
        },
    };
}

async function verify(browser, width, height) {
    const page = await browser.newPage({
        viewport: { width, height }, isMobile: width < 600, hasTouch: width < 600, locale: 'ru-RU',
    });
    page.setDefaultTimeout(6000);
    const state = fixture(), errors = [], posts = [], qrRequests = [];
    let unauthorized = false, invalid = false;
    page.on('pageerror', error => errors.push(error.message));
    page.on('dialog', dialog => dialog.accept());
    await page.route('**/*', route => {
        const req = route.request();
        switch (req.url()) {
            case 'http://router.test/router':
                return route.fulfill({ contentType: 'text/html; charset=utf-8', body: html });
            case 'http://router.test/router.webmanifest':
                return route.fulfill({ json: { name: 'RouterBox S3' } });
            case 'http://router.test/router/status':
                if (unauthorized) return route.fulfill({ status: 401 });
                return route.fulfill({ json: state });
            case 'http://router.test/router/action': {
                const body = req.postDataJSON();
                posts.push(body);
                if (invalid) return route.fulfill({ status: 400, json: { error: 'Invalid settings' } });
                if (body.action === 'policy') {
                    const prev = state.policies.find(item => item.mac === body.mac);
                    if (body.remove) state.policies = state.policies.filter(item => item.mac !== body.mac);
                    else if (prev) Object.assign(prev, body);
                    else state.policies.push(body);
                }
                if (body.action === 'scan') state.wifiScan.busy = true;
                if (body.action === 'updates') state.update.busy = true;
                if (body.action === 'confirm') state.trial.pending = false;
                return route.fulfill({ json: { ok: true } });
            }
            case 'http://router.test/router/qr.svg':
                qrRequests.push(req.method() === 'POST' ? req.postDataJSON() : null);
                return route.fulfill({
                    contentType: 'image/svg+xml',
                    body: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 30 30"><rect width="10" height="10"/></svg>',
                });
            default:
                errors.push('Unexpected request ' + req.url());
                return route.abort();
        }
    });

    const click = selector => page.locator(selector).click();
    const fill = (name, value) => page.locator('[name=' + name + ']').fill(value);
    const valid = name => page.locator('[name=' + name + ']').evaluate(field => field.checkValidity());
    const tab = async name => {
        await click('nav a[href="#' + name + '"]');
        await page.waitForSelector('[data-page="' + name + '"]');
    };
    const shot = async (name, fullPage = false) => {
        const over = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
        assert.ok(over <= 0, name + ' overflow at ' + width + 'px');
        if (screenshots) {
            await page.screenshot({
                path: path.join(screenshots, 'router-' + width + '-' + name + '.png'), fullPage,
            });
        }
    };
    const submit = selector => Promise.all([
        page.waitForResponse('http://router.test/router/action'), click(selector),
    ]);
    const refresh = async () => {
        await click('#refresh');
        await page.waitForSelector('#refresh:enabled');
    };
    await page.goto('http://router.test/router');
    await page.waitForSelector('#ratePlot polyline');
    assert.equal(await page.locator('.spark polyline').count(), 2);
    assert.equal(await page.locator('#ratePlot polyline').count(), 2);
    await shot('overview');
    assert.match(await page.innerText('main'), /48,5 °C/);
    assert.match(await page.innerText('#quality'), /18 мс/);
    assert.match(await page.innerText('#quality'), /96%/);
    assert.equal(await page.locator('#daily button').count(), 23);
    await page.locator('#daily button').first().click();
    assert.match(await page.innerText('#dailyDetail'), /350 МиБ/);
    assert.match(await page.innerText('#usage'), /20 ГиБ/);
    const wrappedHeaders = await page.locator('#usage th').evaluateAll(cells =>
        cells.filter(cell => cell.clientHeight > 35).length);
    assert.equal(wrappedHeaders, 0, 'Traffic headings wrap at ' + width + 'px');
    await shot('history', true);
    await page.evaluate(() => window.scrollTo(0, 0));
    const light = await page.locator('body').evaluate(body => getComputedStyle(body).backgroundColor);
    await click('#theme');
    await page.reload();
    await page.waitForSelector('#ratePlot polyline');
    assert.notEqual(await page.locator('body').evaluate(body => getComputedStyle(body).backgroundColor), light);
    await shot('dark');
    await click('#theme');
    for (const name of ['clients', 'network', 'system']) {
        await tab(name);
        await shot(name, width >= 880);
    }
    assert.match(await page.innerText('#outages'), /DNS/);
    assert.match(await page.innerText('#outages'), /00:00:23/);
    state.outages = [{ start: 0, seconds: 75, reason: 'internet', active: true }];
    await refresh();
    assert.match(await page.innerText('#outages'), /00:01:15/);
    assert.match(await page.innerText('#outages'), /Продолжается/);
    state.clock = false;
    await refresh();
    assert.ok(await page.locator('#updates').isDisabled());
    state.clock = true;
    await refresh();
    await submit('#updates');
    assert.deepEqual(posts.at(-1), { action: 'updates' });
    await page.waitForSelector('#updateStatus');
    state.update = { busy: false, available: true, version: '2.6.1', url: 'javascript:alert(1)', error: false };
    await refresh();
    assert.ok(await page.locator('#release').isHidden());
    state.update.url = 'https://github.com/andrk774/esp32_nat_router_w5500/releases/tag/v2.6.1';
    await refresh();
    assert.equal(await page.getAttribute('#release', 'href'), state.update.url);

    // QR credentials should be requested only after a user action.
    assert.deepEqual(qrRequests, []);
    await tab('overview');
    await click('#share');
    await page.waitForSelector('#code');
    assert.deepEqual(qrRequests, [null]);
    await click('#qr .close');

    // Edit an existing rule, set an overnight schedule and add a blocked device.
    await click('#sample .entry:nth-child(2)');
    assert.equal(await page.inputValue('[name=down]'), '2100');
    await fill('up', '550');
    await click('.days label:nth-child(2)');
    await click('.days label:nth-child(5)');
    await fill('start', '18:35');
    await fill('end', '00:45');
    await shot('editor');
    await submit('#policyForm .primary');
    await page.waitForSelector('#editor', { state: 'hidden' });
    assert.deepEqual(posts.at(-1), {
        action: 'policy', mac: '00:12:34:56:78:91', blocked: false, down: 2100, up: 550,
        daily: 1200, monthly: 0, days: 18, start: 1115, end: 45,
    });
    await click('#sample .entry:nth-child(2)');
    assert.equal(await page.inputValue('[name=up]'), '550');
    await click('#editor .close');
    await tab('clients');
    await click('#newPolicy');
    await fill('mac', '00:00:00:00:00:00');
    assert.equal(await valid('mac'), false);
    await fill('mac', '00:12:34:56:78:90');
    await click('[name=blocked]');
    await submit('#policyForm .primary');
    await page.waitForSelector('#editor', { state: 'hidden' });
    assert.equal(posts.at(-1).blocked, true);
    await click('#offline .entry');
    await submit('#removePolicy');
    await page.waitForSelector('#editor', { state: 'hidden' });
    assert.equal(posts.at(-1).remove, true);

    await tab('system');
    for (const name of ['diagnose', 'restartModem']) {
        await submit('#' + name);
        assert.deepEqual(posts.at(-1), { action: name });
    }
    await click('.lang [lang=en]');
    await tab('overview');
    await shot('english');
    assert.equal(await page.textContent('#health'), 'Internet online');

    // Check UTF-8 length, hidden mode controls, validation and in-progress edits.
    await tab('network');
    await submit('#scan');
    assert.deepEqual(posts.at(-1), { action: 'scan' });
    await page.waitForSelector('#scanStatus');
    state.wifiScan = {
        busy: false, error: false, channel: 11, networks: [
            { ssid: '<img src=x>', channel: 6, rssi: -59 }, { ssid: '', channel: 1, rssi: -81 },
        ],
    };
    await refresh();
    assert.match(await page.innerText('#scanStatus'), /11/);
    assert.match(await page.innerText('#networks'), /<img src=x>/);
    await fill('rebootTime', '02:35');
    await fill('mobileLimit', '-1');
    assert.equal(await valid('mobileLimit'), false);
    await fill('mobileLimit', '1024');
    await fill('telegramChat', 'group');
    assert.equal(await valid('telegramChat'), false);
    await fill('telegramChat', '-100123');
    await fill('telegramToken', 'bad_token_format');
    assert.equal(await valid('telegramToken'), false);
    await fill('telegramToken', '123456789:test_token');
    await page.selectOption('#primary', 'wifi');
    await fill('wifiSsid', 'Ч'.repeat(22));
    assert.equal(await valid('wifiSsid'), false);
    await fill('wifiSsid', 'A Wi-Fi name');
    await fill('wifiPassword', 'apple');
    assert.equal(await valid('wifiPassword'), false);
    await fill('wifiPassword', '12345678');
    await fill('guestPassword', '87654321');
    await click('[name=guest]');
    await click('#guestQR');
    await page.waitForSelector('#code');
    await click('#qr .close');
    assert.deepEqual(qrRequests.at(-1), { ssid: 'Guest Wi-Fi', password: '87654321' });
    // A temporary guest network cannot accept a confirmation after reboot.
    const previous = posts.length;
    await click('#networkForm .primary');
    await page.waitForSelector('#settingsError');
    assert.equal(posts.length, previous);
    await click('[name=guest]');
    await fill('domains', 'ads.example.org\nhttps://example.invalid/');
    assert.equal(await valid('domains'), false);
    await fill('domains', 'ads.example.org\nexample.invalid');
    await refresh();
    assert.equal(await page.inputValue('[name=wifiSsid]'), 'A Wi-Fi name');
    invalid = true;
    await submit('#networkForm .primary');
    await page.waitForSelector('#settingsError');
    invalid = false;
    await submit('#networkForm .primary');
    await page.waitForSelector('#connection');
    const { telegramConfigured, ...editable } = state.settings;
    assert.deepEqual(posts.at(-1), {
        ...editable, action: 'save', guest: false, mode: 'wifi', backup: 'off',
        wifiSsid: 'A Wi-Fi name', wifiPassword: '12345678', guestPassword: '87654321',
        domains: 'ads.example.org\nexample.invalid', smart: false, rebootTime: '02:35', mobileLimit: 1024,
        telegramChat: '-100123', telegramToken: '123456789:test_token',
    });
    assert.equal(await page.inputValue('[name=telegramToken]'), '');

    // Language persists. Names must be rendered literally, including markup.
    await page.reload();
    assert.equal(await page.textContent('#title'), 'Network settings');
    await tab('overview');
    state.trial = { pending: true, remaining: 93, reverted: false };
    state.traffic.mobileWarning = true;
    state.traffic.mobileBytes = 4294967296;
    state.quality[1] = { mode: 'ppp', latency: null, loss: null, stability: null, samples: 0, up: false };
    await refresh();
    assert.match(await page.innerText('#mobileWarning'), /80%/);
    assert.match(await page.innerText('#quality'), /—/);
    assert.match(await page.innerText('#trialRemaining'), /01:3[23]/);
    for (const selector of ['#scan','#newPolicy','#restartModem'])
        assert.ok(await page.locator(selector).isDisabled());
    await shot('trial');
    await tab('network');
    assert.ok(await page.locator('#save').isDisabled());
    await submit('#confirm');
    assert.deepEqual(posts.at(-1), { action: 'confirm' });
    await page.waitForSelector('#setupTrial', { state: 'hidden' });
    await page.waitForSelector('#save:enabled');
    await tab('overview');
    state.trial.reverted = true;
    await refresh();
    assert.ok(await page.locator('#reverted').isVisible());
    state.history = [];
    state.internet = null;
    state.connected = false;
    state.mode = 'off';
    state.ssid = state.clients[0].name = '<img src=x>';
    state.ota = 'pending';
    await refresh();
    await page.waitForSelector('#noHistory');
    assert.equal(await page.textContent('#ssid'), '<img src=x>');
    assert.equal(await page.textContent('#health'), 'Disconnected');
    assert.equal(await page.textContent('#trial'), 'Testing new firmware');
    for (const selector of ['#scan','#newPolicy','#restartModem'])
        assert.ok(await page.locator(selector).isDisabled());
    await shot('pending');
    unauthorized = true;
    await refresh();
    await page.waitForSelector('#connection');
    assert.equal(await page.locator('#share').isDisabled(), true);
    assert.equal(await page.locator('#connection a').getAttribute('href'), '/?auth_required=1');
    unauthorized = false;
    Object.assign(state, fixture(), { adminSet: false, wizard: true });
    await page.reload();
    await page.waitForSelector('#wizard');
    await click('#wizard [data-lang=ru]');
    assert.match(await page.innerText('#wizard'), /домашний Wi-Fi/);
    await shot('wizard');
    await click('#skip');
    await refresh();
    assert.ok(await page.locator('#wizard').isHidden());
    await tab('network');
    assert.ok(await page.locator('[name=telegramEnabled]').isDisabled());
    await tab('system');
    await click('#setup');
    await fill('apSsid', 'New home');
    await fill('adminPassword', 'short');
    assert.equal(await valid('adminPassword'), false);
    await fill('adminPassword', 'testadmin');
    await fill('apPassword', 'testhome');
    await click('#wizardNext');
    await page.selectOption('#wizardMode', 'wifi');
    await fill('wizardSsid', 'New uplink');
    await fill('wizardPassword', 'testuplink');
    await submit('#wizardSave');
    await page.waitForSelector('#wizard', { state: 'hidden' });
    assert.deepEqual(posts.at(-1), {
        action: 'wizard', mode: 'wifi', backup: 'off', apSsid: 'New home', apPassword: 'testhome',
        adminPassword: 'testadmin', wifiSsid: 'New uplink', wifiPassword: 'testuplink', wifiOpen: false, apn: 'internet',
    });
    assert.ok(await page.locator('#connection').isVisible());
    // Older firmware can omit the new status fields. Retain the one-shot guest flow.
    Object.assign(state, fixture());
    for (const key of ['traffic', 'trial', 'quality', 'temperature', 'update', 'wifiScan', 'outages',
                       'telegramState', 'wizard', 'adminSet']) delete state[key];
    for (const key of ['smart', 'rebootTime', 'mobileLimit', 'telegramEnabled', 'telegramConfigured'])
        delete state.settings[key];
    await page.reload();
    await tab('overview');
    await page.waitForSelector('#ratePlot polyline');
    assert.ok(await page.locator('#quality').isHidden());
    await tab('network');
    await click('[name=guest]');
    await fill('guestPassword', '87654321');
    const beforeGuest = posts.length;
    await fill('apn', 'other-apn');
    await click('#save');
    await page.waitForSelector('#settingsError');
    assert.equal(posts.length, beforeGuest);
    await fill('apn', 'internet');
    await submit('#save');
    await page.waitForSelector('#connection');
    assert.deepEqual(posts.at(-1), {
        action: 'save', ...state.settings, guest: true, guestPassword: '87654321', wifiPassword: '',
    });
    // A public demo never opens legacy routes, asks for secrets or waits for a reboot.
    Object.assign(state, fixture(), { adminSet: false, demo: true });
    await page.reload();
    await page.waitForSelector('#demo');
    await tab('overview');
    await page.waitForSelector('#ratePlot polyline');
    await shot('demo');
    await tab('network');
    assert.equal(await page.locator('a[href^="/"]:visible').count(), 0);
    assert.equal(await page.locator('input[type=password]:visible').count(), 0);
    assert.ok(await page.locator('#guestQR').isDisabled());
    await submit('#networkForm .primary');
    await page.waitForSelector('#networkForm .primary:enabled');
    assert.ok(!Object.keys(posts.at(-1)).some(key => /password|telegramToken|telegramChat/i.test(key)));
    assert.ok(await page.locator('#connection').isHidden());
    await tab('system');
    await click('#setup');
    assert.equal(await page.locator('input[type=password]:visible').count(), 0);
    await click('#wizardNext');
    await submit('#wizardSave');
    assert.ok(!Object.keys(posts.at(-1)).some(key => /password|telegramToken|telegramChat/i.test(key)));
    await page.waitForSelector('#wizard', { state: 'hidden' });
    assert.deepEqual(errors, []);
    await page.close();
    console.log('Dashboard tests passed at ' + width + 'px');
}

async function main() {
    const systemChrome = fs.existsSync('/usr/bin/chromium') ? '/usr/bin/chromium' : undefined;
    const browser = await chromium.launch({ executablePath: process.env.CHROMIUM_PATH || systemChrome });
    try {
        for (const [width, height] of [[1366, 960], [390, 844], [320, 640], [600, 800], [880, 1040]]) {
            await verify(browser, width, height);
        }
    } finally {
        await browser.close();
    }
}

module.exports = { fixture };
if (require.main === module) main().catch(error => {
    console.error(error);
    process.exitCode = 1;
});
