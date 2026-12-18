RB.add('modem','USB-модем и SIM','USB modem and SIM',(box,{tr,send,demo})=>{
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
    <div data-id="signal"></div>
    <small data-id="recovery"></small>
    <label>${tr('APN российских операторов для PPP','Russian carriers’ APNs for PPP')}
      <select name="carrier"></select>
    </label>
    <button class="btn soft" type="button" data-id="copy">${tr('Подставить APN в настройки сети','Fill in APN in Network settings')}</button>
    <small>${tr('Сверьте APN с тарифом перед сохранением. В настройках сети можно включить автоматический перезапуск при сбоях.',
      'Check the APN for your plan before saving. Enable automatic restart on failure in Network settings.')}</small>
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
    <strong>${tr('Входящие SMS','SMS inbox')}</strong>
    <small data-id="storage"></small>
    <div class="row wrapline">
      <label>${tr('Ячейка','Slot')}<input name="slot" type="number" value="1" min="1" max="9999" step="1" required></label>
      <button class="btn soft" data-id="sms" type="button">${tr('Прочитать SMS','Read SMS')}</button>
    </div>
    <button class="btn soft" data-id="find" type="button">${tr('Найти первое SMS в 8 ячейках, начиная с указанной','Find first SMS in up to 8 slots starting here')}</button>
    <small>${tr('Модем может пометить сообщение как прочитанное. Части длинного SMS хранятся отдельно.',
      'Reading can mark a message as read. Long messages occupy separate slots.')}</small>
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
  let initial=true, pending=null, reading=false, timer, state={};
  function clear(){
    clearTimeout(timer);
    el('reply').textContent='';
    el('clear').hidden=true;
  }
  el('clear').onclick=clear;
  function controls(){
    const locked=demo || !!state.busy || !!pending || reading;
    el('sms').disabled=el('find').disabled=slot.disabled=locked || !state.slots;
    el('balance').disabled=locked || !state.at || !Number(preset.value);
    band.disabled=el('band').disabled=locked || !state.bands;
    el('save').disabled=locked || Number(preset.value)===state.preset;
  }
  preset.onchange=controls;
  async function request(op,fields){
    clear();
    pending={op,find:fields.find};
    controls();
    const result=await send(op,fields);
    if(!result?.ticket) pending=null;
    else {
      pending.ticket=result.ticket;
      el('reply').textContent=tr('Ожидание ответа модема…','Waiting for the modem…');
    }
    controls();
  }
  el('balance').onclick=()=>request('balance',{preset:Number(preset.value)});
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
      if(!result?.success) text=op==='sms'
        ? tr('Пустая ячейка или неподдерживаемое SMS. Проверьте следующую ячейку.','Empty slot or unsupported SMS. Try the next slot.')
        : tr('Модем не подтвердил запрос. Проверьте поддержку команды и подключение SIM.','Request not confirmed. Check command support and the SIM connection.');
      else if(op==='band') text=tr('Диапазон сохранён в модеме.','Band saved on the modem.');
      else if(op==='sms') text=result.from+(result.unread?tr(' · новое',' · new'):'')+'\n'+result.text;
      else text=result.text;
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
    if(initial){ preset.value=String(d.preset||0); initial=false; }
    el('at').textContent=d.at ? (d.ec25?'Quectel EC25 · ':'')+tr('Отдельный порт AT','Dedicated AT port')
      : tr('Команды недоступны. Нужен PPP-модем с отдельным портом AT.',
           'Commands unavailable. Connect a PPP modem with a dedicated AT port.');
    el('signal').textContent=['RSRP','RSRQ','SINR'].map(key=>{
      const value=d[key.toLowerCase()];
      return key+' '+(Number.isFinite(value)?value+(key==='RSRP'?' dBm':' dB'):'—');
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
},{at:true,ec25:true,rsrp:-91,rsrq:-11,sinr:12.2,used:2,slots:50,preset:1,bands:'0x7FFFFFFFFFFFFFFF',busy:false});
