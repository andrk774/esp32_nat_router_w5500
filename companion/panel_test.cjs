// Run with the repository's Playwright package. The browser makes no network calls.
const {chromium} = require('playwright');
const assert = require('node:assert/strict');
const path = require('node:path');
const origin = 'http://127.0.0.1:8787';
const mac = '02:03:04:05:06:07';
const fixture = {
  home: {online:true, uptime:121, at:1798718400, version:'2.8.0-rc1', internet:true, mode:'eth',
    day:{rx:123456, tx:250000}, mains:true, mobile:349051, count:1, rssi:null,
    clients:{[mac]: {connected:true, rx:12124, tx:65536, blocked:false}}},
  office: {online:false, reports:true}
};

async function test() {
  const browser = await chromium.launch({executablePath:process.env.CHROMIUM_PATH, headless:true});
  try {
    const page = await browser.newPage({viewport:{width:350,height:760}});
    page.setDefaultTimeout(4000);
    const requests = [];
    const errors = [];
    page.on('pageerror', error => errors.push(error));
    await page.route('**/*', route => {
      const req = route.request();
      const {origin:host, pathname} = new URL(req.url());
      assert.equal(host, origin);
      if (['/', '/panel.js', '/panel.css'].includes(pathname)) {
        const name = pathname === '/' ? 'index.html' : pathname.slice(1);
        return route.fulfill({path:path.join(__dirname, name)});
      }
      if (req.headers()['authorization'] !== 'Bearer ' + 'p'.repeat(40)) {
        return route.fulfill({status:401, json:{}});
      }
      if (pathname === '/routers') return route.fulfill({json:fixture});
      if (pathname === '/reports/office') return route.fulfill({json:[
        {opened:1798718050,closed:null,text:'RAM <i>low</i>',snapshot:{heap:1200,largest:317}},
        {opened:1798718400,closed:1798718490,text:'Проверьте DNS',snapshot:null}
      ]});
      if (pathname === '/action') {
        requests.push(req.postDataJSON());
        return route.fulfill({json:{ok:true}});
      }
      return route.abort();
    });
    await page.goto(origin);
    for (const token of ['x', 'p']) {
      await page.fill('#key', token.repeat(40));
      await page.click('form button');
      if (token === 'x') await page.getByText('Проверьте токен панели.').waitFor();
    }
    await page.waitForSelector('#clients-home');
    assert.equal(await page.locator('article').count(), 2);
    assert.equal(await page.locator('#key').inputValue(), '');
    await page.click('summary');
    await page.getByText(mac).waitFor();
    page.once('dialog', dialog => dialog.dismiss());
    await page.getByText('Блокировать', {exact:true}).click();
    assert.equal(requests.length, 0);
    page.once('dialog', dialog => dialog.accept());
    await page.getByText('Блокировать', {exact:true}).click();
    await page.waitForFunction(() => document.querySelector('#note').textContent.includes('принята'));
    assert.deepEqual(requests, [{router:'home', command:'block', address:mac, confirmed:true}]);
    await page.getByRole('button',{name:'Отчёты об авариях'}).click();
    await page.getByText('RAM <i>low</i>').waitFor();
    await page.getByText('90 с',{exact:false}).waitFor();
    await page.locator('dialog summary').click();
    assert.match(await page.locator('dialog pre').textContent(), /"largest": 317/);
    assert(await page.evaluate(() => document.querySelector('dialog').scrollWidth <= innerWidth));
    await page.keyboard.press('Escape');
    await page.locator('dialog').waitFor({state:'hidden'});
    await page.waitForFunction(() => !document.querySelector('dialog').textContent.includes('RAM'));
    assert(await page.evaluate(() => document.documentElement.scrollWidth <= window.innerWidth));
    await page.click('#lang');
    await page.getByText('Reboot').waitFor();
    assert.equal(await page.locator('details').getAttribute('open'), '');
    assert.equal(await page.evaluate(() => localStorage.length + sessionStorage.length), 0);
    await page.setViewportSize({width:1280, height:780});
    await page.click('#lock');
    assert.equal(await page.locator('article').count(), 0);
    assert.deepEqual(errors, []);
    console.log('Companion browser test passed');
  } finally {
    await browser.close();
  }
}
test().catch(error => { console.error(error); process.exitCode = 1; });
