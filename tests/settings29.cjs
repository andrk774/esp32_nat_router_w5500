// Local fixture. Exercise the dashboard-to-maintenance API in both languages.
'use strict';
const {chromium}=require('playwright');
const {fixture}=require('./dashboard.cjs');
const assert=require('node:assert/strict');
const fs=require('node:fs');
const html=fs.readFileSync(__dirname+'/../components/http_server/pages/router.html');
const script=fs.readFileSync(__dirname+'/../web/features/maintenance.js');

async function run(browser,locale,width) {
  const page=await browser.newPage({locale,timezoneId:'Asia/Kolkata',viewport:{width,height:900}});
  page.setDefaultTimeout(10000);
  const posts=[], errors=[];
  const maintenance={day:1,board:0,chip:2,flash:16777216,psram:8388608,settingsClock:true,
    copies:[true,true,false],policy:'open'};
  const rows=[{key:'ap_channel',before:1,after:11},{key:'sta_ttl',before:0,after:64}];
  page.on('pageerror',e=>errors.push(e.message));
  page.on('dialog',d=>d.accept());
  await page.route('**/*',route=>{
    const req=route.request();
    switch(new URL(req.url()).pathname) {
      case '/router':return route.fulfill({contentType:'text/html',body:html});
      case '/router/status':return route.fulfill({json:fixture()});
      case '/router.webmanifest':return route.fulfill({json:{name:'RouterBox'}});
      case '/router-tools.js':return route.fulfill({contentType:'text/javascript',body:script});
      case '/router/extra':{
        if(req.method()==='GET') return route.fulfill({json:{maintenance}});
        const data=req.postDataJSON();
        posts.push(data);
        if(data.op==='scheduleSettings') Object.assign(maintenance,{settingsDue:data.at,settingsRows:[rows[0]]});
        if(data.op==='cancelSettings') maintenance.settingsDue=0;
        return route.fulfill({json:{ok:true,rows:data.op==='compare'?rows:[rows[0]],hidden:3,revision:4000000000}});
      }
      default:return route.abort();
    }
  });
  await page.goto('http://router.test/router#tools');
  const box=page.locator('[data-module=maintenance]');
  await box.locator(':scope > summary').click();
  const b=name=>box.locator('[data-'+name+']');
  const field=name=>box.locator('[name='+name+']');
  const send=async(name,expected)=>{
    const response=page.waitForResponse(r=>r.request().method()==='POST');
    await b(name).click();
    await response;
    assert.deepEqual(posts.at(-1),{module:'maintenance',...expected});
    await page.waitForFunction(()=>!busy);
  };
  await b('edits').locator('summary').click();
  await field('compareFrom').selectOption('1');
  await field('copyTarget').selectOption('0');
  await send('compare',{op:'compare',from:1,slot:0});
  assert.match(await b('diff').innerText(),/1 → 11/);
  assert.equal(await b('diff').locator('input').count(),0);
  await field('compareFrom').selectOption('3');
  await send('compare',{op:'compare',from:3,slot:0});
  await b('diff').locator('input').first().check();
  const partial={slot:0,fields:['ap_channel']};
  await send('preview',{op:'preview',...partial});
  assert.match(await b('review').innerText(),/1 → 11/);
  await send('apply-now',{op:'applySettings',...partial,revision:4000000000,confirmed:true});
  await field('copyTarget').selectOption('3');
  assert(await b('apply-now').isHidden());
  await field('edit_ap_channel').fill('11');
  await send('preview',{op:'preview',slot:3,fields:{ap_channel:11}});
  await field('edit_ap_channel').fill('6');
  assert(await b('apply-now').isHidden());
  await field('edit_ap_channel').fill('11');
  await send('preview',{op:'preview',slot:3,fields:{ap_channel:11}});
  const utc=new Date(Date.now()+3600000).toISOString().slice(0,16);
  assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
  await field('applyAt').fill(utc);
  await send('apply-later',{op:'scheduleSettings',slot:3,fields:{ap_channel:11},
    revision:4000000000,confirmed:true,at:Date.parse(utc+'Z')/1000});
  await b('cancel-edits').waitFor();
  assert(await b('schedule').isDisabled());
  assert.match(await b('edit-due').innerText(),/UTC/);
  assert.match(await b('scheduled-rows').innerText(),/1 → 11/);
  await send('cancel-edits',{op:'cancelSettings'});
  assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
  assert.deepEqual(errors,[]);
  console.log('Settings preview, partial restore and UTC schedule passed',locale,width);
  await page.close();
}
(async()=>{
  const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH||'/usr/bin/chromium'});
  try {await run(browser,'ru-RU',1366);await run(browser,'en-US',320)}
  finally {await browser.close()}
})().catch(err=>{console.error(err);process.exitCode=1});
