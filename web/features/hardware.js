RB.add('hardware','Оборудование','Hardware',(box,{tr,send})=>{
  const modules=[
    ['rtc', tr('Часы DS3231','DS3231 clock'), 'SDA 17 · SCL 18 · 0x68'],
    ['ina', tr('Питание USB · INA226','USB power · INA226'), 'SDA 17 · SCL 18 · 0x40'],
    ['ups', tr('Сигналы ИБП','UPS inputs'), tr('GPIO1 от батареи · GPIO2 низкий заряд · активный низкий уровень','GPIO1 on battery · GPIO2 low battery · active low')],
    ['tf', tr('Журнал на microSD','microSD log'), tr('Встроенный слот · FAT32 · RB27.CSV · до 8 МиБ','Onboard slot · FAT32 · RB27.CSV · up to 8 MiB')],
    ['tft', 'ST7789 · 240 × 240', 'SCK 15 · MOSI 38 · DC 47 · CS 48'],
    ['buttons',tr('Кнопки · удержание 1,5 с','Buttons · hold 1.5 s'),tr('На GND · 39 смена WAN · 41 пауза VPN с перезагрузкой · 42 перезапуск модема','To GND · 39 switch WAN · 41 pause VPN with reboot · 42 restart modem')],
    ['power',tr('Внешний ключ питания модема','External modem power switch'),tr('GPIO16 · открытый сток · подтяжка EN к 3,3 В · 0 отключает','GPIO16 · open drain · pull EN up to 3.3 V · low turns off')]
  ];
  box.innerHTML=`
    <small>${tr('Только для Waveshare S3-ETH без камеры и внешнего JTAG. Перед монтажом обесточьте плату. Только логика 3,3 В.','For Waveshare S3-ETH without a camera or external JTAG. Disconnect power before wiring. Use 3.3 V logic only.')}</small>
    <strong role="status"></strong>
    ${modules.map(([name,title,hint])=>`
      <div class="stack">
        <label class="row">${title}<input type="checkbox" name="${name}"></label>
        <small>${hint}</small>
        <b data-state="${name}"></b>
        ${name==='ina'?`<label data-shunt>${tr('Шунт, мОм (R010 = 10)','Shunt, mΩ (R010 = 10)')}
           <input type="number" min="1" max="100" step="1" required value="10" name="shunt"></label>`:''}
      </div>`).join('')}
    <small>${tr('GPIO16 управляет только входом EN отдельного ключа. Исключите обратную подачу 5 В в плату.','Connect GPIO16 only to the enable input of a separate switch. Prevent 5 V backfeed into the board.')}</small>
    <button type="button" class="btn primary">${tr('Сохранить и перезагрузить','Save and restart')}</button>`;
  const field=name=>box.querySelector(`[name="${name}"]`);
  const showShunt=()=>{box.querySelector('[data-shunt]').hidden=!field('ina').checked;};
  field('ina').onchange=showShunt;
  let first=true, power=false, shunt=10;
  box.querySelector('button').onclick=async()=>{
    const values={};
    modules.forEach(([name])=>{values[name]=field(name).checked;});
    if(values.ina&&!field('shunt').reportValidity())return;
    values.shunt=values.ina?Number(field('shunt').value):shunt;
    if(values.power&&!power&&!confirm(tr('Подключён отдельный ключ 5 В с входом EN на 3,3 В? Перезапуск модема будет отключать его питание.',
      'Is a separate 5 V switch with 3.3 V enable connected? Restarting the modem will cut its power.')))return;
    await send('save',values);
  };
  return data=>{
    power=!!data.power;
    shunt=data.shunt||10;
    if(first){
      first=false;
      modules.forEach(([name])=>{field(name).checked=!!data[name];});
      field('shunt').value=shunt;
      showShunt();
    }
    box.querySelector('strong').textContent=data.conflict?
      tr('Конфликт GPIO или SPI. Модули остановлены.','GPIO or SPI conflict. Accessories stopped.'):
      data.failed?tr('Проверьте настройки и доступную память.','Check settings and available memory.'):'';
    const missing=tr('Нет данных','No data'), ready=tr('Готово','Ready');
    const state={
      rtc:data.clockOk?(data.seeded?tr('Время восстановлено из RTC','Time restored from RTC'):ready):missing,
      ina:Number.isFinite(data.mv)?(data.mv/1000).toFixed(3)+' V · '+data.ma+' mA':missing,
      ups:data.battery>=0?[(data.battery&1)?tr('От батареи','On battery'):tr('От сети','On mains'),
        data.battery&2?tr('Низкий заряд','Low battery'):''].filter(Boolean).join(' · '):missing,
      tf:data.card>0?tr('Записей за сеанс ','Rows this boot ')+data.records:
        data.card===-2?tr('Достигнут лимит файла','File limit reached'):
        data.card===-1?tr('Ошибка карты или файла','Card or file error'):missing,
      tft:data.tftStarted?tr('Передача включена · без обратной связи','Output active · no readback'):missing,
      buttons:data.buttonsOk?ready:missing,
      power:data.powerReady?tr('Управление включено','Control enabled'):missing
    };
    modules.forEach(([name])=>{box.querySelector(`[data-state="${name}"]`).textContent=data[name]?state[name]:'';});
  };
},{rtc:true,clockOk:true,ina:true,shunt:10,mv:5010,ma:740,ups:true,battery:0,tf:true,card:1,records:137});
