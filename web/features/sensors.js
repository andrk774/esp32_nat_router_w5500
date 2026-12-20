RB.add('sensors','Внешние датчики','External sensors',(box,{tr,send})=>{
  const get=q=>box.querySelector(q), field=name=>get('[name="'+name+'"]');
  const check=(name,title)=>`<label class="row">${title}<input type="checkbox" name="${name}"></label>`;
  const number=(name,title,min,max)=>`<label>${title}<input type="number" min="${min}" max="${max}" step="1" required name="${name}"></label>`;
  const radios=[['esp','ESP-NOW'],['ble','BLE']];
  const inputs=['gps','contact','leak','rtu','ds','pms'];
  const missing=tr('Нет свежих данных','No fresh data');
  let current;
  box.innerHTML=`
    <small>${tr('Обесточьте плату перед монтажом. Только логика 3,3 В. Сверьте карту GPIO в разделе «Оборудование».','Disconnect power before wiring. Use 3.3 V logic only. Check the GPIO map in Hardware.')}</small>
    <b data-error role="status" style="color:var(--red)"></b>
    <div class="stack tile">
      ${check('gps',tr('GPS / ГЛОНАСС','GPS / GLONASS'))}
      <small>${tr('Подключите TX приёмника к GPIO15. NMEA RMC · 9600 8N1. Отключите TFT.','Connect receiver TX to GPIO15. NMEA RMC · 9600 8N1. Disconnect the TFT.')}</small>
      <b data-sensor="gps"></b>
      <div class="stack" data-share>
        ${check('shareGps',tr('Передавать координаты и скорость в Companion','Share position and speed with Companion'))}
        <small>${tr('Сервисный токен позволит читать текущие данные. Сервер может хранить маршрут.','The service token will grant access to current data. The server may store the route.')}</small>
      </div>
    </div>
    <div class="stack tile" data-ds>
      ${check('ds',tr('Термометры DS18B20','DS18B20 thermometers'))}
      <small>${tr('До 4 датчиков на GPIO16. Подтяжка 4,7 кОм к 3,3 В, отдельное питание 3,3 В. Отключите ключ модема и E-Ink.','Up to 4 probes on GPIO16. Use a 4.7 kΩ pull-up to 3.3 V and separate 3.3 V power. Disconnect modem switch and E-Ink.')}</small>
      <b style="white-space:pre-line;overflow-wrap:anywhere" data-sensor="ds"></b>
    </div>
    <div class="stack tile" data-pms>
      ${check('pms',tr('Частицы в воздухе · PMS5003','Airborne particles · PMS5003'))}
      <small>${tr('TX на GPIO15, логика 3,3 В, питание модуля 5 В. Активный режим · 9600 8N1. Отключите GPS, TFT и E-Ink. Прогрев 30 с.','TX to GPIO15, 3.3 V logic, 5 V module supply. Active mode · 9600 8N1. Disconnect GPS, TFT and E-Ink. Allow 30 s for warm-up.')}</small>
      <b data-sensor="pms"></b>
    </div>
    <div class="stack tile">
      ${check('contact',tr('Контакт корпуса','Case contact'))}
      <small>${tr('GPIO42 замкнут на GND при закрытой крышке. Отключите кнопки.','GPIO42 connects to GND with the lid closed. Disconnect buttons.')}</small>
      <b data-sensor="contact"></b>
    </div>
    <div class="stack tile" data-leak>
      ${check('leak',tr('Датчик протечки воды','Water leak sensor'))}
      <small>${tr('GPIO39 замыкается на GND при протечке. Используйте сухой контакт или открытый сток. Отключите кнопки и реле. Обрыв не определяется.','GPIO39 connects to GND when wet. Use a dry contact or open drain. Disconnect buttons and relays. A broken wire cannot be detected.')}</small>
      <b role="status" data-sensor="leak"></b>
    </div>
    <div class="stack tile">
      ${check('rtu','Modbus RTU · RS-485')}
      <small>${tr('Преобразователь 3,3 В · TX38, RX47, DE и /RE 48. Только чтение · 9600 8N1. Отключите TFT.','3.3 V transceiver · TX38, RX47, DE and /RE 48. Read only · 9600 8N1. Disconnect TFT.')}</small>
      <b data-sensor="rtu"></b>
      <div class="stack" data-register>
        ${number('slave',tr('Адрес устройства','Device address'),1,247)}
        <label>${tr('Функция','Function')}<select name="function"><option value="4">04 · Input</option><option value="3">03 · Holding</option></select></label>
        ${number('reg',tr('Регистр с нуля · uint16','Zero-based register · uint16'),0,65535)}
      </div>
    </div>
    <div class="stack tile">
      <b>${tr('Радиодатчики · BTHome v2','Wireless sensors · BTHome v2')}</b>
      <small data-no-ble hidden>${tr('Для BLE нужны NimBLE и исправная PSRAM. Очистите адрес BLE, чтобы сохранить другие настройки.','BLE requires NimBLE and working PSRAM. Clear the BLE address to save other settings.')}</small>
      <small>${tr('Один MAC на протокол. Очистите адрес для отключения. ESP-NOW принимает те же пакеты на канале Wi-Fi роутера. Только открытые данные. Подлинность отправителя не проверяется.','One MAC per protocol. Clear the address to disable reception. ESP-NOW receives the same frames on the router Wi-Fi channel. Unencrypted data only. The sender is unauthenticated.')}</small>
      ${radios.map(([key,name])=>`<label>${name} · MAC<input name="${key}Mac" type="text" maxlength="17" placeholder="02:00:00:00:00:01" autocomplete="off" spellcheck="false"></label>
        <b data-sensor="${key}"></b>`).join('')}
    </div>
    <button type="button" class="btn primary">${tr('Сохранить и перезагрузить','Save and restart')}</button>`;
  function show(){
    get('[data-share]').hidden=!field('gps').checked;
    if(!field('gps').checked)field('shareGps').checked=false;
    get('[data-register]').hidden=!field('rtu').checked;
    const busy=inputs.filter(key=>field(key).checked&&current[key+'Busy']);
    const message=field('gps').checked&&field('pms').checked?
      tr('GPS и PMS5003 используют UART1. Выберите одно устройство.','GPS and PMS5003 share UART1. Choose one device.'):
      busy.length?tr('Заняты GPIO · ','GPIO in use · ')+busy.map(key=>({gps:15,pms:15,ds:16,contact:42,leak:39,rtu:'38, 47, 48'})[key]).join(' / '):'';
    get('[data-error]').textContent=message||(current.invalid?tr('Ошибка настроек. Сохраните заново.','Invalid settings. Save again.'):'');
    return message;
  }
  inputs.forEach(key=>field(key).onchange=show);
  get('.primary').onclick=()=>{
    const busy=show();
    if(busy)return alert(busy);
    const v={};
    for(const key of [...inputs,'shareGps'])v[key]=field(key).checked;
    for(const key of ['slave','reg','function']){
      if(v.rtu&&!field(key).reportValidity())return;
      v[key]=v.rtu?Number(field(key).value):current[key];
    }
    for(const [key,title] of radios){
      const addr=field(key+'Mac').value.trim().toUpperCase();
      if(addr&&(!/^([0-9A-F]{2}:){5}[0-9A-F]{2}$/.test(addr)||/^(00:){5}00$|^(FF:){5}FF$/.test(addr)||
        (key==='esp'&&(parseInt(addr.slice(0,2),16)&1))))
        return alert(title+tr(' · проверьте MAC',' · check MAC address'));
      v[key+'Mac']=addr;
    }
    if(v.bleMac&&current.bleSupported===false)return alert(get('[data-no-ble]').textContent);
    if(v.rtu&&!current.rtu&&!confirm(tr('Подключён преобразователь RS-485 и это единственный ведущий на шине?','RS-485 transceiver installed and this router is the only master on the bus?')))return;
    if(v.shareGps&&!current.shareGps&&!confirm(tr('Разрешить чтение координат и скорости по сервисному токену?','Allow position and speed to be read using the service token?')))return;
    send('save',v);
  };
  return data=>{
    if(!current){
      for(const key of ['leak','ds','pms'])get('[data-'+key+']').hidden=typeof data[key]!=='boolean';
      for(const key of [...inputs,'shareGps'])field(key).checked=!!data[key];
      for(const key of ['espMac','bleMac','slave','reg','function'])field(key).value=data[key];
    }
    current=data;
    get('[data-no-ble]').hidden=data.bleSupported!==false;
    show();
    const probes=(data.probes||[]).map(p=>p.rom+' · '+(Number.isFinite(p.c)?p.c.toFixed(2)+' °C':missing));
    if(data.dsFault)probes.push(tr('Проверьте подключение и питание','Check wiring and power'));
    const state={
      ds:data.dsOverflow?tr('Подключите не более 4 датчиков','Connect up to 4 probes'):probes.join('\n')||missing,
      pms:Number.isFinite(data.pm25)?'PM1 · '+data.pm1+' / PM2.5 · '+data.pm25+' / PM10 · '+data.pm10+tr(' мкг/м³',' µg/m³'):missing,
      gps:Number.isFinite(data.lat)&&Number.isFinite(data.lon)?
        data.lat.toFixed(6)+', '+data.lon.toFixed(6)+(Number.isFinite(data.speedKmh)?' · '+data.speedKmh.toFixed(1)+tr(' км/ч',' km/h'):''):missing,
      contact:typeof data.caseOpen==='boolean'?(data.caseOpen?tr('Открыт','Open'):tr('Закрыт','Closed')):missing,
      leak:typeof data.wet==='boolean'?(data.wet?tr('Протечка','Leak detected'):tr('Сухо','Dry')):missing,
      rtu:Number.isFinite(data.rtuValue)?'#'+data.reg+' · '+data.rtuValue:missing
    };
    for(const [key] of radios){
      const metrics=[];
      if(Number.isFinite(data[key+'C']))metrics.push(data[key+'C'].toFixed(2)+' °C');
      if(Number.isFinite(data[key+'HumidityPct']))metrics.push(data[key+'HumidityPct'].toFixed(1)+' % RH');
      if(Number.isFinite(data[key+'BatteryPct']))metrics.push(tr('Заряд ','Battery ')+data[key+'BatteryPct']+' %');
      state[key]=metrics.join(' · ')||missing;
    }
    for(const [key,value] of Object.entries(state))
      get('[data-sensor="'+key+'"]').textContent=!(data[key]||data[key+'Mac'])?'':data[key+'Ready']?value:tr('Устройство не запущено','Device did not start');
  };
},{gps:true,gpsReady:true,shareGps:false,lat:55.7512,lon:37.6175,speedKmh:16.3,contact:true,contactReady:true,
   ds:true,dsReady:true,dsBusy:false,probes:[{rom:'28AA010203040506',c:24.125},{rom:'28BB010203040507',c:-4.25}],
   pms:false,pmsBusy:false,caseOpen:false,leak:false,leakReady:false,leakBusy:true,rtu:true,rtuReady:true,reg:12,slave:1,function:4,rtuValue:238,
   espMac:'02:00:00:00:00:01',espReady:true,espC:22.45,espHumidityPct:46.5,espBatteryPct:89,
   bleMac:'C2:00:00:00:00:02',bleReady:true,bleC:24.22,bleHumidityPct:44.7,bleBatteryPct:75});
