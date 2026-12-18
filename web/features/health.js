RB.add('health','Память и связь','Memory and connection',(box,{tr,send,demo})=>{
  const get=selector=>box.querySelector(selector);
  const time=s=>Math.floor(s/3600)+' '+tr('ч','h')+' '+Math.floor(s%3600/60)+' '+tr('мин','min');
  const size=n=>Math.round(n/1024)+' '+tr('КиБ','KiB');
  const ms=n=>n>=0?n+' '+tr('мс','ms'):'—';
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
    <small>${tr('Сначала синхронизируйте часы. Для замера мобильного канала выберите его активным. Измеряются скорость загрузки и задержка TCP до и во время передачи.','Sync the clock first. Select the mobile uplink as active to test it. Measures download speed and TCP latency before and during transfer.')}</small>
    <div class="stack" data-links></div>
    <h3>${tr('Проверка доступности интернета','Internet checks')}</h3>
    <small>${tr('Два разных публичных IPv4 с открытым TCP-портом 443.','Two distinct public IPv4 addresses accepting TCP on port 443.')}</small>
    <label>${tr('Первый адрес','First address')}<input data-ip="primary" maxlength="15" inputmode="decimal"></label>
    <label>${tr('Второй адрес','Second address')}<input data-ip="secondary" maxlength="15" inputmode="decimal"></label>
    <button type="button" class="btn" data-checks>${tr('Сохранить и перезагрузить','Save and restart')}</button>`;
  const rows=(el,items)=>el.replaceChildren(...items.map(text=>Object.assign(document.createElement('div'),{textContent:text})));
  let started=false,loaded=false;
  get('[data-dns]').onclick=()=>send('dns');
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
    const links=get('[data-links]');
    d.links.forEach((link,i)=>{
      let row=links.children[i];
      if(!row) {
        row=document.createElement('div');
        row.className='stack';
        const button=document.createElement('button');
        button.type='button';
        button.className='btn';
        button.dataset.speed=i;
        button.textContent=tr('Измерить скорость','Measure speed');
        button.onclick=()=>{
          if(confirm(tr('Скачать 512 КиБ с Cloudflare для замера? Провайдер может списать трафик.','Download 512 KiB from Cloudflare? Data charges may apply.')))
            send('speed',{slot:i,confirmed:true});
        };
        row.append(document.createElement('div'),button);
        links.append(row);
      }
      const rate=link.kbps>0?link.kbps+' '+tr('кбит/с','kbit/s'):link.kbps===-1?tr('Идёт замер','Measuring'):link.kbps===-2?tr('Ошибка замера','Test failed'):'—';
      rows(row.firstChild,[
        link.mode+(link.cgnat?tr(' · возможен CGNAT',' · possible CGNAT'):'')+' · '+rate,
        tr('Джиттер ','Jitter ')+ms(link.jitter)+' · '+tr('Задержка ','Latency ')+ms(link.idle)+' → '+ms(link.load)
      ]);
      row.lastChild.disabled=demo||!link.ready;
    });
    while(links.childElementCount>d.links.length) links.lastChild.remove();
  };
},{heapFree:139264,heapMin:88200,largest:65536,heapTrend:-211,psramFree:6210000,psramSize:8388608,appBytes:2457600,appSlot:4194304,diskFree:7813120,diskSize:8003584,nvsFree:822,nvsSize:1890,integrity:true,
 natUsed:72,natCapacity:1024,dnsRestarts:0,boots:4,crashes:0,resets:[1,3,3,1],test:2,elapsed:86400,duration:86400,low:105300,peak:148,offline:12,
 primary:'1.1.1.1',secondary:'8.8.8.8',links:[{mode:'Ethernet',ready:true,kbps:26145,jitter:3,idle:18,load:38},{mode:'4G',ready:true,kbps:9250,jitter:11,idle:55,load:89,cgnat:true}]});
