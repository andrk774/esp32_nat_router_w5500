// All browser requests are intercepted. No connection to a router or report server.
'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs'),path=require('node:path'),vm=require('node:vm');
const {chromium}=require('playwright');
const {fixture}=require('./dashboard.cjs');
const read=file=>fs.readFileSync(path.join(__dirname,'..',file),'utf8');
const html=read('components/http_server/pages/router.html');
const tools=read('web/features/health.js')+`
  RB.add('quality32','Качество сети','Network quality',(box,{send})=>{
    const read=document.createElement('button');
    read.onclick=()=>send('dns');
    box.append(read);
    return (health,data)=>{read.textContent=health.heapFree+' '+data.other};
  },{},'health');`;
const shots=process.argv[2];
if(shots)fs.mkdirSync(shots,{recursive:true});
async function run(browser,width){
  const p=await browser.newPage({viewport:{width,height:960},locale:'ru-RU',hasTouch:width<500});
  p.setDefaultTimeout(6500);
  const state=Object.assign(fixture(),{noticeBoot:1,version:'3.2.0-rc1'});
  const extra={other:'ok'},errors=[],posts=[],messages=[];
  let deny=false;
  vm.runInNewContext(tools,{RB:{add:(key,ru,en,mount,sample)=>extra[key]=sample}});
  delete extra.quality32;
  p.on('pageerror',e=>errors.push(e.message));
  p.on('dialog',d=>{
    messages.push(d.message());
    return /Сохранить настройки\?|Save settings\?/.test(d.message())?d.dismiss():d.accept();
  });
  await p.route('**/*',r=>{
    const q=r.request(),url=new URL(q.url());
    if(url.hostname==='router.test')switch(url.pathname){
      case '/router':return r.fulfill({contentType:'text/html',body:html});
      case '/router.webmanifest':return r.fulfill({json:{}});
      case '/router-tools.js':return r.fulfill({contentType:'text/javascript',body:tools});
      case '/router/status':return r.fulfill(deny?{status:401}:{json:state});
      case '/router/extra':
        if(q.method()==='GET')return r.fulfill({json:extra});
        posts.push(q.postDataJSON());
        return r.fulfill({json:{ok:true}});
    }
    errors.push(q.method()+' '+q.url());
    return r.abort();
  });
  const $=sel=>p.locator(sel);
  const refresh=async()=>{await p.evaluate(()=>refresh());await p.waitForFunction(()=>!fetching&&!toolsReading)};
  const layout=async()=>{
    const bad=await p.evaluate(()=>[document.documentElement,...document.querySelectorAll('dialog[open],#networkView,#mapInfo,#playback,#impact,[data-guard],#results,#shortcuts')]
      .filter(el=>el.clientWidth&&el.scrollWidth>el.clientWidth+1).map(el=>el.id||el.tagName));
    assert.deepEqual(bad,[]);
  };
  const capture=async(id,name)=>{
    await layout();
    if(shots){
      await p.evaluate(()=>document.activeElement?.blur());
      await $(id).screenshot({path:path.join(shots,name+'-'+width+'.png'),animations:'disabled',
        style:'nav{visibility:hidden}'});
    }
  };
  await p.goto('http://router.test/router');
  await $('#flowList button').first().waitFor();
  assert.equal(await $('#flowLinks button').count(),2);
  await $('[data-link=ppp]').click();
  assert.match(await $('#mapDetail').innerText(),/92 мс/);
  await $('.deviceFlow').nth(1).click();
  await $('#mapAction').click();
  assert.equal(await $('[name=down]').inputValue(),'2100');
  await $('[name=blocked]').check();
  assert.match(await $('#policyImpact').innerText(),/заблокирован/);
  await p.keyboard.press('Escape');
  state.uptime+=5;
  state.clients.forEach((c,i)=>{c.rx+=200000*(i+1);c.tx+=20000*(i+1)});
  await refresh();
  await capture('#networkView','map');
  state.mode='ppp';
  state.clients.splice(1,1);
  state.clients[0].name='<img src=malformed>';
  state.uptime+=5;
  state.quality[1].latency=218;
  await refresh();
  assert.equal(await $('.deviceFlow').count(),3);
  assert.equal(await $('.deviceFlow img').count(),0);
  await $('#mapTime').selectOption('0');
  assert.equal(await $('.deviceFlow').count(),4);
  assert.equal(await $('#mapTime').inputValue(),'0');
  assert(await $('#mapAction').isHidden());
  assert.equal(await $('#flowWan').innerText(),'Ethernet');
  await $('[data-link=ppp]').click();
  assert.match(await $('#mapDetail').innerText(),/92 мс/);
  await refresh();
  assert.equal(await $('#mapTime').inputValue(),'0');
  assert.match(await $('#mapDetail').innerText(),/92 мс/);
  await $('#mapCursor').press('ArrowRight');
  assert.equal(await $('#mapTime').inputValue(),'1');
  await $('#mapPlay').click();
  await p.waitForFunction(()=>+document.querySelector('#mapTime').value>=2);
  await $('#mapLive').click();
  assert.equal(await $('#flowWan').innerText(),'USB · PPP');
  assert.match(await $('#mapDetail').innerText(),/218 мс/);
  assert.equal(posts.length,0);
  // Feed 123 successful samples, avoiding network traffic and waits for the poll interval.
  await p.evaluate(()=>{
    for(let i=0;i<123;i++){
      state.uptime+=5;
      lastUpdate=new Date(lastUpdate.getTime()+5000);
      board.update();
    }
  });
  assert.equal(await $('#mapTime option').count(),120);
  await $('#mapClear').click();
  assert.equal(await $('#mapTime option').count(),1);
  assert(await $('#mapPlay').isDisabled());
  await refresh();
  assert.equal(await $('#mapTime option').count(),1); // simulated uptime dropped
  await refresh();
  await $('#mapTime').selectOption('0');
  state.noticeBoot++;
  state.clients=[];
  await refresh();
  assert.equal(await $('#mapTime option').count(),1);
  assert(await $('#mapEmpty').isVisible());
  assert(!await p.evaluate(()=>/MacBook|malformed|00:12:34|192\.168\.4/.test(JSON.stringify(localStorage))));
  await $('#favourites').click();
  await $('[data-pin=topology]').click();
  await $('[data-pin=wan]').click();
  await $('#onlyPinned').click();
  await $('#results [data-move="-1"]:enabled').click();
  assert.equal(await $('#shortcuts [data-open]').first().getAttribute('data-open'),'wan');
  await capture('#finder','favourites');
  await p.keyboard.press('Escape');
  await $('#beginner').click();
  assert(await $('[data-page=network]').isHidden());
  assert(await $('#playback').isHidden());
  assert(await $('#mapAction').isHidden());
  await p.reload();
  await $('#mapEmpty').waitFor();
  assert.equal(await $('#beginner').getAttribute('aria-pressed'),'true');
  assert(await $('#shortcuts').isHidden());
  await $('#advanced').click();
  assert.deepEqual(await $('#shortcuts [data-open]').evaluateAll(els=>els.map(el=>el.dataset.open)),['wan','topology']);
  await $('#favourites').click();
  await $('[data-pin=topology]').click();
  assert.equal(await $('#results [data-open]').count(),1);
  await $('#results [data-open=wan]').click();
  await $('#primary').selectOption('wifi');
  await $('[name=wifiSsid]').fill('Hidden company name');
  await $('[name=wifiPassword]').fill('PrivateCredentials123');
  await $('[name=rebootTime]').fill('04:30');
  await $('[name=mobileLimit]').fill('2048');
  await $('[name=adblock]').uncheck();
  await $('[name=guest]').check();
  assert(await $('#impactConflict').isVisible());
  await $('[name=guest]').uncheck();
  const impact=await $('#impact').innerText();
  assert.match(impact,/Ethernet → Wi-Fi/);
  assert.match(impact,/04:30/);
  assert.match(impact,/2048/);
  assert.match(impact,/Фильтр/);
  assert.doesNotMatch(impact,/Hidden company name|PrivateCredentials123/);
  await capture('#impact','preview');
  await $('#save').click();
  assert.match(messages.at(-1),/04:30/);
  assert.doesNotMatch(messages.at(-1),/PrivateCredentials123/);
  assert.equal(posts.length,0);
  await $('.lang [lang=en]').click();
  assert.match(await $('#impact').innerText(),/Daily restart/);
  await $('#undo').click();
  assert(await $('#impact').isHidden());
  await $('nav [href="#tools"]').click();
  await $('[data-module=quality32]>summary').click();
  const alias=$('[data-module=quality32] fieldset button');
  assert.equal(await alias.innerText(),extra.health.heapFree+' ok');
  await alias.click();
  await p.waitForFunction(()=>!busy);
  assert.deepEqual(posts.at(-1),{module:'health',op:'dns'});
  await $('[data-module=health]>summary').click();
  assert.match(await $('[data-growth]').innerText(),/httpd/);
  extra.health.guard.tracking=false;
  extra.health.guard.powerAvailable=false;
  extra.health.guard.eta=-1;
  await refresh();
  assert.match(await $('[data-growth]').innerText(),/router-diag/);
  assert(await $('[data-auto-power]').isDisabled());
  await layout();
  await $('[data-report-host]').fill('https://logs.example.org');
  await $('[data-save-guard]').click();
  assert.equal(posts.length,1);
  const token='x'.repeat(32);
  await $('[data-report-host]').fill('logs.example.org');
  await $('[data-save-guard]').click();
  assert.equal(posts.length,1);
  await $('[data-report-token]').fill(token);
  await $('[data-save-guard]').click();
  await p.waitForFunction(()=>!busy);
  assert.deepEqual(posts.at(-1),{module:'health',op:'guard',autoPower:false,confirmed:true,reportHost:'logs.example.org',reportToken:token});
  assert.equal(await $('[data-report-token]').inputValue(),'');
  assert(!messages.join(' ').includes(token));
  extra.health.guard.reportHost='logs.example.org';
  extra.health.guard.powerAvailable=true;
  await refresh();
  await $('[data-auto-power]').check();
  await $('[data-save-guard]').click();
  await p.waitForFunction(()=>!busy);
  assert.deepEqual(posts.at(-1),{module:'health',op:'guard',autoPower:true,confirmed:true,reportHost:'logs.example.org'});
  delete extra.health.guard;
  await refresh();
  assert(await $('[data-guard]').isHidden());
  deny=true;
  await refresh();
  assert.equal(await $('#mapTime option').count(),0);
  assert.deepEqual(errors,[]);
  await p.close();
  console.log('Interactive network map, replay, favourites, modes, previews and health controls passed at',width);
}
(async()=>{
  const b=await chromium.launch({executablePath:process.env.CHROMIUM_PATH||'/usr/bin/chromium'});
  try{for(const w of [1366,320,880])await run(b,w)}finally{await b.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
