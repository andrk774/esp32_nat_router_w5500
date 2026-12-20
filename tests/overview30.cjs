// No external services. All measurements are simulated same-origin requests.
'use strict';
const {chromium}=require('playwright');
const {fixture}=require('./dashboard.cjs');
const assert=require('node:assert/strict');
const html=require('node:fs').readFileSync(__dirname+'/../components/http_server/pages/router.html');
async function check(browser,width) {
  const page=await browser.newPage({viewport:{width,height:820},locale:width<500?'ru-RU':'en-US'});
  page.setDefaultTimeout(4500);
  const s=Object.assign(fixture(),{noticeBoot:1,notices:[{age:32,text:'<b>alarm</b>'}],
    lightMode:true,flashOps:{writes:27,bytes:17512,erases:3,erased:12288}});
  let rssi=-49,bad=false;
  const errors=[],calls=[];
  page.on('pageerror',e=>errors.push(e.message));
  page.on('dialog',d=>d.accept());
  await page.route('**/*',r=>{
    const q=r.request(),url=new URL(q.url());
    if(url.hostname==='router.test') switch(url.pathname) {
      case '/router':return r.fulfill({contentType:'text/html',body:html});
      case '/router/status':return r.fulfill({json:s});
      case '/router.webmanifest':return r.fulfill({json:{}});
      case '/router/app.svg':return r.fulfill({contentType:'image/svg+xml',body:'<svg xmlns="http://www.w3.org/2000/svg"/>'});
      case '/router/sample':
        calls.push(q.method());
        assert.equal(q.headers()['x-router-measure'],'1');
        if(q.method()==='POST'){
          assert.equal(q.postDataBuffer().length,65536);
          return r.fulfill({json:{rssi}});
        }
        return r.fulfill({body:Buffer.alloc(bad?5:131072)});
    }
    errors.push(q.url());return r.abort();
  });
  const $=v=>page.locator(v);
  const layout=async()=>assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
  await page.goto('http://router.test/router');
  await page.waitForSelector('#ratePlot polyline');
  await page.waitForSelector('#ramAlert');
  await layout();
  assert((await $('#flashOps').innerText()).includes('27'));
  await $('#appPair').click();
  await page.waitForSelector('#pairCode img');
  await page.keyboard.press('Escape');
  await page.click('[data-lens="coverage"]');
  assert(await $('#measureLan').isDisabled());
  s.lightMode=false;
  await $('#refresh').click();
  await page.waitForSelector('#measureLan:enabled');
  await page.click('[data-spot="7"]');
  await $('#measureLan').click();
  await page.waitForSelector('[data-spot="7"][data-level="good"]');
  rssi=-83;
  await page.click('[data-spot="15"]');
  await $('#measureLan').click();
  await page.waitForSelector('[data-spot="15"][data-level="low"]');
  assert.match(await $('#advice').innerText(),/D3/);
  assert.deepEqual(calls,['POST','GET','POST','GET']);
  bad=true;
  await page.click('[data-spot="18"]');
  await $('#measureLan').click();
  await page.waitForSelector('#measureResult.error');
  assert.equal(await $('[data-spot="18"]').getAttribute('data-level'),null);
  await layout();
  await page.click('[data-lens="events"]');
  assert((await $('#eventList').innerText()).includes('<b>alarm</b>'));
  assert.equal(await $('#eventList b').count(),0);
  await $('#eventKind').selectOption('network');
  assert(!(await $('#eventList').innerText()).includes('alarm'));
  await page.click('[data-lens="flow"]');
  assert.equal(await $('#flowList .deviceFlow').count(),4);
  await $('#widgets summary').click();
  await $('#autoTheme').check();
  await page.locator('#arrange li').first().locator('button').last().click();
  if(width>800) await page.dragAndDrop('#arrange li:nth-child(3)','#arrange li:nth-child(4)');
  await page.reload();
  await page.waitForSelector('#ratePlot polyline');
  assert(await $('#autoTheme').isChecked());
  assert.equal(await $('#arrange li').first().getAttribute('data-key'),'resources');
  if(width>800)assert.equal(await $('#arrange li:nth-child(4)').getAttribute('data-key'),'networkView');
  assert.equal(await $('[data-spot="7"]').getAttribute('data-level'),'good');
  await $('#wall').click();
  await page.waitForSelector('#leaveWall');
  assert(!await $('nav').isVisible());
  await layout();
  await $('#leaveWall').click();
  await page.waitForSelector('nav');
  await page.click('[data-lens="coverage"]');
  await $('#clearSpots').click();
  assert.equal(await $('[data-spot][data-level]').count(),0);
  await layout();
  assert.deepEqual(errors,[]);
  await page.close();
  console.log('Network flow, coverage, local speeds, events, wallboard, persisted order and theme passed',width);
}
(async()=>{const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH||'/usr/bin/chromium'});
  try {for(const width of [1366,320])await check(browser,width)}
  finally {await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
