'use strict';
const assert=require('node:assert/strict'),path=require('node:path'),{chromium}=require('playwright');
(async()=>{
 const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH});
 try{
  for(const width of [320,1280]){
   const p=await browser.newPage({viewport:{width,height:900}});
   p.setDefaultTimeout(4000);
   const errors=[],calls=[],work=[];
   p.on('pageerror',err=>errors.push(err.message));p.on('dialog',d=>d.accept());
   await p.route('**/*',r=>{
    const uri=new URL(r.request().url()).pathname;
    if(['/ops.js','/ops.css','/panel.css','/ops.html'].includes(uri)) return r.fulfill({path:path.join(__dirname,uri.slice(1))});
    if(!uri.startsWith('/ops/')) return r.abort();
    assert.equal(r.request().headers().authorization,'Bearer '+'a'.repeat(40));
    if(uri==='/ops/status')return r.fulfill({json:{fleet:true,approval:true,maintenance:true,names:['home','garden'],job:{phase:'idle'}}});
    if(uri.startsWith('/ops/report/'))return r.fulfill({json:{seen:3600,down:120,excluded:30,clients:[],history:[],versions:[],alerts:[],weekdays:[],providers:[{mode:'ETHTEST',seen:3600,down:120,excluded:30,latency:20}]}});
    if(uri==='/ops/maintenance/home'){
     if(r.request().method()==='POST'){
      const change=r.request().postDataJSON();
      assert.equal(change.confirm,true);
      if(change.cancel)work[0].cancelled=123;
      else work.push({id:1,...change});
     }
     return r.fulfill({json:work});
    }
    calls.push(r.request().postDataJSON());
    return r.fulfill({json:{phase:uri==='/ops/stop'?'stopped':'approval'}});
   });
   await p.goto('http://127.0.0.1:8787/ops.html');
   await p.fill('#token','a'.repeat(40));await p.click('#login button');
   await p.getByText('ETHTEST').waitFor();
   await p.fill('#workStart','2030-06-07T01:00');
   await p.fill('#workEnd','2030-06-07T02:00');
   await p.selectOption('#workLink','eth');
   await p.fill('#workNote','Оптика <i>ISP</i>');
   await p.click('#workForm button');
   await p.getByText('Оптика <i>ISP</i>',{exact:false}).waitFor();
   assert.equal(work[0].end-work[0].start,3600);
   assert.equal(work[0].mode,'eth');
   assert(await p.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
   await p.click('#workList button');
   await p.getByText('Отменено',{exact:false}).waitFor();
   await p.check('#targets input[value=home]');await p.fill('#tag','v2.9.1');
   await p.click('#deploy');
   await p.locator('#progress').filter({hasText:'Telegram'}).waitFor();
   assert(await p.locator('#deploy').isDisabled());
   assert.deepEqual(calls,[{routers:['home'],tag:'v2.9.1',confirm:true}]);
   await p.click('#stop');
   await p.locator('#progress').filter({hasText:'Остановлено'}).waitFor();
   assert(await p.locator('#deploy').isEnabled());
   await p.click('#exit');
   assert.equal(await p.locator('#workList').textContent(),'');
   assert.equal(await p.locator('#token').inputValue(),'');
   assert.deepEqual(errors,[]);
   await p.close();
  }
  console.log('Reports and staged deployment UI passed');
 }finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
