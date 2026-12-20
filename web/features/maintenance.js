RB.add('maintenance','Обслуживание','Maintenance',(box,{tr,send,state,demo})=>{
  const copies=[0,1,2].map(i=>'<option value="'+i+'">№ '+(i+1)+'</option>').join('');
  const settings={
    ap_channel:[tr('Канал Wi-Fi','Wi-Fi channel'),13],
    ap_hidden:[tr('Скрывать сеть','Hide SSID'),1],
    sta_ttl:['TTL',255],
    tx_power:[tr('Мощность, дБм','TX power, dBm'),20,'0 / 2–20',2],
    wd_s:[tr('Перезапуск при потере связи, с','Reconnect watchdog, s'),65535,'0 / 60–65535',60]
  };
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
  <small>${tr('Пробное восстановление распакует копию в отдельной области RAM. Записи в настройки и перезапуска не будет.','Restore a test copy in isolated RAM without saving settings or rebooting.')}</small>
  <div data-rehearsals class="row wrapline"></div>
  <small data-restore-report role="status"></small>
  <small data-edit-due hidden></small>
  <div class="stack" data-scheduled-rows hidden></div>
  <button class="btn soft" data-cancel-edits hidden>${tr('Отменить изменение настроек','Cancel scheduled changes')}</button>
  <details data-edits><summary>${tr('Сравнить и применить выборочно','Compare and apply selected settings')}</summary>
  <div class="stack">
    <small>${tr('Показаны только разрешённые поля. Пароли и профили останутся без изменений.','Only approved fields are shown. Passwords and profiles stay unchanged.')}</small>
    <label>${tr('Сравнить','Compare')}<select name="compareFrom"><option value="3">${tr('Текущие настройки','Current settings')}</option>${copies}</select></label>
    <label>${tr('С чем сравнить','With')}<select name="copyTarget">${copies}<option value="3">${tr('Ввести новые значения','Enter new values')}</option></select></label>
    <button class="btn soft" data-compare>${tr('Сравнить копии','Compare copies')}</button>
    <div data-diff class="stack"></div>
    <div data-manual class="stack" hidden>
      <small>${tr('Оставьте поле пустым, чтобы ничего не менять. Ноль возвращает заводское значение.','Leave fields blank to keep current values. Zero selects the default.')}</small>
      ${Object.entries(settings).map(([key,[label,max,range]])=>`<label>${label} · ${range||'0–'+max}<input name="edit_${key}" type="number" min="0" max="${max}"></label>`).join('')}
    </div>
    <button class="btn soft" data-preview hidden>${tr('Проверить изменения','Preview changes')}</button>
    <div data-ready class="stack tile" hidden>
      <b>${tr('Изменения после перезапуска','Changes after restart')}</b>
      <div data-review class="stack"></div>
      <div data-approve class="stack">
        <small>${tr('После перезагрузки подтвердите настройки в течение 3 минут, иначе роутер вернёт прежние.','Confirm within 3 minutes of reboot or the previous settings will return.')}</small>
        <button class="btn primary" data-apply-now>${tr('Применить сейчас','Apply now')}</button>
        <small data-sync></small>
        <label>${tr('Применить один раз по UTC','Apply once in UTC')}<input name="applyAt" type="datetime-local" required></label>
        <button class="btn" data-apply-later>${tr('Назначить изменение','Schedule changes')}</button>
      </div>
    </div>
  </div></details>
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
    const trial=document.createElement('button');
    trial.className='btn soft';trial.dataset.rehearse=i;trial.type='button';
    trial.textContent=tr('Проверить № ','Check #')+(i+1);
    trial.onclick=async()=>{
      const output=button('restore-report');
      output.textContent='…';
      const result=await send('rehearse',{slot:i});
      output.textContent=result?.restored!=null?
        tr('В RAM восстановлено записей · ','Restored in RAM · ')+result.restored:
        tr('Не удалось проверить копию.','Could not verify this copy.');
    };
    button('rehearsals').append(trial);
    return load;
  });
  const from=field('compareFrom'), target=field('copyTarget'), at=field('applyAt');
  const utc=seconds=>new Date(seconds*1000).toISOString().slice(0,16).replace('T',' ')+' UTC';
  let prepared;
  function invalidate(){
    prepared=null;
    button('ready').hidden=true;
    button('preview').disabled=target.value!=='3' && !button('diff').querySelector(':checked');
  }
  function selectPair(){
    const manual=target.value==='3';
    if(manual) from.value='3';
    from.disabled=manual;
    button('compare').hidden=button('diff').hidden=manual;
    button('compare').disabled=target.value===from.value || !latest.copies?.[target.value];
    button('manual').hidden=!manual;
    button('preview').hidden=!manual;
    button('diff').replaceChildren();
    invalidate();
  }
  from.onchange=target.onchange=selectPair;
  button('diff').onchange=invalidate;
  button('manual').oninput=e=>{e.target.setCustomValidity('');invalidate()};
  function rows(container,report,selectable){
    container.replaceChildren();
    for(const {key,before,after} of report.rows){
      if(!Object.hasOwn(settings,key)) continue;
      const line=document.createElement(selectable?'label':'div');
      if(selectable){
        const check=document.createElement('input');
        check.type='checkbox';
        check.value=key;
        line.append(check);
      }
      line.append(settings[key][0]+' · '+before+' → '+after);
      container.append(line);
    }
    if(!report.rows.length) container.append(tr('В доступных полях нет изменений.','No changes to approved fields.'));
    if(report.hidden) container.append(tr('Другие изменённые записи · ','Other changed records · ')+report.hidden);
  }
  button('compare').onclick=async()=>{
    selectPair();
    const report=await send('compare',{from:+from.value,slot:+target.value});
    if(!report) return;
    const canSelect=from.value==='3';
    rows(button('diff'),report,canSelect);
    button('preview').hidden=!canSelect || !report.rows.length;
  };
  button('preview').onclick=async()=>{
    invalidate();
    const manual=target.value==='3';
    const fields=manual?{}:Array.from(button('diff').querySelectorAll(':checked'),c=>c.value);
    if(manual) for(const key in settings){
      const input=field('edit_'+key);
      if(input.value && +input.value && +input.value<(settings[key][3]||1))
        input.setCustomValidity(tr('Значение вне диапазона','Value out of range'));
      if(!input.reportValidity()) return;
      if(input.value) fields[key]=+input.value;
    }
    if(!Object.keys(fields).length){
      const input=field('edit_ap_channel');
      input.setCustomValidity(tr('Заполните хотя бы одно поле','Enter at least one value'));
      input.reportValidity();
      input.setCustomValidity('');
      return;
    }
    const request={slot:+target.value,fields};
    const report=await send('preview',request);
    if(!report) return;
    rows(button('review'),report,false);
    button('ready').hidden=false;
    button('approve').hidden=!report.rows.length;
    if(report.rows.length) prepared={...request,revision:report.revision,confirmed:true};
  };
  async function apply(later){
    if(!prepared) return;
    const request={...prepared};
    if(later){
      at.setCustomValidity('');
      if(!at.reportValidity()) return;
      request.at=Date.parse(at.value+'Z')/1000;
      const delta=request.at-Date.now()/1000;
      if(!(delta>=60 && delta<=30*86400)){
        at.setCustomValidity(tr('Выберите время от 1 минуты до 30 суток вперёд.','Choose a time 1 minute to 30 days ahead.'));
        at.reportValidity();
        return;
      }
    }
    const when=later?utc(request.at):tr('Сейчас','Now');
    if(confirm(when+' · '+tr('Перезапустить и подтвердить в течение 3 минут?','Restart and confirm within 3 minutes?'))){
      invalidate();
      await send(later?'scheduleSettings':'applySettings',request);
    }
  }
  button('apply-now').onclick=()=>apply(false);
  button('apply-later').onclick=()=>apply(true);
  button('cancel-edits').onclick=()=>send('cancelSettings');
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
    const locked=!!(data.due || data.settingsDue);
    slots.forEach((b,i)=>{
      b.disabled=locked || !data.copies?.[i];
      el('[data-rehearse="'+i+'"]').disabled=!!demo || !data.copies?.[i];
      from.options[i+1].disabled=target.options[i].disabled=!data.copies?.[i];
    });
    if(target.value!=='3' && !data.copies?.[target.value]){
      const index=data.copies?.findIndex(Boolean)??-1;
      target.value=String(index<0?3:index);
      selectPair();
    }
    button('apply').disabled=locked;
    button('apply-now').disabled=locked;
    button('apply-later').disabled=locked || !data.settingsClock;
    button('sync').textContent=data.settingsClock?
      tr('Через 1 минуту – 30 суток. Окно 5 минут.','Choose 1 minute to 30 days ahead. The window lasts 5 minutes.'):
      tr('Для расписания дождитесь синхронизации SNTP.','Wait for SNTP synchronization before scheduling.');
    button('cancel-edits').hidden=button('scheduled-rows').hidden=!data.settingsDue;
    if(data.settingsDue && data.settingsRows) rows(button('scheduled-rows'),{rows:data.settingsRows},false);
    button('edit-due').textContent=data.settingsDue?tr('Изменение настроек · ','Settings change · ')+utc(data.settingsDue):
      ({settingsMissed:tr('Время изменения пропущено','Settings window missed'),settingsFailed:tr('Настройки изменились или возникла ошибка','Settings changed or application failed')})[data.last]||'';
    button('edit-due').hidden=!button('edit-due').textContent;
    button('plan').hidden=!!data.due;
    button('schedule').disabled=locked || !['open','signed'].includes(data.policy) || !state()?.clock;
    button('cancel').hidden=!data.due;
    button('due').textContent=data.due?data.tag+' · '+new Date(data.due*1000).toLocaleString()+' '+tr('(время браузера)','(browser time)'):
      ({missed:tr('Время пропущено','Window missed'),failed:tr('Не удалось запустить установку','Could not start'),started:tr('См. обновление прошивки','See firmware update')})[data.last]||'';
    guide();
  };
},{day:1,board:0,testing:true,chip:2,flash:16777216,psram:8388608,internal:true,external:true,heap:true,slot:true,settingsClock:true,copies:[true,false,false],policy:'open'});
