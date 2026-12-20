// Browser-only simulation. All changes disappear on reload. This script is
// inserted in the static website only, never in the firmware.
window.ROUTERBOX_DEMO = true;
(() => {
  'use strict';
  const version = '__VERSION__';
  const now = Math.floor(Date.now()/1000);
  const settings = {
    mode:'eth',backup:'ppp',watchdog:true,smart:true,apn:'internet',
    wifiSsid:'Office',wifiOpen:false,guest:false,guestSsid:'Guest Wi-Fi',guestMinutes:60,
    adblock:true,domains:'ads.example.org',tz:'MSK-3',mobileLimit:5120,rebootTime:'',
    telegramEnabled:false,telegramConfigured:false,
  };
  const clients = ['MacBook Air','Android TV','Pixel 9','ESP32'].map((name,i) => ({
    name, mac:'02:12:34:56:78:9'+i, ip:'192.168.4.'+(2+i),
    rx:Math.round(953427564/(1+i)), tx:Math.round(72851206/(1+i)),
  }));
  function point(i) {
    const load = 1.2 + .57*Math.sin(i*.37) + .26*Math.cos(i*.91) + .38*Math.sin(i*.16)**12;
    return {cpu:Math.round(16+load*12+4*Math.sin(i)),ram:Math.round(45+8*load),
      rx:Math.round(load*398000),tx:Math.round(load*64100+182000*Math.cos(i*.22)**10)};
  }
  function sampleTraffic() {
    const daily = Array.from({length:31},(_,i)=>{
      const d = new Date();
      d.setDate(d.getDate()-30+i);
      return {date:d.getFullYear()*10000+(d.getMonth()+1)*100+d.getDate(),
        rx:Math.round(1721000000*(1+.62*Math.sin(i*.75))),tx:Math.round(478000000*(1+.8*Math.cos(i*2)))};
    });
    const total = n => daily.slice(-n).reduce((v,x)=>({rx:v.rx+x.rx,tx:v.tx+x.tx}),{rx:0,tx:0});
    const d = new Date();
    return {day:total(1),week:total(d.getDay()||7),month:total(d.getDate()),daily,
      billingDay:1,cycleDays:new Date(d.getFullYear(),d.getMonth()+1,0).getDate(),cycleElapsed:d.getDate(),
      cycleMobile:Math.min(3160000000,Math.round(total(d.getDate()).rx*.65)),
      mobileBytes:Math.min(3160000000,Math.round(total(d.getDate()).rx*.65)),mobileWarning:false};
  }
  const state = {
    flashOps:{writes:458,bytes:731520,erases:52,erased:212992},
    demo:true, adminSet:false, wizard:false, version, settings, clients,
    ssid:'RouterBox Home',apIp:'192.168.4.1',ip:'192.168.1.42',gateway:'192.168.1.1',dns:'1.1.1.1',
    connected:true, gatewayOk:true, dnsOk:true, internet:true, clock:true,
    operator:'Demo Mobile',rssi:-67,network:'LTE',ota:'confirmed',blockedDns:874,
    temperatures:Array.from({length:60},(_,i)=>Math.round((44+i/14+Math.cos(i/3))*10)/10),
    devices:[{mac:clients[3].mac,name:'ESP32',icon:8}],noticeBoot:23,
    notices:[{id:1,text:'Связь восстановлена',age:180}],
    temperature:47.6,telegramState:'disabled',
    policies:[{mac:clients[1].mac,down:12000,up:2000,daily:2400,monthly:0,
      days:127,start:420,end:1380,blocked:false,dayBytes:435291357,monthBytes:1221975636}],
    trial:{pending:false,remaining:0,reverted:false},
    update:{busy:false,error:false,available:false,version:'',url:''},
    outages:[{start:now-485,seconds:0,reason:'switch',active:false},
      {start:now-524,seconds:39,reason:'internet',active:false}],
    traffic:sampleTraffic(),wifiScan:{busy:false,error:false,channel:0,networks:[]},
  };
  let homeSsid = state.ssid;
  function status() {
    state.ssid = settings.guest ? settings.guestSsid : homeSsid;
    const elapsed = Math.floor(Date.now()/1000)-now;
    clients.forEach((c,i)=>{
      c.rx=Math.round((953427564+elapsed*170000)/(1+i));
      c.tx=Math.round((72851206+elapsed*30000)/(1+i));
    });
    state.history = Array.from({length:60},(_,i)=>point(i+Math.floor(elapsed/5)));
    const last = state.history.at(-1);
    Object.assign(state,{uptime:194213+elapsed,rx:3267548433+elapsed*382555,tx:375467345+elapsed*73992,
      ram:last.ram,cpu:last.cpu,free:Math.round(8000000*(1-last.ram/100)),mode:settings.mode});
    const modes = [settings.mode,settings.backup].filter(x=>x && x!=='off');
    state.quality = modes.map(mode=>({mode,latency:mode==='eth'?17:74,loss:mode==='eth'?0:8,failedChecks:0,
      stability:mode==='eth'?100:98,samples:12,up:true}));
    state.traffic.mobileWarning = settings.mobileLimit>0 && state.traffic.mobileBytes>=settings.mobileLimit*1048576*.8;
    return state;
  }
  function simulate(body) {
    switch(body.action) {
      case 'policy': {
        const prev = state.policies.find(item=>item.mac===body.mac);
        if (body.remove) state.policies=state.policies.filter(item=>item.mac!==body.mac);
        else if (prev) Object.assign(prev,body);
        else state.policies.push({dayBytes:0,monthBytes:0,...body});
        break;
      }
      case 'wizard':
      case 'save':
        for (const field of Object.keys(settings)) {
          if (!field.startsWith('telegram') && field in body) settings[field]=body[field];
        }
        if (body.action==='wizard') homeSsid=body.apSsid;
        break;
      case 'scan':
        state.wifiScan.busy=true;
        setTimeout(()=>{state.wifiScan={busy:false,error:false,channel:11,networks:[
          {ssid:'Office',channel:1,rssi:-47},{ssid:'Studio',channel:6,rssi:-59},
          {ssid:'Home',channel:3,rssi:-69},{ssid:'Garden',channel:11,rssi:-82},
        ]};},1250);
        break;
      case 'updates':
        state.update.busy=true;
        setTimeout(()=>{Object.assign(state.update,{busy:false,version});},1100);
        break;
      case 'restartModem':
        state.network='';state.rssi=null;
        setTimeout(()=>{state.network='LTE';state.rssi=-67;},6500);
        break;
      case 'diagnose':
        state.gatewayOk=state.dnsOk=state.internet=null;
        setTimeout(()=>{state.gatewayOk=state.dnsOk=state.internet=true;},2000);
        break;
      default: return false;
    }
    return true;
  }
  // No calls to an actual router, Telegram or GitHub API, even on a shared LAN.
  window.fetch = async (url,opts={})=>{
    if (url==='/router/status' && !opts.body) return Response.json(status());
    if (url==='/router/action' && opts.method==='POST') {
      const body=JSON.parse(opts.body);
      if (Object.keys(body).some(k=>/password|telegramToken|telegramChat/i.test(k))) return Response.json({error:true},{status:400});
      if (simulate(body)) return Response.json({ok:true});
    }
    return Response.json({error:true},{status:404});
  };
})();
