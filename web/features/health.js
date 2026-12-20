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
    <h3>${tr('Работа системы','System health')}</h3>
    <div data-history class="stack"></div>
    <button type="button" class="btn" data-dns>${tr('Перезапустить DNS','Restart DNS relay')}</button>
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
  return d=>{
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
},{heapFree:139264,heapMin:88200,largest:65536,heapTrend:-211,psramFree:6210000,psramSize:8388608,appBytes:2457600,appSlot:4194304,diskFree:7813120,diskSize:8003584,nvsFree:822,nvsSize:1890,integrity:true,
 natUsed:72,natCapacity:1024,dnsRestarts:0,boots:4,crashes:0,resets:[1,3,3,1],test:2,elapsed:86400,duration:86400,low:105300,peak:148,offline:12,
 primary:'1.1.1.1',secondary:'8.8.8.8',failbackMinutes:3,failoverMs:31760,links:[{mode:'Ethernet',ready:true,mtuReady:true,kbps:26145,upload:13400,mtu:1500,jitter:3,idle:18,load:38},{mode:'4G',ready:true,mtuReady:true,kbps:9250,upload:3900,mtu:1420,jitter:11,idle:55,load:89,cgnat:true}]});
