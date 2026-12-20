// Browser fixture only. Intercept every request, including POST.
'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const vm=require('node:vm');
const {chromium}=require('playwright');
const {fixture}=require('./dashboard.cjs');
const html=fs.readFileSync('components/http_server/pages/router.html');
const js=['health','routes'].map(name=>fs.readFileSync('web/features/'+name+'.js','utf8')).join('\n');
async function check(browser,width,locale){
  const page=await browser.newPage({locale,viewport:{width,height:780}});
  page.setDefaultTimeout(5000);
  const extra={},posts=[],errors=[],dialogs=[];
  let confirm=false;
  vm.runInNewContext(js,{RB:{add:(k,ru,en,f,sample)=>extra[k]=sample}});
  const h=extra.health;
  h.failoverMs=1831;
  h.links[0]={mode:'wifi',kbps:9001,upload:2222,warning:1,ready:true,mtuReady:true,mtu:1492,portalReady:true,portal:2};
  h.links[1].ready=false;
  h.failbackMinutes=7;
  extra.routes.connectedBssid='02:FA:AA:BB:CC:DD';
  extra.routes.networks[0].bssid='02:00:00:00:00:01';
  page.on('pageerror',e=>errors.push(e.message));
  page.on('dialog',d=>{dialogs.push(d.message());return confirm?d.accept():d.dismiss()});
  await page.route('**/*',route=>{
    const req=route.request();
    switch(req.url()){
      case 'http://router.test/router':return route.fulfill({contentType:'text/html',body:html});
      case 'http://router.test/router/status':return route.fulfill({json:fixture()});
      case 'http://router.test/router.webmanifest':return route.fulfill({json:{}});
      case 'http://router.test/router-tools.js':return route.fulfill({contentType:'application/javascript',body:js});
      case 'http://router.test/router/extra':
        if(req.method()==='GET') return route.fulfill({json:extra});
        posts.push(req.postDataJSON());
        return route.fulfill({json:{ok:true}});
      default:errors.push(req.url());return route.abort();
    }
  });
  const send=async(button,json)=>{
    const response=page.waitForResponse(r=>r.request().method()==='POST');
    await button.click();
    await response;
    await page.waitForFunction(()=>!busy);
    assert.deepEqual(posts.at(-1),json);
  };
  await page.goto('http://router.test/router#tools');
  const health=page.locator('[data-module=health]');
  await health.locator('> summary').click();
  const text=await health.innerText();
  for(const value of ['2222','1492','1831']) assert(text.includes(value),value);
  assert.match(text,/вход|sign.in/i);
  assert.match(text,/задержка растёт|latency rising/i);
  assert(await health.locator('[data-upload="1"]').isDisabled());
  for(const op of ['upload','mtu','portal']) await health.locator('[data-'+op+'="0"]').click();
  assert.equal(dialogs.length,3);
  assert.deepEqual(posts,[]);
  confirm=true;
  for(const op of ['upload','mtu','portal']){
    await send(health.locator('[data-'+op+'="0"]'),{op,module:'health',slot:0,confirmed:true});
  }
  const minutes=health.locator('[name=failbackMinutes]');
  assert.equal(await minutes.inputValue(),'7');
  await minutes.fill('0');
  await health.locator('[data-failback]').click();
  assert.equal(posts.length,3);
  await minutes.fill('2');
  await send(health.locator('[data-failback]'),{module:'health',op:'failback',minutes:2});
  const routes=page.locator('[data-module=routes]');
  await routes.locator('> summary').click();
  assert.match(await routes.innerText(),/02:FA:AA:BB:CC:DD/);
  await routes.locator('[name=preferred]').selectOption('0');
  await routes.locator('[name=originalBssid]').fill('02:fa:aa:bb:cc:dd');
  await send(routes.locator('[name=wifiSelect]'),{module:'routes',op:'wifiSelect',slot:0,automatic:false,bssid:'02:FA:AA:BB:CC:DD'});
  await routes.locator('details summary').last().click();
  await routes.locator('[name=wifiSlot]').selectOption('1');
  assert.equal(await routes.locator('[name=bssid]').inputValue(),'02:00:00:00:00:01');
  await routes.locator('[name=wifiSlot]').selectOption('2');
  assert.equal(await routes.locator('[name=bssid]').inputValue(),'');
  await routes.locator('[name=bssid]').fill('01:00:00:00:00:01');
  await routes.locator('[name=wifiSave]').click();
  assert.equal(posts.length,5);
  await routes.locator('[name=bssid]').fill('02:00:00:00:00:02');
  await send(routes.locator('[name=wifiSave]'),{module:'routes',op:'wifiSave',slot:2,ssid:'Hotel',open:true,password:'',bssid:'02:00:00:00:00:02'});
  assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
  assert.deepEqual(errors,[]);
  await page.close();
  console.log('WAN confirmations, failback, Wi-Fi pinning and status passed at '+width+'px');
}
(async()=>{
  const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH||'/usr/bin/chromium'});
  try{await check(browser,320,'ru-RU');await check(browser,1366,'en-US')}finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
