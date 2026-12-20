RB.add('routes','Профили VPN и Wi-Fi','VPN and Wi-Fi profiles',(box,{tr,send,demo,state})=>{
  box.innerHTML=`
    <strong role="status" data-state="vpn"></strong>
    <label>${tr('Активный VPN','Active VPN')}<select name="active"></select></label>
    <label data-picker hidden>${tr('Добавить подключённое устройство','Add a connected device')}<select name="device"></select></label>
    <label>${tr('Только эти клиенты · до 10 MAC-адресов','Only these clients · up to 10 MAC addresses')}
      <textarea name="clients" rows="2" spellcheck="false" placeholder="02:11:22:33:44:55"></textarea>
    </label>
    <small>${tr('Разделяйте адреса пробелами или запятыми. Без списка новый профиль направляет всех через VPN. При обрыве туннеля выбранные клиенты теряют доступ в интернет.',
      'Separate MAC addresses with spaces or commas. Leave blank to route everyone through a saved profile. Selected clients lose Internet access if the tunnel drops.')}</small>
    <small>${tr('DNS роутера общий. При выборе по MAC настройте защищённый DNS на самих устройствах, чтобы запросы шли через VPN.',
      'The router shares a DNS resolver. With MAC selection, configure encrypted DNS on the devices to send queries through the VPN.')}</small>
    <button class="btn primary" type="button" name="vpnSelect">${tr('Применить VPN','Apply VPN')}</button>
    <details>
      <summary>${tr('Сохранить или удалить туннель','Save or delete a tunnel')}</summary>
      <div class="stack">
        <label>${tr('Ячейка VPN','VPN slot')}<select name="vpnSlot"></select></label>
        <label>${tr('Название','Name')}<input name="name" maxlength="32" autocomplete="off" required></label>
        <label class="private">WireGuard / AmneziaWG · .conf<input type="file" name="conf" accept=".conf,text/plain" required></label>
        <small>${tr('До 3072 байт. Один узел с AllowedIPs = 0.0.0.0/0. Загружайте ключи только в доверенной сети. Активный профиль защищён от замены.',
          'Up to 3072 bytes. One peer with AllowedIPs = 0.0.0.0/0. Upload keys only on a trusted network. Switch away before replacing an active profile.')}</small>
        <div class="row wrapline">
          <button class="btn" type="button" name="vpnSave">${tr('Сохранить VPN','Save VPN')}</button>
          <button class="btn soft" type="button" name="vpnRemove">${tr('Удалить VPN','Delete VPN')}</button>
        </div>
      </div>
    </details>
    <strong data-state="wifi"></strong>
    <label>${tr('Предпочтительная сеть Wi-Fi WAN','Preferred Wi-Fi uplink')}<select name="preferred"></select></label>
    <label data-original>${tr('BSSID сети из настроек WAN','BSSID for the original WAN network')}<input name="originalBssid" maxlength="17" spellcheck="false" placeholder="02:11:22:33:44:55" autocomplete="off"></label>
    <label class="row">${tr('Пробовать другие сохранённые сети','Try other saved networks')}<input name="automatic" type="checkbox"></label>
    <small>${tr('BSSID закрепляет сеть за одной точкой доступа. Пустое поле разрешает любую точку с этим SSID. Для входа в сеть отеля используйте инструкции отеля. Проверка доступна в разделе «Память и связь».',
      'A BSSID pins a network to one access point. Leave blank to allow any access point with that SSID. Follow hotel instructions for sign-in. Check for a sign-in page in Memory and connection.')}</small>
    <small>${tr('Для режима путешествий выберите Wi-Fi STA в настройках WAN. Профиль Travel включает DHCP и перебор сетей, включая сохранённые открытые.',
      'Choose Wi-Fi STA in WAN settings for travel. The Travel preset enables DHCP and cycles through saved networks, including open ones.')}</small>
    <button class="btn primary" type="button" name="wifiSelect">${tr('Применить Wi-Fi','Apply Wi-Fi')}</button>
    <details>
      <summary>${tr('Сохранить или удалить сеть','Save or delete a network')}</summary>
      <div class="stack">
        <label>${tr('Ячейка Wi-Fi','Wi-Fi slot')}<select name="wifiSlot"></select></label>
        <label>SSID · 2.4 GHz<input name="ssid" maxlength="32" required autocomplete="off"></label>
        <label>BSSID · ${tr('необязательно','optional')}<input name="bssid" maxlength="17" placeholder="02:11:22:33:44:55" autocomplete="off" spellcheck="false"></label>
        <label class="row">${tr('Открытая сеть без пароля','Open network without a password')}<input type="checkbox" name="open"></label>
        <label class="private">${tr('Пароль Wi-Fi','Wi-Fi password')}<input name="password" type="password" minlength="8" maxlength="63" required autocomplete="new-password"></label>
        <div class="row wrapline">
          <button class="btn" type="button" name="wifiSave">${tr('Сохранить сеть','Save network')}</button>
          <button class="btn soft" type="button" name="wifiRemove">${tr('Удалить сеть','Delete network')}</button>
        </div>
      </div>
    </details>
    <small role="alert"></small>`;
  const el=name=>box.querySelector('[name="'+name+'"]');
  const error=box.querySelector('[role=alert]');
  const empty=tr('Свободно','Empty');
  const bytes=s=>new TextEncoder().encode(s).length;
  const pin=name=>{
    const s=el(name).value.trim().toUpperCase();
    if(s && (!/^[0-9A-F][02468ACE](:[0-9A-F]{2}){5}$/.test(s)||s==='00:00:00:00:00:00')) {
      error.textContent=tr('Проверьте BSSID точки доступа.','Check the access point BSSID.');
      el(name).focus();
      return null;
    }
    error.textContent='';
    return s;
  };
  let initial=true, data={}, deviceKey;
  function connectedDevices(){
    const clients=state?.()?.clients||[];
    const key=JSON.stringify(clients.map(c=>[c.mac,c.name]));
    if(deviceKey===key)return;
    deviceKey=key;
    box.querySelector('[data-picker]').hidden=!clients.length;
    const menu=el('device');
    menu.replaceChildren(new Option(tr('Выберите устройство','Choose a device'),''));
    for(const c of clients)menu.add(new Option(c.name?c.name+' · '+c.mac:c.mac,c.mac));
  }
  const addresses=()=>el('clients').value.split(/[\s,]+/).filter(Boolean).map(s=>s.toUpperCase());
  el('device').onchange=()=>{
    const mac=el('device').value.toUpperCase(), selected=addresses();
    if(mac && !selected.includes(mac)) el('clients').value=[...selected,mac].join('\n');
    el('device').value='';
  };
  function wifiEditor(){
    const entry=data.networks?.[Number(el('wifiSlot').value)-1];
    el('ssid').value=entry?.ssid||'';
    el('bssid').value=entry?.bssid||'';
    el('open').checked=!!entry?.open;
    el('password').value='';
    el('password').disabled=el('open').checked;
    el('wifiRemove').disabled=demo || !entry?.ssid || +el('wifiSlot').value===data.preferred;
  }
  function vpnEditor(){
    const slot=Number(el('vpnSlot').value);
    el('name').value=data.vpns?.[slot-1]||'';
    el('conf').value='';
    el('vpnSave').disabled=demo || slot===data.active;
    el('vpnRemove').disabled=el('vpnSave').disabled || !el('name').value;
  }
  function wifiPolicy(){
    box.querySelector('[data-original]').hidden=!!+el('preferred').value || (!!data.travel && !!data.networks?.some(n=>n?.ssid));
    el('automatic').disabled=!+el('preferred').value || data.travel;
    el('automatic').checked=!!data.travel || (!el('automatic').disabled && !!data.automatic);
  }
  el('open').onchange=()=>{
    el('password').value='';
    el('password').disabled=el('open').checked;
  };
  el('preferred').onchange=wifiPolicy;
  el('vpnSlot').onchange=vpnEditor;
  el('wifiSlot').onchange=wifiEditor;
  el('vpnSelect').onclick=()=>{
    const clients=addresses();
    if(clients.length>10 || new Set(clients).size!==clients.length ||
      clients.some(s=>!/^([0-9A-F]{2}:){5}[0-9A-F]{2}$/.test(s)))
      return error.textContent=tr('Проверьте список MAC-адресов.','Check the MAC address list.');
    if(clients.length && !+el('active').value && !data.legacyEnabled)
      return error.textContent=tr('Сначала выберите включённый VPN.','Select an enabled VPN first.');
    error.textContent='';
    send('vpnSelect',{slot:+el('active').value,clients});
  };
  el('wifiSelect').onclick=()=>{
    const slot=+el('preferred').value;
    const usePin=!box.querySelector('[data-original]').hidden;
    const bssid=usePin?pin('originalBssid'):'';
    if(bssid!==null)send('wifiSelect',{slot,automatic:!!slot && el('automatic').checked,...(usePin?{bssid}:{})});
  };
  const overwrite=()=>confirm(tr('Заменить сохранённый профиль?','Replace the saved profile?'));
  el('vpnSave').onclick=async()=>{
    if(!el('name').reportValidity() || !el('conf').reportValidity())return;
    const slot=+el('vpnSlot').value, name=el('name').value.trim(), file=el('conf').files[0];
    if(!name || bytes(name)>32 || !file || !file.size || file.size>3072)
      return error.textContent=tr('Название до 32 байт, файл до 3072 байт.','Use a name up to 32 bytes and a file up to 3072 bytes.');
    if(data.vpns?.[slot-1] && !overwrite())return;
    error.textContent='';
    let conf;
    try{conf=await file.text();}catch{error.textContent=tr('Ошибка чтения файла.','Cannot read the file.');return;}
    if(await send('vpnSave',{slot,name,conf}))el('conf').value='';
  };
  el('wifiSave').onclick=async()=>{
    if(!el('ssid').reportValidity() || !el('password').reportValidity())return;
    const slot=+el('wifiSlot').value, ssid=el('ssid').value, open=el('open').checked;
    const password=open?'':el('password').value;
    const bssid=pin('bssid');
    if(bssid===null)return;
    if(bytes(ssid)>32 || bytes(password)>63)
      return error.textContent=tr('SSID до 32 байт, пароль до 63 байт.','Use an SSID up to 32 bytes and a password up to 63 bytes.');
    if(data.networks?.[slot-1]?.ssid && !overwrite())return;
    error.textContent='';
    if(await send('wifiSave',{slot,ssid,open,password,bssid}))el('password').value='';
  };
  for(const type of ['wifi','vpn'])el(type+'Remove').onclick=()=>{
    if(confirm(tr('Удалить сохранённый профиль?','Delete this saved profile?')))
      send(type+'Remove',{slot:+el(type+'Slot').value});
  };
  return d=>{
    data=d;
    connectedDevices();
    const active=d.vpns?.[d.active-1] || tr('Основной VPN','Original VPN');
    const state=d.invalid?tr('Ошибка профиля','Invalid profile'):d.paused?tr('Пауза до перезагрузки','Paused until reboot'):
      d.up?tr('Подключён','Connected'):d.active||d.legacyEnabled?tr('Нет связи','Disconnected'):tr('Отключён','Off');
    box.querySelector('[data-state=vpn]').textContent=active+' · '+state;
    const current=d.networks?.[d.attempting-1]?.ssid;
    box.querySelector('[data-state=wifi]').textContent=!d.station?tr('Wi-Fi STA выключен','Wi-Fi STA inactive'):
      (current?'Wi-Fi STA · '+current:tr('Wi-Fi STA · основная сеть','Wi-Fi STA · original network'))+
        (d.connectedBssid?' · BSSID '+d.connectedBssid:'');
    if(!initial)return;
    initial=false;
    el('active').add(new Option(tr('Основной VPN','Original VPN')+(d.legacyEnabled?'':tr(' · выкл.',' · off')),'0'));
    el('preferred').add(new Option(d.travel?tr('Первая сохранённая сеть','First saved network'):tr('Из настроек WAN','Use WAN settings'),'0'));
    for(let i=0;i<4;i++){
      const name=d.vpns?.[i];
      if(name)el('active').add(new Option((i+1)+' · '+name,i+1));
      el('vpnSlot').add(new Option((i+1)+' · '+(name||empty),i+1));
    }
    for(let i=0;i<6;i++){
      const n=d.networks?.[i];
      const name=n?.ssid?n.ssid+(n.open?tr(' · открытая',' · open'):''):'';
      if(name)el('preferred').add(new Option(name,i+1));
      el('wifiSlot').add(new Option((i+1)+' · '+(name||empty),i+1));
    }
    el('active').value=d.invalid?0:d.active||0;
    el('preferred').value=d.preferred||0;
    el('originalBssid').value=d.bssid||'';
    el('clients').value=(d.clients||[]).join('\n');
    const slot=(d.vpns||[]).findIndex(n=>!n);
    el('vpnSlot').value=slot>=0?slot+1:d.active===1?2:1;
    const free=Array.from({length:6},(_,i)=>i+1).find(i=>!d.networks?.[i-1]?.ssid);
    el('wifiSlot').value=free||1;
    wifiEditor();
    vpnEditor();
    wifiPolicy();
  };
},{active:1,vpns:['Office','Home','',''],up:true,clients:['00:12:34:56:78:90'],
  station:true,preferred:1,attempting:1,connectedBssid:'02:23:45:67:89:AB',automatic:true,
  networks:[{ssid:'Phone',bssid:'02:23:45:67:89:AB'},{ssid:'Hotel',open:true}]});
