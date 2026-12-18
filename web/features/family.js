RB.add('family','Семья и гости','Family and guests',(box,{tr,send,state})=>{
  const el=name=>box.querySelector('[name="'+name+'"]');
  const btn=(name,title,cls='soft')=>`<button type="button" class="btn ${cls}" name="${name}">${title}</button>`;
  const num=(name,title,max,min=0)=>`<label>${title}<input type="number" required min="${min}" max="${max}" name="${name}"></label>`;
  const check=(name,title)=>`<label><input type="checkbox" name="${name}">${title}</label>`;
  const times=(a,b)=>`<div class="pair"><label>${tr('С','From')}<input required type="time" name="${a}"></label>
    <label>${tr('До','Until')}<input required type="time" name="${b}"></label></div>`;
  const week=tr('Пн Вт Ср Чт Пт Сб Вс','Mo Tu We Th Fr Sa Su').split(' ');
  const categories=[tr('Для взрослых','Adult content'),tr('Ставки','Betting'),tr('Соцсети','Social media'),
    tr('Игры','Games'),tr('Видео','Video')];
  box.innerHTML=`
    <small role="alert" name="warning"></small>
    <label>${tr('Профиль или группа','Profile or group')}<select name="slot"></select></label>
    <div class="stack tile" name="summary">
      <strong name="today"></strong><div class="meter"><span name="bar"></span></div>
      <small name="usage"></small>
      ${btn('bonus',tr('+30 минут сегодня','+30 minutes today'),'primary')}
    </div>
    <details open><summary>${tr('Устройства и ограничения','Devices and limits')}</summary>
    <div class="stack">
      <label>${tr('Название · до 32 байт','Name · up to 32 bytes')}<input name="label" maxlength="32" required></label>
      ${check('child',tr('Детский профиль','Child profile'))}
      ${btn('preset',tr('Детский шаблон · час в день с 8 до 20','Child preset · one hour daily from 8 am to 8 pm'))}
      <label>${tr('Добавить подключённое устройство','Add a connected device')}<select name="clients"></select></label>
      <label>${tr('От 1 до 8 MAC-адресов, каждый с новой строки','1 to 8 MAC addresses, one per line')}
        <textarea name="macs" rows="2" spellcheck="false" placeholder="02:12:34:56:78:90"></textarea></label>
      <small>${tr('Закрепите MAC для этой сети. Одно устройство может входить только в одну группу. Все участники делят время, трафик и скорость. Индивидуальные ограничения остаются в силе.',
        'Use a stable MAC on this network. Each device can belong to one group. Members share time, data and speed. Individual limits still apply.')}</small>
      <div class="pair">${num('minutes',tr('Минут в день','Minutes a day'),1440)}${num('daily',tr('МиБ в день','MiB a day'),2147483647)}</div>
      <small>${tr('0 снимает лимит. Первый пакет в интернет открывает минуту для всей группы. Фоновые запросы тоже тратят время. Квоты обновляются в местную полночь.',
        '0 removes a limit. The first internet packet starts one shared minute. Background traffic counts. Quotas reset at local midnight.')}</small>
      <strong>${tr('Когда можно в интернет','Internet access hours')}</strong>
      <div class="calendar">${week.map((day,i)=>`<button type="button" data-day="${1<<i}">${day}</button>`).join('')}</div>
      ${times('start','end')}
      <small>${tr('Пустой выбор дней разрешает доступ в любое время. Интервал через полночь относится ко дню начала.',
        'Clear all days for unrestricted hours. Overnight intervals count towards the start day.')}</small>
      <strong>${tr('Что блокировать в DNS роутера','Block in router DNS')}</strong>
      ${categories.map((title,i)=>check('category'+i,title)).join('')}
      <small>${tr('Фильтр охватывает часть доменов. Другой DNS и VPN могут его обойти.','The lists cover selected domains. Other DNS services and VPNs can bypass filtering.')}</small>
      <strong>${tr('Скорость по времени · Кбит/с','Scheduled speed · kbit/s')}</strong>
      ${times('from','until')}
      <div class="pair">${num('down',tr('Загрузка','Download'),1000000)}${num('up',tr('Отдача','Upload'),1000000)}</div>
      <small>${tr('Каждый день. Совпадающее время означает целые сутки. Укажите 0 для снятия ограничения.',
        'Applies daily. Equal times cover the full day. Set 0 for unlimited speed.')}</small>
      ${check('arrivals',tr('Уведомлять о подключении в журнале','Log an alert when a member joins'))}
      ${check('notify',tr('Также передавать имя и последние 4 знака MAC в настроенный Telegram',
        'Also send name and last 4 MAC digits to configured Telegram'))}
      <small role="alert" name="problem"></small>
      ${btn('save',tr('Сохранить и перезапустить','Save and restart'),'primary')}
      ${btn('remove',tr('Удалить и перезапустить','Delete and restart'),'danger')}
    </div></details>
    <details><summary>${tr('Сигнал устройств и производители','Device signal and vendors')}</summary>
      <div class="stack"><small>${tr('До 20 замеров с шагом 30 секунд при подключении. Производитель определяется локально по префиксу MAC.',
        'Up to 20 readings at 30-second intervals while connected. Vendor estimates use a local MAC prefix list.')}</small>
      <div name="signals" class="stack"></div></div>
    </details>
    <details><summary>${tr('Гостевой портал и ваучеры','Guest portal and vouchers')}</summary>
    <div class="stack">
      ${check('enabled',tr('Требовать ваучер в гостевом режиме','Require a voucher in guest mode'))}
      <small>${tr('Сохраните портал и подтвердите настройки после перезапуска. Выдайте код до включения гостевого режима в разделе сети. Нужны также гостевой пароль Wi-Fi и включённый веб-сервер.',
        'Save the portal and confirm after reboot. Issue a code before starting guest mode in Network. A guest Wi-Fi password and enabled web server are required.')}</small>
      <label>${tr('Логотип · PNG или JPEG до 1 МБ','Logo · PNG or JPEG up to 1 MB')}
        <input type="file" name="file" accept="image/png,image/jpeg"></label>
      <small>${tr('Браузер подготовит чёрно-белый значок 40 × 40.','The browser converts your image into a monochrome 40 × 40 icon.')}</small>
      <canvas name="logo" width="40" height="40" style="width:80px;height:80px;image-rendering:pixelated" hidden></canvas>
      <small name="logoError" role="alert"></small>
      ${btn('clear',tr('Убрать логотип','Clear logo'))}
      ${btn('portal',tr('Сохранить портал и перезапустить','Save portal and restart'))}
      <div class="tile stack" name="passes">
        <strong name="address"></strong>
        <small>${tr('Одновременно подключается одно устройство. Введите код на странице роутера в гостевой сети. Доступ ограничен сроком ваучера и таймером сети. Перезапуск завершает сеанс.',
          'One connected device at a time. Enter the code on the router page over guest Wi-Fi. Access ends at voucher expiry, guest timeout or reboot.')}</small>
        ${num('duration',tr('Срок с первого входа, мин','Minutes from first use'),1440,1)}
        ${btn('issue',tr('Создать одноразовый код','Issue a one-use code'),'primary')}
        <div name="secret" class="stack" hidden><strong>${tr('Запишите код. Он появится один раз.','Save the code now. It is shown only once.')}</strong>
          <code name="code" aria-live="polite"></code>${btn('hide',tr('Скрыть','Hide'))}</div>
        <div class="stack" name="vouchers"></div>
      </div>
    </div></details>`;
  const mark=(button,on)=>{
    button.classList.toggle('primary',on);
    button.setAttribute('aria-pressed',String(on));
  };
  const days=[...box.querySelectorAll('[data-day]')];
  days.forEach(b=>b.onclick=()=>mark(b,b.getAttribute('aria-pressed')!=='true'));
  const schedule=(mask,start,end)=>{
    days.forEach(b=>mark(b,!!(mask&+b.dataset.day)));
    setTime('start',start);setTime('end',end);
  };
  const filter=mask=>categories.forEach((_,i)=>el('category'+i).checked=!!(mask&(1<<i)));
  const setTime=(key,n)=>el(key).value=[Math.floor(n/60),n%60].map(x=>String(x).padStart(2,'0')).join(':');
  const minute=key=>el(key).value.split(':').reduce((n,v)=>n*60+Number(v),0);
  const problem=message=>el('problem').textContent=message;
  const numbers=['minutes','daily','up','down'];
  const selected=()=>+el('slot').value;
  let data={},first=true,signature='',logo='',devices='',vouchers='';
  const row=()=>data.profiles?.find(p=>p.id===selected());
  function usage(){
    const p=row();
    el('summary').hidden=el('remove').hidden=!p;
    if(!p)return;
    const total=p.minutes+p.bonus;
    el('today').textContent=p.name+' · '+(p.minutes?`${p.used} / ${total} ${tr('мин','min')}`:tr('Без лимита времени','No time limit'));
    el('bar').style.width=(total?Math.min(100,100*p.used/total):0)+'%';
    el('usage').textContent=p.daily?`${(p.bytes/1048576).toFixed(1)} / ${p.daily} ${tr('МиБ','MiB')}`:tr('Без квоты трафика','Unlimited data');
    el('bonus').hidden=!p.minutes||total>1410;
    el('bonus').disabled=!state().clock;
  }
  function arrival(){
    if(!el('arrivals').checked)el('notify').checked=false;
    el('notify').disabled=!el('arrivals').checked;
  }
  function load(){
    const p=row()||{};
    el('label').value=p.name||'';
    el('macs').value=(p.macs||[]).join('\n');
    for(const k of numbers)el(k).value=p[k]||0;
    for(const k of ['child','arrivals','notify'])el(k).checked=!!p[k];
    filter(p.categories||0);
    schedule(p.days||0,p.start||0,p.end||0);
    setTime('from',p.from||0);setTime('until',p.until||0);
    arrival();usage();problem('');
  }
  el('arrivals').onchange=arrival;
  el('slot').onchange=load;
  el('preset').onclick=()=>{
    el('child').checked=true;el('minutes').value=60;
    filter(3);schedule(127,480,1200);
  };
  const addresses=()=>el('macs').value.split(/\r?\n/).map(x=>x.trim().toUpperCase()).filter(Boolean);
  el('clients').onchange=()=>{
    const mac=el('clients').value;
    if(mac&&!addresses().includes(mac))el('macs').value=[...addresses(),mac].join('\n');
    el('clients').value='';
  };
  el('bonus').onclick=()=>send('bonus',{id:selected()});
  el('remove').onclick=()=>{
    if(confirm(tr('Удалить профиль и его счётчики?','Delete this profile and its usage?')))send('remove',{id:selected()});
  };
  el('save').onclick=()=>{
    problem('');
    for(const key of ['label',...numbers,'start','end','from','until'])if(!el(key).reportValidity())return;
    const name=el('label').value.trim();
    if(!name||new TextEncoder().encode(name).length>32)return problem(tr('Введите название до 32 байт.','Use a name of up to 32 bytes.'));
    const macs=addresses(),id=selected();
    if(!macs.length||macs.length>8||new Set(macs).size!==macs.length||
        macs.some(m=>!/^([A-F0-9][02468ACE])(:[A-F0-9]{2}){5}$/.test(m)||m==='00:00:00:00:00:00'||
        data.profiles?.some(p=>p.id!==id&&p.macs.includes(m))))
      return problem(tr('Проверьте MAC-адреса и уберите повторы во всех группах.','Check MAC addresses and remove duplicates across all groups.'));
    send('save',{id,name,macs,child:el('child').checked,arrivals:el('arrivals').checked,notify:el('notify').checked,
      days:days.reduce((n,b)=>b.classList.contains('primary')?n|+b.dataset.day:n,0),
      categories:categories.reduce((n,_,i)=>el('category'+i).checked?n|(1<<i):n,0),
      start:minute('start'),end:minute('end'),from:minute('from'),until:minute('until'),
      ...Object.fromEntries(numbers.map(k=>[k,+el(k).value]))});
  };
  function drawLogo(hex){
    const c=el('logo'),ctx=c.getContext('2d');
    logo=hex;c.hidden=!hex;el('clear').hidden=!hex;
    ctx.fillStyle='white';ctx.fillRect(0,0,40,40);ctx.fillStyle='#115549';
    for(let i=0;i<1600;i++)if(parseInt(hex[i>>2],16)&(8>>(i%4)))ctx.fillRect(i%40,i/40|0,1,1);
  }
  el('clear').onclick=()=>{el('file').value='';drawLogo('');};
  el('file').onchange=async()=>{
    const file=el('file').files[0];
    if(!file)return;
    el('portal').disabled=true;el('logoError').textContent='';
    try{
      if(!['image/png','image/jpeg'].includes(file.type)||file.size>1048576)throw Error();
      const image=await createImageBitmap(file);
      const ctx=document.createElement('canvas').getContext('2d');
      ctx.fillStyle='white';ctx.fillRect(0,0,40,40);
      const ratio=40/Math.max(image.width,image.height),w=ratio*image.width,h=ratio*image.height;
      ctx.drawImage(image,(40-w)/2,(40-h)/2,w,h);image.close();
      const rgba=ctx.getImageData(0,0,40,40).data;
      let hex='',bits=0;
      for(let i=0;i<1600;i++){
        const j=4*i;
        bits=2*bits+Number(3*rgba[j]+6*rgba[j+1]+rgba[j+2]<1600);
        if(i%4===3){hex+=bits.toString(16);bits=0;}
      }
      if(file===el('file').files[0])drawLogo(hex);
    }catch{el('logoError').textContent=tr('Не удалось прочитать изображение.','Could not read the image.');}
    finally{el('portal').disabled=false;}
  };
  el('portal').onclick=()=>send('portal',{enabled:el('enabled').checked,logo});
  el('duration').value=60;
  const hide=()=>{el('code').textContent='';el('secret').hidden=true;};
  el('hide').onclick=hide;
  el('issue').onclick=async()=>{
    if(!el('duration').reportValidity())return;
    hide();
    const result=await send('issue',{minutes:+el('duration').value});
    if(result?.code){el('code').textContent='#'+result.id+' · '+result.code;el('secret').hidden=false;}
  };
  function signals(rows){
    el('signals').replaceChildren();
    if(!rows.length)el('signals').textContent=tr('Ожидание первого замера','Waiting for a reading');
    for(const s of rows){
      const vendor=s.vendor==='local'?tr('Локальный MAC','Local MAC'):s.vendor||tr('Неизвестно','Unknown');
      const values=s.history.split(',').map(Number);
      const tile=document.createElement('div'),plot=document.createElement('div');
      tile.className='tile stack';plot.className='radioPlot';
      tile.textContent=`${s.mac} · ${vendor} · ${values.at(-1)} dBm · ${s.age} ${tr('с назад','s ago')}`;
      plot.setAttribute('aria-label',s.history+' dBm');plot.setAttribute('role','img');
      for(const value of values){
        const bar=document.createElement('i');bar.title=value+' dBm';
        bar.style.height=Math.min(100,Math.max(2,100+value))+'%';plot.append(bar);
      }
      tile.append(plot);el('signals').append(tile);
    }
  }
  return update=>{
    data=update;
    const router=state(),clients=router.clients||[],profiles=data.profiles||[],passes=data.vouchers||[];
    el('warning').textContent=data.error?tr('Ошибка хранения правил или квот. Проверьте настройки и память.','Rule or quota storage error. Check settings and storage.'):
      !router.clock?tr('Квоты и расписание ждут синхронизации часов.','Quotas and schedules are waiting for clock sync.'):'';
    const key=JSON.stringify(profiles.map(p=>[p.id,p.name]));
    if(signature!==key){
      const current=selected();signature=key;
      el('slot').replaceChildren(...Array.from({length:8},(_,i)=>{
        const p=profiles.find(p=>p.id===i+1);
        return new Option((i+1)+' · '+(p?(p.child?tr('Ребёнок','Child'):tr('Группа','Group'))+' · '+p.name:tr('Новый профиль','New profile')),i+1);
      }));
      el('slot').value=current||profiles[0]?.id||1;load();
    }
    usage();
    if(devices!==JSON.stringify(clients.map(c=>[c.mac,c.name]))){
      devices=JSON.stringify(clients.map(c=>[c.mac,c.name]));
      el('clients').replaceChildren(new Option(tr('Выберите устройство','Choose a device'),''),...clients.map(c=>new Option([c.name,c.mac].filter(Boolean).join(' · '),c.mac)));
    }
    signals(data.signals||[]);
    if(first){first=false;el('enabled').checked=!!data.enabled;drawLogo(data.logo||'');}
    el('passes').hidden=!data.enabled;
    el('issue').disabled=passes.length>=8;
    el('address').textContent='http://'+(router.apIp||'192.168.4.1')+'/';
    if(vouchers!==JSON.stringify(passes)){
      vouchers=JSON.stringify(passes);
      el('vouchers').replaceChildren(...passes.map(v=>{
        const b=document.createElement('button');
        b.type='button';b.className='btn soft';b.name='revoke'+v.id;
        b.textContent=tr('Отозвать','Revoke')+' #'+v.id+' · '+v.minutes+' '+tr('мин','min');
        b.onclick=async()=>{if(await send('revoke',{id:v.id}))hide();};
        return b;
      }));
    }
  };
},{enabled:true,profiles:[{id:1,name:'Alex',child:true,minutes:60,used:23,bonus:0,daily:1024,bytes:226492416,
  days:127,start:480,end:1200,from:1080,until:1200,down:4096,up:1024,categories:3,arrivals:true,macs:['02:12:34:56:78:90']}],
  signals:[{mac:'02:12:34:56:78:90',vendor:'local',history:'-64,-62,-58,-59,-57,-51,-55,-54',age:7}],vouchers:[{id:1,minutes:30}]});
