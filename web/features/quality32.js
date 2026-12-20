// Existing WAN tests run on the router. LAN tests run from this browser.
// Never retain addresses, MACs, device names or individual client traffic.
RB.add('quality32','Качество сети','Network quality',(box,{tr,state,send,demo})=>{
  const find=id=>box.querySelector('[data-q="'+id+'"]');
  const ms=tr(' мс',' ms'), mb=tr(' Мбит/с',' Mbps');
  const mean=a=>a.reduce((n,x)=>n+x,0)/a.length;
  const valid=n=>Number.isFinite(n)&&n>=0;
  const hour=h=>String(h).padStart(2,'0')+':00';
  const rate=n=>(n/1e6).toFixed(2)+mb;
  const nowSlot=()=>Math.floor(Date.now()/900000);
  const key='rb32-quality';
  box.innerHTML=`
    <style>
      .q32rows{display:grid;gap:7px;min-width:0}
      .q32rows>div{display:flex;flex-wrap:wrap;justify-content:space-between;gap:4px 14px;padding:10px 12px;background:var(--paper);border:1px solid var(--line);border-radius:12px;overflow-wrap:anywhere}
      .q32rows>div>b{text-align:right}
      .q32plot{height:52px;display:flex;gap:3px;align-items:end}
      .q32plot>span{flex:1;min-width:0;background:var(--line);border-radius:3px}
      .q32plot>span[data-present]{background:var(--purple)}
      .q32plot>span[data-best]{background:#0eab8c}
    </style>
    <div data-q="conflict" role="status"></div>
    <h3 data-q="title"></h3>
    <div class="q32rows" data-q="ratings"></div>
    <small>${tr('Предварительная оценка по задержке TCP, джиттеру, сбоям связи и замерам скорости. Сервис или игра могут работать иначе.','Estimates use TCP latency, jitter, failed checks and speed tests. Individual apps may differ.')}</small>
    <h3>Bufferbloat</h3>
    <div data-q="bloat" role="status"></div>
    <small>${tr('Изменение задержки во время загрузки. Короткая проба может не заполнить быстрый канал.','Latency change during download. A short sample may not saturate a fast link.')}</small>
    <div class="row wrapline">
      <button type="button" class="btn soft" data-q="down">${tr('Проверить загрузку','Test download')}</button>
      <button type="button" class="btn soft" data-q="up">${tr('Проверить отдачу','Test upload')}</button>
    </div>
    <h3>${tr('Когда скачивать большие файлы','When to download large files')}</h3>
    <div data-q="best"></div>
    <div class="q32plot" data-q="plot" aria-hidden="true"></div>
    <div class="row wrapline"><small>00:00</small><small>12:00</small><small>23:00</small></div>
    <small>${tr('Средняя занятость активного канала по часам браузера за 7 дней. Серый цвет означает пропуск. Рекомендация учитывает задержку и сбои.','Average traffic on this link over 7 days by local hour. Grey means no data. Recommendations account for latency and failures.')}</small>
    <label class="row"><span>${tr('Запоминать нагрузку каждые 15 минут, пока открыты инструменты','Save load every 15 minutes while Tools is open')}</span><input type="checkbox" data-q="collect"></label>
    <h3>${tr('Сравнение мощности Wi-Fi','Wi-Fi power comparison')}</h3>
    <div data-q="power"></div>
    <small>${tr('Сравнивайте в одном месте с одного устройства. Измените мощность в обслуживании и повторите замер. Проба по Wi-Fi внутри сети, 192 КиБ.','Use one device in the same spot. Change TX power in Maintenance and repeat. Local Wi-Fi test, 192 KiB.')}</small>
    <button type="button" class="btn soft" data-q="measure">${tr('Измерить при текущей мощности','Measure at current power')}</button>
    <div class="q32rows" data-q="results"></div>
    <small data-q="note" role="status"></small>
    <button type="button" class="btn" data-q="clear">${tr('Удалить местную историю качества','Clear local quality history')}</button>
  `;
  const summary=text=>{find('note').textContent=text};
  const row=(parent,left,right)=>{
    const item=document.createElement('div'),title=document.createElement('span'),value=document.createElement('b');
    title.textContent=left;value.textContent=right;item.append(title,value);parent.append(item);
  };
  let samples=[],trials=[],health={},measuring=false;
  const modes=['eth','wifi','ppp','ecm','rndis'];
  if(!demo)try{
    const d=JSON.parse(localStorage.getItem(key)||'{}');
    find('collect').checked=d.collect===true;
    if(Array.isArray(d.samples))samples=d.samples.slice(-672).filter(s=>s&&modes.includes(s.mode)&&
      Number.isInteger(s.slot)&&[s.bytes,s.delay,s.failed].every(valid)&&s.bytes<1e10&&s.delay<=60000&&s.failed<=100);
    if(Array.isArray(d.trials))trials=d.trials.slice(-48).filter(t=>t&&[t.power,t.down,t.up].every(valid)&&t.power<=84);
  }catch{summary(tr('История браузера недоступна','Browser history unavailable'))}
  else {
    for(let i=1;i<=96;i++){
      const slot=nowSlot()-i,h=new Date(slot*900000).getHours();
      samples.push({slot,mode:'eth',bytes:60000+9000*(h-4)**2,delay:18,failed:0});
    }
    trials=[{power:40,down:4400000,up:2900000},{power:72,down:8200000,up:3600000}];
  }
  const save=()=>{
    if(!demo)try{localStorage.setItem(key,JSON.stringify({collect:find('collect').checked,samples,trials}))}
    catch{summary(tr('Не удалось сохранить в браузере','Cannot save in this browser'))}
  };
  const active=()=>health.links?.find(l=>l.mode===state()?.mode);
  for(const name of ['down','up']){
    find(name).onclick=()=>{
      const link=active(),down=name==='down';
      if(demo||!link?.ready)return;
      const message=down?tr('Скачать 512 КиБ с Cloudflare?','Download 512 KiB from Cloudflare?'):
        tr('Отправить 256 КиБ нулей в Cloudflare?','Upload 256 KiB of zeros to Cloudflare?');
      if(confirm(message+tr(' Возможен расход мобильного трафика.',' Mobile data charges may apply.')))
        send(down?'speed':'upload',{slot:health.links.indexOf(link),confirmed:true});
    };
  }
  function linkRatings(s,link,q){
    const parent=find('ratings');
    parent.replaceChildren();
    find('title').textContent=tr('Активный канал · ','Active link · ')+(s.mode||'—').toUpperCase();
    const r=link?.idle,l=link?.load,delta=l-r;
    find('bloat').textContent=link?.kbps===-1?tr('Идёт проверка…','Measuring…'):
      link?.kbps>0&&valid(r)&&valid(l) ? r+' → '+l+ms+' ('+(delta>0?'+':'')+delta+ms+') · '+
        (delta<=15?tr('низкая прибавка','low increase'):delta<=50?tr('заметная','noticeable'):tr('высокая','high')):
        tr('Нужен успешный замер загрузки','Run a successful download test');
    for(const name of ['up','down'])find(name).disabled=demo||!link?.ready;
    const need=tr('Мало данных','Insufficient data');
    const bad=tr('Возможны перебои','May stutter'),good=tr('Подходит','Suitable');
    const grade=(delay,jitter,kbps,up)=>{
      if(s.internet===false||q?.up===false)return tr('Нет связи','Offline');
      if(!link||!q||!q.samples||!valid(q.latency)||!valid(q.failedChecks))return need;
      if(q.latency>delay||q.failedChecks>5)return bad;
      if(jitter&&valid(link.jitter)&&link.jitter>jitter)return bad;
      if((kbps&&link.kbps>0&&link.kbps<kbps)||(up&&link.upload>0&&link.upload<up))return bad;
      if((jitter&&!valid(link.jitter))||(kbps&&!(link.kbps>0))||(up&&!(link.upload>0)))return need;
      return good;
    };
    row(parent,tr('Игры','Gaming'),grade(65,20,0,0));
    row(parent,tr('Видеосвязь','Video calls'),grade(150,35,2000,1500));
    row(parent,tr('Видео 1080p','1080p video'),grade(300,0,5500,0));
    const addresses=new Map();
    for(const c of s.clients||[]){
      if(!c.ip||!c.mac||c.ip==='0.0.0.0')continue;
      if(!addresses.has(c.ip))addresses.set(c.ip,new Set());
      addresses.get(c.ip).add(c.mac.toUpperCase());
    }
    const duplicates=[...addresses].filter(([ip,set])=>set.size>1||ip===s.apIp);
    const warning=find('conflict');
    warning.className=duplicates.length?'notice error':'small';
    warning.textContent=duplicates.length?
      tr('Конфликт адресов DHCP. Проверьте назначения для ','DHCP address conflict. Check assignments for ')+
        duplicates.map(([ip,set])=>ip+' ('+[...set].join(', ')+')').join(' · '):
      tr('Среди видимых адресов DHCP совпадений нет','No duplicates among visible DHCP addresses');
  }
  function hours(s,q){
    const slot=nowSlot();
    samples=samples.filter(t=>slot-t.slot>=0&&slot-t.slot<672);
    if(find('collect').checked&&modes.includes(s.mode)&&s.internet===true&&q?.up&&valid(q.latency)&&
       valid(q.failedChecks)&&!samples.some(t=>t.slot===slot&&t.mode===s.mode)){
      const rates=(s.history||[]).slice(-12).filter(h=>valid(h.rx)&&valid(h.tx)).map(h=>h.rx+h.tx);
      if(rates.length){
        samples.push({slot,mode:s.mode,bytes:Math.round(mean(rates)),delay:q.latency,failed:q.failedChecks});
        samples=samples.slice(-672);save();
      }
    }
    const groups=Array.from({length:24},()=>[]);
    for(const t of samples)if(t.mode===s.mode)groups[new Date(t.slot*900000).getHours()].push(t);
    const values=groups.map(g=>g.length?mean(g.map(p=>p.bytes)):0),peak=Math.max(1,...values);
    // Require repeated samples and exclude hours with failed WAN checks.
    const rank=groups.map((g,h)=>({h,cost:g.length>=2&&!g.some(p=>p.failed>0)?
      values[h]/peak+mean(g.map(p=>p.delay))/500:Infinity})).filter(v=>Number.isFinite(v.cost)).sort((a,b)=>a.cost-b.cost);
    const best=rank.length>=2?rank[0].h:null;
    find('best').textContent=best==null?tr('Нужно по две успешные пробы в разные часы.','Collect two good samples each in at least two hours.'):
      hour(best)+' – '+hour((best+1)%24)+' · '+rate(values[best]*8)+' · '+groups[best].length+tr(' проб',' samples');
    find('plot').replaceChildren(...values.map((value,h)=>{
      const bar=document.createElement('span');
      bar.style.height=(groups[h].length?Math.max(9,value/peak*100):5)+'%';
      if(groups[h].length)bar.dataset.present='';
      if(h===best)bar.dataset.best='';
      bar.title=hour(h)+' · '+(groups[h].length?rate(value*8):'—');
      return bar;
    }));
  }
  function tx(){
    const power=health.wifiTxQdbm;
    find('power').textContent=valid(power)?tr('Предел передатчика · ','TX limit · ')+power/4+' dBm':
      tr('Нет показания мощности','Power reading unavailable');
    find('measure').disabled=measuring||!valid(power);
    const result=find('results');
    result.replaceChildren();
    for(const level of [...new Set(trials.map(t=>t.power))].sort((a,b)=>a-b)){
      const group=trials.filter(t=>t.power===level);
      row(result,level/4+' dBm × '+group.length,'↓ '+rate(mean(group.map(t=>t.down)))+' · ↑ '+rate(mean(group.map(t=>t.up))));
    }
  }
  find('measure').onclick=async()=>{
    const power=health.wifiTxQdbm,boot=state()?.noticeBoot;
    if(!valid(power)||measuring)return;
    measuring=true;tx();summary(tr('Измеряем…','Measuring…'));
    try{
      const result=demo?{down:8150000,up:3650000}:await RB.measureLan();
      if(!box.isConnected||power!==health.wifiTxQdbm||boot!==state()?.noticeBoot||!valid(result.down)||!valid(result.up))throw Error();
      trials.push({power,down:result.down,up:result.up});
      trials=trials.slice(-48);save();summary('');
    }catch{summary(tr('Подключитесь к Wi-Fi роутера и повторите.','Connect to the router Wi-Fi and retry.'))}
    finally{measuring=false;tx()}
  };
  find('collect').onchange=save;
  find('clear').onclick=()=>{
    if(measuring)return;
    samples=[];trials=[];find('collect').checked=false;
    save();tx();hours(state());
  };
  return data=>{
    const s=state();
    if(!s||!data)return;
    health=data;
    const q=s.quality?.find(row=>row.mode===s.mode);
    linkRatings(s,active(),q);hours(s,q);tx();
  };
},{wifiTxQdbm:72,links:[
  {mode:'eth',kbps:26145,upload:13400,jitter:3,idle:18,load:38},
  {mode:'ppp',kbps:5112,upload:1700,jitter:11,idle:74,load:201}
]},'health');
