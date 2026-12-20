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
  const data={family:{enabled:true,date:20261228,minute:95,profiles:[{...profile,used:29,bonus:0,bytes:2048,reasons:['minutes']}],
    requests:[{id:'0123456789abcdef',minutes:30,left:500,profile:1}],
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
        if(posts.at(-1).op==='preview')return route.fulfill({json:{ok:true,week:53,holiday:false,reasons:['weekly']}});
        if(posts.at(-1).count===2)return route.fulfill({json:{ok:true,batch:
          '2:23456789ABCDEFGH:fe3bfc16d06ea8bb75a5dba3aec11507faafe0130082ee71c575eaf51e3b42e8b240804513f82a10457dba6dadd2632e84cf041bdfeafa0\n'+
          '3:23456789ABCDEFGJ:feb3fc13d06e96bb7535dbafaec15507faafe01c008befc9ce51599b27e8f12b755c80761ffb49904e10bacab5d353ee8f4104c81fea8b8'}});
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
  assert.match(await el('restrictions').textContent(),/минут/);
  await send('approve1',{op:'answer',id:'0123456789abcdef',approve:true});
  await send('bonus',{op:'bonus',id:1});
  await send('save',{op:'save',...profile});
  await el('clients').selectOption(router.clients[0].mac);
  await family.locator('[data-day="2"]').click();
  await send('save',{op:'save',...profile,days:3,macs:[...profile.macs,router.clients[0].mac]});
  await el('ask').check();
  await el('holiday').check();
  await el('first').fill('2028-02-29');
  await el('last').fill('2028-02-28');
  await el('save').click();assert.equal(posts.length,0);
  await el('last').fill('2028-03-03');
  await el('open').fill('08:15');
  await el('close').fill('21:00');
  await send('save',{op:'save',...profile,days:3,macs:[...profile.macs,router.clients[0].mac],
    ask:true,vacation:{first:20280229,last:20280303,start:495,end:1260}});
  await el('weekly').fill('10081');
  await el('save').click();assert.equal(posts.length,0);
  await el('weekly').fill('300');
  await el('task').fill('Уроки');
  await el('alternate').check();
  await el('evenStart').fill('08:45');
  await el('evenEnd').fill('20:00');
  await family.locator('[data-even="4"]').click();
  await send('save',{op:'save',...profile,days:3,macs:[...profile.macs,router.clients[0].mac],
    weekly:300,task:'Уроки',even:{days:7,start:525,end:1200},
    ask:true,vacation:{first:20280229,last:20280303,start:495,end:1260}});
  assert.equal(await el('previewDate').inputValue(),'2026-12-28');
  await el('previewTime').fill('02:30');
  await send('preview',{op:'preview',id:1,date:20261228,minute:150});
  assert.match(await el('forecast').textContent(),/53/);
  assert.match(await el('forecast').textContent(),/недел/);
  assert.deepEqual(await overflow(),[]);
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
  await el('count').fill('2');
  await el('cap').fill('512');
  await send('issue',{op:'issue',minutes:30,count:2,cap:512});
  assert.match(await el('cards').textContent(),/512/);
  assert.equal(await family.locator('[name=cards] svg').count(),2);
  assert(!await page.evaluate(()=>JSON.stringify(localStorage).includes('23456789ABCDEFGH')));
  if(process.env.QR_PYTHON){
    // Decode the actual SVG rendered on both mobile and desktop. QR vectors
    // originate from the firmware's fixed version 1-M host test.
    for(let i=0;i<2;i++){
      const svg=family.locator('[name=cards] svg').nth(i);
      await svg.evaluate(node=>node.scrollIntoView({block:'center',behavior:'instant'}));
      const png=await svg.screenshot();
      const value=require('node:child_process').execFileSync(process.env.QR_PYTHON,
        ['-c','import sys,io,zxingcpp; from PIL import Image; print(zxingcpp.read_barcode(Image.open(io.BytesIO(sys.stdin.buffer.read())).convert("L")).text)'],
        {input:png,encoding:'utf8'});
      assert.equal(value.trim(),['23456789ABCDEFGH','23456789ABCDEFGJ'][i]);
    }
  }
  await el('print').click();
  const paper=family.frameLocator('iframe');
  assert.equal(await paper.locator('svg').count(),2);
  assert.match(await paper.locator('body').textContent(),/23456789ABCDEFGJ/);
  assert(!/external|unsafe/.test(await paper.locator('body').textContent()));
  assert.deepEqual(await overflow(),[]);
  await el('hide').click();
  assert.equal(await el('cards').textContent(),'');
  assert.equal(await family.locator('iframe').count(),0);
  await send('revoke4',{op:'revoke',id:4});
  const png=await page.evaluate(()=>{
    const c=document.createElement('canvas');c.width=c.height=4;c.getContext('2d').fillRect(0,0,4,4);
    return c.toDataURL().split(',')[1];
  });
  await el('file').setInputFiles({name:'logo.png',mimeType:'image/png',buffer:Buffer.from(png,'base64')});
  await page.waitForSelector('[name="logo"]:visible');
  await send('portal',{op:'portal',enabled:true,logo:'f'.repeat(400)});
  Object.assign(data.family.profiles[0],{weekly:300,weekUsed:128,task:'<img> Read',done:false,canBonus:true,
    even:{days:3,start:525,end:1200}});
  await page.click('.lang [lang=en]');
  await page.waitForSelector('summary:text("Family and guests")');
  await openAll();
  assert.deepEqual(await overflow(),[]);
  assert.equal(await el('weekly').inputValue(),'300');
  assert.equal(await el('evenStart').inputValue(),'08:45');
  assert(await el('alternate').isChecked());
  assert.match(await el('weekUsage').textContent(),/128/);
  assert.equal(await family.locator('img').count(),0);
  page.once('dialog',dialog=>dialog.dismiss());
  await el('approveTask').click();
  assert.equal(posts.length,0);
  page.once('dialog',dialog=>dialog.accept());
  await send('approveTask',{op:'task',id:1,date:20261228,task:'<img> Read',approve:true});
  await el('weekly').fill('0');
  await el('task').fill('');
  await el('alternate').uncheck();
  await send('save',{op:'save',...profile,weekly:0,task:'',even:null});
  assert.deepEqual(errors,[]);
  await page.close();
  console.log('Family dashboard passed at '+width+'px');
}
(async()=>{
  const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH||'/usr/bin/chromium'});
  try{for(const width of [1366,320])await test(browser,width);}finally{await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1;});
