// Offline browser test. Requests are intercepted before opening the firmware panel.
'use strict';
const {chromium}=require('playwright');
const {fixture}=require('./dashboard.cjs');
const assert=require('node:assert/strict');
const fs=require('node:fs');
const html=fs.readFileSync('components/http_server/pages/router.html');
const script=fs.readFileSync('web/features/radio32.js');
const MiB=1048576;
const plan={day:1024,dayCarry:204*MiB,dayUsed:1024*MiB,dayDaily:10*MiB,
  night:512,nightCarry:0,nightUsed:0,nightDaily:25*MiB};
const report={ok:true,synced:true,start:23,end:7,daysLeft:21,
  plans:[plan,{...plan,dayUsed:1300*MiB,dayDaily:0,night:0}]};

async function run(browser){
  const page=await browser.newPage({viewport:{width:320,height:800},locale:'ru-RU'});
  page.setDefaultTimeout(5000);
  const status=fixture();
  Object.assign(status,{mode:'ppp',uptime:300,history:[{rx:875000,tx:125000,cpu:20,ram:33}]});
  Object.assign(status.traffic,{cycleDays:30,cycleElapsed:10,daily:[{date:20240228,rx:12,tx:34}]});
  const radio={slot:1,dual:true,slotPending:false,session:33,temperature:40,band:3};
  const modem={at:true,session:33,sample:72,rsrp:-104,cellId:42};
  const posts=[],errors=[];
  page.on('pageerror',e=>errors.push(e.message));
  page.on('dialog',d=>d.accept());
  await page.route('**/*',route=>{
    const req=route.request();
    switch(req.url()){
      case 'http://router.test/router':return route.fulfill({contentType:'text/html; charset=utf-8',body:html});
      case 'http://router.test/router-tools.js':return route.fulfill({contentType:'application/javascript',body:script});
      case 'http://router.test/router/status':return route.fulfill({json:status});
      case 'http://router.test/router.webmanifest':return route.fulfill({json:{}});
      case 'http://router.test/router/extra':
        if(req.method()==='GET')return route.fulfill({json:{radio,modem}});
        posts.push(req.postDataJSON());
        return route.fulfill({json:report});
      default:errors.push(req.url());return route.abort();
    }
  });
  const panel=page.locator('[data-module=radio32]');
  const field=id=>panel.locator('[data-sim="'+id+'"]');
  const read=id=>field(id).textContent();
  const tick=async(seconds=60)=>{
    status.uptime+=seconds;
    await page.waitForFunction(()=>!toolsReading&&!fetching);
    await page.evaluate(()=>refresh());
    await page.waitForFunction(()=>!toolsReading&&!fetching);
  };
  const fits=async()=>assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth+1));
  await page.goto('http://router.test/router#tools');
  await panel.locator('>summary').click();
  await field('report').click();
  await field('forecast').getByText(/01\.03\.2024/).waitFor();
  assert.match(await read('forecast'),/нет расхода/i);
  assert.match(await read('forecast'),/исчерпан/i);
  assert.doesNotMatch(await field('forecast').innerText(),/2024Остаток|расходаОстаток/);
  assert.equal(await field('demand').inputValue(),'3');
  report.synced=false;
  await field('report').click();
  await field('forecast').getByText(/часы/i).waitFor();
  assert.doesNotMatch(await read('forecast'),/01\.03\.2024/);
  assert.equal(await field('demand').inputValue(),'');
  report.synced=true;
  plan.dayCarry=4096*MiB;
  report.start=report.end;
  await field('report').click();
  await field('forecast').getByText(/хватит/i).waitFor();
  assert.doesNotMatch(await read('forecast'),/ночь/i);
  delete plan.dayDaily;
  await field('report').click();
  await field('forecast').getByText(/счётчик/i).waitFor();
  // An unmetered night still contributes to projected traffic and plan costs.
  Object.assign(plan,{dayDaily:1024,night:0,nightUsed:512*MiB});
  report.start=23;
  await field('report').click();
  await page.waitForFunction(()=>document.querySelector('[data-sim=demand]').value==='4.5');
  await fits();

  // A cheap base fee need not be the cheapest total. Prices include fractional GiB.
  await field('demand').fill('3.5');
  async function add(name,fee,pack,rate){
    for(const [id,value] of Object.entries({name,fee,pack,rate}))await field(id).fill(String(value));
    await field('add').click();
  }
  await add('<svg onload=alert(1)>',10,1,25);
  await add('Дом',60,5,0);
  assert.match(await read('winner'),/Дом.*60[,.]00/);
  assert.match(await read('plans'),/72[,.]50/);
  assert.equal(await field('plans').locator('svg').count(),0);
  await field('demand').fill('1.5');
  assert.match(await read('winner'),/svg.*22[,.]50/);
  await field('demand').fill('3');
  assert.match(await read('winner'),/svg.*Дом.*60[,.]00/);
  await field('demand').fill('-1');
  assert.doesNotMatch(await read('winner'),/22[,.]50/);
  await fits();

  // Three mobile samples yield (40,8), (45,6), (50,4). Ignore CPU temperature,
  // Ethernet traffic, a pending slot, cached readings and an immediate refresh.
  await field('view').selectOption('history');
  await tick(1);
  status.mode='eth';radio.temperature=90;modem.sample++;await tick();
  status.mode='ppp';radio.slotPending=true;modem.sample++;await tick();
  radio.slotPending=false;status.internet=false;modem.sample++;
  status.history[0].rx=625000;radio.temperature=45;await tick();
  status.internet=true;modem.sample++;status.history[0].rx=375000;radio.temperature=50;await tick();
  assert.match(await read('days'),/28\.02.*67.*2\s*\/\s*3/);
  assert.match(await read('relation'),/r = -1[,.]00/);
  assert.match(await read('temps'),/40.*8[,.]00/);
  await tick();
  assert.match(await read('relation'),/3\s*·\s*r/);
  modem.rsrp=-76;modem.sample++;
  await tick();
  await tick();
  await tick();
  assert.match(await read('days'),/RSRP -97/);
  radio.slot=2;modem.sample++;await tick();
  await field('slot').selectOption('2');
  assert.match(await read('days'),/1\s*\/\s*1/);
  assert.doesNotMatch(await read('relation'),/-1[,.]00/);
  status.internet=false;status.dnsOk=null;await tick();
  assert.match(await read('days'),/50.*1\s*\/\s*2/);
  status.internet=status.dnsOk=true;
  await fits();

  // The AT cache cannot finish a trial. A single exceptional reading cannot
  // outweigh the median from another placement. Keep the cell fixed.
  await field('view').selectOption('antenna');
  async function start(name){
    await field('position').fill(name);
    await field('measure').click();
  }
  async function samples(...values){
    for(const value of values){modem.sample++;modem.rsrp=value;await tick();}
  }
  await start('Окно');
  await tick();
  assert.match(await read('progress'),/0\s*\/\s*3/);
  await samples(-107,-104,-65);
  assert.doesNotMatch(await read('best'),/Окно/);
  await start('Дверь');
  await samples(-99,-96,-98);
  assert.match(await read('best'),/Дверь.*-98/);
  await fits();
  modem.cellId++;await tick();
  assert.doesNotMatch(await read('best'),/Дверь/);
  radio.review=14;await tick();
  assert(await field('measure').isDisabled());

  // Reload in English, verify persisted prices and the 30-day boundary.
  status.traffic.daily=[{date:20240328,rx:0,tx:0}];
  delete radio.review;
  radio.slot=1;
  await page.reload();
  await panel.locator('>summary').click();
  await page.click('.lang [lang=en]');
  await panel.locator('>summary').getByText(/SIM analytics/).waitFor();
  await field('demand').fill('3.5');
  assert.match(await read('winner'),/Дом/);
  await field('report').click();
  await field('forecast').getByText(/Renewal/).waitFor();
  assert.equal(await field('demand').inputValue(),'3.5');
  await field('view').selectOption('history');
  assert.match(await read('days'),/28[./]02/);
  status.traffic.daily[0].date=20240329;
  await tick();
  assert.doesNotMatch(await read('days'),/28[./]02/);
  assert.doesNotMatch(await read('forecast'),/Renewal/);
  await field('clear').click();
  assert.doesNotMatch(await read('days'),/29[./]03/);
  await fits();
  // Invalid saved data and unavailable persistence must not stop the tools page.
  await page.addInitScript(()=>{
    localStorage.setItem('router-radio32-0','{');
    localStorage.setItem('router-radio32-1','{"days":[null],"pairs":[null]}');
    localStorage.setItem('router-radio32-plans','[false, {}]');
    const write=Storage.prototype.setItem;
    Storage.prototype.setItem=function(key,value){
      if(key.startsWith('router-radio32-')) throw new DOMException('Full','QuotaExceededError');
      write.call(this,key,value);
    };
  });
  await page.reload();
  await panel.locator('>summary').click();
  await field('demand').fill('5.5');
  await add('Weekend',20,10,0);
  assert.match(await read('storage'),/unavailable/i);
  assert.match(await read('plans'),/Weekend.*20[,.]00/);
  await fits();
  assert.deepEqual(posts,Array.from({length:6},()=>({module:'radio',op:'report'})));
  assert.deepEqual(errors,[]);
  await page.close();
}
(async()=>{
  const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH||'/usr/bin/chromium'});
  try{await run(browser);console.log('SIM forecast, plan comparison, daily history, heat and antenna series passed');}
  finally{await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1});
