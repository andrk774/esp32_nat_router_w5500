RB.add('modem','USB-модем и SIM','USB modem and SIM',(box,{tr,send,demo,refresh})=>{
  const carriers=[
    [tr('Профиль модема','Modem default'),''],
    [tr('МТС','MTS'),'internet.mts.ru'],
    [tr('МегаФон','MegaFon'),'internet'],
    [tr('билайн','Beeline'),'internet.beeline.ru'],
    ['t2','internet.tele2.ru'],
    ['Yota','internet.yota'],
    [tr('Ростелеком','Rostelecom'),'internet.rtk.ru'],
    [tr('Т-Мобайл','T-Mobile RU'),'m.tinkoff']
  ];
  box.innerHTML=`
    <strong data-id="at"></strong>
    <div class="tile stack">
      <strong data-id="network" style="overflow-wrap:anywhere"></strong>
      <small data-id="mvno"></small>
      <div data-id="cell"></div>
      <div data-id="signal"></div>
      <small data-id="diagnosis" role="status"></small>
    </div>
    <strong>${tr('Настройка антенны','Antenna alignment')}</strong>
    <meter data-id="meter" min="0" max="100" value="0" style="width:100%" aria-label="${tr('Сила сигнала','Signal strength')}"></meter>
    <small data-id="peak"></small>
    <button class="btn soft" data-id="align" type="button" aria-pressed="false"></button>
    <small>${tr('Поворачивайте антенну медленно. Чем выше и чаще звук, тем сильнее сигнал. Режим работает три минуты, пока эта панель открыта.',
      'Turn the antenna slowly. Higher, faster beeps mean a stronger signal. Alignment runs for three minutes while this panel is visible.')}</small>
    <small data-id="recovery"></small>
    <label>${tr('APN российских операторов для PPP','Russian carriers’ APNs for PPP')}
      <select name="carrier"></select>
    </label>
    <button class="btn soft" type="button" data-id="copy">${tr('Подставить APN в настройки сети','Fill in APN in Network settings')}</button>
    <small>${tr('Сверьте APN с тарифом перед сохранением. В настройках сети можно включить автоматический перезапуск при сбоях.',
      'Check the APN for your plan before saving. Enable automatic restart on failure in Network settings.')}</small>
    <small data-id="detected"></small>
    <small data-id="validation" role="status"></small>
    <label><input type="checkbox" name="autoApn">${tr('Настраивать APN автоматически','Configure APN automatically')}</label>
    <small>${tr('Только для PPP с отдельным портом AT в домашней сети. Оставьте APN в настройках сети пустым. Введённое вручную значение имеет приоритет. Автонастройка меняет профиль модема.',
      'PPP with a dedicated AT port on the home network only. Leave the network APN blank. A manual APN takes priority. Automatic setup changes the modem profile.')}</small>
    <small>${tr('Роутер проверяет интернет и DNS через модем. При сбое возможна одна повторная попытка с перезапуском USB на слот за загрузку. Настроить разные APN можно в «LTE и тарифы SIM».',
      'The router tests internet and DNS via the modem. A failure can trigger one USB restart per slot per boot. Set separate APNs in LTE and SIM plans.')}</small>
    <label><input type="checkbox" name="homeOnly">${tr('Запретить мобильный интернет в роуминге','Block mobile data while roaming')}</label>
    <small>${tr('Без подтверждения домашней сети мобильный интернет блокируется, в том числе через RNDIS и ECM. Проверка каждые 5 с. При смене сети возможны расходы. Для полной защиты подключите запрет у оператора.',
      'Without verified home registration, mobile data is blocked, including RNDIS and ECM. Checks run every 5 s. Charges are possible during handover. Ask your carrier to block roaming for full protection.')}</small>
    <button class="btn" data-id="policy" type="button">${tr('Сохранить APN и роуминг','Save APN and roaming options')}</button>
    <label>${tr('Баланс SIM через USSD','SIM balance via USSD')}
      <select name="preset">
        <option value="0">${tr('Отключено','Off')}</option>
        <option value="1">*100# · ${tr('МТС, МегаФон, Yota','MTS, MegaFon, Yota')}</option>
        <option value="2">*102# · ${tr('билайн','Beeline')}</option>
        <option value="3">*105# · t2</option>
      </select>
    </label>
    <small>${tr('Проверьте код у оператора. Сохраните его для кнопки баланса в Telegram. Для разового запроса сохранение не требуется.',
      'Verify the code with your carrier. Save it to enable the Telegram balance button. A one-time check uses your current selection.')}</small>
    <div class="row wrapline">
      <button class="btn" data-id="balance" type="button">${tr('Запросить баланс','Check balance')}</button>
      <button class="btn soft" data-id="save" type="button">${tr('Сохранить код','Save code')}</button>
    </div>
    <label>${tr('Разовый запрос остатков по USSD','One-time data check via USSD')}
      <select name="dataCode">
        <option value="11">*100*1#</option>
        <option value="12">*558#</option>
        <option value="13">*155*0#</option>
      </select>
    </label>
    <button class="btn soft" data-id="package" type="button">${tr('Проверить пакет','Check allowance')}</button>
    <small>${tr('Проверьте код у оператора. При одном значении в МБ или ГБ панель покажет его в МиБ. Сверьте смысл с текстом ответа.',
      'Check the code with your carrier. A single MB or GB value is shown in MiB. Check what it means against the original reply.')}</small>
    <strong>${tr('Входящие SMS','SMS inbox')}</strong>
    <small data-id="storage"></small>
    <div class="row wrapline">
      <label>${tr('Ячейка','Slot')}<input name="slot" type="number" value="1" min="1" max="9999" step="1" required></label>
      <button class="btn soft" data-id="sms" type="button">${tr('Прочитать SMS','Read SMS')}</button>
    </div>
    <button class="btn soft" data-id="find" type="button">${tr('Найти первое SMS в 8 ячейках, начиная с указанной','Find first SMS in up to 8 slots starting here')}</button>
    <small>${tr('Модем может пометить сообщение как прочитанное. Части длинного SMS хранятся отдельно.',
      'Reading can mark a message as read. Long messages occupy separate slots.')}</small>
    <strong>${tr('Отправка SMS','Send SMS')}</strong>
    <label>${tr('Номер с кодом страны','International phone number')}
      <input name="smsPhone" type="tel" placeholder="+79001234567" dir="ltr" autocomplete="off" maxlength="16" pattern="[+][1-9][0-9]{7,14}" required>
    </label>
    <label>${tr('Сообщение','Message')}
      <textarea name="smsText" rows="3" maxlength="70" dir="auto" autocomplete="off" spellcheck="false" required></textarea>
    </label>
    <small>${tr('Одно SMS до 70 символов без эмодзи. Оператор может взимать плату.','One SMS up to 70 characters without emoji. Carrier charges may apply.')}</small>
    <button class="btn" data-id="send" type="button"></button>
    <div class="private" data-id="reply" role="status" style="white-space:pre-wrap;overflow-wrap:anywhere" dir="auto"></div>
    <button class="btn soft" data-id="clear" type="button" hidden>${tr('Скрыть ответ','Hide reply')}</button>
    <strong>${tr('Диапазоны LTE','LTE bands')}</strong>
    <small data-id="mask"></small>
    <div class="row wrapline">
      <select name="band" aria-label="LTE">
        <option value="0">${tr('Все доступные','All available')}</option>
      </select>
      <button class="btn soft" data-id="band" type="button">${tr('Задать диапазон','Set band')}</button>
    </div>
    <small>${tr('Только Quectel EC25. Новая маска вступит в силу при следующем включении модема. Для восстановления связи выберите все диапазоны и снова выключите и включите модем.',
      'Quectel EC25 only. The new mask takes effect on the next modem boot. To restore service, choose all bands and power-cycle the modem again.')}</small>`;
  const el=id=>box.querySelector('[data-id="'+id+'"]');
  const field=name=>box.querySelector('[name="'+name+'"]');
  const preset=field('preset'), slot=field('slot'), band=field('band'), carrier=field('carrier');
  for(const [name,value] of carriers) carrier.add(new Option(name+(value?' · '+value:''),value));
  for(const b of [1,3,7,8,20,28,38,40]) band.add(new Option('B'+b,String(b)));
  const apn=document.querySelector('#networkForm input[name=apn]');
  el('copy').disabled=!apn || demo;
  el('copy').onclick=()=>{
    apn.value=carrier.value;
    apn.dispatchEvent(new Event('input',{bubbles:true}));
    location.hash='network';
    setTimeout(()=>apn.focus(),150);
  };
  const automatic=field('autoApn'), guard=field('homeOnly');
  const phone=field('smsPhone'), body=field('smsText');
  let initial=true, pending=null, reading=false, timer, state={}, picked=false;
  carrier.onchange=()=>{picked=true;};
  guard.onchange=automatic.onchange=()=>controls();
  el('policy').onclick=()=>{
    if(confirm(tr('Сохранить параметры модема и перезагрузить роутер? Подтвердите настройки после перезагрузки.',
                  'Save modem options and restart? Confirm the settings after reboot.')))
      send('policy',{homeOnly:guard.checked,autoApn:automatic.checked});
  };
  const diagnoses={
    disabled:tr('Выберите USB-модем как основной или резервный канал в настройках сети.','Select a USB modem as the main or backup uplink in Network.'),
    sim:tr('SIM не обнаружена. Отключите питание и проверьте установку карты.','SIM missing. Turn off power and check the card.'),
    pin:tr('Требуется PIN. Отключите запрос PIN в телефоне.','PIN required. Disable the SIM PIN prompt using a phone.'),
    puk:tr('SIM заблокирована. Обратитесь к оператору за PUK.','SIM locked. Ask your carrier for the PUK.'),
    denied:tr('Сеть отказала в регистрации. Проверьте активацию SIM и ограничения тарифа.','Registration denied. Check SIM activation and plan restrictions.'),
    searching:tr('Поиск сети. Проверьте антенну и доступность выбранного диапазона.','Searching for service. Check the antenna and the selected band.'),
    unregistered:tr('Нет регистрации LTE. Проверьте покрытие и SIM.','LTE registration unavailable. Check coverage and SIM.'),
    roaming:tr('Роуминг. Мобильный интернет заблокирован.','Roaming. Mobile data blocked.'),
    unverified:tr('Домашняя сеть не подтверждена. Мобильный интернет заблокирован. Нужен ответ AT+CEREG от PPP-модема.','Home registration unverified. Mobile data blocked. A PPP modem must report AT+CEREG.'),
    spend:tr('Мобильная связь приостановлена. Проверьте предел расходов в «LTE и тарифы SIM», часы и статистику.',
      'Mobile data paused. Check the spending cap in LTE and SIM plans, clock and statistics.'),
    quota:tr('Исчерпан лимит мобильного трафика. Проверьте расход за период.','Mobile data quota reached. Check billing cycle usage.'),
    usb:tr('Нет IP. Проверьте режим USB, кабель передачи данных и питание модема.','No IP. Check USB mode, data cable and modem power.'),
    ppp:tr('PPP не получил IP. Сверьте APN с тарифом, проверьте баланс и услугу передачи данных.','PPP has no IP. Check plan APN, balance and data service.'),
    upstream:tr('IP получен, но узлы проверки недоступны. Проверьте пакет трафика и ограничения оператора.','IP assigned but test hosts are unreachable. Check data allowance and carrier restrictions.'),
    dns:tr('Интернет доступен по IP, но DNS не отвечает. Проверьте адрес DNS в настройках сети.','IP connectivity works but DNS failed. Check the DNS address in Network.'),
    weak:tr('Слабый сигнал. Переставьте антенну и сравните уровень.','Weak signal. Move the antenna and compare readings.'),
    testing:tr('Идёт проверка мобильного интернета…','Checking mobile connectivity…'),
    ok:tr('Мобильный интернет и DNS доступны.','Mobile internet and DNS are reachable.')
  };

  let audio, alignment, tick, nextTone=0, nextPoll=0;
  function strength(){
    const lte=Number.isFinite(state.rsrp);
    const dbm=lte?state.rsrp:state.rssi;
    if(!Number.isFinite(dbm)) return null;
    const level=(dbm+(lte?125:113))/(lte?50:55);
    return {key:lte?'RSRP':'RSSI',dbm,level:Math.min(1,Math.max(0,level))};
  }
  function stop(){
    clearInterval(tick);
    alignment=null;
    if(audio){ void audio.close(); audio=null; }
    el('peak').textContent='';
    controls();
  }
  function sound(){
    const now=Date.now();
    if(!alignment) return;
    if(now>=alignment.end || !box.isConnected || !box.getClientRects().length ||
       document.hidden || state.session!==alignment.session || !state.at) return stop();
    if(now>=nextPoll){
      nextPoll=now+1850;
      refresh?.();
    }
    const s=strength();
    if(!s || now-alignment.updated>8000){
      el('peak').textContent=tr('Ожидание свежего замера…','Waiting for a fresh sample…');
      return;
    }
    if(s.key!==alignment.key) { alignment.key=s.key; alignment.best=s.dbm; }
    alignment.best=Math.max(alignment.best,s.dbm);
    el('peak').textContent=s.key+' '+s.dbm+' dBm · '+tr('лучший','best')+' '+alignment.best+' dBm'+
        (audio?.state==='running'?'':tr(' · звук недоступен',' · audio unavailable'));
    if(now<nextTone || audio?.state!=='running') return;
    const tone=audio.createOscillator(), gain=audio.createGain(), t=audio.currentTime;
    tone.frequency.value=320+850*s.level;
    gain.gain.setValueAtTime(0,t);
    gain.gain.linearRampToValueAtTime(.06,t+.012);
    gain.gain.linearRampToValueAtTime(0,t+.11);
    tone.connect(gain).connect(audio.destination);
    tone.start(t);
    tone.stop(t+.12);
    nextTone=now+1100-850*s.level;
  }
  el('align').onclick=async()=>{
    if(alignment){
      stop();
      await send('align',{enabled:false});
      return;
    }
    const session=state.session;
    try {
      audio=new (window.AudioContext || window.webkitAudioContext)();
      void audio.resume().catch(()=>{});
    } catch { audio=null; }
    const result=await send('align',{enabled:true});
    if(!result?.ok) return stop();
    alignment={session,end:Date.now()+180000,updated:0,sample:state.sample};
    nextPoll=Date.now()+1800;
    nextTone=0;
    tick=setInterval(sound,125);
    controls();
  };
  function clear(){
    clearTimeout(timer);
    el('reply').textContent='';
    el('clear').hidden=true;
  }
  el('clear').onclick=clear;
  function controls(){
    const locked=demo || !!state.busy || !!pending || reading;
    el('policy').disabled=locked || (guard.checked===!!state.homeOnly && automatic.checked===!!state.autoApn);
    el('align').disabled=!alignment && (locked || !state.at);
    el('align').textContent=alignment?tr('Остановить настройку','Stop alignment'):tr('Начать настройку со звуком','Start alignment with sound');
    el('align').setAttribute('aria-pressed',String(!!alignment));
    el('send').disabled=locked || !state.at || !state.session || !!state.cooldown;
    el('send').textContent=tr('Отправить SMS','Send SMS')+(state.cooldown?' · '+state.cooldown+tr(' с',' s'):'');
    phone.disabled=body.disabled=locked || !state.at;
    el('sms').disabled=el('find').disabled=slot.disabled=locked || !state.slots;
    el('balance').disabled=locked || !state.at || !Number(preset.value);
    el('package').disabled=locked || !state.at || !state.session;
    band.disabled=el('band').disabled=locked || !state.bands;
    el('save').disabled=locked || Number(preset.value)===state.preset;
  }
  preset.onchange=controls;
  async function request(op,fields){
    clear();
    pending={op,find:fields.find};
    controls();
    const result=await send(op,fields);
    if(!result?.ticket) {
      pending=null;
      if(op==='send') el('reply').textContent=uncertain;
    }
    else {
      pending.ticket=result.ticket;
      if(op==='send') phone.value=body.value='';
      el('reply').textContent=tr('Ожидание ответа модема…','Waiting for the modem…');
    }
    controls();
  }
  const uncertain=tr('Отправка SMS не подтверждена. Перед повтором проверьте, не было ли списания.',
                     'SMS submission unconfirmed. Check for a charge before trying again.');
  body.oninput=()=>body.setCustomValidity('');
  el('send').onclick=()=>{
    body.setCustomValidity(!body.value.trim() || /[\u0000-\u0009\u000b\u000c\u000e-\u001f\u007f-\u009f\ud800-\udfff\ufffe\uffff]/.test(body.value)
      ?tr('Введите текст без эмодзи и управляющих символов.','Enter text without emoji or control characters.'):'');
    if(!phone.reportValidity() || !body.reportValidity()) return;
    if(confirm(tr('Отправить одно платное SMS на номер ','Send one potentially billable SMS to ')+phone.value+'?\n\n'+body.value))
      request('send',{phone:phone.value,text:body.value,confirm:true,session:state.session});
  };
  el('balance').onclick=()=>request('balance',{preset:Number(preset.value)});
  el('package').onclick=()=>{
    const selected=field('dataCode');
    if(confirm(selected.selectedOptions[0].text+' · '+tr('Проверили код у оператора? Возможны расходы. Отправить USSD?',
      'Verified this code with your carrier? Charges may apply. Send USSD?')))
      request('package',{preset:Number(selected.value),session:state.session,confirm:true});
  };
  el('save').onclick=()=>send('save',{preset:Number(preset.value)});
  el('sms').onclick=()=>{ if(slot.reportValidity()) request('sms',{slot:Number(slot.value)}); };
  el('find').onclick=()=>{ if(slot.reportValidity()) request('sms',{slot:Number(slot.value),find:true}); };
  el('band').onclick=()=>{
    if(confirm(tr('Выбранный диапазон может оказаться недоступным в вашей сети. Изменить настройку самого модема?',
                  'The chosen band may have no coverage. Change the setting on the modem itself?')))
      request('band',{band:Number(band.value)});
  };
  async function collect(){
    reading=true;
    controls();
    const {ticket,op,find}=pending;
    const result=await send('result',{ticket});
    reading=false;
    if(!result?.pending){
      pending=null;
      let text;
      if(op==='send') text=result?.success
        ?tr('Модем подтвердил отправку SMS. Доставка не проверялась.','Modem accepted the SMS. Delivery is unverified.')
        :uncertain;
      else if(!result?.success) text=op==='sms'
        ? tr('Пустая ячейка или неподдерживаемое SMS. Проверьте следующую ячейку.','Empty slot or unsupported SMS. Try the next slot.')
        : tr('Модем не подтвердил запрос. Проверьте поддержку команды и подключение SIM.','Request not confirmed. Check command support and the SIM connection.');
      else if(op==='band') text=tr('Диапазон сохранён в модеме.','Band saved on the modem.');
      else if(op==='sms'){
        text=result.from+(result.unread?tr(' · новое',' · new'):'')+'\n'+result.text;
        if(result.tariffChange) text+='\n\n'+tr('Возможно, условия тарифа изменились. Сверьте их с оператором.',
          'Possible plan change. Verify the terms with your carrier.');
      } else {
        text=result.text;
        if(Number.isFinite(result.dataBytes)) text+='\n\n'+tr('Распознан объём, МиБ','Detected data, MiB')+
          ' · '+Number((result.dataBytes/1048576).toFixed(2));
        if(op==='package' && Number.isFinite(result.localBytes) && Number.isFinite(result.difference)){
          const mib=bytes=>Number((bytes/1048576).toFixed(2))+' '+tr('МиБ','MiB');
          text+='\nSIM '+result.planSlot+' · '+(result.night?tr('Ночь','Night'):tr('День','Day'))+
            tr(' · остаток по роутеру ',' · local remainder ')+mib(result.localBytes)+
            tr('\nОператор минус роутер · ','\nCarrier minus router · ')+
            (result.difference>0?'+':'')+mib(result.difference)+
            tr('\nУбедитесь, что оператор указал остаток этого пакета. Счётчики не изменены.',
              '\nVerify that the carrier reports the same remaining allowance. Counters are unchanged.');
        }
      }
      if(op==='sms' && result?.slot){
        text=tr('Ячейка ','Slot ')+result.slot+' · '+text;
        if(find) slot.value=String(result.slot>=state.slots?1:result.slot+1);
      }
      el('reply').textContent=text;
      el('clear').hidden=false;
      timer=setTimeout(clear,60000);
    }
    controls();
  }
  return d=>{
    state=d;
    if(initial){
      preset.value=String(d.preset||0);
      guard.checked=!!d.homeOnly;
      automatic.checked=!!d.autoApn;
      initial=false;
    }
    const match=d.suggested && carriers.find(([,value])=>value===d.suggested);
    if(!picked) carrier.value=match?match[1]:'';
    el('detected').textContent=d.manualApn?tr('Приоритет у APN из настроек сети.','Network APN takes priority.'):
      d.slotManual?tr('Ручной APN выбранной SIM.','Manual APN for this SIM.'):
      d.apnFallback&&!d.applied?tr('APN выбирает сеть.','Network-selected APN.'):
      d.applied?tr('Применён APN ','Applied APN ')+d.applied:
      d.suggested?tr('Рекомендован APN ','Suggested APN ')+d.suggested:
      tr('Не удалось подобрать APN. Уточните его у оператора.','No APN match. Check with your carrier.');
    const validations=['',tr('Проверяем интернет и DNS…','Checking internet and DNS…'),
      tr('При подключении интернет и DNS работали.','Internet and DNS passed at connection time.'),
      tr('Проверка не прошла. Повторное подключение USB…','Check failed. Reconnecting USB…'),
      tr('Доступ через APN не подтверждён.','APN connectivity unverified.'),
      tr('Модем не подтвердил запись APN.','Modem did not acknowledge the APN.')];
    el('validation').textContent=(d.apnFallback?tr('Вторая попытка · ','Second attempt · '):'')+(validations[d.apnState]||'');
    el('mvno').textContent=d.mvno?tr('Возможный виртуальный оператор · ','Possible MVNO · ')+d.mvno+
      (d.mvnoSource==='sim'?tr(' · имя на SIM, средняя уверенность',' · SIM name, moderate confidence'):tr(' · только имя сети, низкая уверенность',' · network name only, low confidence')):
      tr('Виртуальный оператор неизвестен. Одного кода сети недостаточно.','MVNO unknown. A network code alone is inconclusive.');
    const operator=!d.mvno && match && /^[0-9]{5,6}$/.test(d.carrier)
      ? match[0]+' ('+d.carrier+')' : d.carrier||tr('Оператор неизвестен','Unknown carrier');
    el('network').textContent=operator+' · '+
      (d.registration===1 && !d.roamingBlocked?tr('Домашняя сеть','Home network'):d.registration===5?tr('Роуминг','Roaming'):
      tr('Нет подтверждения сети','Network unverified'));
    el('cell').textContent='Cell ID '+(d.cellId??'—')+' · PCI '+(d.pci??'—')+' · EARFCN '+(d.earfcn??'—');
    el('diagnosis').textContent=diagnoses[d.diagnosis]||'';
    const level=strength();
    el('meter').value=level?level.level*100:0;
    el('meter').hidden=!level;
    if(alignment && d.sample!==alignment.sample){
      alignment.sample=d.sample;
      alignment.updated=Date.now();
    }
    el('at').textContent=d.at ? (d.ec25?'Quectel EC25 · ':'')+tr('Отдельный порт AT','Dedicated AT port')
      : tr('Команды недоступны. Нужен PPP-модем с отдельным портом AT.',
           'Commands unavailable. Connect a PPP modem with a dedicated AT port.');
    el('signal').textContent=['RSSI','RSRP','RSRQ','SINR'].map(key=>{
      const value=d[key.toLowerCase()];
      return key+' '+(Number.isFinite(value)?value+(key==='RSRP'||key==='RSSI'?' dBm':' dB'):'—');
    }).join(' · ');
    el('recovery').textContent=(d.power?tr('При перезапуске питание USB отключается на 2 с.','Restart cuts USB power for 2 s.')
      :tr('Перезапуск переинициализирует USB. Внешнее питание остаётся включённым.','Restart resets USB. External power remains on.'))+
      (d.backoff?' '+tr('Пауза до повтора, с','Retry delay, s')+' '+d.backoff:'');
    el('storage').textContent=d.slots?tr('Занято ячеек','Occupied slots')+' '+d.used+' / '+d.slots
      :tr('Хранилище SMS недоступно.','SMS storage unavailable.');
    slot.max=String(d.slots||9999);
    el('mask').textContent=d.bands?tr('Маска LTE','LTE mask')+' '+d.bands
      :tr('Настройка диапазонов недоступна.','Band selection unavailable.');
    controls();
    if(pending?.ticket && !reading && d.busy===false) void collect();
  };
},{at:true,ec25:true,carrier:'25020',mvno:'Т-Мобайл',mvnoSource:'sim',autoApn:true,apnState:2,suggested:'m.tinkoff',applied:'m.tinkoff',registration:1,cellId:1480721,pci:123,earfcn:1350,diagnosis:'ok',rssi:-71,rsrp:-91,rsrq:-11,sinr:12.2,used:2,slots:50,preset:1,bands:'0x7FFFFFFFFFFFFFFF',busy:false});
