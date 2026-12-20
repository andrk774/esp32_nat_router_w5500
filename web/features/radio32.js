// Read-only companion to the existing radio module. The router already reports
// usage by billing cycle. Only summaries and user-entered plans stay in this browser.
RB.add('radio32','Аналитика SIM','SIM analytics',(box,{tr,state,send,demo})=>{
  const el=id=>box.querySelector('[data-sim="'+id+'"]');
  const node=(parent,tag,text='',cls='')=>{
    const child=document.createElement(tag);
    child.textContent=text;
    child.className=cls;
    parent.append(child);
    return child;
  };
  const button=(key,title)=>`<button type="button" data-sim="${key}" class="btn soft">${title}</button>`;
  const number=(key,label,max=1000000)=>`<label>${label}<input type="number" required min="0" max="${max}" step="0.01" data-sim="${key}"></label>`;
  const gib=tr('ГиБ','GiB'),mbps=tr('Мбит/с','Mbps');
  box.innerHTML=`
    <label>${tr('Раздел','View')}
      <select data-sim="view">
        <option value="billing">${tr('Прогноз и выбор тарифа','Forecast and plans')}</option>
        <option value="history">${tr('Качество связи и нагрев','Signal and heat')}</option>
        <option value="antenna">${tr('Положение антенны','Antenna position')}</option>
      </select>
    </label>
    <small data-sim="storage" role="status"></small>
    <div class="stack" data-sim="billing">
      ${button('report',tr('Рассчитать по счётчикам SIM','Read SIM counters'))}
      <div class="stack" data-sim="forecast" role="status"></div>
      <small>${tr('Для каждого пакета берём средний расход за день с начала периода, включая сегодня. Фактический остаток уточняйте у оператора.',
        'Each allowance uses mean daily usage this cycle, including today. Check your actual balance with the carrier.')}</small>
      <h3 class="rule">${tr('Самый выгодный тариф','Cheapest plan')}</h3>
      ${number('demand',tr('Трафик за период, ГиБ','Usage per cycle, GiB'),100000)}
      <small data-sim="basis" hidden></small>
      <strong data-sim="winner" role="status"></strong>
      <div class="timeline" data-sim="plans"></div>
      <div class="tile stack">
        <label>${tr('Название тарифа','Plan name')}<input data-sim="name" maxlength="32" required></label>
        ${number('fee',tr('Абонплата за период, ₽','Fee per cycle, ₽'))}
        ${number('pack',tr('Пакет, ГиБ','Included, GiB'))}
        ${number('rate',tr('Сверх пакета, ₽ за ГиБ','Extra usage, ₽ per GiB'))}
        ${button('add',tr('Добавить тариф','Add plan'))}
        <small data-sim="error" role="status"></small>
      </div>
      <small>${tr('До восьми тарифов с одинаковым периодом. Сверх пакета считаем пропорционально объёму. Нулевая ставка означает безлимит без доплаты.',
        'Add up to eight plans with the same cycle. Excess usage is prorated. A zero extra rate means unlimited data.')}</small>
    </div>
    <div class="stack" data-sim="history" hidden>
      <label>${tr('История за 30 дней','30-day history')}
        <select data-sim="slot"><option value="1">SIM 1</option><option value="2">SIM 2</option></select>
      </label>
      <small data-sim="live"></small>
      <div class="timeline" data-sim="days"></div>
      <small>${tr('Доля замеров с интернетом и DNS. Запись только в разделе «Ещё» при активном мобильном канале, не чаще раза в 30 с. Дни без данных пропущены.',
        'Share of observations with internet and DNS. Recorded only in the visible Tools tab on mobile WAN, at most once per 30 s. Unsampled days are skipped.')}</small>
      <h3 class="rule">${tr('Температура модема и скорость','Modem heat and throughput')}</h3>
      <strong data-sim="relation"></strong>
      <div class="timeline" data-sim="temps"></div>
      <small>${tr('Средняя суммарная скорость приёма и передачи с шагом 5 °C. До 240 пар за 30 дней. Трафик зависит от нагрузки и сигнала. Корреляция не доказывает перегрев.',
        'Mean combined RX and TX in 5 °C bands. Up to 240 pairs over 30 days. Demand and signal affect traffic. Correlation cannot establish overheating.')}</small>
      ${button('clear',tr('Очистить историю этой SIM','Clear history for this SIM'))}
    </div>
    <div class="stack" data-sim="antenna" hidden>
      <strong data-sim="signal"></strong>
      <small>${tr('Установите внешнюю антенну, введите название позиции и дождитесь трёх новых замеров RSRP. Оставьте вкладку открытой. Повторите в другой точке.',
        'Place the external antenna, name the position and wait for three fresh RSRP readings. Keep this tab open. Repeat at a second position.')}</small>
      <label>${tr('Положение антенны','Antenna position')}<input data-sim="position" maxlength="32" required></label>
      ${button('measure',tr('Начать серию','Start trial'))}
      <small data-sim="progress" role="status"></small>
      <strong data-sim="best"></strong>
      <div class="timeline" data-sim="trials"></div>
      ${button('reset',tr('Сбросить серии','Clear trials'))}
      <small>${tr('Сравниваем медианы RSRP до восьми позиций в одной сессии. Смена слота, соты или диапазона сбрасывает сравнение. Проверьте скорость отдельно.',
        'Compare median RSRP at up to eight positions in one session. A slot, cell or band change clears trials. Verify speed separately.')}</small>
    </div>`;
  const decimal=n=>n.toLocaleString(tr('ru-RU','en-GB'),{minimumFractionDigits:2,maximumFractionDigits:2});
  const money=n=>decimal(n/100)+' ₽';
  const valid=(v,max)=>Number.isSafeInteger(v)&&v>=0&&v<=max;
  const empty=()=>({days:[],pairs:[]});
  const history=[empty(),empty()];
  const prefix='router-radio32-';
  function read(key){
    if(demo) return;
    try{return JSON.parse(localStorage.getItem(prefix+key));}catch{return null;}
  }
  function write(key,value){
    if(demo) return;
    try{localStorage.setItem(prefix+key,JSON.stringify(value));}
    catch{el('storage').textContent=tr('Запись недоступна. Изменения сохранятся до выхода из раздела.','Storage unavailable. Changes last until you leave Tools.');}
  }
  el('storage').textContent=demo?tr('Демонстрация. Данные временные.','Temporary demo data.'):
    tr('Тарифы для сравнения и история хранятся в этом браузере по адресу роутера. Учёт идёт по слоту SIM.',
       'Comparison plans and history stay in this browser at this router address. History follows the SIM slot.');
  el('view').onchange=()=>{
    for(const id of ['billing','history','antenna']) el(id).hidden=el('view').value!==id;
  };

  // Store money in kopecks and traffic in hundredths of a GiB.
  const saved=read('plans');
  const plans=Array.isArray(saved)?saved.slice(0,8).filter(p=>typeof p?.name==='string'&&p.name.length<=32&&
    [p.fee,p.pack,p.rate].every(v=>valid(v,1e8))):[];
  function rank(){
    const target=el('plans');
    target.replaceChildren();
    const demand=el('demand').valueAsNumber,ok=el('demand').validity.valid;
    const costs=plans.map(p=>({p,total:p.fee+Math.round(Math.max(0,Math.round(demand*100)-p.pack)*p.rate/100)}))
      .sort((a,b)=>a.total-b.total);
    el('winner').textContent=!ok?tr('Укажите объём трафика','Enter usage'):
      costs.length<2?tr('Добавьте минимум два тарифа','Add at least two plans'):
      tr('Минимум · ','Lowest · ')+costs.filter(c=>c.total===costs[0].total).map(c=>c.p.name).join(', ')+' · '+money(costs[0].total);
    for(const {p,total} of costs){
      const row=node(target,'div','','row');
      const info=node(row,'div');
      node(info,'strong',p.name+(ok?' · '+money(total):''));
      node(info,'small',money(p.fee)+' · '+p.pack/100+' '+gib+' · +'+money(p.rate)+'/'+gib);
      const remove=node(row,'button',tr('Удалить','Remove'),'link');
      remove.type='button';
      remove.onclick=()=>{
        plans.splice(plans.indexOf(p),1);
        write('plans',plans);
        rank();
      };
    }
    el('add').disabled=plans.length>=8;
    el('error').textContent=plans.length>=8?tr('Для добавления удалите один тариф.','Remove a plan first.'):'';
  }
  el('add').onclick=()=>{
    if(plans.length>=8 || !['name','fee','pack','rate'].every(id=>el(id).reportValidity())) return;
    const name=el('name').value.trim();
    if(!name||plans.some(p=>p.name===name)){
      el('error').textContent=tr('Введите уникальное название','Enter a unique name');
      return;
    }
    const [fee,pack,rate]=['fee','pack','rate'].map(id=>Math.round(el(id).valueAsNumber*100));
    plans.push({name,fee,pack,rate});
    write('plans',plans);
    for(const id of ['name','fee','pack','rate']) el(id).value='';
    rank();
  };
  el('demand').oninput=()=>{
    el('basis').hidden=true;
    rank();
  };
  rank();

  // traffic.daily ends with the router's local date. UTC arithmetic keeps that
  // calendar date intact even when the browser uses a different timezone.
  const dayMs=86400000;
  function today(){
    const s=state(),n=s.traffic?.daily?.at(-1)?.date;
    if(!s.clock||!Number.isInteger(n)) return null;
    const day=Date.UTC(Math.floor(n/10000),Math.floor(n/100)%100-1,n%100)/dayMs;
    if(!valid(day,3000000)||+new Date(day*dayMs).toISOString().slice(0,10).replace(/-/g,'')!==n) return null;
    return day;
  }
  const date=day=>new Date(day*dayMs).toLocaleDateString(tr('ru-RU','en-GB'),
    {timeZone:'UTC',day:'2-digit',month:'2-digit',year:'numeric'});
  let radio={}, modem={};
  function forecast(report){
    const out=el('forecast'),day=today();
    out.replaceChildren();
    if(!el('basis').hidden){
      el('demand').value='';
      el('demand').oninput();
    }
    const {cycleElapsed:elapsed,cycleDays:length}=state().traffic||{};
    if(!report?.synced||!Array.isArray(report.plans)||report.plans.length!==2||day===null||
        !valid(length,31)||!valid(elapsed,length)||!elapsed||report.daysLeft!==length-elapsed+1){
      node(out,'small',tr('Проверьте часы и счётчики, затем обновите прогноз.','Check clock and counters, then reload the forecast.'));
      return;
    }
    node(out,'strong',tr('Обновление пакетов · ','Renewal · ')+date(day+report.daysLeft));
    for(const [i,p] of report.plans.entries()){
      const row=node(out,'div','','tile stack');
      node(row,'strong','SIM '+(i+1));
      const packs=report.start===report.end?['day']:['day','night'];
      let complete=true,usage=0;
      for(const part of packs){
        const used=p[part+'Used'],limit=p[part]*1048576+p[part+'Carry'];
        // Include traffic outside capped hours when pricing replacement plans.
        const measured=valid(used,Number.MAX_SAFE_INTEGER);
        if(measured) usage+=used;
        else complete=false;
        if(!p[part]) continue;
        const line=node(row,'div');
        const title=part==='day'?tr('День','Day'):tr('Ночь','Night');
        // The firmware omits *Daily for an assigned package while bytes
        // are pending attribution. Never extrapolate those counters.
        if(!Number.isFinite(p[part+'Daily'])||!measured||!Number.isFinite(limit)){
          node(line,'small',title+' · '+tr('Проверьте счётчики','Check counters'));
          complete=false;
          continue;
        }
        const left=limit-used,days=used?Math.ceil(left*elapsed/used):0;
        const estimate=left<=0?tr('пакет исчерпан','used up'):!used?tr('нет расхода','no usage'):
          days>=report.daysLeft?tr('хватит до обновления','lasts through renewal'):
          tr('закончится около ','runs out around ')+date(day+days);
        node(line,'div',title+' · '+estimate);
        node(line,'small',tr('Остаток ','Left ')+decimal(Math.max(0,left)/1048576)+' '+tr('МиБ','MiB'));
      }
      if(!packs.some(part=>p[part])){
        node(row,'div',tr('Пакет не задан','No allowance set'));
        continue;
      }
      if(!complete||!usage) continue;
      const demand=Math.ceil(usage/1073741824*length/elapsed*100)/100;
      const apply=node(row,'button',tr('Сравнить по прогнозу · ','Compare estimate · ')+demand+' '+gib,'link');
      apply.type='button';
      apply.onclick=()=>{
        el('demand').value=demand;
        el('basis').hidden=false;
        el('basis').textContent=tr('По прогнозу SIM ','Based on forecast for SIM ')+(i+1);
        rank();
      };
      if(i+1===radio.slot&&!el('demand').value&&identified()) apply.onclick();
    }
  }
  el('report').onclick=async()=>{
    if(demo) forecast({...radio.report,daysLeft:state().traffic.cycleDays+1-state().traffic.cycleElapsed});
    else forecast(await send('report'));
  };

  // Local rolling history per SIM slot. The status snapshot supplies the
  // active uplink, the latest five-second data rate and the billing date.
  for(let i=0;i<2;i++){
    const h=read(i);
    if(!Array.isArray(h?.days)||!Array.isArray(h.pairs)) continue;
    history[i].days=h.days.slice(-30).filter(d=>valid(d?.day,3000000)&&valid(d.count,100000)&&d.count>0&&
      valid(d.good,d.count)&&valid(d.measured,d.count)&&Number.isFinite(d.rsrp)&&Number.isFinite(d.uptime));
    history[i].pairs=h.pairs.slice(-240).filter(p=>valid(p?.day,3000000)&&Number.isFinite(p.temp)&&
      Number.isFinite(p.speed)&&p.speed>=0);
  }
  function retain(day){
    if(day===null) return;
    history.forEach((h,i)=>{
      let changed=false;
      for(const name of ['days','pairs']){
        const kept=h[name].filter(d=>d.day>day-30&&d.day<=day);
        changed||=kept.length!==h[name].length;
        h[name]=kept;
      }
      if(changed) write(i,h);
    });
  }
  function chart(parent,label,value,ratio){
    const item=node(parent,'div');
    node(item,'strong',label);
    node(item,'small',value);
    const meter=node(item,'div','','meter');
    meter.setAttribute('aria-hidden','true');
    node(meter,'span').style.width=Math.round(ratio*100)+'%';
  }
  function heat(pairs){
    const rows=el('temps');
    rows.replaceChildren();
    const n=pairs.length,groups=new Map();
    let x=0,y=0;
    for(const {temp,speed} of pairs){
      x+=temp;
      y+=speed;
      const key=Math.floor(temp/5)*5;
      const group=groups.get(key)||{count:0,sum:0};
      group.count++;
      group.sum+=speed;
      groups.set(key,group);
    }
    let xx=0,yy=0,xy=0;
    for(const {temp,speed} of pairs){
      const a=temp-x/n,b=speed-y/n;
      xx+=a*a;
      yy+=b*b;
      xy+=a*b;
    }
    el('relation').textContent=tr('Пар · ','Pairs · ')+n+' · '+
      (n>=3&&xx>0&&yy>1e-12?'r = '+decimal(xy/Math.sqrt(xx*yy)):
        tr('Для корреляции нужны три пары с разными значениями','Correlation requires three pairs with variation'));
    const peak=Math.max(0,...[...groups.values()].map(g=>g.sum/g.count));
    for(const [k,g] of [...groups].sort(([a],[b])=>a-b)){
      const speed=g.sum/g.count;
      chart(rows,k+'…'+(k+4)+' °C',decimal(speed)+' '+mbps+' · n = '+g.count,peak?speed/peak:0);
    }
  }
  function showHistory(){
    const h=history[+el('slot').value-1],rows=el('days');
    rows.replaceChildren();
    if(!h.days.length) node(rows,'small',tr('Замеров пока нет','No readings yet'));
    for(const d of h.days.slice().reverse()){
      const score=d.good/d.count;
      chart(rows,date(d.day)+' · '+Math.round(score*100)+'%',d.good+' / '+d.count+
        (d.measured?' · RSRP '+Math.round(d.rsrp/d.measured)+' dBm':''),score);
    }
    heat(h.pairs);
  }
  el('slot').onchange=showHistory;
  el('clear').onclick=()=>{
    if(!confirm(tr('Удалить локальную историю SIM ','Clear local history for SIM ')+el('slot').value+'?')) return;
    const i=+el('slot').value-1;
    history[i]=empty();
    write(i,history[i]);
    showHistory();
  };
  const identified=()=>[1,2].includes(radio.slot)&&!radio.slotPending&&!radio.review&&radio.cardRead!==false;
  const sameSession=()=>modem.at&&modem.session===radio.session&&Number.isInteger(radio.session)&&modem.sample>0;
  const signal=()=>sameSession()&&modem.rsrp>=-160&&modem.rsrp<=-30&&Number.isFinite(modem.rsrp);
  function record(day){
    const s=state(),mobile=['ppp','rndis','ecm'].includes(s.mode);
    const ready=identified()&&day!==null;
    el('live').textContent=!ready?tr('Проверьте SIM и часы роутера','Check SIM and router clock'):
      !mobile?tr('Мобильный канал не активен','Mobile WAN inactive'):'SIM '+radio.slot+' · '+s.mode.toUpperCase()+
        (Number.isFinite(radio.temperature)?' · '+radio.temperature+' °C':tr(' · температура недоступна',' · temperature unavailable'));
    const success=s.internet===true&&s.dnsOk===true;
    const failure=s.internet===false||s.dnsOk===false;
    if(!mobile||!ready||!Number.isFinite(s.uptime)||(!success&&!failure)) return;
    const index=radio.slot-1,h=history[index];
    let d=h.days.at(-1);
    if(d?.day===day&&s.uptime>=d.uptime&&s.uptime-d.uptime<30) return;
    if(d?.day!==day){
      d={day,count:0,good:0,rsrp:0,measured:0};
      h.days.push(d);
    }
    d.uptime=s.uptime;
    d.count++;
    if(success) d.good++;
    if(signal()&&(d.session!==modem.session||d.sample!==modem.sample)){
      d.session=modem.session;
      d.sample=modem.sample;
      d.rsrp+=modem.rsrp;
      d.measured++;
    }
    const last=h.pairs.at(-1),point=s.history?.at(-1);
    const fresh=!last||last.session!==modem.session||last.sample!==modem.sample||s.uptime<last.uptime;
    if(fresh&&sameSession()&&s.connected&&Number.isFinite(radio.temperature)&&
        Number.isFinite(point?.rx)&&Number.isFinite(point.tx)&&point.rx>=0&&point.tx>=0){
      h.pairs.push({day,temp:radio.temperature,speed:(point.rx+point.tx)*8/1e6,
        sample:modem.sample,session:modem.session,uptime:s.uptime});
      if(h.pairs.length>240) h.pairs.shift();
    }
    write(index,h);
    return true;
  }

  // Position names, cell IDs and trial results never leave the open page.
  const trials=[];
  let source,trial;
  function showTrials(){
    const rows=el('trials');
    rows.replaceChildren();
    trials.sort((a,b)=>b.median-a.median);
    for(const t of trials) node(rows,'div',t.name+' · '+t.median+' dBm ('+t.values.join(', ')+')');
    const top=trials[0]?.median;
    el('best').textContent=trials.length<2?tr('Нужны две разные позиции','Test at least two positions'):
      tr('Лучший сигнал · ','Strongest signal · ')+trials.filter(t=>t.median===top).map(t=>t.name).join(', ')+' · '+top+' dBm';
    el('measure').textContent=trial?tr('Отменить серию','Cancel trial'):tr('Начать серию','Start trial');
    el('measure').disabled=!trial&&(!signal()||!identified()||trials.length>=8);
    el('position').disabled=!!trial;
    el('reset').disabled=!trial&&!trials.length;
    if(trial) el('progress').textContent=trial.name+' · '+trial.values.length+' / 3';
  }
  function reset(reason){
    trials.length=0;
    trial=null;
    el('progress').textContent=reason;
    showTrials();
  }
  el('reset').onclick=()=>reset('');
  el('measure').onclick=()=>{
    el('progress').textContent='';
    if(trial) trial=null;
    else{
      if(!el('position').reportValidity()) return;
      const name=el('position').value.trim();
      if(!name||trials.some(t=>t.name===name)){
        el('progress').textContent=tr('Введите новое название позиции','Enter a new position name');
        return;
      }
      trial={name,values:[],sample:modem.sample,uptime:state().uptime};
    }
    showTrials();
  };
  function antenna(){
    const current=identified()&&sameSession()?[radio.slot,radio.session,radio.band,modem.cellId].join('/'):'';
    el('signal').textContent=current&&signal()?'SIM '+radio.slot+(radio.band?' · B'+radio.band:'')+' · RSRP '+modem.rsrp+' dBm':
      tr('Нужны подтверждённый слот и RSRP с порта AT','Needs a known SIM slot and RSRP from the AT port');
    if(source!==current&&(trial||trials.length)) reset(tr('Условия изменились. Начните заново.','Conditions changed. Start again.'));
    source=current;
    if(trial){
      const age=state().uptime-trial.uptime;
      if(age<0||age>120||modem.sample<trial.sample){
        trial=null;
        el('progress').textContent=tr('Серия прервана. Повторите замер.','Trial interrupted. Please retry.');
      }else if(signal()&&modem.sample!==trial.sample){
        trial.values.push(modem.rsrp);
        trial.sample=modem.sample;
        trial.uptime=state().uptime;
        if(trial.values.length===3){
          trial.median=trial.values.slice().sort((a,b)=>a-b)[1];
          trials.push(trial);
          trial=null;
          el('position').value='';
          el('progress').textContent=tr('Серия завершена','Trial complete');
        }
      }
    }
    showTrials();
  }

  let first=true,lastDay;
  return (data,all)=>{
    radio=data;
    modem=all.modem||{};
    const day=today();
    if(first&&identified()) el('slot').value=radio.slot;
    if(day!==lastDay){
      retain(day);
      if(!first&&el('forecast').childElementCount) forecast(null);
    }
    if(demo&&first){
      plans.push({name:tr('Старт','Start'),pack:500,fee:35000,rate:9000},
                 {name:tr('Семейный','Family'),pack:2000,fee:69000,rate:5000});
      el('demand').value='12';
      el('report').onclick();
      rank();
      if(day!==null){
        history[0].days=[3,2,1,0].map(i=>({day:day-i,count:20,good:20-i,rsrp:-92-i,measured:1}));
        history[0].pairs=[40,43,47,50].map((temp,i)=>({day,temp,speed:9-i}));
      }
    }
    if((!demo&&record(day))||first||day!==lastDay) showHistory();
    first=false;
    lastDay=day;
    antenna();
  };
},{slot:1,band:3,report:{start:0,end:0,synced:true,plans:[1,2].map(i=>({
  day:10240,dayUsed:i*2147483648,dayCarry:0,dayDaily:0
}))}},'radio');
