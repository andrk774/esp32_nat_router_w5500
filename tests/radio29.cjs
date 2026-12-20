// Browser-side firmware fixture. All navigation, AT requests and alerts are local mocks.
'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const {chromium}=require('playwright');
const {fixture}=require('./dashboard.cjs');
async function test(){
  const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH||'/usr/bin/chromium'});
  try {
    const page=await browser.newPage({viewport:{width:320,height:700},locale:'ru-RU'});
    const html=fs.readFileSync('components/http_server/pages/router.html');
    const js=['modem','radio'].map(name=>fs.readFileSync('web/features/'+name+'.js','utf8')).join('\n');
    const state={radio:{session:3,dual:true,slot:1,review:37,cardRead:true,matchSlot:2,temperature:47,band:7,ca:[7,3],pick:3},
      modem:{at:true,preset:1,session:3,slots:2,busy:false,mvno:'Tinkoff Mobile',mvnoSource:'sim',apnState:2}};
    const plan={dayDaily:67108864,qualitySamples:3,day:1024,night:1024,rate:6000,dayUsed:1024,nightUsed:0,dayCarry:0,nightCarry:0,
      total:1024,credit:0,cost:12345};
    const report={cycleDays:28,anchor:20240229,daysLeft:16,simWatch:true,budget:12345,important:2,slot:1,start:23,end:7,plans:[plan,plan],synced:true,
      carriers:[{name:'<svg onload=alert(9)>',samples:4,good:3,rsrp:-85,spread:3}],bands:[],
      cells:[{plmn:'25001',id:123456,band:7,hour:15,at:1742724503}],losses:[],credits:[]};
    let accept=false,privateOp;
    const errors=[],posts=[],dialogs=[];
    page.setDefaultTimeout(6000);
    page.on('pageerror',e=>errors.push(e.message));
    page.on('dialog',d=>{dialogs.push(d.message()); return accept?d.accept():d.dismiss();});
    await page.addInitScript(()=>{window.open=(...args)=>window.opened=args;});
    await page.route('**/*',r=>{
      const req=r.request(), path=new URL(req.url()).pathname;
      if(path==='/router') return r.fulfill({contentType:'text/html; charset=utf-8',body:html});
      if(path==='/router-tools.js') return r.fulfill({contentType:'application/javascript',body:js});
      if(path==='/router/status') return r.fulfill({json:fixture()});
      if(path!=='/router/extra') return r.abort();
      if(req.method()==='GET') return r.fulfill({json:state});
      const cmd=req.postDataJSON();
      posts.push(cmd);
      if(cmd.op==='report') return r.fulfill({json:{ok:true,...report}});
      if(cmd.op==='balance'||cmd.op==='package'||cmd.op==='sms'){
        privateOp=cmd.op;
        return r.fulfill({json:{ok:true,ticket:15}});
      }
      if(cmd.op==='result') return r.fulfill({json:{ok:true,success:true,pending:false,
        ...(privateOp==='package'?{localBytes:1342177280,difference:-268435456,planSlot:1,night:false}:{}),
        ...(privateOp==='sms'?{text:'new plan',from:'test',tariffChange:true}:{text:'Data',dataBytes:1073741824})}});
      return r.fulfill({json:{ok:true}});
    });
    await page.goto('http://router.test/router#tools');
    const radio=page.locator('[data-module=radio]');
    const field=id=>radio.locator('[data-radio="'+id+'"]');
    await radio.locator('> summary').click();
    assert.match(await field('live').textContent(),/47.*B7.*B3|B7.*B3.*47/);
    await field('load').click();
    await field('save').waitFor({state:'visible'});
    assert.match(await radio.textContent(),/123[.,]45/);
    assert.match(await field('clock').textContent(),/16/);
    assert.match(await field('usage1').textContent(),/64 МиБ/);
    assert.match(await field('reviewHint').textContent(),/SIM 1/);
    await field('review').click();
    assert.equal(posts.length,1);
    assert.equal(await field('cycleDays').inputValue(),'28');
    assert.equal(await field('anchor').inputValue(),'2024-02-29');
    assert.ok(await field('simWatch').isChecked());
    await field('day1').fill('555');
    await field('match').click();
    assert.equal(await field('day1').inputValue(),'555');
    assert.match(await radio.textContent(),/svg onload/);
    assert.equal(await radio.locator('fieldset svg, svg[onload]').count(),0);
    assert.equal(await page.evaluate(()=>window.opened),undefined);
    await field('map').click();
    assert.equal(await page.evaluate(()=>window.opened),undefined);
    await field('select').click();
    await field('pick').click();
    assert.equal(posts.length,1);
    accept=true;
    await field('match').click();
    assert.equal(await field('day1').inputValue(),'1024');
    assert.equal(posts.length,1);
    await field('map').click();
    const [url,,flags]=await page.evaluate(()=>window.opened);
    assert.match(url,/^https:\/\/www\.cellmapper\.net\/.*250.*482/);
    assert.match(flags,/noreferrer/);
    await field('pick').click();
    await page.waitForSelector('#refresh:enabled');
    assert.deepEqual(posts.at(-1),{op:'pick',module:'radio',band:3,session:3,confirm:true});
    await field('select').click();
    await page.waitForSelector('#refresh:enabled');
    assert.deepEqual(posts.at(-1),{op:'select',module:'radio',slot:2,session:3,confirm:true});
    await field('review').click();
    await page.waitForSelector('#refresh:enabled');
    assert.deepEqual(posts.at(-1),{op:'review',module:'radio',slot:1,review:37,session:3,confirm:true});
    await field('cycleDays').selectOption('0');
    assert.ok(await field('anchor').isDisabled());
    await field('cycleDays').selectOption('30');
    await field('anchor').fill('2026-01-05');
    await field('qualitySim').check();
    assert.equal(await field('budget').inputValue(),'123.45');
    await field('apnMode1').selectOption('1');
    await field('apn1').fill('custom.apn');
    await field('apnMode2').selectOption('2');
    await field('reserve2').fill('17');
    await field('alerts').check();
    await field('phone').fill('+1000');
    await field('save').click();
    assert.ok(!posts.some(p=>p.op==='save'));
    await field('phone').fill('+12345678901');
    await field('autoSim').check();
    await field('save').click();
    await page.waitForSelector('#refresh:enabled');
    assert.equal(posts.at(-1).phone,'+12345678901');
    assert.equal(posts.at(-1).autoSim,true);
    assert.equal(posts.at(-1).plans[1].rate,6000);
    assert.equal(posts.at(-1).budget,12345);
    assert.equal(posts.at(-1).cycleDays,30);
    assert.equal(posts.at(-1).anchor,20260105);
    assert.equal(posts.at(-1).qualitySim,true);
    assert.equal(posts.at(-1).simWatch,true);
    assert.equal(posts.at(-1).plans[0].apn,'custom.apn');
    assert.equal(posts.at(-1).plans[1].apnMode,2);
    assert.equal(posts.at(-1).plans[1].reserve,17);
    assert.equal(posts.at(-1).confirm,true);
    assert.ok(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
    await page.click('[data-module=modem] > summary');
    assert.match(await page.locator('[data-id=mvno]').textContent(),/Tinkoff Mobile.*SIM/);
    assert.match(await page.locator('[data-id=validation]').textContent(),/DNS/);
    await page.click('[data-id=balance]');
    await page.waitForFunction(()=>document.querySelector('[data-id=reply]').textContent.includes('1024'));
    await page.selectOption('[name=dataCode]','13');
    await page.click('[data-id=package]');
    await page.waitForFunction(()=>document.querySelector('[data-id=reply]').textContent.includes('1024'));
    await page.waitForFunction(()=>document.querySelector('[data-id=reply]').textContent.includes('-256'));
    assert.match(await page.locator('[data-id=reply]').textContent(),/SIM 1.*1280/);
    assert.deepEqual(posts.find(p=>p.op==='package'),
      {module:'modem',op:'package',preset:13,session:3,confirm:true});
    await page.click('[data-id=sms]');
    await page.waitForFunction(()=>document.querySelector('[data-id=reply]').textContent.includes('тариф'));
    state.radio={slot:1};
    await page.click('.lang [lang=en]');
    await page.waitForSelector('summary:text("LTE and SIM plans")');
    assert.ok(await field('select').isDisabled());
    assert.ok(await field('pick').isDisabled());
    assert.ok(await field('review').isHidden());
    assert.match(await radio.textContent(),/28 days/);
    assert.deepEqual(errors,[]);
    assert.ok(!dialogs.includes('9'));
    console.log('Bilingual LTE and SIM panel, private parser results and opt-in actions passed');
  } finally { await browser.close(); }
}
test().catch(err=>{ console.error(err); process.exitCode=1; });
