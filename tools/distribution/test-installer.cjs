// Run with Playwright and Chromium. Only local files are served. No serial I/O.
'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { chromium } = require('playwright');

const site = path.resolve(process.argv[2]);
const origin = 'https://example.test/nested/project/';
const url = origin + 'install/';

async function check(browser, width, serial) {
  const page = await browser.newPage({viewport: {width, height: 850}, locale: 'ru-RU'});
  const errors = [];
  page.on('pageerror', error => errors.push(error.message));
  page.setDefaultTimeout(5000);
  await page.route('**/*', route => {
    const target = route.request().url();
    const file = path.resolve(site, target.slice(origin.length) + (target.endsWith('/') ? 'index.html' : ''));
    if (!target.startsWith(origin) || !file.startsWith(site + path.sep) || !fs.existsSync(file)) {
      errors.push('Unexpected request ' + target);
      return route.abort();
    }
    return route.fulfill({path: file});
  });
  await page.addInitScript(enabled => {
    window.requests = 0;
    Object.defineProperty(navigator, 'serial', {value: enabled ? {
      async requestPort() {
        window.requests++;
        return {readable:{}, writable:{}, async open() {}, async close() {}};
      },
    } : undefined});
  }, serial);

  await page.goto(url);
  if (!serial) {
    assert(await page.locator('#unsupported').isVisible());
    assert(!await page.locator('#connect').isVisible());
  } else {
    const backup = page.locator('#backup');
    const connect = page.locator('#connect');
    await backup.waitFor();
    assert(!await backup.isChecked());
    assert(await connect.isDisabled());
    assert.equal(await connect.innerText(), 'Выбрать порт');
    assert.equal(await page.evaluate(() => document.body.scrollWidth), width);
    await page.getByRole('button', {name: 'EN'}).click();
    assert.equal(await connect.innerText(), 'Select port');
    assert.equal(await page.evaluate(() => document.body.scrollWidth), width);
    await backup.check();
    assert(await connect.isEnabled());
    await backup.uncheck();
    assert(await connect.isDisabled());
    assert.equal(await page.evaluate(() => window.requests), 0);
    await backup.check();
    await connect.click();
    await page.getByText('Install RouterBox S3', {exact: true}).click();
    await page.getByText(/Do you want to erase the device/).waitFor();
    assert(!await page.locator('ew-checkbox').evaluate(el => el.checked));
    assert.equal(await page.evaluate(() => window.requests), 1);
    const result = await page.evaluate(async () => {
      const manifest = new URL(document.querySelector('esp-web-install-button').getAttribute('manifest'), location.href);
      const {builds} = await (await fetch(manifest)).json();
      const images = await Promise.all(builds[0].parts.map(async part => {
        const response = await fetch(new URL(part.path, manifest));
        return [part.offset, (await response.arrayBuffer()).byteLength];
      }));
      return {chips: builds.map(b => b.chipFamily), images};
    });
    assert.deepEqual(result.chips, ['ESP32-S3']);
    assert.deepEqual(result.images.map(([offset]) => offset), [0, 0x8000, 0x19000, 0x20000]);
    assert(result.images.every(([, size]) => size > 0));
  }
  assert.deepEqual(errors, []);
  await page.close();
}

async function main() {
  const chrome = fs.existsSync('/usr/bin/chromium') ? '/usr/bin/chromium' : undefined;
  const browser = await chromium.launch({executablePath: process.env.CHROMIUM_PATH || chrome});
  try {
    await check(browser, 320, true);
    await check(browser, 960, true);
    await check(browser, 390, false);
    console.log('Web installer tests passed');
  } finally {
    await browser.close();
  }
}

main().catch(error => {
  console.error(error);
  process.exitCode = 1;
});
