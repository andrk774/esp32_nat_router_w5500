RB.add('hardware','Оборудование','Hardware',(box,{tr,send})=>{
  const legacy=[
    ['rtc',tr('Часы DS3231','DS3231 clock'),'SDA 17 · SCL 18 · 0x68'],
    ['ina',tr('Питание · INA226 / INA219','Power · INA226 / INA219'),'SDA 17 · SCL 18 · 0x40'],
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
  const additions=[
    ['eink','E-Ink · SSD1681 · 200 × 200',tr('Waveshare 1,54″ V2, чёрно-белый. SCK 15 · MOSI 38 · DC 47 · CS 48 · RST 16 · BUSY 42. Снимок раз в 3 мин.','Waveshare 1.54″ V2 black and white. SCK 15 · MOSI 38 · DC 47 · CS 48 · RST 16 · BUSY 42. Snapshot every 3 min.')],
    ['co2','CO₂ · SCD40 / SCD41',tr('SDA 17 · SCL 18 · 0x62. Снятие предупреждения на 100 ppm ниже порога.','SDA 17 · SCL 18 · 0x62. Alarm clears 100 ppm below threshold.')],
    ['pwm',tr('ШИМ вентилятора · 25 кГц','Fan PWM · 25 kHz'),tr('Для охлаждения по BME280. Драйвер ШИМ на 3,3 В. От 40 % на пороге до 100 % при нагреве ещё на 10 °C.','Requires BME280 fan control and a 3.3 V PWM driver. From 40% at the threshold to 100% at 10 °C above it.')],
    ['shed',tr('Отключать нагрузку при низком заряде','Shed load on low battery'),tr('GPIO41 · EN отдельного ключа с подтяжкой к GND. ИБП или MAX17048. При потере данных выход выключается. Автозапуск через 10 с после восстановления.','GPIO41 · separate switch EN with pull-down. UPS or MAX17048. Turns off if readings fail. Restarts automatically after 10 s of healthy readings.')],
    ['otaGuard',tr('Контроль питания при OTA','OTA power check'),tr('Нужны 5 с стабильных показаний всех включённых источников. ИБП от сети, заряд выше порога, для INA задайте порог просадки. В Mini и безопасном режиме обновление будет заблокировано.','Requires 5 s of stable readings from all enabled sources. UPS on mains, charge above threshold and a voltage limit for INA. Blocks updates in Mini and safe mode.')]
  ];
  const monitors=[
    ['tfCheck',tr('Проверять microSD при записи','Check microSD when logging'),tr('Один раздел FAT32. Проверка таблицы и чтение записанной строки. При ошибке запись прекращается до перезапуска. Без форматирования и ремонта.','Single FAT32 volume. Checks the allocation table and reads back the saved row. Errors stop logging until restart. No format or repair.')],
    ['tach',tr('Тахометр и сигнал остановки','Fan speed and stall alert'),tr('GPIO42 · открытый коллектор с подтяжкой к 3,3 В. Включите охлаждение. При скорости ниже 120 об/мин в двух полных интервалах по 2 с включается предупреждение.','GPIO42 · open collector pulled up to 3.3 V. Enable fan control. Below 120 RPM for two full 2 s intervals triggers an alert.')],
    ['aging',tr('Оценка износа аккумулятора','Battery degradation estimate'),tr('Нужны ИБП, MAX17048 и INA на всей нагрузке. Укажите исходную полезную ёмкость в настройках INA. При замене батареи смените номер для новой истории.','Requires UPS inputs, MAX17048 and an INA measuring the full load. Enter original usable capacity under INA. Change the number for a replacement battery to start new history.')]
  ];
  const events=[tr('В сети','Online'),tr('Нет интернета','Offline'),tr('Трафик','Traffic'),
    tr('От ИБП','On UPS'),tr('Низкий заряд','Low battery'),tr('Нагрев','Heat')];
  const options={
    ina:['shunt',tr('Шунт, мОм (R010 = 10)','Shunt, mΩ (R010 = 10)'),1,100],
    gauge:['lowPct',tr('Предупреждать при заряде, %','Low charge alert, %'),5,50],
    co2:['co2Limit',tr('Порог CO₂, ppm','CO₂ alert, ppm'),600,5000],
    tf:['retention',tr('Хранить дней, 0 без очистки','Days to keep, 0 disables cleanup'),0,31],
    tach:['ppr',tr('Импульсов на оборот','Pulses per revolution'),1,4],
    aging:['batteryId',tr('Номер аккумулятора','Battery number'),1,255],
    fan:['fanC',tr('Порог вентилятора и RGB, °C','Fan and RGB threshold, °C'),15,80]
  };
  const get=q=>box.querySelector(q), field=name=>get('[name="'+name+'"]');
  const number=(name,title,min,max)=>`<label>${title}<input type="number" min="${min}" max="${max}" step="1" required name="${name}"></label>`;
  const channels=[1,2];
  let current, modules, extended, selectedPin=17;
  const pinNumbers=[...Array(22).keys(),...Array.from({length:11},(_,i)=>i+38)];
  const diagram=()=>`
    <div class="tile stack">
      <b>${tr('Карта GPIO · выберите вывод','GPIO map · choose a pin')}</b>
      <small>${tr('По номерам GPIO. Цвета учитывают изменения до сохранения.','Ordered by GPIO number. Colors reflect your unsaved choices.')}</small>
      <div style="display:grid;grid-template-columns:repeat(auto-fit,minmax(39px,1fr));gap:5px">
        ${pinNumbers.map(pin=>`<button type="button" class="btn" style="padding:4px" data-pin="${pin}">${pin}</button>`).join('')}
      </div>
      <b data-pin-info aria-live="polite"></b>
      <small>${tr('Зелёный — назначен, красный — конфликт. GPIO26–37 заняты памятью. Внешнюю проводку сверяйте со схемой.','Green indicates assigned pins, red indicates conflicts. GPIO26–37 reserved for memory. Check external wiring against the schematic.')}</small>
      <b style="color:var(--red)" data-collision role="status"></b>
    </div>`;
  function drawPins(p){
    if(!p)return '';
    const uses=new Map(pinNumbers.map(n=>[n,[]]));
    const pin=(n,label)=>uses.get(n)?.push(label);
    const group=(enabled,pins,names)=>{if(enabled)pins.forEach((n,i)=>pin(n,names[i]))};
    const strap=tr('Загрузка','Boot strap');
    [0,3,45,46].forEach(n=>pin(n,strap));
    group(true,[19,20,43,44],['USB D−','USB D+','TX0','RX0']);
    group(true,p.eth||[],['W5500 MISO','W5500 MOSI','W5500 SCK','W5500 CS','W5500 INT','W5500 RST']);
    group(true,[p.led,p.pixel,p.ant,p.antEn],['LED','WS2812','ANT','ANT EN']);
    const i2c=['rtc','ina','bme','gauge','co2'].filter(key=>field(key)?.checked).map(key=>key==='ina'?
      field('ina219')?.checked?'INA219':'INA226':({rtc:'DS3231',bme:'BME280',gauge:'MAX17048',co2:'SCD4x'})[key]);
    if(p.sda===17&&p.scl===18)i2c.push('OLED');
    else group(true,[p.sda,p.scl],['OLED SDA','OLED SCL']);
    if(i2c.length)group(true,[17,18],['SDA','SCL'].map(line=>line+' · '+i2c.join(', ')));
    const on=key=>field(key)?.checked;
    group(on('tf'),[4,5,6,7],['TF CS','TF MISO','TF MOSI','TF SCK']);
    group(on('tft'),[15,38,47,48],['TFT SCK','TFT MOSI','TFT DC','TFT CS']);
    group(on('eink'),[15,38,47,48,16,42],['SCK','MOSI','DC','CS','RST','BUSY'].map(s=>'E-Ink '+s));
    group(on('ups'),[1,2],['UPS BAT','UPS LOW']);
    group(on('buttons'),[39,41,42],['WAN','VPN',tr('Модем','Modem')].map(s=>tr('Кнопка ','Button ')+s));
    group(on('relays'),[39,41],[tr('Реле 1','Relay 1'),tr('Реле 2','Relay 2')]);
    if(on('power'))pin(16,tr('Питание модема','Modem power'));
    if(on('fan'))pin(40,tr('Вентилятор','Fan')+(on('pwm')?' PWM':''));
    if(on('shed'))pin(41,tr('Ключ нагрузки','Load switch'));
    if(p.leak)pin(39,tr('Датчик протечки','Leak sensor'));
    if(p.gps)pin(15,'GPS RX');
    if(p.pms)pin(15,'PMS5003 RX');
    if(p.ds)pin(16,'DS18B20');
    if(on('tach'))pin(42,tr('Тахометр','Fan tachometer'));
    if(p.contact)pin(42,tr('Контакт корпуса','Case contact'));
    group(p.rtu,[38,47,48],['RS-485 TX','RS-485 RX','RS-485 DE']);
    const collisions=[];
    for(const [n,labels] of uses){
      const el=get('[data-pin="'+n+'"]');
      const bad=labels.length>1;
      if(bad)collisions.push(n);
      const text='GPIO'+n+' · '+(labels.join(' + ')||tr('Нет назначения','Unassigned'));
      el.title=text;
      el.setAttribute('aria-label',text);
      el.setAttribute('aria-pressed',String(n===selectedPin));
      el.style.background=bad?'var(--red)':labels.length?'var(--mint)':'var(--paper)';
      el.style.color=bad?'var(--paper)':labels.length?'var(--green)':'var(--grey)';
      el.style.borderColor=n===selectedPin?'var(--ink)':'transparent';
      if(n===selectedPin)get('[data-pin-info]').textContent=text;
    }
    if(p.spi3&&on('tf'))collisions.push('SPI3');
    const message=collisions.length?tr('Конфликт GPIO или SPI · ','GPIO or SPI conflict · ')+collisions.join(', '):'';
    get('[data-collision]').textContent=message;
    return message;
  }
  function build(data){
    extended=Number.isFinite(data.fanC);
    modules=extended?[...legacy,...extra]:legacy;
    if(Number.isFinite(data.co2Limit))modules.push(...additions);
    if(Number.isFinite(data.ppr))modules.push(...monitors);
    box.innerHTML=`
      <small>${tr('Только для Waveshare S3-ETH без камеры и внешнего JTAG. Перед монтажом обесточьте плату. Только логика 3,3 В.','For Waveshare S3-ETH without a camera or external JTAG. Disconnect power before wiring. Use 3.3 V logic only.')}</small>
      <strong role="status"></strong><small data-profile></small>
      ${data.pinUse?diagram():''}
      ${modules.map(([name,title,hint])=>`
        <div class="stack">
          <label class="row">${title}<input type="checkbox" name="${name}"></label>
          <small>${hint}</small>
          <b ${name==='tach'||name==='tfCheck'?'role="status"':''} data-state="${name}"></b>
          ${options[name]&&(extended||name==='ina')?`<div data-setting="${name}">${number(...options[name])}</div>`:''}
          ${name==='ina'&&data.pinUse?`<div class="stack" data-setting="ina">
            <label class="row">INA219 ${tr('вместо INA226','instead of INA226')}<input name="ina219" type="checkbox"></label>
            ${number('sagMv',tr('Порог просадки, мВ','Low voltage alert, mV'),0,25000)}
            <small>${tr('1000–25000 мВ, 0 отключает. Для USB 5 В начните с 4750.','1000–25000 mV, 0 disables. For 5 V USB start at 4750.')}</small>
            ${number('capacityWh',tr('Полезная ёмкость, Вт·ч','Usable capacity, Wh'),0,10000)}
            <small>${tr('Для прогноза включите MAX17048 и измеряйте всю нагрузку. 0 отключает прогноз.','Enable MAX17048 and measure the full load to estimate runtime. 0 disables estimates.')}</small>
          </div>`:''}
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
    if(data.pinUse){
      field('ina219').checked=!!data.ina219;
      field('sagMv').value=data.sagMv??0;
      field('capacityWh').value=data.capacityWh??0;
      box.querySelectorAll('[data-pin]').forEach(el=>el.onclick=()=>{
        selectedPin=Number(el.dataset.pin);
        drawPins(current.pinUse);
      });
      box.querySelectorAll('input[type="checkbox"]').forEach(el=>el.addEventListener('change',()=>drawPins(current.pinUse)));
    }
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
    if(current.pinUse){
      const conflict=drawPins(current.pinUse);
      if(conflict)return alert(conflict);
      v.ina219=field('ina219').checked;
      for(const key of ['sagMv','capacityWh']){
        if(v.ina&&!field(key).reportValidity())return;
        v[key]=v.ina?Number(field(key).value):current[key]??0;
      }
      if(v.sagMv&&v.sagMv<1000)return alert(tr('Порог от 1000 мВ или 0.','Enter at least 1000 mV or 0.'));
    }
    if(v.relays&&v.buttons)return alert(tr('Реле и кнопки занимают одни и те же GPIO. Выберите один вариант.','Relays and buttons share pins. Choose one.'));
    if(v.fan&&!v.bme)return alert(tr('Включите BME280 для вентилятора.','Enable BME280 for fan control.'));
    if(v.tach&&!v.fan)return alert(tr('Включите охлаждение для тахометра.','Enable fan control for the tachometer.'));
    if(v.tfCheck&&!v.tf)return alert(tr('Включите журнал на microSD.','Enable microSD logging.'));
    if(v.aging&&(!v.gauge||!v.ina||!v.ups||!v.capacityWh))return alert(tr('Включите ИБП, MAX17048, INA и задайте ёмкость.','Enable UPS, MAX17048 and INA, then enter usable capacity.'));
    if(v.pwm&&!v.fan)return alert(tr('Включите охлаждение по BME280 для ШИМ.','Enable BME280 fan control for PWM.'));
    if(v.shed&&!v.ups&&!v.gauge)return alert(tr('Включите ИБП или MAX17048 для контроля нагрузки.','Enable UPS inputs or MAX17048 for load control.'));
    if(v.otaGuard&&(!(v.ina||v.ups||v.gauge)||v.ina&&!v.sagMv))
      return alert(tr('Для OTA включите ИБП, MAX17048 или INA. Для включённого INA нужен порог просадки.','Enable UPS, MAX17048 or INA for OTA. Each enabled INA requires a low voltage limit.'));
    if(v.saver&&!v.ups)return alert(tr('Для экономии заряда включите сигналы ИБП.','Enable UPS inputs for battery saver.'));
    if(extended)v.colors=events.map((_,i)=>parseInt(field('color'+i).value.slice(1),16));
    if(v.aging&&current.aging&&(v.batteryId!==current.batteryId||v.capacityWh!==current.capacityWh||v.shunt!==current.shunt||v.ina219!==!!current.ina219)&&
        !confirm(tr('Новые измерения заменят историю батареи. Продолжить?','New readings will replace battery history. Continue?')))return;
    if(v.retention&&v.retention!==current.retention&&!confirm(tr('Удалять старые суточные файлы RB28 на microSD? Срок хранения в днях — '+v.retention+'.',
      'Delete expired daily RB28 logs on microSD? Days to keep — '+v.retention+'.')))return;
    if((v.relays&&!current.relays||v.fan&&!current.fan||v.pwm&&!current.pwm)&&!confirm(tr('Драйверы и подтяжки подключены? Не подключайте нагрузку напрямую к GPIO.',
      'Are the drivers and pull resistors connected? Never drive a load directly from a GPIO.')))return;
    if(v.power&&!current.power&&!confirm(tr('Подключён отдельный ключ 5 В с входом EN на 3,3 В? Перезапуск модема будет отключать его питание.',
      'Is a separate 5 V switch with 3.3 V enable connected? Restarting the modem will cut its power.')))return;
    if(v.shed&&!current.shed&&!confirm(tr('К GPIO41 подключён только вход EN ключа? Нагрузка должна допускать автоматическое отключение и повторное включение.',
      'Is GPIO41 connected only to the switch enable input? Your load must allow automatic shutdown and restart.')))return;
    send('save',v);
  }
  return data=>{
    if(!current)build(data);
    current=data;
    drawPins(data.pinUse);
    get('strong').textContent=data.conflict?
      tr('Конфликт GPIO или SPI. Модули остановлены.','GPIO or SPI conflict. Accessories stopped.'):
      data.failed?tr('Проверьте настройки и доступную память.','Check settings and available memory.'):'';
    get('[data-profile]').textContent=data.car||data.dacha?
      !data.ups?tr('Для контроля питания в этом режиме включите сигналы ИБП.','Enable UPS inputs for power monitoring in this profile.'):
      data.car?tr('Авто · задержка при потере питания 10 с','Car · 10 s power loss delay'):
      tr('Дача · напоминания каждые 30 мин без сети питания','Dacha · reminders every 30 min without mains'):'';
    const missing=tr('Нет данных','No data'), ready=tr('Готово','Ready'), off=tr('Выкл.','Off');
    const sd={
      waiting:tr('Ожидаем записи','Waiting for a write'),
      ok:data.records?tr('Строка проверена','Row verified'):tr('FAT проверена','FAT checked'),
      mount:tr('Нет карты или не удалось открыть FAT','Card missing or FAT mount failed'),
      layout:tr('Повреждённая или неподдерживаемая структура FAT32','Invalid or unsupported FAT32 layout'),
      read:tr('Ошибка чтения карты','Card read failed'),
      dirty:tr('В FAT есть отметка сбоя. Проверьте карту на ПК.','FAT error flag set. Check the card on a computer.'),
      mirror:tr('Копии FAT не совпадают','FAT copies differ'),
      full:tr('Карта заполнена','Card full'),
      write:tr('Ошибка записи или повреждённый журнал','Write failed or incompatible log'),
      verify:tr('Не удалось подтвердить запись','Readback failed'),
      memory:tr('Недостаточно памяти для проверки','Insufficient memory for checks')
    };
    const state={
      tfCheck:(sd[data.sdHealth]||missing)+(Number.isFinite(data.sdFreeMiB)?tr(' · свободно ',' · free ')+data.sdFreeMiB+tr(' МиБ',' MiB'):''),
      tach:!data.tachReady?tr('Проверьте тахометр и охлаждение','Check tachometer and cooling'):
        (data.fanStall?tr('⚠ Остановка или нет сигнала · ','⚠ Stall or no signal · '):'')+
        (Number.isFinite(data.fanRpm)?data.fanRpm+tr(' об/мин',' RPM'):missing),
      aging:Number.isFinite(data.lossPct)&&Array.isArray(data.batteryHistory)?tr('Износ ≈ ','Estimated loss ≈ ')+data.lossPct+' %'+
        tr(' · учтённые циклы и ёмкость, от новых к старым — ',' · observed cycles and capacity, newest first — ')+
        data.batteryHistory.filter(v=>Number.isFinite(v.cycles)&&Number.isFinite(v.wh))
          .map(v=>v.cycles.toFixed(2)+' → '+v.wh.toFixed(2)+tr(' Вт·ч',' Wh')).join(' · '):
        tr('Ожидаем непрерывного разряда на 20 п. п. за 10 минут или дольше','Waiting for a 20-point discharge over at least 10 minutes'),
      rtc:data.clockOk?(data.seeded?tr('Время восстановлено из RTC','Time restored from RTC'):ready):missing,
      ina:Number.isFinite(data.mv)?(data.mv/1000).toFixed(3)+' V · '+data.ma+' mA':missing,
      ups:data.battery>=0?[(data.battery&1)?tr('От батареи','On battery'):tr('От сети','On mains'),
        data.battery&2?tr('Низкий заряд','Low battery'):''].filter(Boolean).join(' · '):missing,
      tf:data.card===2?tr('Ожидаем часы и подтверждение настроек','Waiting for time and settings confirmation'):
        data.card===1?tr('Записей за сеанс ','Rows this boot ')+data.records+(data.retention?tr(' · удалено файлов ',' · files removed ')+data.removed:''):
        data.card===-2?tr('Достигнут лимит файла','File limit reached'):
        data.card===-1?tr('Ошибка карты или файла','Card or file error'):missing,
      tft:data.tftStarted?tr('Передача включена · без обратной связи','Output active · no readback'):missing,
      eink:data.einkStatus===1?tr('Экран обновлён','Display refreshed'):data.einkStatus===-1?tr('Проверьте BUSY и подключение','Check BUSY and wiring'):tr('Ожидаем обновления','Waiting for refresh'),
      co2:Number.isFinite(data.co2Ppm)?data.co2Ppm+' ppm'+(data.co2High?tr(' · высокий уровень',' · high'):''):missing,
      pwm:data.pwmFault?tr('Ошибка ШИМ. Проверьте охлаждение.','PWM error. Check cooling.'):Number.isFinite(data.fanPct)?data.fanPct+' %':missing,
      shed:typeof data.loadOn==='boolean'?(data.loadOn?tr('Нагрузка включена','Load on'):tr('Нагрузка отключена','Load off')):missing,
      otaGuard:data.otaPowerOk?tr('Питание стабильно','Supply stable'):tr('OTA заблокировано. Проверьте питание и датчики.','OTA blocked. Check power and sensors.'),
      buttons:data.buttonsOk?ready:missing,
      power:data.powerReady?tr('Управление включено','Control enabled'):missing,
      bme:Number.isFinite(data.ambientC)&&Number.isFinite(data.humidityPct)?data.ambientC.toFixed(1)+' °C · '+data.humidityPct.toFixed(1)+' %':missing,
      gauge:Number.isFinite(data.chargePct)?data.chargePct+' % · '+data.batteryMv+' mV'+(data.chargeLow?tr(' · низкий заряд',' · low'):''):missing,
      saver:data.saving?tr('Экономия активна','Saving power')+(data.txLimited?' · Wi-Fi ≤ 7 dBm':''):tr('Ожидание','Standby'),
      fan:data.fanOn===undefined?missing:data.fanOn?tr('Вкл.','On'):off,
      rgb:data.rgbReady?(data.saving?off:ready):tr('Пиксель недоступен','Pixel unavailable'),
      relays:data.relayReady?ready:tr('Выходы заблокированы. Проверьте питание и датчики.','Outputs locked. Check power and sensors.')
    };
    if(data.historyFault)state.aging+=tr(' · ⚠ История не сохранена',' · ⚠ History was not saved');
    if(Number.isFinite(data.powerW))state.ina+=' · '+data.powerW.toFixed(2)+' W';
    if(Number.isFinite(data.wh))state.ina+=tr(' · с запуска ',' · since boot ')+data.wh.toFixed(3)+' Wh · min '+data.minMv+' mV';
    if(data.sagMv&&Number.isFinite(data.sagCount))state.ina+=tr(' · просадок ',' · dips ')+data.sagCount+(data.sag?' ⚠':'');
    if(Number.isFinite(data.runtimeMin))state.ina+=' · ≈ '+data.runtimeMin+tr(' мин',' min');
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
   tfCheck:true,sdHealth:'ok',sdFreeMiB:7400,tach:false,ppr:2,aging:true,batteryId:1,
   lossPct:10,cycles:5.2,batteryHistory:[{cycles:5.2,wh:28.5},{cycles:5,wh:29.1}],
   pinUse:{ds:true,eth:[12,11,13,14,10,9],pixel:21,sda:17,scl:18,gps:true,rtu:true,contact:true},
   sagMv:4750,capacityWh:32,minMv:4830,powerW:3.707,wh:9.2,sag:false,sagCount:0,
   eink:false,einkStatus:0,co2:true,co2Ppm:742,co2Limit:1200,pwm:false,fanPct:0,shed:false,otaGuard:false,otaPowerOk:true,
   bme:true,ambientC:27.6,humidityPct:52.3,gauge:true,chargePct:87,batteryMv:4040,lowPct:20,retention:14,removed:2,
   fan:true,fanC:40,fanOn:false,relays:true,relayReady:true,left1:0,left2:0,saver:true,rgb:true,rgbReady:true,
   colors:[0x00a030,0xdc0000,0x50b4ff,0xff7800,0xff0078,0x9600ff]});
