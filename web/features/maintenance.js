RB.add('maintenance','Обслуживание','Maintenance',(box,{tr,send,state,demo})=>{
  box.innerHTML=`
  <h3>${tr('Проверка при запуске','Startup checks')}</h3>
  <small data-mcu></small><div data-tests></div>
  <button class="btn soft" data-run>${tr('Повторить проверку памяти','Repeat memory test')}</button>
  <details><summary>${tr('Мастер устранения неполадок','Troubleshooting wizard')}</summary>
  <div class="stack"><label>${tr('Что не работает?','What went wrong?')}
  <select name="symptom"><option>${tr('Интернет','Internet')}</option><option>${tr('Сеть Wi-Fi','Wi-Fi network')}</option><option>${tr('USB-модем','USB modem')}</option><option>${tr('Обновление','Update')}</option></select></label>
  <p data-guide></p><button class="btn soft" data-next>${tr('Следующий шаг','Next step')}</button></div></details>
  <label>${tr('День обновления пакета 4G','Mobile plan renewal day')}<input type="number" name="billingDay" min="1" max="31" required></label>
  <small>${tr('Если такого дня нет, берётся последний день месяца.','Shorter months use their final day.')}</small>
  <label>${tr('Плата Waveshare с W5500','Waveshare W5500 board')}<select name="board"><option>ESP32-S3-ETH</option><option>ESP32-S3-POE-ETH</option><option>ESP32-S3-POE-ETH-M</option></select></label>
  <small>${tr('Проверьте разводку SPI2. MISO 12, MOSI 11, SCLK 13, CS 14, INT 10, RST 9. Модель платы указывается вручную.','Check SPI2 wiring. MISO 12, MOSI 11, SCLK 13, CS 14, INT 10, RST 9. Select the board manually.')}</small>
  <label>${tr('Канал проверки обновлений','Update checks')}<select name="releaseChannel"><option>${tr('Стабильные','Stable')}</option><option>${tr('Включая тестовые','Include prereleases')}</option></select></label>
  <button class="btn primary" data-apply>${tr('Сохранить и перезапустить','Save and restart')}</button>
  <h3>${tr('Локальные копии','Local restore points')}</h3>
  <small>${tr('Копии зашифрованы ключом устройства. Сброс кнопкой удалит их. Экспортируйте отдельную копию перед прошивкой.','Encrypted with the device key. A physical reset deletes the copies. Export a separate backup before flashing.')}</small>
  <div data-slots class="stack"></div>
  <h3>${tr('Ночная установка','Night installation')}</h3>
  <small>${tr('Один запуск в течение выбранного часа по времени роутера. Потребуется интернет. Сохраните копию настроек.','One attempt during the next selected hour in router time. Internet required. Save your settings first.')}</small>
  <div class="stack" data-plan>
  <label>${tr('Точный тег версии','Exact release tag')}<input name="nightTag" placeholder="v2.8.0" maxlength="29" autocapitalize="off" spellcheck="false"></label>
  <label>${tr('Начало установки','Start time')}<select name="nightHour">${[0,1,2,3,4,5].map(h=>'<option>0'+h+':00</option>').join('')}</select></label>
  <button class="btn" data-schedule>${tr('Назначить установку','Schedule installation')}</button>
  </div>
  <small data-due></small><button class="btn soft" data-cancel hidden>${tr('Отменить установку','Cancel installation')}</button>`;
  const el=s=>box.querySelector(s);
  const field=name=>el('[name='+name+']');
  const button=name=>el('[data-'+name+']');
  let first=true, latest={}, step=0;
  field('nightHour').selectedIndex=3;
  button('run').onclick=()=>send('check');
  button('apply').onclick=()=>{
    if(field('billingDay').reportValidity() && confirm(tr('Перезапустить роутер и подтвердить настройки за 3 минуты?','Restart and confirm settings within 3 minutes?')))
      send('settings',{day:Number(field('billingDay').value),board:field('board').selectedIndex,testing:!!field('releaseChannel').selectedIndex});
  };
  const slots=[0,1,2].map(i=>{
    const item=document.createElement('div');
    item.className='row wrapline';
    item.innerHTML='<b>№ '+(i+1)+'</b><button class="btn soft">'+tr('Сохранить','Save')+'</button><button class="btn">'+tr('Вернуть','Restore')+'</button>';
    button('slots').append(item);
    const [save,load]=item.querySelectorAll('button');
    save.onclick=()=>confirm(tr('Записать настройки поверх выбранной копии?','Replace this copy with the current settings?')) && send('snapshot',{slot:i,confirmed:true});
    load.onclick=()=>confirm(tr('Вернуть настройки и прежний пароль? Подтвердите за 3 минуты.','Restore settings and the previous password? Confirm within 3 minutes.')) && send('restore',{slot:i,confirmed:true});
    return load;
  });
  button('schedule').onclick=()=>{
    const tag=field('nightTag').value.trim();
    if(!/^v\d+\.\d+\.\d+(-rc\d+)?$/.test(tag) || (!latest.testing && tag.includes('-rc'))) {
      field('nightTag').setCustomValidity(tr('Введите новый тег из выбранного канала','Enter a newer tag from the chosen channel'));
      field('nightTag').reportValidity(); return;
    }
    const allowUnsigned=latest.policy==='open';
    const label=allowUnsigned?tr('Установить без цифровой подписи с GitHub и перезагрузить?','Install unsigned from GitHub and reboot?'):tr('Установить подписанную версию и перезагрузить?','Install the signed image and reboot?');
    if(confirm(tag+' · '+label)) send('schedule',{tag,hour:field('nightHour').selectedIndex,allowUnsigned,confirmed:true});
  };
  field('nightTag').oninput=()=>field('nightTag').setCustomValidity('');
  button('cancel').onclick=()=>send('cancel');
  function guide(){
    const s=state()||{};
    const paths=[
      [s.mobileBlocked ? tr('Проверьте лимит и роуминг в настройках 4G.','Check the mobile cap and roaming.') :
       !s.connected ? tr('Проверьте кабель и получение IP по DHCP.','Check the cable and DHCP lease.') :
       s.gatewayOk===false ? tr('Шлюз не отвечает. Проверьте основной роутер.','Gateway unreachable. Check the upstream router.') :
       s.dnsOk===false ? tr('DNS не отвечает. Проверьте выбранный сервер и время для DoH.','DNS is down. Check the resolver and time for DoH.') :
       tr('Запустите диагностику в разделе «Система».','Run diagnostics under System.'),
       tr('Проверьте правила доступа, VPN и резервный канал.','Check access rules, VPN and the backup link.')],
      [tr('Сверьте имя сети и расписание. Проверьте уровень сигнала рядом с роутером.','Check SSID and schedule. Test close to the router.'),
       tr('Запустите поиск сетей и выберите наименее загруженный канал.','Scan and select a less congested channel.')],
      [tr('Откройте «USB-модем и SIM» и проверьте регистрацию и уровень сигнала.','Check registration and signal under USB modem and SIM.'),
       tr('Проверьте APN, режим USB и питание модема под нагрузкой.','Check APN, USB mode and power under load.')],
      [!latest.slot || !latest.external ? tr('Проверьте таблицу разделов и PSRAM.','Check partitions and PSRAM.') :
       !s.clock ? tr('Дождитесь синхронизации часов.','Wait for clock synchronization.') : tr('Сверьте модель, версию и выбранный канал.','Verify model, version and channel.'),
       tr('Сверьте SHA-256 из релиза и наличие подписи для закреплённого ключа.','Check the release SHA-256 and signature for your pinned key.')]];
    const steps=paths[field('symptom').selectedIndex];
    button('guide').textContent=(step+1)+' / '+steps.length+' · '+steps[step];
    button('next').textContent=step?tr('Сначала','Start over'):tr('Следующий шаг','Next step');
  }
  field('symptom').onchange=()=>{step=0;guide()};
  button('next').onclick=()=>{step=1-step;guide()};
  return data=>{
    latest=data;
    if(first){
      field('billingDay').value=data.day;
      field('board').selectedIndex=data.board;
      field('releaseChannel').selectedIndex=data.testing?1:0;
      first=false;
    }
    button('mcu').textContent='ESP32-S3 rev '+Math.floor(data.chip/100)+'.'+data.chip%100+' · Flash '+Math.round(data.flash/1048576)+' MiB · PSRAM '+Math.round(data.psram/1048576)+' MiB';
    button('tests').textContent=[['internal','RAM'],['external','PSRAM'],['heap',tr('Куча','Heap')],['slot','OTA']].map(([k,name])=>name+' '+(data[k]?'✓':'×')).join(' · ');
    slots.forEach((b,i)=>b.disabled=!!data.due || !data.copies?.[i]);
    button('apply').disabled=!!data.due;
    button('plan').hidden=!!data.due;
    button('schedule').disabled=!['open','signed'].includes(data.policy) || !state()?.clock;
    button('cancel').hidden=!data.due;
    button('due').textContent=data.due?data.tag+' · '+new Date(data.due*1000).toLocaleString()+' '+tr('(время браузера)','(browser time)'):
      ({missed:tr('Время пропущено','Window missed'),failed:tr('Не удалось запустить установку','Could not start'),started:tr('См. обновление прошивки','See firmware update')})[data.last]||'';
    guide();
  };
},{day:1,board:0,testing:true,chip:2,flash:16777216,psram:8388608,internal:true,external:true,heap:true,slot:true,copies:[true,false,false],policy:'open'});
