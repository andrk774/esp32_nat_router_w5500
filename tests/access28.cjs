// Exercise the actual dashboard with synthetic local responses only.
'use strict';
const {chromium}=require('playwright');
const {fixture}=require('./dashboard.cjs');
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const html=fs.readFileSync(path.join(__dirname,'../components/http_server/pages/router.html'));
const script=fs.readFileSync(path.join(__dirname,'../web/features/access.js'));
async function run(browser,width,locale){
  const page=await browser.newPage({locale,viewport:{width,height:850}});
  page.setDefaultTimeout(5000);
  const errors=[],posts=[];
  const access={tls:true,clock:true,events:[{at:1704067200,event:'login',role:'admin',ip:'192.0.2.4'}]};
  page.on('pageerror',e=>errors.push(e.message));
  page.on('dialog',d=>d.accept());
  await page.route('**/*',route=>{
    const req=route.request();
    switch(new URL(req.url()).pathname){
      case '/router':return route.fulfill({contentType:'text/html',body:html});
      case '/router/status':return route.fulfill({json:fixture()});
      case '/router.webmanifest':return route.fulfill({json:{name:'RouterBox'}});
      case '/router-tools.js':return route.fulfill({contentType:'text/javascript',body:script});
      case '/router/extra':{
        if(req.method()==='GET') return route.fulfill({json:{access}});
        const data=req.postDataJSON();
        posts.push(data);
        if(data.op==='begin') return route.fulfill({json:{ok:true,secret:'TEST-SEED'}});
        if(data.op==='totp') access.totp=true;
        if(data.op==='observer') access.observer=true;
        if(data.op==='token'){
          access.token=true;
          return route.fulfill({json:{ok:true,token:'test-token'}});
        }
        if(data.op==='revoke') access.token=false;
        if(data.op==='tls') return route.fulfill({json:{ok:true,reboot:true,port:443}});
        return route.fulfill({json:{ok:true}});
      }
      default:return route.abort();
    }
  });
  await page.goto('http://router.test/router#tools');
  const panel=page.locator('details[data-module=access]');
  await panel.locator(':scope > summary').click();
  await panel.locator('details').evaluateAll(items=>items.forEach(d=>d.open=true));
  const input=name=>panel.locator('[name='+name+']');
  const button=op=>panel.locator('[data-'+op+']');
  const confirm=async op=>{
    await input('admin').fill('test-only-admin');
    const sent=page.waitForResponse(r=>r.request().method()==='POST');
    await button(op).click();
    await sent;
    assert.equal(await input('admin').inputValue(),'');
  };
  assert.match(await button('log').textContent(),/login/);
  await button('begin').click();
  assert(!posts.length);
  await confirm('begin');
  await button('secret').waitFor();
  assert.equal(await button('secret').textContent(),'TEST-SEED');
  await input('code').fill('012345');
  await confirm('enable');
  assert.equal(posts.at(-1).code,'012345');
  await button('secret').waitFor({state:'hidden'});
  assert.equal(await button('secret').textContent(),'');
  await input('observer').fill('test-only-observer');
  await confirm('set');
  assert.equal(posts.at(-1).password,'test-only-observer');
  await confirm('issue');
  await button('token').waitFor();
  assert.equal(await button('token').textContent(),'test-token');
  await confirm('revoke');
  await button('output').waitFor({state:'hidden'});
  assert(!await page.evaluate(()=>JSON.stringify(localStorage).includes('test-token')));
  assert(!await page.evaluate(()=>document.documentElement.scrollWidth>innerWidth));
  for(const name of ['cert','key'])
    await input(name).setInputFiles({name:name+'.pem',mimeType:'text/plain',buffer:Buffer.from('test-'+name)});
  await confirm('tls');
  await page.waitForFunction(()=>document.querySelector('#connection a').href==='https://router.test/');
  assert.equal(posts.at(-1).key,'test-key');
  assert.deepEqual(posts.map(p=>p.op),['begin','totp','observer','token','revoke','tls']);
  assert(posts.every(p=>p.module==='access' && p.admin==='test-only-admin'));
  assert.deepEqual(errors,[]);
  await page.close();
}
(async()=>{
  const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH});
  try {
    await Promise.all([run(browser,375,'ru-RU'),run(browser,1250,'en-US')]);
    console.log('Access panel tests passed');
  } finally {await browser.close();}
})().catch(error=>{console.error(error);process.exitCode=1;});
