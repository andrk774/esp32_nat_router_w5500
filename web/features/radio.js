RB.add('radio','LTE и тарифы SIM','LTE and SIM plans',(box,{tr,send,demo})=>{
  const el=id=>box.querySelector('[data-radio="'+id+'"]');
  const button=(id,label)=>`<button type="button" class="btn soft" data-radio="${id}">${label}</button>`;
  const checkbox=(id,label)=>`<label><input type="checkbox" data-radio="${id}">${label}</label>`;
  const number=(id,label,max,step=1,min=0)=>`<label>${label}<input type="number" data-radio="${id}"
    min="${min}" max="${max}" step="${step}" required></label>`;
  const select=id=>`<select data-radio="${id}"><option value="1">SIM 1</option><option value="2">SIM 2</option></select>`;
  const slotForm=i=>`<div class="tile stack">
    <strong>SIM ${i}</strong>
    <div data-radio="usage${i}" class="stack"></div>
    <label>APN · SIM ${i}
      <select data-radio="apnMode${i}">
        <option value="0">${tr('Общие настройки','Use global settings')}</option>
        <option value="1">${tr('Вручную','Manual')}</option>
        <option value="2">${tr('Подобрать и проверить','Detect and verify')}</option>
      </select>
    </label>
    <label data-radio="apnField${i}" hidden>APN
      <input data-radio="apn${i}" maxlength="63" autocomplete="off" autocapitalize="none" spellcheck="false" disabled>
      <small data-radio="apnHint${i}"></small>
    </label>
    <div class="pair">
      ${number('day'+i,tr('День, МиБ','Day, MiB'),10000000)}
      ${number('night'+i,tr('Ночь, МиБ','Night, MiB'),10000000)}
    </div>
    ${number('rate'+i,tr('Цена за ГиБ, ₽','Rate per GiB, ₽'),1000000,.01)}
    ${number('reserve'+i,tr('Резерв для важных устройств, %','Reserve for important devices, %'),100)}
  </div>`;
  box.innerHTML=`
    <strong data-radio="live"></strong>
    <small data-radio="status" role="status"></small>
    <strong data-radio="limited" role="status"></strong>
    <small data-radio="card" role="status"></small>
    <div class="tile stack" data-radio="changed" hidden>
      <strong data-radio="reviewHint" role="status"></strong>
      <small>${tr('Проверьте тариф и APN. Пока карта не подтверждена, автосмена SIM и аварийные SMS приостановлены. Счётчики сохраняются.',
        'Review the plan and APN. Automatic SIM changes and outage SMS are paused until you confirm the card. Counters stay in place.')}</small>
      ${button('match','')}
      ${button('editPlan',tr('Выбрать тариф','Choose a plan'))}
      ${button('review',tr('Оставить сохранённый тариф','Keep the saved plan'))}
    </div>
    ${button('select','')}
    <small>${tr('Смена SIM доступна на модемах Quectel с QDSIM и двумя подключёнными слотами. Проверьте APN и PIN обеих карт.',
      'Switching requires a Quectel modem with QDSIM and two wired slots. Check the APN and PIN for both cards.')}</small>
    ${button('pick','')}
    <small>${tr('EC25 сравнивает доступность интернета, разброс и средний RSRP в одной сети. Нужны хотя бы три замера на каждом из двух диапазонов. Маска действует со следующего включения модема.',
      'EC25 compares connectivity, RSRP range and average within one network. It needs at least three samples on each of two bands. The mask takes effect on the next modem boot.')}</small>
    ${button('load',tr('Показать тарифы и историю','Show plans and history'))}
    <div class="stack" style="overflow-wrap:anywhere" data-radio="details" hidden>
      <strong>${tr('Пакеты на расчётный период','Billing cycle allowances')}</strong>
      <small data-radio="clock"></small>
      <label>${tr('Обновление пакетов и лимитов','Allowance and cap renewal')}
        <select data-radio="cycleDays">
          <option value="0">${tr('Ежемесячно','Monthly')}</option>
          <option value="28">${tr('Каждые 28 дней','Every 28 days')}</option>
          <option value="30">${tr('Каждые 30 дней','Every 30 days')}</option>
        </select>
      </label>
      <label data-radio="fixed" hidden>${tr('Дата одного из обновлений','A renewal date')}
        <input data-radio="anchor" type="date" min="2024-01-01" max="2099-12-31" required disabled>
      </label>
      <small>${tr('Укажите дату обновления у оператора по времени роутера. Для ежемесячного периода действует день из настроек обслуживания. При смене периода расход SIM сохраняется до следующей границы.',
        'Use a carrier renewal date in router local time. Monthly cycles use the day in Maintenance. Changing the cycle keeps SIM usage until the next renewal.')}</small>
      <small>${tr('В расчётной стоимости каждый ГиБ учитывается по заданной цене. Нулевой пакет отключает автопереход. Общий лимит роутера сохраняется.',
        'Estimated cost uses your rate for every GiB. A zero allowance disables automatic switching. The router’s global cap still applies.')}</small>
      <strong data-radio="combined"></strong>
      ${number('budget',tr('Предел расходов обеих SIM за период, ₽','Spending cap for both SIMs per cycle, ₽'),1000000,.01)}
      <small>${tr('0 отключает предел. Укажите обе цены. При достижении суммы роутер блокирует мобильный канал до следующего периода. Это оценка по трафику без абонплаты, SMS и округления оператора.',
        '0 disables the cap. Set both rates. The router blocks mobile data at the cap until the next cycle. This traffic estimate excludes fixed fees, SMS and carrier rounding.')}</small>
      <small data-radio="important"></small>
      <small>${tr('Задайте список MAC в «Доступ в интернет и Wi-Fi». Последняя доля каждого ненулевого пакета останется устройствам из списка на любом мобильном канале. 0 отключает резерв.',
        'Set the MAC list in Internet access and Wi-Fi. On any mobile uplink only listed devices can use the last share of each nonzero allowance. 0 disables the reserve.')}</small>
      <small>${tr('Для отдельных APN оставьте APN в настройках сети пустым. Нужен PPP с отдельным портом AT. Профиль выбирает QDSIM, иначе укажите слот ниже.',
        'For separate APNs, leave the Network APN blank. PPP with a dedicated AT port is required. QDSIM selects the slot, otherwise choose it below.')}</small>
      <small>${tr('Рекомендация на сутки делит остаток пакета поровну на оставшиеся дни, включая сегодня. Общие лимиты могут быть ниже.',
        'The daily recommendation divides each remaining allowance over the days left, including today. Combined limits may be lower.')}</small>
      ${slotForm(1)}${slotForm(2)}
      <label>${tr('Профиль SIM без QDSIM','SIM profile without QDSIM')}${select('slot')}</label>
      <div class="pair">
        ${number('start',tr('Ночь с, ч','Night from, h'),23)}
        ${number('end',tr('До, ч','Until, h'),23)}
      </div>
      <small>${tr('Время роутера. Одинаковые часы оставляют только дневной пакет.','Router local time. Equal hours use only the day allowance.')}</small>
      ${checkbox('rollover',tr('Переносить остаток на следующий период','Carry unused data into the next cycle'))}
      ${checkbox('autoSim',tr('При исчерпании пакета менять SIM один раз за период','Switch SIM once per cycle when data runs out'))}
      ${checkbox('qualitySim',tr('Менять SIM при ухудшении связи','Switch SIM when quality drops'))}
      <small>${tr('Сначала проверьте обе карты по очереди. Нужны три замера на каждом слоте. При трёх сбоях или слабом сигнале роутер может перейти на проверенную SIM. Пауза между сменами от 30 минут.',
        'Test both cards in turn. Each slot needs three readings. Three failures or persistent weak signal can trigger a switch to a proven SIM. Changes are at least 30 minutes apart.')}</small>
      ${checkbox('simWatch',tr('Предлагать выбор тарифа при замене SIM','Suggest a plan when the SIM changes'))}
      <small>${tr('Нужен модем с отдельным портом AT и поддержкой чтения ICCID. Роутер хранит только локальный отпечаток карты. Без подтверждения карты автоматические смены SIM и аварийные SMS приостановлены.',
        'Requires a dedicated AT port and ICCID support. Only a local card fingerprint is stored. Automatic switching and outage SMS pause while the card is unverified.')}</small>
      ${checkbox('alerts',tr('Платное SMS после трёх минут без интернета','Billable SMS after three minutes offline'))}
      <label data-radio="recipient">${tr('Номер получателя','Recipient')}
        <input type="tel" autocomplete="off" data-radio="phone" pattern="[+][1-9][0-9]{7,14}" maxlength="16" placeholder="+79001234567">
        <small data-radio="phoneHint"></small>
      </label>
      <small>${tr('Только в домашней сети. Одна попытка за сбой, максимум одна в сутки. Номер хранится в настройках.',
        'Home network only. One attempt per outage, at most once in 24 hours. The number is stored in settings.')}</small>
      <button type="button" data-radio="save" class="btn primary">${tr('Сохранить тарифы','Save plans')}</button>
      <strong>${tr('Журнал пополнений','Top-up log')}</strong>
      <small>${tr('Запишите уже внесённую сумму. Роутер не проводит платежи.','Log an existing top-up. The router cannot make payments.')}</small>
      <label>SIM${select('creditSlot')}</label>
      ${number('amount',tr('Сумма, ₽','Amount, ₽'),1000000,.01,.01)}
      ${button('credit',tr('Записать пополнение','Log top-up'))}
      <div class="timeline" data-radio="credits"></div>
      <strong>${tr('Операторы и диапазоны','Carriers and bands')}</strong>
      <small>${tr('Доля успешных проверок, средний RSRP и разброс с момента загрузки. Замеры проводятся по очереди.',
        'Successful check rate, mean RSRP and range since boot. Samples are taken at different times.')}</small>
      <div class="timeline" data-radio="carriers"></div>
      <strong>${tr('Смена сот и лучшее время','Cell changes and best hour')}</strong>
      <small>${tr('Час с лучшей доступностью и RSRP по трём или более замерам в этой соте. Время роутера.',
        'Hour with the best connectivity and RSRP across at least three samples in this cell. Router local time.')}</small>
      <div class="timeline" data-radio="cells"></div>
      <strong>${tr('Сбои мобильной связи','Mobile outages')}</strong>
      <div class="timeline" data-radio="losses"></div>
    </div>`;
  const reasons={
    usb:tr('Нет порта AT','AT port unavailable'),sim:tr('SIM отсутствует','SIM absent'),pin:'PIN',puk:'PUK',
    spend:tr('Предел расходов или ожидание часов','Spending cap or clock pending'),quota:tr('Лимит','Quota'),roaming:tr('Роуминг','Roaming'),weak:tr('Слабый сигнал','Weak signal'),dns:'DNS',
    unverified:tr('Нет подтверждения сети','Unverified network'),ppp:tr('Нет адреса PPP','No PPP address'),
    unregistered:tr('Нет регистрации','Unregistered'),searching:tr('Поиск сети','Searching'),
    denied:tr('Сеть отказала','Registration denied'),upstream:tr('Нет доступа в интернет','Upstream failure')
  };
  const jobs=['',tr('Смена SIM','SIM change'),tr('Автосмена SIM','Automatic SIM change'),tr('Диапазон LTE','LTE band'),'SMS',tr('Смена SIM по качеству','Quality-based SIM change')];
  let state={},loaded=false,important=0,savedPlans=[];
  for(const i of [1,2]){
    const mode=el('apnMode'+i),input=el('apn'+i);
    mode.onchange=()=>{
      el('apnField'+i).hidden=input.disabled=mode.value!=='1';
      input.setCustomValidity('');
    };
    input.oninput=()=>input.setCustomValidity('');
  }
  const mib=bytes=>Number((bytes/1048576).toFixed(2))+' '+tr('МиБ','MiB');
  const money=v=>(v/100).toFixed(2)+' ₽';
  const stamp=v=>v?new Date(v*1000).toLocaleString(tr('ru-RU','en-GB')):'—';
  const node=(parent,tag,text)=>{
    const n=document.createElement(tag);
    n.textContent=text;
    parent.append(n);
    return n;
  };
  function usage(p,i){
    const target=el('usage'+i);
    target.replaceChildren();
    for(const k of ['day','night']){
      const remaining=p[k+'Carry'],used=p[k+'Used'],limit=p[k]*1048576+remaining;
      const title=k==='day'?tr('День','Day'):tr('Ночь','Night');
      node(target,'small',title+' · '+mib(used)+(limit?' / '+mib(limit):'')+
        (remaining?tr(' · перенос ',' · carried ')+mib(remaining):''));
      if(Number.isFinite(p[k+'Daily'])) node(target,'small',
        tr('Рекомендация на сутки · ','Recommended per day · ')+mib(p[k+'Daily']));
      if(limit){
        const meter=node(target,'meter','');
        meter.setAttribute('aria-label',title);
        meter.max=limit;
        meter.value=Math.min(limit,used);
        meter.style.width='100%';
      }
    }
    if(Number.isInteger(p.qualitySamples)) node(target,'small',
      tr('Замеры для автосмены · ','Quality readings · ')+p.qualitySamples+' / 3');
    node(target,'small',tr('За всё время ','All time ')+mib(p.total));
    node(target,'strong',tr('Расход ','Cost ')+money(p.cost)+tr(' · пополнения ',' · top-ups ')+money(p.credit));
  }
  function timeline(id,rows,render){
    const list=el(id);
    list.replaceChildren();
    if(!rows.length) node(list,'small',tr('Пока нет данных','No observations yet'));
    for(const row of rows) render(node(list,'div',''),row);
  }
  function show(report){
    if(!report?.plans || report.plans.length!==2) return;
    el('details').hidden=false;
    savedPlans=report.plans;
    el('load').textContent=tr('Обновить показатели','Refresh readings');
    el('clock').textContent=!report.synced?tr('Проверьте часы и счётчики.','Check the clock and counters.'):
      report.daysLeft?tr('Дней до обновления, включая сегодня · ','Days left, including today · ')+report.daysLeft:'';
    el('credit').disabled=!report.synced;
    important=report.important||0;
    el('important').textContent=tr('Важных устройств в списке · ','Important devices listed · ')+important;
    el('combined').textContent=tr('Расход обеих SIM · ','Combined cost · ')+
      money(report.plans.reduce((sum,p)=>sum+p.cost,0))+(report.budget?' / '+money(report.budget):'');
    if(!loaded){
      loaded=true;
      el('budget').value=(report.budget||0)/100;
      el('cycleDays').value=report.cycleDays||0;
      if(report.anchor) el('anchor').value=String(report.anchor).replace(/^(\d{4})(\d{2})(\d{2})$/,'$1-$2-$3');
      el('cycleDays').onchange();
      for(const id of ['slot','start','end']) el(id).value=report[id];
      for(const id of ['rollover','autoSim','qualitySim','simWatch','alerts']) el(id).checked=!!report[id];
      el('phone').required=!report.alerts;
      el('phoneHint').textContent=report.alerts?tr('Оставьте пустым, чтобы сохранить прежний номер.','Leave blank to keep the saved number.'):'';
      el('alerts').onchange();
      report.plans.forEach((p,i)=>{
        const n=i+1;
        el('reserve'+n).value=p.reserve||0;
        el('apnMode'+n).value=p.apnMode||0;
        el('apn'+n).required=p.apnMode!==1;
        el('apnHint'+n).textContent=p.apnMode===1?tr('Пустое поле сохранит прежний APN.','Leave blank to keep the saved APN.'):'';
        el('apnMode'+n).onchange();
        for(const id of ['day','night','rate']) el(id+(i+1)).value=id==='rate'?p.rate/100:p[id];
      });
    }
    report.plans.forEach((p,i)=>usage(p,i+1));
    timeline('credits',report.credits,(row,c)=>{
      node(row,'strong','SIM '+c.slot+' · '+money(c.kopecks));
      node(row,'small',stamp(c.at));
    });
    timeline('carriers',[...report.carriers,...report.bands],(row,c)=>{
      node(row,'strong',c.name+(c.band?' · B'+c.band:'')+' · '+Math.round(c.good*100/c.samples)+'%');
      node(row,'small',c.good+' / '+c.samples+(Number.isFinite(c.rsrp)?' · '+c.rsrp+' dBm · Δ '+c.spread+' dB':''));
    });
    timeline('cells',report.cells,(row,c)=>{
      const tower=Math.floor(c.id/256);
      node(row,'strong',c.plmn+' · Cell ID '+c.id+(c.band?' · B'+c.band:''));
      node(row,'small',stamp(c.at)+(Number.isInteger(c.hour)?tr(' · лучше в ',' · best at ')+c.hour+':00':''));
      if(!/^\d{5,6}$/.test(c.plmn)||!Number.isInteger(c.id)||c.id<0||c.id>0xfffffff) return;
      const map=node(row,'button',tr('Карта','Map')+' · eNB '+tower+' ↗');
      map.type='button'; map.className='link'; map.dataset.radio='map'; map.disabled=demo;
      map.onclick=()=>{
        if(confirm(tr('Передать CellMapper код сети и номер базовой станции? Эти данные могут раскрыть район.',
          'Share the network and base station IDs with CellMapper? They can reveal your area.')))
          window.open('https://www.cellmapper.net/enbid?mcc='+c.plmn.slice(0,3)+'&mnc='+
            Number(c.plmn.slice(3))+'&rat=LTE&enbid='+tower,'_blank','noopener,noreferrer');
      };
    });
    timeline('losses',report.losses,(row,c)=>{
      node(row,'strong',(reasons[c.reason]||'—')+' · '+c.seconds+tr(' с',' s'));
      node(row,'small',stamp(c.at));
    });
  }
  const read=async()=>show(await send('report'));
  el('load').onclick=read;
  el('cycleDays').onchange=()=>{ el('fixed').hidden=el('anchor').disabled=el('cycleDays').value==='0'; };
  el('editPlan').onclick=async()=>{
    if(!loaded) await read();
    if(loaded && state.review) el('day'+state.slot).focus();
  };
  el('match').onclick=async()=>{
    const {slot,matchSlot,review}=state;
    if(!matchSlot || !review) return;
    if(!loaded) await read();
    if(!loaded || state.review!==review || state.slot!==slot || state.matchSlot!==matchSlot) return;
    if(!confirm(tr('Подставить пакеты и цену из другого слота? Проверьте значения и APN перед сохранением.',
      'Fill in allowances and rate from the other slot? Check the values and APN before saving.'))) return;
    const p=savedPlans[matchSlot-1];
    el('day'+slot).value=p.day;
    el('night'+slot).value=p.night;
    el('rate'+slot).value=p.rate/100;
    el('day'+slot).focus();
  };
  el('review').onclick=()=>{
    const {slot,session,review}=state;
    if(review && confirm('SIM '+slot+' · '+tr(
      'Подтвердить замену карты и применить сохранённый тариф? Изменения в форме не сохранятся. Автоматические действия возобновятся.',
      'Confirm this card and keep the saved plan? Form edits will stay unsaved. Automatic actions will resume.')))
      send('review',{confirm:true,slot,session,review});
  };
  el('select').onclick=()=>{
    const slot=3-state.slot;
    if(confirm(tr('Связь PPP прервётся. Возможны расходы. Перейти на SIM ','PPP will drop. Charges may apply. Switch to SIM ')+slot+'?'))
      send('select',{slot,session:state.session,confirm:true});
  };
  el('pick').onclick=()=>{
    if(confirm('B'+state.pick+' · '+tr('Записать выбор в модем? Если связь пропадёт, верните все диапазоны в настройках модема.',
      'Write the selection to the modem? If service is lost, restore all bands in modem settings.')))
      send('pick',{session:state.session,band:state.pick,confirm:true});
  };
  el('alerts').onchange=()=>{
    el('recipient').hidden=el('phone').disabled=!el('alerts').checked;
    if(!el('alerts').checked) el('phone').value='';
  };
  el('save').onclick=async()=>{
    for(const input of el('details').querySelectorAll('input')){
      if(input!==el('amount') && !input.reportValidity()) return;
    }
    const opts={confirm:true,budget:Math.round(el('budget').value*100),
      cycleDays:+el('cycleDays').value,anchor:el('anchor').disabled?0:Number(el('anchor').value.replace(/-/g,''))};
    for(const key of ['slot','start','end']) opts[key]=Number(el(key).value);
    for(const key of ['rollover','autoSim','qualitySim','simWatch','alerts']) opts[key]=el(key).checked;
    opts.phone=el('phone').value;
    opts.plans=[1,2].map(i=>({day:+el('day'+i).value,night:+el('night'+i).value,
      rate:Math.round(el('rate'+i).value*100),reserve:+el('reserve'+i).value,
      apnMode:+el('apnMode'+i).value,apn:el('apn'+i).disabled?'':el('apn'+i).value}));
    for(const [index,p] of opts.plans.entries()){
      if(p.apn&&!/^[a-z0-9]+(?:-+[a-z0-9]+|[.][a-z0-9]+)*$/i.test(p.apn)){
        const input=el('apn'+(index+1));
        input.setCustomValidity(tr('Проверьте APN. Используйте латинские буквы, цифры, точки и дефисы.',
          'Check the APN. Use Latin letters, digits, dots and hyphens.'));
        input.reportValidity();
        return;
      }
      if(opts.budget&&!p.rate){
        alert(tr('Для предела расходов укажите обе цены за ГиБ.','Set both rates per GiB for the spending cap.'));
        return;
      }
      if(p.reserve&&(!important||!(p.day||(p.night&&opts.start!==opts.end)))){
        alert(tr('Для резерва нужны ненулевой пакет и список MAC в разделе «Доступ в интернет и Wi-Fi».',
          'The reserve requires an allowance and a MAC list in Internet access and Wi-Fi.'));
        return;
      }
    }
    if((opts.autoSim||opts.qualitySim) && opts.plans.some(p=>!p.day)){
      alert(tr('Для автосмены задайте дневные пакеты обеих SIM.','Set both day allowances to enable automatic switching.'));
      return;
    }
    let message=tr('Сохранить тарифы и перезагрузить роутер? После запуска подтвердите настройки.',
      'Save plans and reboot? Confirm settings after restart.');
    if(opts.plans.some(p=>p.apnMode)) message+=tr('\nНастройка APN меняет профиль модема. При автоподборе возможен один повтор с перезапуском USB на слот за загрузку.',
      '\nAPN setup changes the modem profile. Automatic selection can restart USB once per slot per boot.');
    if(opts.autoSim||opts.qualitySim) message+=tr('\nСмена SIM прервёт PPP и может привести к расходам.','\nSIM changes interrupt PPP and can incur charges.');
    if(opts.alerts) message+=tr('\nРазрешить платные SMS на ','\nAllow billable SMS to ')+(opts.phone||tr('прежний номер','the existing number'))+'?';
    if(confirm(message) && (await send('save',opts))?.ok) el('phone').value='';
  };
  el('credit').onclick=async()=>{
    if(!el('amount').reportValidity()) return;
    const slot=+el('creditSlot').value,kopecks=Math.round(el('amount').value*100);
    if(!confirm(tr('Записать пополнение ','Record top-up ')+money(kopecks)+' · SIM '+slot+'?')) return;
    if((await send('credit',{slot,kopecks}))?.ok){ el('amount').value=''; await read(); }
  };
  return data=>{
    state=data;
    el('live').textContent=[state.slotPending?tr('QDSIM · ждём номер слота','QDSIM · waiting for slot'):
      'SIM '+state.slot+(state.dual?' · QDSIM':tr(' · профиль SIM',' · SIM profile')),
      state.band?'B'+state.band:'',
      state.ca?.length>1?'LTE-A · '+state.ca.map(b=>'B'+b).join(' + '):
        state.ca?.length?tr('Без агрегации','No aggregation'):tr('CA нет данных','CA unknown'),
      Number.isFinite(state.temperature)?state.temperature+' °C':'— °C'].filter(Boolean).join(' · ');
    el('status').textContent=state.storageError?tr('Ошибка памяти. Проверьте тарифы и статистику.','Storage error. Check plans and stats.'):
      state.job?jobs[state.job]+' · '+(state.busy?tr('выполняется','pending'):state.success?tr('модем подтвердил','modem confirmed'):
      tr('нет подтверждения, возможны расходы','unconfirmed, charges possible')):'';
    el('limited').textContent=state.spendBlocked?tr('Мобильный канал заблокирован. Проверьте предел расходов, часы и статистику.',
      'Mobile data blocked. Check the spending cap, clock and statistics.'):state.reserving?
      tr('Резерв активен. Мобильный интернет доступен только важным устройствам.',
        'Reserve active. Only important devices can use mobile data.'):'';
    el('card').textContent=state.cardRead===false?tr(
      'Карта не опознана. Автосмена SIM и аварийные SMS приостановлены.',
      'Card unverified. Automatic SIM changes and outage SMS are paused.'):'';
    el('changed').hidden=!state.review;
    el('reviewHint').textContent=state.review?tr('Замена карты в слоте SIM ','Card changed in slot SIM ')+state.slot:'';
    el('match').hidden=!state.matchSlot;
    if(state.matchSlot) el('match').textContent=tr('Карта знакома · подставить тариф SIM ',
      'Card recognized · use plan from SIM ')+state.matchSlot;
    el('review').disabled=demo||!!state.busy||!state.review;
    el('pick').disabled=demo||!!state.busy||!state.pick;
    el('select').disabled=demo||!!state.busy||!state.dual;
    el('select').textContent=state.dual?tr('Перейти на SIM ','Switch to SIM ')+(3-state.slot):
      tr('Смена SIM недоступна','SIM switching unavailable');
    el('pick').textContent=state.pick?tr('Автовыбор · применить B','Auto pick · apply B')+state.pick:
      tr('Автовыбор · мало данных','Auto pick · insufficient data');
    if(demo && data.report) show(data.report);
  };
},{slot:1,dual:true,band:3,pick:3,ca:[3,7],temperature:45,report:{
  slot:1,start:23,end:7,rollover:true,synced:true,budget:75000,important:1,daysLeft:18,
  plans:[1,2].map(i=>({day:10240,night:4096,dayUsed:i*1850000000,nightUsed:45000000,
    dayDaily:Math.floor((10240*1048576+520000000-i*1850000000)/18),nightDaily:Math.floor((4096*1048576-45000000)/18),
    apnMode:i===1?2:1,reserve:10*i,dayCarry:520000000,nightCarry:0,rate:5500,cost:9707*i,total:32000000000*i,credit:30000})),
  carriers:[{name:'25001',samples:68,good:65,rsrp:-92,spread:9},{name:'25002',samples:24,good:20,rsrp:-105,spread:16}],
  bands:[{name:'25001',band:3,samples:47,good:46,rsrp:-90,spread:7},{name:'25001',band:7,samples:21,good:19,rsrp:-96,spread:9}],
  credits:[{slot:1,at:1735819400,kopecks:30000}],cells:[{at:1735819500,id:1480721,plmn:'25001',hour:15,band:3}],
  losses:[{at:1735822400,seconds:18,reason:'dns'}]
}});
