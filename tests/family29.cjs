// Dashboard interactions stay inside the stubbed router origin.
'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const {chromium}=require('playwright');
const {fixture}=require('./dashboard.cjs');
const read=file=>fs.readFileSync(path.join(__dirname,'..',file));
const html=read('components/http_server/pages/router.html');
const script=read('web/features/family.js');
async function test(browser,width){
  const page=await browser.newPage({viewport:{width,height:800},locale:'ru-RU'});
  const router=fixture(),errors=[],posts=[];
  page.setDefaultTimeout(5000);
  page.on('pageerror',e=>errors.push(e.message));
  const profile={id:1,name:'<img src=external>',child:true,minutes:30,daily:1024,days:1,start:1320,end:120,
    from:1380,until:420,up:128,down:1024,categories:3,macs:['02:01:02:03:04:05'],arrivals:true,notify:false};
  const data={family:{enabled:true,profiles:[{...profile,used:29,bonus:0,bytes:2048}],
    vouchers:[{id:4,minutes:15}],signals:[{mac:profile.macs[0],vendor:'local',history:'-60,-64,-61',age:5}]}};
  router.clients[0].name='<a>unsafe</a>';router.clients[0].mac='B8:27:EB:02:03:04';
  await page.route('**/*',route=>{
    const req=route.request(),url=new URL(req.url());
    assert.equal(url.host,'router.test');
    switch(url.pathname){
      case '/router':return route.fulfill({contentType:'text/html',body:html});
      case '/router.webmanifest':return route.fulfill({json:{}});
      case '/router/status':return route.fulfill({json:router});
      case '/router-tools.js':return route.fulfill({contentType:'text/javascript',body:script});
      case '/router/extra':
        if(req.method()==='GET')return route.fulfill({json:data});
        posts.push(req.postDataJSON());
        return route.fulfill({json:{ok:true,code:'23456789ABCDEFGH',id:3}});
      default:errors.push(req.url());return route.abort();
    }
  });
  await page.goto('http://router.test/router');
  await page.waitForSelector('#ratePlot polyline');
  await page.click('nav a[href="#tools"]');
  const family=page.locator('[data-module=family]');
  await family.locator('summary').first().click();
  const el=name=>family.locator('[name="'+name+'"]');
  const send=async(name,body)=>{
    await el(name).click();await page.waitForSelector('#refresh:enabled');
    assert.deepEqual(posts.pop(),{module:'family',...body});
  };
  const openAll=()=>family.locator('details').evaluateAll(nodes=>nodes.forEach(e=>e.open=true));
  const overflow=()=>family.evaluate(box=>[...box.querySelectorAll('*')].filter(e=>e.clientWidth&&
    (e.getBoundingClientRect().right>innerWidth+1||(!['INPUT','TEXTAREA','SELECT'].includes(e.tagName)&&e.scrollWidth>e.clientWidth+1)))
    .map(e=>e.outerHTML.slice(0,80)));
  await openAll();
  assert.equal(await family.locator('img,a').count(),0);
  assert.match(await el('signals').textContent(),/-61/);
  assert.deepEqual(await overflow(),[]);
  await send('bonus',{op:'bonus',id:1});
  await send('save',{op:'save',...profile});
  await el('clients').selectOption(router.clients[0].mac);
  await family.locator('[data-day="2"]').click();
  await send('save',{op:'save',...profile,days:3,macs:[...profile.macs,router.clients[0].mac]});
  await el('macs').fill(profile.macs[0]+'\n'+profile.macs[0]);
  await el('save').click();assert.equal(posts.length,0);
  assert.match(await el('problem').textContent(),/MAC/);
  await el('slot').selectOption('2');
  await el('preset').click();
  assert.equal(await el('minutes').inputValue(),'60');
  assert.equal(await el('child').isChecked(),true);
  await el('duration').fill('30');
  await send('issue',{op:'issue',minutes:30});
  assert.match(await el('code').textContent(),/23456789ABCDEFGH/);
  await el('hide').click();assert.equal(await el('code').textContent(),'');
  await send('revoke4',{op:'revoke',id:4});
  const png=await page.evaluate(()=>{
    const c=document.createElement('canvas');c.width=c.height=4;c.getContext('2d').fillRect(0,0,4,4);
    return c.toDataURL().split(',')[1];
  });
  await el('file').setInputFiles({name:'logo.png',mimeType:'image/png',buffer:Buffer.from(png,'base64')});
  await page.waitForSelector('[name="logo"]:visible');
  await send('portal',{op:'portal',enabled:true,logo:'f'.repeat(400)});
  await page.click('.lang [lang=en]');
  await page.waitForSelector('summary:text("Family and guests")');
  await openAll();
  assert.deepEqual(await overflow(),[]);
  assert.deepEqual(errors,[]);
  await page.close();
  console.log('Family dashboard passed at '+width+'px');
}
(async()=>{
  const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH||'/usr/bin/chromium'});
  try{for(const width of [1366,320])await test(browser,width);}finally{await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1;});
