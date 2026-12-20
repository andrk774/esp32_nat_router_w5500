'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const {chromium}=require('playwright');
const {fixture}=require('./dashboard.cjs');

async function check(browser,width){
  const page=await browser.newPage({locale:width===320?'ru-RU':'en-US',viewport:{width,height:830}});
  const s=fixture(),posts=[],errors=[];
  const health={links:[{mode:'eth',idle:22,load:133,jitter:4,kbps:8800,upload:1800,ready:true}],wifiTxQdbm:72};
  s.quality=[{mode:'eth',up:true,samples:10,latency:54,failedChecks:0}];
  s.clients[1].ip=s.clients[0].ip;
  page.setDefaultTimeout(7000);
  page.on('pageerror',e=>errors.push(e.message));
  let allow=false;
  page.on('dialog',d=>allow?d.accept():d.dismiss());
  await page.route('**/*',route=>{
    const req=route.request();
    switch(req.url()){
      case 'http://router.test/router':
        return route.fulfill({contentType:'text/html',path:'components/http_server/pages/router.html'});
      case 'http://router.test/router-tools.js':
        return route.fulfill({contentType:'text/javascript',body:fs.readFileSync('web/features/quality32.js')});
      case 'http://router.test/router/status':return route.fulfill({json:s});
      case 'http://router.test/router.webmanifest':return route.fulfill({json:{}});
      case 'http://router.test/router/sample':
        assert.equal(req.headers()['x-router-measure'],'1');
        if(req.method()==='GET')return route.fulfill({body:Buffer.alloc(131072)});
        assert.equal(req.postDataBuffer().length,65536);
        return route.fulfill({json:{rssi:-50}});
      case 'http://router.test/router/extra':
        if(req.method()==='GET')return route.fulfill({json:{health}});
        posts.push(req.postDataJSON());
        return route.fulfill({json:{ok:true}});
      default:errors.push(req.url());return route.abort();
    }
  });
  const panel=page.locator('[data-module="quality32"]');
  const field=k=>panel.locator('[data-q="'+k+'"]');
  const tick=async()=>{
    await page.waitForFunction(()=>!toolsReading&&!fetching&&!busy);
    await page.evaluate(()=>refresh());
    await page.waitForFunction(()=>!toolsReading&&!fetching&&!busy);
  };
  await page.addInitScript(()=>{
    const slot=Math.floor(Date.now()/900000);
    const samples=[2,3,4,10,11,12,18,19,20].map(n=>({slot:slot-n,mode:'eth',
      delay:20,bytes:n>16?40:8000,failed:n>16?10:0}));
    localStorage.setItem('rb32-quality',JSON.stringify({samples}));
  });
  await page.goto('http://router.test/router#tools');
  await panel.locator('>summary').click();
  assert.match(await field('bloat').innerText(),/\+111/);
  assert.match(await field('conflict').innerText(),/192\.168\.4\.2/);
  assert.equal(await field('ratings').locator('b').count(),3);
  assert.match(await field('best').innerText(),/\d\d:00/);
  assert.equal(await field('plot').locator('[data-best]').count(),1);
  assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth+1));
  await field('collect').check();await tick();
  await field('measure').click();
  await field('results').getByText(/18 dBm/).waitFor();
  health.wifiTxQdbm=40;health.links[0].kbps=-2;
  s.clients[1].ip='';s.quality[0].latency=null;
  await tick();
  assert.doesNotMatch(await field('bloat').innerText(),/111/);
  assert.doesNotMatch(await field('conflict').innerText(),/192\.168/);
  assert.match(await field('ratings').textContent(),/Мало данных|Insufficient data/);
  await field('measure').click();
  await field('results').getByText(/10 dBm/).waitFor();
  const history=await page.evaluate(()=>localStorage.getItem('rb32-quality'));
  assert.equal(JSON.parse(history).trials.length,2);
  assert.equal(JSON.parse(history).samples.length,10);
  assert(!history.includes(s.clients[0].mac)&&!history.includes(s.clients[0].ip));
  await field('down').click();
  assert.equal(posts.length,0);
  allow=true;
  for(const k of ['up','down']){
    await field(k).click();
    await tick();
    assert.deepEqual(posts.at(-1),{op:k==='up'?'upload':'speed',module:'health',slot:0,confirmed:true});
  }
  await field('clear').click();
  assert.equal(await field('results').innerText(),'');
  assert(!(await field('collect').isChecked()));
  assert.deepEqual(errors,[]);
  await page.close();
  console.log('Bufferbloat, suggested download times, quality, IP conflict and TX power passed',width);
}
(async()=>{
  const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH||'/usr/bin/chromium'});
  try{for(const w of [320,1280])await check(browser,w)}finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
