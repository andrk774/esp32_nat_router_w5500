RB.add('health','Память и связь','Memory and connection',(box,{tr,send,demo})=>{
  const get=selector=>box.querySelector(selector);
  const time=s=>Math.floor(s/3600)+' '+tr('ч','h')+' '+Math.floor(s%3600/60)+' '+tr('мин','min');
  const size=n=>Math.round(n/1024)+' '+tr('КиБ','KiB');
  const ms=n=>n>=0?n+' '+tr('мс','ms'):'—';
  const reading=(n,unit)=>n>0?n+' '+unit:n===-1?tr('Идёт замер','Measuring'):n===-2?tr('Нет результата','Inconclusive'):'—';
  const rate=n=>reading(n,tr('кбит/с','kbit/s'));
  const portal=n=>n===2?tr('Возможно, сеть требует входа. Уточните у администратора сети.','The network may require sign-in. Ask the network operator.'):
    n===1?tr('Сеть не запросила вход','No sign-in detected'):reading(n,'');
  const tests=tr(['Нет испытания','Идёт испытание','Завершено','Прервано перезагрузкой','Остановлено'],
    ['No test','Running','Complete','Interrupted by reboot','Stopped']);
  const causes=tr(['Неизвестно','Питание','RST','Программный сброс','Сбой ПО','WDT прерывания','WDT задачи','WDT','Пробуждение','Просадка питания','SDIO','USB','JTAG','eFuse','Сбой питания','Блокировка CPU'],
    ['Unknown','Power on','RST','Software reset','Panic','Interrupt WDT','Task WDT','WDT','Wakeup','Brownout','SDIO','USB','JTAG','eFuse','Power glitch','CPU lockup']);
  box.innerHTML=`
    <h3>${tr('Свободная память','Available memory')}</h3>
    <div data-memory class="stack"></div>
    <strong data-warnings role="status"></strong>
    <div class="stack" data-guard hidden>
      <h3>${tr('Прогноз запаса RAM','RAM reserve forecast')}</h3>
      <div data-reserve></div>
      <div data-growth></div>
      <small>${tr('Прогноз до 12 КиБ свободной внутренней памяти по минутным замерам минимум за 10 минут. Учёт по задачам включает PSRAM. Рост выделений сам по себе не доказывает утечку.','Time to 12 KiB free internal RAM, estimated from at least 10 minutes of one-minute samples. Task totals include PSRAM. Growth alone does not prove a leak.')}</small>
      <h3>${tr('Восстановление USB','USB recovery')}</h3>
      <div data-usb-state></div>
      <label class="row"><span>${tr('Перезапускать питание зависшего модема','Power cycle an unresponsive modem')}</span><input type="checkbox" data-auto-power></label>
      <small>${tr('Заменяет обычный автоперезапуск модема. После успешного подключения PPP в домашней сети оператора нужны потеря связи и полное молчание AT не менее 90 с. До двух попыток за запуск роутера, интервал от 10 минут.','Replaces the standard modem watchdog. Requires a working PPP connection on the home carrier followed by link loss and complete AT silence for at least 90 seconds. Up to two attempts per boot, at least 10 minutes apart.')}</small>
      <small data-no-power>${tr('Нужны настроенный MODEM_EN и отдельный порт AT в режиме PPP.','Requires MODEM_EN and a dedicated AT port in PPP mode.')}</small>
      <h3>${tr('Отчёты о сбоях','Fault reports')}</h3>
      <div data-delivery></div>
      <small>${tr('Только для доверенной сети. Указанный сервер получит причину сбоя и показатели памяти, времени работы, служб, Ethernet, USB и сброса. Очистите имя сервера, чтобы выключить отправку и удалить токен.','Configure on a trusted LAN. The server receives the fault reason and counters for memory, uptime, tasks, Ethernet, USB and reset. Clear the host to disable reports and erase the token.')}</small>
      <label>${tr('Сервер HTTPS без пути и порта','HTTPS host without path or port')}<input data-report-host maxlength="96" placeholder="logs.example.org" autocapitalize="off" autocomplete="off" spellcheck="false"></label>
      <label class="private">${tr('Токен сервера','Server token')}<input data-report-token type="password" autocomplete="new-password" maxlength="96" pattern="[A-Za-z0-9_\\-]{24,96}">
        <small>${tr('24–96 символов A–Z, a–z, 0–9, _ или -. Для того же сервера оставьте пустым, чтобы сохранить токен.','24–96 characters, A–Z, a–z, 0–9, _ or -. Leave blank to keep the token for the same host.')}</small>
      </label>
      <button class="btn soft" data-save-guard>${tr('Сохранить и перезапустить','Save and restart')}</button>
    </div>
    <h3>${tr('Работа системы','System health')}</h3>
    <div data-history class="stack"></div>
    <button type="button" class="btn" data-dns>${tr('Перезапустить DNS','Restart DNS relay')}</button>
    <div data-diagnostic class="stack">
      <h3>${tr('Ethernet и службы','Ethernet and services')}</h3>
      <div data-watch class="stack"></div>
      <div class="row wrapline">
        <select data-worker aria-label="Служба / Service">
          <option value="0">WAN</option><option value="1">WAN I/O</option>
          <option value="2">DNS</option><option value="3">HTTPS</option>
        </select>
        <button class="btn soft" data-reopen>${tr('Восстановить службу','Recover service')}</button>
      </div>
      <small>${tr('Запрос выполнится, когда задача ответит. Настройки сохранятся.','Queued until the task responds. Settings stay unchanged.')}</small>
      <details><summary>${tr('Перед последним перезапуском','Before last restart')}</summary>
        <p class="small">${tr('Время от старта, свободная RAM, крупнейший блок, задержки задач и ошибки передачи. После потери питания история может исчезнуть.','Uptime, free RAM, largest block, overdue tasks and transmit errors. A power loss may clear this history.')}</p>
        <div data-lastboot></div>
      </details>
      <h3>${tr('Помехи Wi-Fi за 24 часа','Wi-Fi interference over 24 hours')}</h3>
      <small>${tr('Средняя оценка по соседним сетям, ниже лучше. Пропуски означают отсутствие сканирований.','Mean score from nearby networks. Lower is better. Gaps indicate missing scans.')}</small>
      <div data-hour-grid></div>
      <div data-unsteady role="status"></div>
      <h3>${tr('Периодические проверки','Scheduled checks')}</h3>
      <div data-services></div>
      <small>${tr('Каждые 15 минут выбранные сайты получают HTTPS-запрос. Сравнение DNS отправляет example.com трём серверам и приостанавливается при VPN или DoH. Возможен расход мобильного трафика.','Every 15 minutes each selected site receives an HTTPS request. DNS comparison sends example.com to three resolvers and pauses with VPN or DoH. Mobile charges may apply.')}</small>
      ${['DNS · 1.1.1.1 / 8.8.8.8 / 9.9.9.9','GitHub','Telegram','VK',tr('Сканировать Wi-Fi каждый час','Scan Wi-Fi hourly')].map((name,i)=>'<label class="row"><span>'+name+'</span><input type="checkbox" data-probe="'+(1<<i)+'"></label>').join('')}
      <button class="btn soft" data-monitor-save>${tr('Сохранить наблюдение и перезапустить','Save monitoring and restart')}</button>
    </div>
    <h3>${tr('Испытание стабильности','Stability test')}</h3>
    <div data-result></div>
    <label>${tr('Длительность','Duration')}<select data-duration>
    ${[24,48,72].map(h=>'<option value="'+h+'">'+h+' '+tr('ч','h')+'</option>').join('')}</select></label>
    <button type="button" class="btn" data-start></button>
    <h3>${tr('Качество каналов','Link quality')}</h3>
    <small>${tr('Для замера скорости синхронизируйте часы. Мобильный канал можно тестировать, когда он активен. Замер загрузки также показывает задержку TCP до и во время передачи.','Sync the clock to measure speed. Mobile tests require the active uplink. Download tests also compare TCP latency before and during transfer.')}</small>
    <div class="stack" data-links></div>
    <small>${tr('Проверка MTU даёт рекомендацию для IPv4. Фильтрация ICMP и потери пакетов влияют на результат. Настройки не меняются.','The IPv4 MTU estimate can be affected by ICMP filtering and packet loss. Settings stay unchanged.')}</small>
    <div class="stack" data-backup>
      <h3>${tr('Резервный канал','Backup link')}</h3>
      <div data-switch role="status"></div>
      <label>${tr('Стабильная работа основного канала до возврата, мин','Stable primary connection before automatic return, min')}<input name="failbackMinutes" type="number" min="1" max="60" step="1" required></label>
      <small>${tr('Нужны успешные проверки TCP и DNS. При отказе или блокировке резерва ожидание отменяется.','Both TCP and DNS checks must pass. A failed or blocked backup cancels the wait.')}</small>
      <button type="button" class="btn" data-failback>${tr('Сохранить и перезагрузить','Save and restart')}</button>
    </div>
    <h3>${tr('Проверка доступности интернета','Internet checks')}</h3>
    <small>${tr('Два разных публичных IPv4 с открытым TCP-портом 443.','Two distinct public IPv4 addresses accepting TCP on port 443.')}</small>
    <label>${tr('Первый адрес','First address')}<input data-ip="primary" maxlength="15" inputmode="decimal"></label>
    <label>${tr('Второй адрес','Second address')}<input data-ip="secondary" maxlength="15" inputmode="decimal"></label>
    <button type="button" class="btn" data-checks>${tr('Сохранить и перезагрузить','Save and restart')}</button>`;
  const rows=(el,items)=>el.replaceChildren(...items.map(text=>Object.assign(document.createElement('div'),{textContent:text})));
  let started=false,loaded=false;
  get('[data-dns]').onclick=()=>send('dns');
  get('[data-failback]').onclick=()=>{
    const field=get('[name=failbackMinutes]');
    if(field.reportValidity()&&confirm(tr('Изменить время возврата и перезапустить роутер? После входа подтвердите настройки.','Change return delay and restart? Confirm settings after signing in.')))
      send('failback',{minutes:+field.value});
  };
  get('[data-checks]').onclick=()=>{
    if(confirm(tr('Изменить адреса и перезапустить роутер? После входа подтвердите настройки.','Change addresses and restart? Confirm settings after signing in.')))
      send('endpoints',{primary:get('[data-ip=primary]').value.trim(),secondary:get('[data-ip=secondary]').value.trim()});
  };
  get('[data-start]').onclick=()=>{
    if(started&&!confirm(tr('Остановить испытание?','Stop the test?'))) return;
    if(!started&&!confirm(tr('Начать новое испытание и заменить прошлый результат?','Start a new test and replace the previous result?'))) return;
    send('test',{hours:started?0:Number(get('[data-duration]').value),confirmed:true});
  };
  const num=n=>Number(n).toLocaleString();
  const auto=get('[data-auto-power]'),host=get('[data-report-host]'),token=get('[data-report-token]');
  let guard;
  get('[data-save-guard]').onclick=async()=>{
    if(!guard||demo)return;
    const target=host.value.trim();
    const valid=!target||(/^[a-z0-9.-]{1,96}$/i.test(target)&&/\.[a-z]{2,}$/i.test(target)&&
      target.split('.').every(x=>/^[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$/i.test(x)));
    host.setCustomValidity(!valid||(!target&&token.value)?tr('Проверьте имя сервера. Для отключения очистите оба поля.','Check host. Clear both fields to disable.'): '');
    token.required=!!target&&target!==guard.reportHost;
    if(!host.reportValidity()||!token.reportValidity())return;
    const data={confirmed:true,autoPower:auto.checked,reportHost:target};
    if(token.value)data.reportToken=token.value;
    const warning=[auto.checked?tr('Перезапуск питания прервёт мобильную связь.','Power cycling interrupts mobile data.'):'',
      target?tr('Получатель отчётов — ','Reports go to ')+target:tr('Отчёты отключены.','Reports off.'),
      tr('Сохранить и перезагрузить роутер?','Save and restart the router?')];
    if(confirm(warning.filter(Boolean).join('\n'))&&await send('guard',data))token.value='';
  };
  function updateGuard(g){
    get('[data-guard]').hidden=!g;
    if(!g){guard=null;token.value='';return}
    if(!guard){auto.checked=g.autoPower;host.value=g.reportHost||''}
    guard=g;
    get('[data-no-power]').hidden=g.powerAvailable;
    auto.disabled=!g.powerAvailable&&!g.autoPower;
    const usb={idle:tr('Ожидание','Idle'),ok:tr('Отвечает','Responding'),suspect:tr('Нет ответа','Unresponsive'),
      hung:tr('Зависание','Stalled'),blocked:tr('Перезапуск запрещён','Blocked'),cooldown:tr('Ожидание повтора','Cooling down'),
      exhausted:tr('Лимит попыток','Retry limit reached'),recovering:tr('Идёт восстановление','Recovering')};
    const delivery={disabled:tr('Выключено','Off'),idle:tr('Ожидание','Idle'),pending:tr('В очереди','Queued'),
      sent:tr('Отправлено','Sent'),failed:tr('Ошибка отправки','Delivery failed')};
    get('[data-usb-state]').textContent=[usb[g.usbState]||'—',tr('Сбоев ','Failures ')+g.usbFailures,
      tr('Циклов ','Cycles ')+g.cycles,g.usbWait>0?g.usbWait+tr(' с',' s'):'',
      g.powerError?tr('Сбой управления питанием','Power control failed'):''].filter(Boolean).join(' · ');
    get('[data-delivery]').textContent=[delivery[g.delivery]||'—',g.reason].filter(Boolean).join(' · ');
    const eta=g.eta<0?'—':g.eta<60?g.eta+tr(' с',' s'):time(g.eta);
    get('[data-reserve]').textContent=tr('Замеров ','Samples ')+g.samples+' · '+tr('Убыль ','Loss ')+
      (g.lossPerHour>0?num(g.lossPerHour)+tr(' Б/ч',' B/h'):'—')+' · '+tr('До порога ','To reserve ')+eta;
    const suspects=(g.suspects||[]).map(x=>x.task+' · +'+num(x.growth)+tr(' Б за ',' B in ')+x.seconds+tr(' с',' s'));
    rows(get('[data-growth]'),g.tracking?suspects:[tr('Для учёта по задачам нужна сборка esp32-s3-router-diag.','Task tracking requires the esp32-s3-router-diag build.')]);
  }
  const toggles=Array.from(box.querySelectorAll('[data-probe]'));
  get('[data-reopen]').onclick=()=>{
    if(confirm(tr('Запросить восстановление выбранной службы?','Request recovery of the selected service?')))
      send('reopen',{task:Number(get('[data-worker]').value),confirmed:true});
  };
  get('[data-monitor-save]').onclick=()=>{
    const flags=toggles.reduce((n,t)=>t.checked?n|Number(t.dataset.probe):n,0);
    if(confirm(tr('Перезапустить с выбранными проверками? После входа подтвердите настройки.','Restart with these checks? Confirm the settings after signing in.')))
      send('monitor',{flags,confirmed:true});
  };
  function monitor(m){
    get('[data-diagnostic]').hidden=!m;
    if(!m)return;
    if(!loaded)toggles.forEach(t=>t.checked=!!(m.flags&Number(t.dataset.probe)));
    const names=['WAN','WAN I/O','DNS','HTTPS'];
    const tasks=bits=>names.filter((_,i)=>bits&(1<<i)).join(', ')||'—';
    const link=m.eth?Math.abs(m.eth)+' '+tr('Мбит/с','Mbit/s')+' · '+(m.eth>0?'Full duplex':'Half duplex'):tr('нет линка','link down');
    rows(get('[data-watch]'),[
      'W5500 · '+link,
      tr('Передач ','Frames ')+num(m.frames)+' · '+tr('ошибок ','errors ')+num(m.failed),
      m.watching?tr('Без отклика · ','Overdue · ')+tasks(m.stalled):tr('Наблюдение выключено','Watch disabled'),
      ...(m.workers?[tr('Задержки / восстановления','Delays / recoveries')+' · '+names.map((name,i)=>name+' '+m.workers[i*2]+'/'+m.workers[i*2+1]).join(' · ')]:[])
    ]);
    const logs=(m.previous||[]).map(([sec,free,largest,mask,err])=>sec+tr(' с',' s')+' · '+size(free)+' / '+size(largest)+' · '+tasks(mask)+' · TX '+err);
    rows(get('[data-lastboot]'),logs.length?logs:[tr('Нет записей','No records')]);
    const history=m.channels||[],grid=get('[data-hour-grid]');
    const max=Math.max(1,...history.flatMap(row=>row.slice(1,4)));
    grid.replaceChildren();
    for(const row of [[null,1,6,11],...history]){
      const line=document.createElement('div');
      line.className='hour31';
      const title=row[0]===null;
      if(!title)line.dataset.hour=row[0];
      for(let col=0;col<4;col++){
        const cell=document.createElement('span');
        cell.textContent=col?(title?'CH '+row[col]:num(row[col])):title?tr('Ч. назад','H ago'):row[0];
        if(!title && col)cell.style.background='rgba(233,139,45,'+(.04+.48*row[col]/max)+')';
        line.append(cell);
      }
      grid.append(line);
    }
    if(!history.length)grid.textContent=tr('Запустите сканирование после синхронизации часов.','Run a scan after clock synchronization.');
    rows(get('[data-unsteady]'),(m.unstable||[]).map(x=>tr('Обрывы за 10 мин · ','Drops in 10 min · ')+x));
    const service=[],scores=[];
    if(m.samples) ['1.1.1.1','8.8.8.8','9.9.9.9','GitHub','Telegram','VK'].forEach((name,i)=>{
      if(!(m.flags&(i<3?1:2<<(i-3))))return;
      const value=m.samples[2*i],age=m.samples[2*i+1];
      if(i<3 && value>0 && age<1000 && age>=0)scores.push([value,name]);
      service.push(name+' · '+(age<0?'—':(value===-3?tr('приостановлено','paused'):value<=0?tr('нет ответа','no response'):i<3?ms(value):'HTTP '+value)+' · '+time(age)));
    });
    if(scores.length>1)service.unshift(tr('Быстрее ответил ','Fastest response ')+scores.sort((a,b)=>a[0]-b[0])[0][1]);
    rows(get('[data-services]'),service);
  }
  return d=>{
    updateGuard(d.guard);
    monitor(d.monitor);
    if(!loaded) {
      for(const id of ['primary','secondary']) get('[data-ip='+id+']').value=d[id]||'';
      get('[name=failbackMinutes]').value=d.failbackMinutes||3;
      loaded=true;
    }
    rows(get('[data-memory]'),[
      'RAM · '+size(d.heapFree)+' · '+tr('минимум ','low ')+size(d.heapMin),
      tr('Крупнейший блок RAM','Largest RAM block')+' · '+size(d.largest),
      tr('Изменение за последние 12 замеров','Change over last 12 samples')+' · '+size(d.heapTrend),
      'PSRAM · '+size(d.psramFree)+' / '+size(d.psramSize),
      ...(d.appSlot?[tr('Запас в разделе прошивки','Firmware slot remaining')+' · '+size(d.appSlot-d.appBytes)+' / '+size(d.appSlot)]:[]),
      ...(d.diskSize?[tr('Хранилище файлов','File storage')+' · '+size(d.diskFree)+' / '+size(d.diskSize)]:[]),
      ...(d.nvsSize?['NVS · '+d.nvsFree+' / '+d.nvsSize+' '+tr('записей','entries')]:[])
    ]);
    get('[data-warnings]').textContent=[
      d.historyError&&tr('Не удалось сохранить журнал в NVS.','Could not save the log to NVS.'),
      d.suspected&&tr('RAM устойчиво убывает, проверьте нагрузку.','RAM keeps dropping. Check load.'),
      d.natUsed*100>=85*d.natCapacity&&tr('NAT заполнена на 85% или больше.','NAT at least 85% full.'),
      d.conflict&&tr('Подсети пересекаются.','Overlapping subnets.'),
      d.flap&&tr('Автовыбор временно приостановлен из-за частых переключений.','Frequent switches. Automatic preference paused.'),
      ...d.links.map(l=>l.warning===1?l.mode+' · '+tr('Задержка растёт.','Latency rising.'):l.warning===2?l.mode+' · '+tr('Две неудачные проверки подряд.','Two consecutive checks failed.'):''),
      d.integrity==null ? tr('Проверена только часть настроек.','Settings check incomplete.') :
        !d.integrity&&tr('Не удалось проверить настройки.','Settings check failed.')
    ].filter(Boolean).join(' ');
    rows(get('[data-history]'),[
      'NAT · '+d.natUsed+' / '+d.natCapacity+' · '+tr('перезапусков DNS ','DNS restarts ')+d.dnsRestarts,
      tr('Запусков ','Boots ')+d.boots+' · '+tr('сбоев ','crashes ')+d.crashes,
      tr('Последние причины','Recent reset reasons')+' · '+d.resets.map(i=>causes[i]||causes[0]).join(' → '),
      d.integrity?tr('Настройки проверены при запуске','Settings verified at startup'):''
    ]);
    started=d.test===1;
    get('[data-duration]').disabled=started;
    get('[data-start]').textContent=started?tr('Остановить','Stop'):tr('Начать испытание','Start test');
    get('[data-result]').textContent=tests[d.test]+(d.test?' · '+time(d.elapsed)+' / '+time(d.duration)+' · RAM min '+size(d.low)+' · NAT max '+d.peak+' · '+tr('без связи ','offline ')+d.offline+' '+tr('с','s'):'');
    get('[data-backup]').hidden=d.links.length<2;
    get('[data-switch]').textContent=tr('Последний переход на резерв до успешной проверки','Last failover until a successful check')+' · '+(d.failoverMs?ms(d.failoverMs):'—')+
      (d.waiting?' · '+tr('Ожидание возврата. Стабильно ','Waiting for primary. Stable for ')+d.stableSeconds+' / '+d.failbackMinutes*60+' '+tr('с','s'):'');
    const links=get('[data-links]');
    d.links.forEach((link,i)=>{
      let row=links.children[i];
      if(!row) {
        row=document.createElement('div');
        row.className='stack';
        row.append(document.createElement('div'));
        const actions=document.createElement('div');
        actions.className='row wrapline';
        const test=(op,label,prompt)=>{
          const button=document.createElement('button');
          button.type='button';
          button.className='btn';
          button.dataset[op]=i;
          button.textContent=label;
          button.onclick=()=>{
            if(confirm(prompt))send(op,{slot:i,confirmed:true});
          };
          actions.append(button);
        };
        test('speed',tr('Измерить загрузку','Test download'),tr('Скачать 512 КиБ с Cloudflare для замера? Провайдер может списать трафик.','Download 512 KiB from Cloudflare? Data charges may apply.'));
        test('upload',tr('Измерить отдачу','Test upload'),tr('Отправить 256 КиБ нулевых данных на Cloudflare по HTTPS? Провайдер может списать трафик.','Upload 256 KiB of zeros to Cloudflare over HTTPS? Data charges may apply.'));
        test('mtu',tr('Проверить MTU','Check MTU'),tr('Отправить до 18 запросов ICMP без фрагментации? Возможна тарификация. Адрес ','Send up to 18 ICMP requests with fragmentation disabled? Data charges may apply. Target ')+d.primary);
        test('portal',tr('Нужен ли вход в Wi-Fi?','Check Wi-Fi sign-in'),tr('Отправить один HTTP-запрос на connectivitycheck.gstatic.com без учётных данных? Роутер не откроет страницу входа.','Send one HTTP request to connectivitycheck.gstatic.com without credentials? The router will not open the sign-in page.'));
        row.append(actions);
        links.append(row);
      }
      rows(row.firstChild,[
        link.mode+(link.cgnat?tr(' · возможен CGNAT',' · possible CGNAT'):''),
        tr('Загрузка ','Download ')+rate(link.kbps)+' · '+tr('Отдача ','Upload ')+rate(link.upload),
        tr('Джиттер ','Jitter ')+ms(link.jitter)+' · '+tr('Задержка ','Latency ')+ms(link.idle)+' → '+ms(link.load),
        tr('Рекомендация MTU ','Suggested MTU ')+reading(link.mtu,tr('байт','bytes')),
        ...(link.mode==='wifi'&&link.portal?[portal(link.portal)]:[])
      ]);
      const [down,up,mtu,login]=row.lastChild.children;
      down.disabled=up.disabled=demo||!link.ready;
      mtu.disabled=demo||!link.mtuReady;
      login.hidden=link.mode!=='wifi';
      login.disabled=demo||!link.portalReady;
    });
    while(links.childElementCount>d.links.length) links.lastChild.remove();
  };
},{guard:{autoPower:false,powerAvailable:true,usbState:'ok',usbFailures:0,cycles:0,usbWait:0,
   samples:12,lossPerHour:2304,eta:198400,tracking:true,suspects:[{task:'httpd',growth:320,seconds:600}],
   reportHost:'',delivery:'disabled',reason:''},
   monitor:{watching:true,eth:100,frames:34858,failed:1,workers:[0,0,0,0,1,1,0,0],stalled:0,
   flags:19,samples:[23,40,31,35,22,32,200,31,0,-1,0,-1],
   channels:[[0,220,140,62],[1,178,133,70],[2,134,94,56],[3,212,118,49],[4,106,118,82],[5,63,167,37]],
   previous:[[4310,106012,32768,0,0],[4305,108012,32920,0,0]]},heapFree:139264,heapMin:88200,largest:65536,heapTrend:-211,psramFree:6210000,psramSize:8388608,appBytes:2457600,appSlot:4194304,diskFree:7813120,diskSize:8003584,nvsFree:822,nvsSize:1890,integrity:true,
 natUsed:72,natCapacity:1024,dnsRestarts:0,boots:4,crashes:0,resets:[1,3,3,1],test:2,elapsed:86400,duration:86400,low:105300,peak:148,offline:12,
 primary:'1.1.1.1',secondary:'8.8.8.8',failbackMinutes:3,failoverMs:31760,links:[{mode:'Ethernet',ready:true,mtuReady:true,kbps:26145,upload:13400,mtu:1500,jitter:3,idle:18,load:38},{mode:'4G',ready:true,mtuReady:true,kbps:9250,upload:3900,mtu:1420,jitter:11,idle:55,load:89,cgnat:true}]});
