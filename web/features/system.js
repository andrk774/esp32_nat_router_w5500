RB.add('system','Моя сеть','My network',(box,{tr,send,demo,state})=>{
  box.innerHTML=`
  <div class="tile stack">
    <div class="row wrapline"><b data-uplink></b><span data-pref class="small"></span></div>
    <div class="branch stack" data-map></div>
    <div class="row wrapline">
      <button class="btn soft" data-switch>${tr('Сменить канал','Switch link')}</button>
      <button class="btn" data-auto>${tr('Автовыбор','Automatic')}</button>
    </div>
    <small>${tr('Ручной выбор действует до перезагрузки. При сбое остаётся резерв.','Manual preference lasts until reboot. Failover stays active.')}</small>
  </div>
  <div class="row wrapline"><button class="btn" data-test>${tr('Измерить скорость','Measure speed')}</button><b data-rate></b></div>
  <small>${tr('Скачивание 512 КиБ по HTTPS с Cloudflare. Результат ограничен возможностями ESP32.','Downloads 512 KiB from Cloudflare over HTTPS. The ESP32 limits the result.')}</small>
  <h3>${tr('Сигнал модема за 24 часа','24-hour modem signal')}</h3>
  <div class="radioPlot" role="img"></div>
  <small data-radio></small>
  <h3>${tr('Календарь трафика','Traffic calendar')}</h3>
  <div class="calendar"></div><small data-usage></small>
  <p class="tile" data-estimate></p>
  <button data-allow class="btn" hidden></button>
  <details><summary>${tr('История подключений','Connection history')}</summary><div data-log class="timeline"></div></details>
  <label>${tr('Режим работы','Operating profile')}
    <select name="preset"><option>Home</option><option>Travel</option><option>Industrial</option><option>Mini</option></select>
  </label>
  <small data-info></small>
  <label><input type="checkbox" name="cap">${tr('Приостановить 4G при 100% лимита','Pause cellular data at 100%')}</label>
  <small>${tr('Лимит задаётся в разделе «Сеть». Учитывается трафик активного канала после синхронизации часов.','Set the allowance in Network. Uses active link totals once the clock is synced.')}</small>
  <label><input type="checkbox" name="notify">${tr('Сообщать в Telegram о новых устройствах','Notify about new devices on Telegram')}</label>
  <label>${tr('Приоритетное устройство','Priority device')}<input name="priority" maxlength="17" placeholder="02:12:34:56:78:90" autocomplete="off"></label>
  <label>${tr('Общая скорость остальных, кбит/с','Shared background rate, kbit/s')}<input type="number" name="rate" min="0" max="1000000" value="0"></label>
  <small>${tr('Выберите устройство на карте или введите MAC. Ограничение действует, пока оно передаёт данные, и ещё две секунды. 0 отключает приоритет.','Choose a device on the map or enter its MAC. The cap applies during its traffic and two seconds afterwards. Set 0 to disable.')}</small>
  <button class="btn primary" data-save>${tr('Применить и перезапустить','Apply and restart')}</button>
  <div class="row wrapline"><button class="btn" data-export>${tr('Отчёт без паролей','Export diagnostics')}</button>
  <button class="btn" data-restart>${tr('Перезагрузить','Restart')}</button></div>`;
  const get=q=>box.querySelector(q);
  const field=name=>get('[name='+name+']');
  const button=name=>get('[data-'+name+']');
  const explain=()=>button('info').textContent=[
    tr('Стандартные настройки сети.','Use configured network settings.'),
    tr('В режиме Wi-Fi автоматически подключаться к сохранённым сетям.','Automatically try saved networks in Wi-Fi uplink mode.'),
    tr('Проверять связь каждые 15 с и восстанавливать связь с модемом.','Check connectivity every 15 seconds and recover stalled modems.'),
    tr('Приостановить дополнительные службы, дисплеи и управление ботом. Доступны сеть и обновления.','Pause optional services, displays and bot control. Networking and updates remain active.')
  ][field('preset').selectedIndex];
  field('preset').onchange=explain;
  button('save').onclick=()=>{
    if(!field('rate').reportValidity()) return;
    if(confirm(tr('Применить настройки и перезапустить роутер?','Apply and restart the router?')))
      send('save',{preset:field('preset').selectedIndex,cap:field('cap').checked,
        notify:field('notify').checked,priority:field('priority').value.trim(),rate:Number(field('rate').value)});
  };
  for(const [name,op,title] of [
    ['test','speed',tr('Скачать 512 КиБ через активный канал?','Download 512 KiB on the current link?')],
    ['allow','allow',tr('Изменить временный доступ к мобильному интернету? Возможны расходы.','Change temporary cellular access? Charges may apply.')],
    ['switch','switch',tr('Сменить канал? Текущие соединения могут прерваться.','Switch links? Current connections may drop.')],
    ['restart','restart',tr('Перезагрузить роутер?','Restart the router?')]
  ]) button(name).onclick=()=>confirm(title) && send(op);
  button('auto').onclick=()=>send('auto');
  let current={}, first=true, picked, mapKey, usageKey;
  button('export').onclick=()=>{
    const s=state();
    // Explicit fields only. Never serialize raw status, credentials, SSIDs, addresses or messages.
    const log={version:s.version,uptime:s.uptime,ota:s.ota,mode:s.mode,internet:s.internet,dns:s.dnsOk,
      gateway:s.gatewayOk,temperature:s.temperature,rssi:s.rssi,clients:s.clients.length,
      reset:current.reset,freeHeap:current.freeHeap,minHeap:current.minHeap,
      links:(s.quality||[]).map(({mode,up,latency,loss,stability})=>({mode,up,latency,loss,stability})),
      events:(s.outages||[]).map(({start,seconds,reason})=>({start,seconds,reason}))};
    const a=document.createElement('a');
    a.href=URL.createObjectURL(new Blob([JSON.stringify(log,null,2)],{type:'application/json'}));
    a.download='RouterBox-diagnostics.json'; a.click();setTimeout(()=>URL.revokeObjectURL(a.href),1000);
  };
  function node(parent,tag,text) {
    const el=document.createElement(tag);
    if(text!==undefined) el.textContent=text;
    parent.append(el);return el;
  }
  function drawMap(s) {
    const key=JSON.stringify(s.clients.map(c=>[c.mac,c.name,c.ip]));
    if(mapKey===key) return;
    const map=button('map'); map.replaceChildren();mapKey=key;
    for(const client of s.clients) {
      const b=node(map,'button');b.className='mapNode';b.type='button';
      const name=client.name||client.mac;
      const glyph=/android tv|television|tv|roku/i.test(name)?'📺':/phone|pixel|galaxy|android/i.test(name)?'📱':
         /macbook|computer|desktop|laptop|pc/i.test(name)?'💻':'📡';
      node(b,'span',glyph);
      const desc=node(b,'span');node(desc,'b',name);node(desc,'br');node(desc,'small',client.ip||client.mac);
      b.title=tr('Назначить приоритет','Select for priority');
      b.onclick=()=>{field('priority').value=client.mac; field('rate').focus();};
    }
    if(!s.clients.length) node(map,'small',tr('Нет устройств','No devices'));
  }
  function traffic(s) {
    const days=s.traffic?.daily||[];
    const key=JSON.stringify(days);
    if(key!==usageKey) {
      usageKey=key;
      const calendar=get('.calendar');calendar.replaceChildren();
      const top=Math.max(1,...days.map(d=>d.rx+d.tx));
      for(const d of days) {
        const date=String(d.date);
        const b=node(calendar,'button',date.slice(6));b.type='button';
        if(d===days[0]) b.style.gridColumnStart=(new Date(+date.slice(0,4),+date.slice(4,6)-1,+date.slice(6)).getDay()||7);
        b.style.background='color-mix(in srgb,var(--green) '+Math.round(8+30*(d.rx+d.tx)/top)+'%,var(--paper))';
        b.title=date.slice(6)+'.'+date.slice(4,6)+' · ↓ '+bytes(d.rx)+' ↑ '+bytes(d.tx);
        b.onclick=()=>{picked=d.date;button('usage').textContent=b.title;};
        if(picked===d.date || (!picked && d===days.at(-1))) button('usage').textContent=b.title;
      }
      if(!days.length) button('usage').textContent=tr('Ждём синхронизацию времени','Waiting for time sync');
    }
    const cap=s.settings.mobileLimit*1048576, used=s.traffic?.mobileBytes||0;
    const n=(days.at(-1)?.date||0)%100;
    const remaining=Math.max(0,cap-used);
    const estimate=used && n ? Math.floor(n*remaining/used) : null;
    button('estimate').textContent=cap && n ? tr('Осталось ','Remaining ')+bytes(remaining)+
      (estimate===null?'':tr(' · примерно '+estimate+' дн. по среднему расходу с начала месяца',' · about '+estimate+' days at this month’s average')) :
      tr('Для прогноза нужны лимит 4G и статистика.','Set a mobile allowance to see a forecast.');
  }
  return data=>{
    current=data;
    const s=state();
    if(first) {
      for(const key of ['notify','cap']) field(key).checked=!!data[key];
      field('priority').value=data.priority||''; field('rate').value=data.rate||0;
      field('preset').selectedIndex=data.preset||0;explain();first=false;
    }
    for(const key of ['test','restart','save','allow','switch','auto']) button(key).disabled=demo;
    button('uplink').textContent=wanName(s.mode)+' → RouterBox S3';
    button('pref').textContent=data.preference>=0?tr('Вручную','Manual'):tr('Автовыбор','Automatic');
    button('auto').hidden=!(data.preference>=0);
    button('switch').hidden=s.settings.backup==='off'||data.blocked;
    button('allow').hidden=!data.blocked && !data.override;
    button('allow').textContent=data.blocked?tr('Разрешить 4G до перезагрузки','Allow 4G until reboot'):tr('Вернуть ограничение','Resume cutoff');
    button('rate').textContent=data.speed===-1?tr('Идёт замер…','Measuring…'):data.speed===-2?
      tr('Ошибка замера','Measurement failed'):data.speed>0?num(data.speed/1000,2)+tr(' Мбит/с',' Mbit/s'):'—';
    if(data.speed===-1) button('test').disabled=true;
    drawMap(s);traffic(s);
    const plot=get('.radioPlot');plot.replaceChildren();
    const readings=(data.signal||[]).filter(Number.isFinite);
    for(const level of data.signal||[]) {
      const bar=node(plot,'i');
      bar.style.height=level==null?'0%':Math.max(2,Math.min(100,level+120))+'%';
      if(level!=null) bar.title=level+' dBm';
    }
    const range=readings.length ? Math.min(...readings)+' … '+Math.max(...readings)+' dBm · '+tr('шаг 15 мин','15 min intervals') :
      tr('Нет показаний за текущий запуск','No readings since boot');
    plot.setAttribute('aria-label',range);button('radio').textContent=range;plot.hidden=!readings.length;
    const history=button('log');history.replaceChildren();
    for(const e of data.events||[]) {
      const row=node(history,'div');row.className='row wrapline';
      node(row,'b',e.mac);
      node(row,'small',(e.joined?tr('В сети','Joined'):tr('Отключение','Left'))+' · '+duration(e.age)+tr(' назад',' ago'));
    }
    if(!history.childElementCount) node(history,'small',tr('Событий пока нет','No events yet'));
  };
},{signal:Array.from({length:96},(_,i)=>Math.round(-73+Math.sin(i/7)*12+Math.cos(i/3)*5)),
   preference:-1,speed:6520,events:[{mac:'02:12:34:56:78:92',joined:true,age:340}]});
