// No remote services or hardware. All browser requests are mocked in process.
'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const {chromium}=require('playwright');
const {fixture}=require('./dashboard.cjs');
const html=fs.readFileSync(path.join(__dirname,'../components/http_server/pages/router.html'));
const script=fs.readFileSync(path.join(__dirname,'../web/features/rules.js'));

async function check(browser,width){
  const page=await browser.newPage({viewport:{width,height:840},locale:'ru-RU'});
  const router=fixture(),posts=[],errors=[];
  router.clients[0].name='<img src=x>';
  const data={rules:{days:31,start:1380,end:420,guestDown:1024,guestUp:512,macs:[],hosts:['printer 42'],fallback:1,block:false}};
  page.setDefaultTimeout(5000);
  page.on('pageerror',e=>errors.push(e.message));
  await page.route('**/*',route=>{
    const req=route.request(),url=new URL(req.url());
    if(url.host!=='router.test')throw Error(req.url());
    switch(url.pathname){
      case '/router':return route.fulfill({contentType:'text/html',body:html});
      case '/router.webmanifest':return route.fulfill({json:{}});
      case '/router/status':return route.fulfill({json:router});
      case '/router-tools.js':return route.fulfill({contentType:'text/javascript',body:script});
      case '/router/extra':{
        if(req.method()==='GET')return route.fulfill({json:data});
        const p=req.postDataJSON();
        if(['pause','resume'].includes(p.op))data.rules.block=p.op==='pause';
        posts.push(p);
        return route.fulfill({json:{ok:true}});
      }
      default:errors.push(req.url());return route.abort();
    }
  });
  await page.goto('http://router.test/router');
  await page.waitForSelector('#ratePlot polyline');
  await page.click('nav a[href="#tools"]');
  const rules=page.locator('[data-module=rules]');
  await rules.locator('summary').click();
  const el=name=>rules.locator('[name='+name+']');
  const send=async(name,expected)=>{
    await el(name).click();
    await page.waitForSelector('#refresh:enabled');
    assert.deepEqual(posts.pop(),{module:'rules',...expected});
  };
  assert.equal(await rules.locator('img').count(),0);
  assert.match(await el('example').textContent(),/192\.168\.4\.42/);
  await send('pause',{op:'pause'});
  await send('pause',{op:'resume'});
  await el('password').fill('short');
  await el('activate').click();
  assert.equal(posts.length,0);
  await el('password').fill('Temporary01');
  await send('activate',{op:'temporary',minutes:60,password:'Temporary01'});
  assert.equal(await el('password').inputValue(),'');
  await el('backupOnly').check();
  await el('save').click();
  assert.equal(posts.length,0);
  assert.match(await el('problem').textContent(),/MAC/);
  await el('clients').selectOption(router.clients[0].mac);
  await el('calls').click();
  await el('games').click();
  await el('background').fill('1024');
  await el('autoChannel').check();
  await rules.locator('[data-day="32"]').click();
  await send('save',{op:'save',backupOnly:true,macs:[router.clients[0].mac],hosts:['printer 42'],
    ports:['UDP 3478-3481','UDP 27015-27030'],background:1024,autoChannel:true,
    start:1380,end:420,days:63,fallback:1,guestDown:1024,guestUp:512});
  const overflow=()=>rules.evaluate(box=>[...box.querySelectorAll('*')].filter(e=>e.clientWidth>0&&
    (e.getBoundingClientRect().right>innerWidth+1||(!['INPUT','TEXTAREA'].includes(e.tagName)&&e.scrollWidth>e.clientWidth+1)))
    .map(e=>e.outerHTML.slice(0,60)));
  assert.deepEqual(await overflow(),[]);
  await page.click('.lang [lang=en]');
  await page.waitForSelector('summary:text("Internet access and Wi-Fi")');
  assert.deepEqual(await overflow(),[]);
  assert.deepEqual(errors,[]);
  await page.close();
  console.log('Rules UI passed at '+width+'px');
}
(async()=>{
  const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH||'/usr/bin/chromium'});
  try{for(const w of [1366,320])await check(browser,w);}finally{await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1;});
