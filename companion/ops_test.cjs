'use strict';
const assert=require('node:assert/strict'),path=require('node:path'),{chromium}=require('playwright');
(async()=>{
 const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH});
 try{
  for(const width of [320,1280]){
   const p=await browser.newPage({viewport:{width,height:900}});
   p.setDefaultTimeout(4000);
   const errors=[],calls=[];
   p.on('pageerror',err=>errors.push(err.message));p.on('dialog',d=>d.accept());
   await p.route('**/*',r=>{
    const uri=new URL(r.request().url()).pathname;
    if(['/ops.js','/ops.css','/panel.css','/ops.html'].includes(uri)) return r.fulfill({path:path.join(__dirname,uri.slice(1))});
    if(!uri.startsWith('/ops/')) return r.abort();
    assert.equal(r.request().headers().authorization,'Bearer '+'a'.repeat(40));
    if(uri==='/ops/status')return r.fulfill({json:{fleet:true,names:['home','garden'],job:{phase:'idle'}}});
    if(uri.startsWith('/ops/report/'))return r.fulfill({json:{seen:3600,down:120,clients:[],history:[],versions:[],alerts:[],weekdays:[],providers:[{mode:'ETHTEST',seen:3600,down:120,latency:20}]}});
    calls.push(r.request().postDataJSON());return r.fulfill({json:{phase:'ready'}});
   });
   await p.goto('http://127.0.0.1:8787/ops.html');
   await p.fill('#token','a'.repeat(40));await p.click('#login button');
   await p.getByText('ETHTEST').waitFor();
   assert(await p.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
   await p.check('#targets input[value=home]');await p.fill('#tag','v2.9.1');
   await p.click('#deploy');
   assert.deepEqual(calls,[{routers:['home'],tag:'v2.9.1',confirm:true}]);
   await p.click('#exit');
   assert.equal(await p.locator('#token').inputValue(),'');
   assert.deepEqual(errors,[]);
   await p.close();
  }
  console.log('Reports and staged deployment UI passed');
 }finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
