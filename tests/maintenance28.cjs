// Smoke test every tool together. All requests stay inside the browser fixture.
'use strict';
const {chromium}=require('playwright');
const {fixture}=require('./dashboard.cjs');
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const vm=require('node:vm');
const html=fs.readFileSync(path.join(__dirname,'../components/http_server/pages/router.html'));
const modules28=['system','modem','network','routes','telegram','hardware','update','access','rules','maintenance','health','radio','family','sensors'];
const script=modules28.map(name=>fs.readFileSync(path.join(__dirname,'../web/features/'+name+'.js'),'utf8')).join('\n');

async function run(browser,width,locale) {
  const page=await browser.newPage({locale,viewport:{width,height:1300}});
  page.setDefaultTimeout(5500);
  const extra={}, posts=[], errors=[];
  vm.runInNewContext(script,{RB:{add:(name,ru,en,mount,sample={})=>extra[name]=sample}});
  const s=Object.assign(fixture(),{version:'3.0.0-rc1',temporaryWifi:true,noticeBoot:1});
  page.on('pageerror',e=>errors.push(e.message));
  page.on('dialog',d=>d.accept());
  page.on('console',m=>{if(m.type()==='warning') console.log(m.text())});
  await page.route('**/*',route=>{
    const req=route.request();
    switch(new URL(req.url()).pathname) {
      case '/router':return route.fulfill({contentType:'text/html',body:html});
      case '/router/status':return route.fulfill({json:s});
      case '/router.webmanifest':return route.fulfill({json:{name:'RouterBox'}});
      case '/router-tools.js':return route.fulfill({contentType:'text/javascript',body:script});
      case '/router/extra':{
        if(req.method()==='GET') return route.fulfill({json:extra});
        const data=req.postDataJSON();
        posts.push(data);
        if(data.op==='schedule') Object.assign(extra.maintenance,{due:1800000000,tag:data.tag});
        if(data.op==='cancel') extra.maintenance.due=0;
        return route.fulfill({json:{ok:true}});
      }
      default:return route.abort();
    }
  });
  await page.goto('http://router.test/router#tools');
  const box=page.locator('[data-module=maintenance]');
  await box.locator(':scope > summary').click();
  await box.locator('[data-tests]').filter({hasText:'PSRAM ✓'}).waitFor();
  assert.equal(await page.locator('[data-module]').count(),14);
  assert(await page.locator('#toolsNote').isHidden());
  assert(await page.locator('#share').isDisabled());
  assert(await page.locator('#guestQR').isEnabled());
  assert(await box.locator('[data-slots] button').nth(3).isDisabled());
  if(width===1366 && process.argv[2]) {
    s.uptime+=5;
    s.clients.forEach((client,i)=>{client.rx+=631000*(4-i);client.tx+=38000*(i+1)});
    await page.evaluate(()=>refresh());
    await page.waitForFunction(()=>Number.isFinite(state.clients[0].downBps));
    fs.mkdirSync(process.argv[2],{recursive:true});
    await page.evaluate(()=>window.scrollTo({top:0,behavior:'instant'}));
    await page.screenshot({path:path.join(process.argv[2],'desktop-tools-29.png'),animations:'disabled'});
  }
  const send=async (button,expected)=>{
    const response=page.waitForResponse(r=>r.request().method()==='POST');
    await button.click();
    await response;
    assert.deepEqual(posts.at(-1),{module:'maintenance',...expected});
    await page.waitForFunction(()=>!busy);
  };
  await send(box.locator('[data-run]'),{op:'check'});
  await send(box.locator('[data-slots] button').nth(2),{op:'snapshot',slot:1,confirmed:true});
  await send(box.locator('[data-slots] button').nth(1),{op:'restore',slot:0,confirmed:true});
  await box.locator('[name=billingDay]').fill('31');
  await box.locator('[name=board]').selectOption({index:2});
  await send(box.locator('[data-apply]'),{op:'settings',day:31,board:2,testing:true});
  await box.locator('[name=nightTag]').fill('v3.0.0-rc1');
  await send(box.locator('[data-schedule]'),{op:'schedule',tag:'v3.0.0-rc1',hour:3,allowUnsigned:true,confirmed:true});
  await box.locator('[data-cancel]').waitFor();
  assert(await box.locator('[data-apply]').isDisabled());
  assert(await box.locator('[data-slots] button').nth(1).isDisabled());
  await send(box.locator('[data-cancel]'),{op:'cancel'});
  await box.locator('[data-schedule]').waitFor();
  const health=page.locator('[data-module=health]');
  await health.locator('summary').first().click();
  assert.match(await health.locator('[data-memory]').innerText(),/PSRAM/);
  assert.match(await health.locator('[data-memory]').innerText(),/1696/);
  await send(health.locator('[data-speed="1"]'),{module:'health',op:'speed',slot:1,confirmed:true});
  await health.locator('[data-duration]').selectOption('72');
  await send(health.locator('[data-start]'),{module:'health',op:'test',hours:72,confirmed:true});
  await send(health.locator('[data-dns]'),{module:'health',op:'dns'});
  await page.locator('#toolsList details').evaluateAll(ds=>ds.forEach(d=>d.open=true));
  assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
  s.temporaryWifi=false;
  s.noticeBoot++;
  s.uptime+=5;
  s.clients[0].rx+=100000;
  await page.waitForFunction(()=>state.noticeBoot===2);
  assert(await page.locator('#share').isEnabled());
  assert(await page.evaluate(()=>state.clients[0].downBps===undefined));
  const overview=page.locator('nav [href="#overview"]');
  if(width>=1060) {
    await page.locator('[data-quick=diagnostics]').click();
    await page.waitForSelector('[data-page=system] .topic [data-topic=diagnostics]');
    await page.locator('[data-quick=guest]').click();
    await page.waitForSelector('#networkForm .topic [data-topic=guest]');
    await page.locator('[data-quick=usage]').click();
    await page.waitForSelector('#usage.topic');
  } else {
    await overview.click();
    assert(await page.locator('.quickNav').isHidden());
  }
  await page.locator('#healthDetail').click();
  await page.waitForSelector('[data-module=health][open].topic [data-memory]');
  assert.deepEqual(errors,[]);
  console.log('Maintenance and all fourteen tools passed',width,locale);
  await page.close();
}
(async()=>{
  const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH||'/usr/bin/chromium'});
  try {await run(browser,1366,'ru-RU');await run(browser,320,'en-US')}
  finally {await browser.close()}
})().catch(err=>{console.error(err);process.exitCode=1});
