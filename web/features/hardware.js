RB.add('hardware','Оборудование','Hardware',(box,{tr,send})=>{
  const legacy=[
    ['rtc',tr('Часы DS3231','DS3231 clock'),'SDA 17 · SCL 18 · 0x68'],
    ['ina',tr('Питание USB · INA226','USB power · INA226'),'SDA 17 · SCL 18 · 0x40'],
    ['ups',tr('Сигналы ИБП','UPS inputs'),tr('GPIO1 от батареи · GPIO2 низкий заряд · активный низкий уровень','GPIO1 on battery · GPIO2 low battery · active low')],
    ['tf',tr('Журнал на microSD','microSD log'),tr('FAT32 · 0 оставляет RB27.CSV до 8 МиБ. 1–31 включает ежедневные файлы и удаление старых журналов RB28 по UTC.','FAT32 · 0 keeps RB27.CSV up to 8 MiB. 1–31 enables daily files and deletes expired RB28 logs by UTC date.')],
    ['tft','ST7789 · 240 × 240','SCK 15 · MOSI 38 · DC 47 · CS 48'],
    ['buttons',tr('Кнопки · удержание 1,5 с','Buttons · hold 1.5 s'),tr('На GND · 39 смена WAN · 41 пауза VPN с перезагрузкой · 42 перезапуск модема','To GND · 39 switch WAN · 41 pause VPN with reboot · 42 restart modem')],
    ['power',tr('Внешний ключ питания модема','External modem power switch'),tr('GPIO16 · открытый сток · подтяжка EN к 3,3 В · 0 отключает','GPIO16 · open drain · pull EN up to 3.3 V · low turns off')]
  ];
  const extra=[
    ['bme',tr('Температура и влажность · BME280','Temperature & humidity · BME280'),'SDA 17 · SCL 18 · 0x76'],
    ['gauge',tr('Заряд аккумулятора · MAX17048','Battery charge · MAX17048'),'SDA 17 · SCL 18 · 0x36 · Li-ion 1S'],
    ['saver',tr('Экономия заряда от ИБП','UPS battery saver'),tr('На батарее до 7 дБм Wi-Fi, RGB выключен, запись реже. В «Авто» включается автоматически.','On battery, caps Wi-Fi at 7 dBm, turns off RGB and slows logging. Automatic in Car.')],
    ['fan',tr('Охлаждение по BME280','BME280 fan control'),tr('GPIO40 · EN с подтяжкой к 3,3 В. При потере датчика вентилятор включается. Гистерезис 3 °C.','GPIO40 · Pull EN up to 3.3 V. Sensor loss turns fan on. Hysteresis 3 °C.')],
    ['rgb',tr('События RGB · WS2812','RGB events · WS2812'),tr('Штатный пиксель, обычно GPIO21. Чёрный гасит подсветку. Для нагрева действует порог вентилятора.','Status pixel, normally GPIO21. Black turns it off. Heat uses the fan threshold.')],
    ['relays',tr('Два внешних реле','Two external relays'),tr('GPIO39 и 41. Отсоедините кнопки. Активный высокий уровень. Нужны драйверы с подтяжкой к GND. Только безопасная низковольтная нагрузка.','GPIO39 and 41. Disconnect buttons. Active high. Use drivers with pull-downs to GND. Safe low-voltage loads only.')]
  ];
  const events=[tr('В сети','Online'),tr('Нет интернета','Offline'),tr('Трафик','Traffic'),
    tr('От ИБП','On UPS'),tr('Низкий заряд','Low battery'),tr('Нагрев','Heat')];
  const options={
    ina:['shunt',tr('Шунт, мОм (R010 = 10)','Shunt, mΩ (R010 = 10)'),1,100],
    gauge:['lowPct',tr('Предупреждать при заряде, %','Low charge alert, %'),5,50],
    tf:['retention',tr('Хранить дней, 0 без очистки','Days to keep, 0 disables cleanup'),0,31],
    fan:['fanC',tr('Порог вентилятора и RGB, °C','Fan and RGB threshold, °C'),15,80]
  };
  const get=q=>box.querySelector(q), field=name=>get('[name="'+name+'"]');
  const number=(name,title,min,max)=>`<label>${title}<input type="number" min="${min}" max="${max}" step="1" required name="${name}"></label>`;
  const channels=[1,2];
  let current, modules, extended;
  function build(data){
    extended=Number.isFinite(data.fanC);
    modules=extended?[...legacy,...extra]:legacy;
    box.innerHTML=`
      <small>${tr('Только для Waveshare S3-ETH без камеры и внешнего JTAG. Перед монтажом обесточьте плату. Только логика 3,3 В.','For Waveshare S3-ETH without a camera or external JTAG. Disconnect power before wiring. Use 3.3 V logic only.')}</small>
      <strong role="status"></strong><small data-profile></small>
      ${modules.map(([name,title,hint])=>`
        <div class="stack">
          <label class="row">${title}<input type="checkbox" name="${name}"></label>
          <small>${hint}</small>
          <b data-state="${name}"></b>
          ${options[name]&&(extended||name==='ina')?`<div data-setting="${name}">${number(...options[name])}</div>`:''}
          ${name==='rgb'?`<div class="stack" data-setting="rgb">${events.map((title,i)=>
            `<label class="row">${title}<input style="width:72px;height:40px;padding:3px" type="color" name="color${i}"></label>`).join('')}</div>`:''}
        </div>`).join('')}
      <div class="tile stack" data-control hidden>
        ${number('pulse',tr('Длительность, с','Duration, s'),1,300)}
        ${channels.map(i=>`<div class="row wrapline">
          <b data-left="${i}"></b>
          <button type="button" class="btn" data-start="${i}">${tr('Включить','Start')}</button>
          <button type="button" class="btn" data-stop="${i}">${tr('Выключить','Stop')}</button>
        </div>`).join('')}
      </div>
      <small>${tr('GPIO16 управляет только входом EN отдельного ключа. Исключите обратную подачу 5 В в плату.','Connect GPIO16 only to the enable input of a separate switch. Prevent 5 V backfeed into the board.')}</small>
      <button type="button" class="btn primary">${tr('Сохранить и перезагрузить','Save and restart')}</button>`;
    const show=()=>box.querySelectorAll('[data-setting]').forEach(el=>{
      const key=el.dataset.setting;
      el.hidden=!field(key).checked&&!(key==='fan'&&field('rgb').checked);
    });
    for(const [name] of modules){
      field(name).checked=!!data[name];
      field(name).onchange=show;
      const key=options[name]?.[0];
      if(key&&field(key))field(key).value=data[key]??(key==='shunt'?10:0);
    }
    if(extended)events.forEach((_,i)=>{
      field('color'+i).value='#'+Number(data.colors?.[i]||0).toString(16).padStart(6,'0');
    });
    show();
    field('pulse').value='10';
    for(const relay of channels){
      get('[data-start="'+relay+'"]').onclick=()=>{
        if(!field('pulse').reportValidity())return;
        const seconds=Number(field('pulse').value);
        if(confirm(tr('Включить реле '+relay+' на '+seconds+' с?','Activate relay '+relay+' for '+seconds+' s?')))
          send('relay',{relay,seconds});
      };
      get('[data-stop="'+relay+'"]').onclick=()=>send('relay',{relay,seconds:0});
    }
    get('.primary').onclick=save;
  }
  function save(){
    const v={};
    for(const [key] of modules)v[key]=field(key).checked;
    for(const [name,[key]] of Object.entries(options)){
      if(!field(key))continue;
      if(get('[data-setting="'+name+'"]').hidden){
        v[key]=key==='retention'?0:current[key]??10;
      }else{
        if(!field(key).reportValidity())return;
        v[key]=Number(field(key).value);
      }
    }
    if(v.relays&&v.buttons)return alert(tr('Реле и кнопки занимают одни и те же GPIO. Выберите один вариант.','Relays and buttons share pins. Choose one.'));
    if(v.fan&&!v.bme)return alert(tr('Включите BME280 для вентилятора.','Enable BME280 for fan control.'));
    if(v.saver&&!v.ups)return alert(tr('Для экономии заряда включите сигналы ИБП.','Enable UPS inputs for battery saver.'));
    if(extended)v.colors=events.map((_,i)=>parseInt(field('color'+i).value.slice(1),16));
    if(v.retention&&v.retention!==current.retention&&!confirm(tr('Удалять старые суточные файлы RB28 на microSD? Срок хранения в днях — '+v.retention+'.',
      'Delete expired daily RB28 logs on microSD? Days to keep — '+v.retention+'.')))return;
    if((v.relays&&!current.relays||v.fan&&!current.fan)&&!confirm(tr('Драйверы и подтяжки подключены? Не подключайте нагрузку напрямую к GPIO.',
      'Are the drivers and pull resistors connected? Never drive a load directly from a GPIO.')))return;
    if(v.power&&!current.power&&!confirm(tr('Подключён отдельный ключ 5 В с входом EN на 3,3 В? Перезапуск модема будет отключать его питание.',
      'Is a separate 5 V switch with 3.3 V enable connected? Restarting the modem will cut its power.')))return;
    send('save',v);
  }
  return data=>{
    if(!current)build(data);
    current=data;
    get('strong').textContent=data.conflict?
      tr('Конфликт GPIO или SPI. Модули остановлены.','GPIO or SPI conflict. Accessories stopped.'):
      data.failed?tr('Проверьте настройки и доступную память.','Check settings and available memory.'):'';
    get('[data-profile]').textContent=data.car||data.dacha?
      !data.ups?tr('Для контроля питания в этом режиме включите сигналы ИБП.','Enable UPS inputs for power monitoring in this profile.'):
      data.car?tr('Авто · задержка при потере питания 10 с','Car · 10 s power loss delay'):
      tr('Дача · напоминания каждые 30 мин без сети питания','Dacha · reminders every 30 min without mains'):'';
    const missing=tr('Нет данных','No data'), ready=tr('Готово','Ready'), off=tr('Выкл.','Off');
    const state={
      rtc:data.clockOk?(data.seeded?tr('Время восстановлено из RTC','Time restored from RTC'):ready):missing,
      ina:Number.isFinite(data.mv)?(data.mv/1000).toFixed(3)+' V · '+data.ma+' mA':missing,
      ups:data.battery>=0?[(data.battery&1)?tr('От батареи','On battery'):tr('От сети','On mains'),
        data.battery&2?tr('Низкий заряд','Low battery'):''].filter(Boolean).join(' · '):missing,
      tf:data.card===2?tr('Ожидаем часы и подтверждение настроек','Waiting for time and settings confirmation'):
        data.card===1?tr('Записей за сеанс ','Rows this boot ')+data.records+(data.retention?tr(' · удалено файлов ',' · files removed ')+data.removed:''):
        data.card===-2?tr('Достигнут лимит файла','File limit reached'):
        data.card===-1?tr('Ошибка карты или файла','Card or file error'):missing,
      tft:data.tftStarted?tr('Передача включена · без обратной связи','Output active · no readback'):missing,
      buttons:data.buttonsOk?ready:missing,
      power:data.powerReady?tr('Управление включено','Control enabled'):missing,
      bme:Number.isFinite(data.ambientC)&&Number.isFinite(data.humidityPct)?data.ambientC.toFixed(1)+' °C · '+data.humidityPct.toFixed(1)+' %':missing,
      gauge:Number.isFinite(data.chargePct)?data.chargePct+' % · '+data.batteryMv+' mV'+(data.chargeLow?tr(' · низкий заряд',' · low'):''):missing,
      saver:data.saving?tr('Экономия активна','Saving power')+(data.txLimited?' · Wi-Fi ≤ 7 dBm':''):tr('Ожидание','Standby'),
      fan:data.fanOn===undefined?missing:data.fanOn?tr('Вкл.','On'):off,
      rgb:data.rgbReady?(data.saving?off:ready):tr('Пиксель недоступен','Pixel unavailable'),
      relays:data.relayReady?ready:tr('Выходы заблокированы. Проверьте питание и датчики.','Outputs locked. Check power and sensors.')
    };
    for(const [name] of modules)
      get('[data-state="'+name+'"]').textContent=(data[name]||name==='saver'&&data.saving)?state[name]:'';
    get('[data-control]').hidden=!data.relays;
    for(const i of channels){
      const sec=data['left'+i];
      get('[data-left="'+i+'"]').textContent=tr('Реле ','Relay ')+i+' · '+(sec===undefined?missing:sec?sec+' s':off);
      get('[data-start="'+i+'"]').disabled=!data.relayReady||!!sec;
      get('[data-stop="'+i+'"]').disabled=!sec;
    }
  };
},{rtc:true,clockOk:true,ina:true,shunt:10,mv:5010,ma:740,ups:true,battery:0,tf:true,card:1,records:137,
   bme:true,ambientC:27.6,humidityPct:52.3,gauge:true,chargePct:87,batteryMv:4040,lowPct:20,retention:14,removed:2,
   fan:true,fanC:40,fanOn:false,relays:true,relayReady:true,left1:0,left2:0,saver:true,rgb:true,rgbReady:true,
   colors:[0x00a030,0xdc0000,0x50b4ff,0xff7800,0xff0078,0x9600ff]});
