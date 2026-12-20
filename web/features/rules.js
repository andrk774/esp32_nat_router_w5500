RB.add('rules','Доступ в интернет и Wi-Fi','Internet access and Wi-Fi',(box,{tr,send,state})=>{
  const el=name=>box.querySelector('[name="'+name+'"]');
  const days=tr('Пн Вт Ср Чт Пт Сб Вс','Mo Tu We Th Fr Sa Su').split(' ');
  const speed=(key,label)=>`<label>${label}<input type="number" name="${key}" min="0" max="1000000" required></label>`;
  const button=(key,label,extra='')=>`<button type="button" class="btn ${extra}" name="${key}">${label}</button>`;
  box.innerHTML=`
    <div class="tile stack">
      ${button('pause','', 'danger')}
      <small>${tr('Все клиенты сохранят доступ к локальной сети, DHCP и панели. Пауза действует до ручного включения или перезагрузки.','Clients keep access to the LAN, DHCP and dashboard. The pause ends when you resume or reboot.')}</small>
    </div>
    <h3>${tr('Временный пароль домашнего Wi-Fi','Temporary home Wi-Fi password')}</h3>
    <small>${tr('Только для защищённой сети. Пароль заменит основной через несколько секунд. Все устройства отключатся при замене и возврате пароля. Доступ к локальной сети сохранится. Для изоляции используйте гостевой режим.','For secured networks only. The new password replaces the original in a few seconds. Each change disconnects all devices. Local access stays available. Use guest mode for isolation.')}</small>
    <div class="stack" data-temporary>
      <label>${tr('Новый пароль · 8–63 знака ASCII','New password · 8–63 ASCII characters')}
        <input type="password" name="password" minlength="8" maxlength="63" autocomplete="new-password" required>
      </label>
      <label>${tr('Срок действия в минутах','Duration in minutes')}
        <input type="number" name="minutes" min="5" max="1440" value="60" required>
      </label>
      ${button('activate',tr('Временно заменить пароль','Set temporary password'),'soft')}
    </div>
    <small name="expiry" role="status"></small>
    ${button('restore',tr('Вернуть основной пароль','Restore original password'),'soft')}

    <h3 class="rule">${tr('Важные устройства и резервный 4G','Important devices and 4G backup')}</h3>
    <label class="row">${tr('На резервном 4G всегда пускать только устройства из списка','Always limit 4G backup to listed devices')}<input type="checkbox" name="backupOnly"></label>
    <label>${tr('До 16 MAC-адресов, по одному в строке','Up to 16 MAC addresses, one per line')}
      <textarea name="macs" rows="3" spellcheck="false" maxlength="320" placeholder="02:12:34:56:78:90"></textarea>
    </label>
    <label>${tr('Добавить подключённое устройство','Add a connected device')}<select name="clients"></select></label>
    <small>${tr('Список также определяет, кому доступен резерв пакета в «LTE и тарифы SIM», даже при снятом флажке. Для стабильной работы отключите смену MAC на устройстве в этой сети.','The SIM allowance reserve in LTE and SIM plans also uses this list, even when unchecked. Use a stable MAC address on this network.')}</small>

    <h3 class="rule">${tr('Скорость гостевой сети','Guest bandwidth')}</h3>
    <small>${tr('Кбит/с · 0 снимает ограничение. Действует в гостевом режиме.','kbit/s · 0 means unlimited. Applies in guest mode.')}</small>
    <div class="pair">${speed('guestDown',tr('Загрузка','Download'))}${speed('guestUp',tr('Отдача','Upload'))}</div>

    <h3 class="rule">${tr('Когда выключать точку доступа','Wi-Fi off schedule')}</h3>
    <small>${tr('Укажите дни отключения по местному времени. Пустой выбор отменяет расписание. Точка может быть выключена до 18 часов. После перезагрузки у вас есть 5 минут для входа.','Select local start days. Clear all days to disable. Off periods can last up to 18 hours. You have 5 minutes to sign in after a reboot.')}</small>
    <div class="calendar">${days.map((day,i)=>`<button type="button" data-day="${1<<i}" aria-pressed="false">${day}</button>`).join('')}</div>
    <div class="pair">
      <label>${tr('Выключить','Turn off')}<input type="time" name="start" required></label>
      <label>${tr('Включить','Turn on')}<input type="time" name="end" required></label>
    </div>
    <small name="clock"></small>
    <label class="row">${tr('Менять канал при сильных помехах','Change channel on strong interference')}<input type="checkbox" name="autoChannel"></label>
    <small>${tr('Только без подключённых клиентов. Два сканирования с интервалом 5 минут должны показать более свободный канал.','Only while no clients are connected. Two scans 5 minutes apart must agree on a clearer channel.')}</small>
    <small name="channel"></small>

    <h3 class="rule">${tr('Видеозвонки и онлайн-игры','Video calls and online games')}</h3>
    <small>${tr('Каждое правило задаёт протокол и порт сервера. Кнопки добавляют примеры. Уточните порты у поставщика сервиса.','Each rule specifies a protocol and server port. The buttons add examples. Check the ports with your provider.')}</small>
    <div class="pair">${button('calls',tr('+ Звонки','+ Calls'))}${button('games',tr('+ Игры','+ Games'))}</div>
    <label>${tr('До 12 правил, по одному в строке','Up to 12 rules, one per line')}
      <textarea name="ports" rows="3" maxlength="240" spellcheck="false" placeholder="UDP 3478-3481&#10;TCP 443"></textarea>
    </label>
    ${speed('background',tr('Предел для остальных соединений, Кбит/с','Other traffic limit, kbit/s'))}
    <small>${tr('Лимит действует 2 секунды после каждого приоритетного пакета. Если задан приоритет по MAC, применяется меньший предел. Для отключения очистите список и задайте 0.','The limit lasts 2 seconds after each priority packet. The lower limit applies when MAC priority is set. To disable, clear the list and enter 0.')}</small>

    <h3 class="rule">${tr('Локальные имена и резерв DNS','Local names and DNS failover')}</h3>
    <label>${tr('Имя и последнее число адреса IPv4 · до 12 строк','Name and final IPv4 octet · up to 12 lines')}
      <textarea name="hosts" rows="3" maxlength="480" placeholder="printer 42" autocapitalize="none" spellcheck="false"></textarea>
      <small name="example"></small>
    </label>
    <label>${tr('Порядок проверки резервных DNS','Backup DNS probe order')}
      <select name="fallback">
        <option value="0">${tr('Выключено','Off')}</option>
        <option value="1">1.1.1.1 → 9.9.9.9 → 8.8.8.8</option>
        <option value="2">9.9.9.9 → 8.8.8.8 → 1.1.1.1</option>
        <option value="3">8.8.8.8 → 1.1.1.1 → 9.9.9.9</option>
      </select>
    </label>
    <small>${tr('При сбое основного DNS запросы клиентов получит первый доступный сервер из списка. После восстановления роутер вернётся к основному.','If the main DNS fails, the first available server in the list receives client queries until the main server recovers.')}</small>
    <small name="resolver"></small>
    <small role="alert" class="danger" name="problem"></small>
    ${button('save',tr('Сохранить правила и перезапустить','Save rules and restart'),'primary')}`;

  const lines=key=>el(key).value.split(/\r?\n/).map(v=>v.trim().replace(/\s+/g,' ')).filter(Boolean);
  function append(key,value){
    if(value && !lines(key).some(v=>v.toUpperCase()===value.toUpperCase()))
      el(key).value=[...lines(key),value].join('\n');
  }
  el('clients').onchange=()=>{ append('macs',el('clients').value);el('clients').value=''; };
  el('calls').onclick=()=>append('ports','UDP 3478-3481');
  el('games').onclick=()=>append('ports','UDP 27015-27030');
  const week=[...box.querySelectorAll('[data-day]')];
  function mark(day,on){
    day.setAttribute('aria-pressed',String(on));
    day.classList.toggle('primary',on);
  }
  week.forEach(day=>day.onclick=()=>mark(day,day.getAttribute('aria-pressed')!=='true'));
  const showTime=n=>[Math.floor(n/60),n%60].map(x=>String(x).padStart(2,'0')).join(':');
  const minutes=key=>el(key).value.split(':').reduce((n,x)=>n*60+Number(x),0);
  const problem=msg=>{ el('problem').textContent=msg; };
  let first=true,blocked=false,reserve=false,clientList='';
  function showBlock(pause){
    blocked=pause;
    el('pause').textContent=pause?tr('Вернуть интернет всем клиентам','Resume internet for everyone'):tr('Отключить интернет всем клиентам','Pause internet for everyone');
    el('pause').classList.toggle('danger',!pause);
    el('pause').classList.toggle('primary',pause);
  }
  el('pause').onclick=async()=>{
    const next=!blocked;
    if(await send(next?'pause':'resume'))showBlock(next);
  };
  el('activate').onclick=async()=>{
    const pw=el('password');
    pw.setCustomValidity(/^[ -~]{8,63}$/.test(pw.value)?'':tr('Введите 8–63 печатных знака ASCII.','Use 8–63 printable ASCII characters.'));
    if(!pw.reportValidity()||!el('minutes').reportValidity())return;
    if(await send('temporary',{password:pw.value,minutes:Number(el('minutes').value)}))pw.value='';
  };
  el('restore').onclick=()=>send('restore');
  el('save').onclick=()=>{
    problem('');
    for(const key of ['start','end','guestDown','guestUp','background'])if(!el(key).reportValidity())return;
    const days=week.reduce((mask,day)=>mask|(day.getAttribute('aria-pressed')==='true'?Number(day.dataset.day):0),0);
    const start=minutes('start'),end=minutes('end'),off=(end-start+1440)%1440;
    if(days&&(!off||off>1080))return problem(tr('Укажите интервал от минуты до 18 часов.','Set an off interval from 1 minute to 18 hours.'));
    const backupOnly=el('backupOnly').checked,macs=lines('macs').map(v=>v.toUpperCase());
    if(reserve&&!macs.length)return problem(tr('Перед очисткой списка отключите резерв в «LTE и тарифы SIM».',
      'Disable the reserve in LTE and SIM plans before clearing this list.'));
    if((backupOnly&&!macs.length)||macs.length>16||new Set(macs).size!==macs.length||
       macs.some(v=>!/^([A-F0-9][02468ACE])(:[A-F0-9]{2}){5}$/.test(v)||v==='00:00:00:00:00:00'))
      return problem(tr('Проверьте список MAC-адресов. Уберите повторы.','Check the MAC list and remove duplicates.'));
    const ports=lines('ports').map(v=>v.toUpperCase()),background=Number(el('background').value);
    if(!!ports.length!==!!background||ports.length>12||ports.some(v=>{
      const m=v.match(/^(UDP|TCP) (\d{1,5})(?:-(\d{1,5}))?$/);
      return !m||+m[2]<1||+m[2]>65535||(m[3]&&(+m[3]<+m[2]||+m[3]>65535));
    }))return problem(tr('Проверьте правила портов и предел для остальных соединений.','Check port rules and the limit for other traffic.'));
    const hosts=lines('hosts').map(v=>v.toLowerCase());
    if(hosts.length>12||new Set(hosts.map(v=>v.split(' ')[0])).size!==hosts.length||hosts.some(v=>{
      const m=v.match(/^[a-z0-9](?:[a-z0-9-]{0,29}[a-z0-9])? (\d{1,3})$/);
      return !m||+m[1]<1||+m[1]>254;
    }))return problem(tr('Укажите уникальные имена до 31 знака и число от 1 до 254.','Use unique names up to 31 characters and a number from 1 to 254.'));
    send('save',{backupOnly,macs,ports,background,hosts,start,end,days,autoChannel:el('autoChannel').checked,
      guestDown:Number(el('guestDown').value),guestUp:Number(el('guestUp').value),fallback:Number(el('fallback').value)});
  };
  return data=>{
    if(first){
      first=false;
      for(const key of ['backupOnly','autoChannel'])el(key).checked=!!data[key];
      for(const key of ['guestDown','guestUp','background','fallback'])el(key).value=data[key]||0;
      for(const key of ['macs','hosts','ports'])el(key).value=(data[key]||[]).join('\n');
      for(const key of ['start','end'])el(key).value=showTime(data[key]||0);
      week.forEach(day=>mark(day,!!(data.days&Number(day.dataset.day))));
    }
    const router=state(), clients=router.clients||[], hash=JSON.stringify(clients.map(c=>[c.name,c.mac]));
    if(hash!==clientList){
      clientList=hash;
      el('clients').replaceChildren(new Option(tr('Выбрать устройство','Choose a device'),''),...clients.map(c=>new Option([c.name,c.mac].filter(Boolean).join(' · '),c.mac)));
    }
    reserve=!!data.reserveEnabled;
    showBlock(!!data.block);
    box.querySelector('[data-temporary]').hidden=!!data.remaining||!!data.changing;
    el('restore').hidden=!data.remaining;
    el('expiry').textContent=data.passwordError?tr('Не удалось сменить пароль.','Password change failed.'):data.changing?
      tr('Пароль меняется…','Changing password…'):data.remaining?
      tr('До возврата основного пароля, мин. ','Original password returns in minutes · ')+Math.ceil(data.remaining/60):
      tr('Перезагрузка сразу вернёт основной пароль.','A reboot immediately restores the original password.');
    el('clock').textContent=router.clock?'':tr('Расписание ждёт синхронизации часов.','The schedule is waiting for clock sync.');
    el('channel').textContent=data.channelLocked?tr('Фиксированный канал или Wi-Fi WAN. Автовыбор приостановлен.','Paused for a fixed channel or Wi-Fi WAN.'):
      data.lastChannel?tr('Последний выбранный канал ','Last selected channel ')+data.lastChannel:'';
    el('example').textContent='printer.home.arpa → '+(router.apIp||'192.168.4.1').replace(/\d+$/,'42');
    el('resolver').textContent=data.dnsLocked?tr('Резерв отключён при DoH или VPN.','DNS failover is disabled with DoH or VPN.'):
      data.fallbackIp?tr('Активен резервный DNS ','Active backup DNS ')+data.fallbackIp:'';
  };
},{backupOnly:false,reserveEnabled:true,macs:['02:12:34:56:78:90'],guestDown:2048,guestUp:512,autoChannel:true,
   start:1380,end:420,days:31,ports:['UDP 3478-3481'],background:2000,hosts:['printer 42'],fallback:2});
