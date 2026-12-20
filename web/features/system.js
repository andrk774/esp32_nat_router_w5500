RB.add('system','Моя сеть','My network',(box,{tr,send,demo,state})=>{
  box.innerHTML=`
  <div class="tile stack">
    <div class="row wrapline"><b data-uplink></b><span data-pref class="small"></span></div>
    <div class="branch stack" data-map></div>
    <small>${tr('Выберите узел, чтобы задать имя, значок и приоритет. Скорость появится после двух замеров.',
      'Select a node to set its name, icon and priority. Rates appear after two samples.')}</small>
    <label>${tr('Мои устройства','My devices')}<select data-device-list></select></label>
    <div class="stack" data-device-edit hidden>
      <strong data-selected></strong>
      <label>${tr('Своё имя','Custom name')}<input data-alias maxlength="48" autocomplete="off"></label>
      <label>${tr('Значок','Icon')}<select data-glyph></select></label>
      <small>${tr('Сохранённые устройства считаются знакомыми. Можно запомнить до 16 MAC, имя до 48 байт.',
        'Saved devices are recognized by MAC. Up to 16 devices and 48 bytes per name.')}</small>
      <div class="row wrapline">
        <button class="btn soft" data-remember>${tr('Запомнить','Remember')}</button>
        <button class="btn" data-forget hidden>${tr('Забыть','Forget')}</button>
      </div>
    </div>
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
  <details data-history>
    <summary>${tr('История подключений за 30 дней','30-day connection history')}</summary>
    <div class="stack">
      <small>${tr('Последние 128 событий Wi-Fi. Время показано в вашем часовом поясе. CSV содержит MAC-адреса.',
        'Last 128 Wi-Fi events in your time zone. The CSV includes MAC addresses.')}</small>
      <p data-history-error class="notice" hidden>${tr('Не удалось сохранить журнал.','History checkpoint failed.')}</p>
      <div data-log class="timeline"></div>
      <button class="btn" data-history-csv>${tr('Скачать историю в CSV','Download history as CSV')}</button>
    </div>
  </details>
  <label>${tr('Режим работы','Operating profile')}
    <select name="preset"><option>Home</option><option>Travel</option><option>Industrial</option><option>Mini</option><option>${tr('Авто','Car')}</option><option>${tr('Дача','Dacha')}</option></select>
  </label>
  <small data-info></small>
  <label><input type="checkbox" name="cap">${tr('Приостановить 4G при 100% лимита','Pause cellular data at 100%')}</label>
  <small>${tr('Лимит задаётся в разделе «Сеть». Учитывается трафик активного канала после синхронизации часов.','Set the allowance in Network. Uses active link totals once the clock is synced.')}</small>
  <label><input type="checkbox" name="notify">${tr('Сообщать в Telegram о неизвестных устройствах','Notify about unknown devices on Telegram')}</label>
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
    tr('Приостановить дополнительные службы, дисплеи и управление ботом. Доступны сеть и обновления.','Pause optional services, displays and bot control. Networking and updates remain active.'),
    tr('Автоподключение к знакомым сетям Wi-Fi. При включённом ИБП пропускать краткие перебои питания и экономить заряд.',
       'Automatically reconnect to saved Wi-Fi networks. With UPS enabled, ignore short power cuts and save battery.'),
    tr('При включённом ИБП напоминать о долгом отключении питания каждые 30 минут и предупреждать о низком заряде.',
       'With UPS enabled, repeat outage reminders every 30 minutes and warn about low battery.')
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
  const selector=button('device-list'), alias=button('alias'), glyph=button('glyph');
  const iconNames=tr(['Авто','Телефон','ТВ','Ноутбук','Компьютер','Принтер','Консоль','Камера','Свет'],
    ['Automatic','Phone','TV','Laptop','Desktop','Printer','Console','Camera','Light']);
  deviceGlyphs.forEach((emoji,i)=>glyph.add(new Option(emoji+' '+iconNames[i],String(i))));
  const clientByMAC=mac=>state().clients.find(c=>c.mac===mac);
  function selectDevice(mac) {
    selector.value=mac;
    const label=deviceLabel(mac);
    button('device-edit').hidden=!mac;
    alias.value=label?.name||'';
    alias.placeholder=clientByMAC(mac)?.name||mac;
    alias.setCustomValidity('');
    glyph.value=String(label?.icon||0);
    button('forget').hidden=!label;
    button('selected').textContent=mac;
    for(const b of box.querySelectorAll('.mapNode')) b.setAttribute('aria-pressed',b.dataset.address===mac);
  }
  selector.onchange=()=>selectDevice(selector.value);
  alias.oninput=()=>alias.setCustomValidity('');
  async function saveDevice(remove) {
    const mac=selector.value, name=remove?'':alias.value.trim(), icon=remove?0:Number(glyph.value);
    if(!mac || demo) return;
    if(new TextEncoder().encode(name).length>48 || /[\x00-\x1f\x7f]/.test(name)) {
      alias.setCustomValidity(tr('До 48 байт, без управляющих символов.','Use up to 48 bytes without control characters.'));
      alias.reportValidity();
      return;
    }
    if(remove && !confirm(tr('Снова сообщать об этом устройстве?','Resume unknown-device alerts for this device?'))) return;
    if(await send('label',{mac,name,icon,remove})) {
      const s=state();
      s.devices=(s.devices||[]).filter(d=>d.mac!==mac);
      if(!remove) s.devices.push({mac,name,icon});
      drawMap(s);
      selectDevice(!remove || clientByMAC(mac)?mac:'');
    }
  }
  button('remember').onclick=()=>saveDevice(false);
  button('forget').onclick=()=>saveDevice(true);
  function drawMap(s) {
    const key=JSON.stringify([s.clients.map(c=>[c.mac,c.name,c.ip]),s.devices]);
    const map=button('map');
    if(mapKey!==key) {
      const selected=selector.value;
      map.replaceChildren();
      mapKey=key;
      selector.replaceChildren(new Option(tr('Выберите устройство','Choose a device'),''));
      for(const client of s.clients) {
        const b=node(map,'button');
        b.className='mapNode';b.type='button';
        b.dataset.address=client.mac;
        b.setAttribute('aria-pressed',selected===client.mac);
        const label=deviceLabel(client.mac), name=label?.name||client.name||client.mac;
        node(b,'span',deviceGlyph(client)).className='glyph';
        const desc=node(b,'span');desc.className='address';
        node(desc,'b',name);node(desc,'br');node(desc,'small',client.ip||client.mac);
        const speeds=node(b,'span');speeds.className='speeds';
        node(speeds,'span').className='rx';node(speeds,'span').className='tx';
        b.title=tr('Выбрать для настройки и приоритета','Select for customization and priority');
        b.onclick=()=>{
          field('priority').value=client.mac;
          selectDevice(client.mac);
          button('device-edit').scrollIntoView({block:'nearest'});
        };
        selector.add(new Option(name+' · '+client.mac,client.mac));
      }
      for(const d of s.devices||[]) if(!clientByMAC(d.mac))
        selector.add(new Option((d.name||tr('Не в сети','Offline'))+' · '+d.mac,d.mac));
      if(!s.clients.length) node(map,'small',tr('Нет устройств','No devices'));
      selector.value=selected;
      if(!selector.value) selectDevice('');
    }
    s.clients.forEach((c,i)=>{
      map.children[i].querySelector('.rx').textContent='↓ '+displayRate(c.downBps);
      map.children[i].querySelector('.tx').textContent='↑ '+displayRate(c.upBps);
    });
    button('remember').disabled=button('forget').disabled=demo;
  }
  function drawHistory(data) {
    const log=button('log');
    log.replaceChildren();
    const rows=[['epoch_seconds','age_seconds','mac','event']];
    const events=data.history?.map(row=>{
      const [when,kind,mac]=row.split(',');
      return {mac,joined:kind!=='-',alerted:kind==='!',age:when.startsWith('-')?-Number(when):null,
        epoch:when.startsWith('-')?null:Number(when)};
    })||data.events||[];
    for(const e of events) {
      const row=node(log,'div');row.className='row wrapline';
      const who=node(row,'div'), label=deviceLabel(e.mac);
      node(who,'b',label?.name||e.mac);
      if(label?.name) node(who,'small',e.mac);
      const what=node(row,'div');
      const kind=e.alerted?tr('Неизвестное устройство','Unknown device'):e.joined?tr('Подключение','Joined'):tr('Отключение','Left');
      node(what,'span',kind).className=e.alerted?'danger':'';
      node(what,'small',e.epoch?new Date(e.epoch*1000).toLocaleString(tr('ru-RU','en-GB')):
        duration(e.age)+tr(' назад',' ago'));
      rows.push([e.epoch,e.age,e.mac,e.alerted?'unknown':e.joined?'joined':'left']);
    }
    if(!events.length) node(log,'small',tr('Событий пока нет','No events yet'));
    button('history-error').hidden=!data.historyError;
    button('history-csv').disabled=!events.length;
    button('history-csv').onclick=()=>downloadCSV('clients',rows);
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
    button('estimate').textContent=forecast(s);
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
    button('switch').hidden=s.settings.backup==='off'||data.blocked||!!s.roamingBlocked||!!s.spendBlocked;
    button('allow').hidden=!!s.spendBlocked || (!data.override && (!data.blocked || !!s.roamingBlocked));
    button('allow').textContent=data.blocked?tr('Разрешить 4G до перезагрузки','Allow 4G until reboot'):tr('Вернуть ограничение','Resume cutoff');
    button('rate').textContent=data.speed===-1?tr('Идёт замер…','Measuring…'):data.speed===-2?
      tr('Ошибка замера','Measurement failed'):data.speed>0?num(data.speed/1000,2)+tr(' Мбит/с',' Mbit/s'):'—';
    if(data.speed===-1 || s.lightMode) button('test').disabled=true;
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
    drawHistory(data);
  };
},{signal:Array.from({length:96},(_,i)=>Math.round(-73+Math.sin(i/7)*12+Math.cos(i/3)*5)),
   preference:-1,speed:6520,events:[{mac:'02:12:34:56:78:92',joined:true,age:340}]});
