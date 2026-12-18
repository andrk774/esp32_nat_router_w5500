// Exercise the real panel in Chromium with no USB, network or speaker output.
'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const { chromium } = require('playwright');
const { fixture } = require('./dashboard.cjs');
const html = fs.readFileSync('components/http_server/pages/router.html');
const js = fs.readFileSync('web/features/modem.js');
const radio = {
    at:true, ec25:true, carrier:'25001', suggested:'internet.mts.ru', registration:1,
    rsrp:-114, pci:0, earfcn:700, cellId:456789, diagnosis:'dns', session:12, sample:1,
    preset:1, busy:false, autoApn:false, homeOnly:false,
};

async function main() {
    const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH || '/usr/bin/chromium'});
    try {
        const page=await browser.newPage({viewport:{width:320,height:760},locale:'ru-RU'});
        page.setDefaultTimeout(5000);
        const errors=[], posts=[], confirmations=[];
        let accept=false;
        page.on('dialog',d=>{ confirmations.push(d.message()); return accept?d.accept():d.dismiss(); });
        page.on('pageerror',e=>errors.push(e.message));
        await page.addInitScript(()=>{
            window.pitches=[];
            const Original=AudioContext;
            // Keep Web Audio timing and oscillator behavior, route into a silent gain.
            window.AudioContext=class extends Original {
                createOscillator() {
                    const o=super.createOscillator();
                    const start=o.start.bind(o);
                    o.start=(...args)=>{window.pitches.push(o.frequency.value); start(...args);};
                    return o;
                }
                get destination(){return this.createMediaStreamDestination();}
            };
        });
        await page.route('**/*',r=>{
            const url=new URL(r.request().url());
            if(url.pathname==='/router') return r.fulfill({contentType:'text/html; charset=utf-8',body:html});
            if(url.pathname==='/router/status') return r.fulfill({json:fixture()});
            if(url.pathname==='/router-tools.js') return r.fulfill({contentType:'application/javascript',body:js});
            if(url.pathname==='/router/extra'){
                if(r.request().method()==='GET') return r.fulfill({json:{modem:radio}});
                const req=r.request().postDataJSON();
                posts.push(req);
                if(req.op==="align" && req.enabled) ++radio.sample;
                return r.fulfill({json:req.op==='send'?{ok:true,ticket:14}:
                    req.op==='result'?{ok:true,success:true,pending:false}:{ok:true}});
            }
            return r.abort();
        });
        await page.goto('http://router.test/router#tools');
        await page.click('[data-module=modem] > summary');
        assert.equal(await page.inputValue('[name=carrier]'),'internet.mts.ru');
        assert.match(await page.textContent('[data-id=network]'),/МТС.*25001/);
        assert.match(await page.textContent('[data-id=cell]'),/456789.*PCI 0.*EARFCN 700/);
        assert.match(await page.textContent('[data-id=diagnosis]'),/DNS/);
        assert.ok(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
        await page.selectOption('[name=carrier]','internet');
        await page.click('[data-id=align]');
        await page.waitForFunction(()=>window.pitches.length>0);
        const first=await page.evaluate(()=>window.pitches[0]);
        radio.rsrp=-80; radio.sample=3;
        await page.waitForFunction(pitch=>window.pitches.at(-1)>pitch,first);
        await page.click('[data-id=align]');
        await page.waitForSelector('#refresh:enabled');
        assert.deepEqual(posts.filter(p=>p.op==='align').map(p=>p.enabled),[true,false]);
        assert.equal(await page.inputValue('[name=carrier]'),'internet');
        await page.fill('[name=smsPhone]','+12345678901');
        await page.fill('[name=smsText]','Привет 🚀');
        await page.click('[data-id=send]');
        assert.equal(confirmations.length,0);
        await page.fill('[name=smsText]','Привет');
        await page.click('[data-id=send]');
        assert.match(confirmations.at(-1),/12345678901/);
        assert.ok(!posts.some(p=>p.op==='send'));
        accept=true;
        await page.click('[data-id=send]');
        await page.waitForSelector('[data-id=clear]');
        assert.deepEqual(posts.filter(p=>p.op==='send'),[
            {module:'modem',op:'send',phone:'+12345678901',text:'Привет',session:12,confirm:true}
        ]);
        assert.equal(await page.inputValue('[name=smsText]'),'');
        assert.equal(await page.inputValue('[name=smsPhone]'),'');
        assert.match(await page.textContent('[data-id=reply]'),/SMS/);
        await page.check('[name=homeOnly]');
        await page.check('[name=autoApn]');
        await page.click('[data-id=policy]');
        await page.waitForSelector('#refresh:enabled');
        assert.deepEqual(posts.at(-1),{module:'modem',op:'policy',homeOnly:true,autoApn:true});
        radio.at=false; radio.roamingBlocked=true; radio.diagnosis='unverified';
        await page.click('.lang [lang=en]');
        await page.waitForSelector('summary:text("USB modem and SIM")');
        assert.match(await page.textContent('[data-id=diagnosis]'),/block/i);
        assert.doesNotMatch(await page.textContent('[data-id=network]'),/Home network/);
        assert.ok(await page.isDisabled('[data-id=send]'));
        assert.ok(await page.isDisabled('[data-id=align]'));
        assert.ok(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
        assert.deepEqual(errors,[]);
        console.log('Modem 2.8 panel, antenna audio, SMS confirmation and roaming policy passed');
    } finally { await browser.close(); }
}
main().catch(e=>{console.error(e);process.exitCode=1;});
