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
    <div name="requests" class="stack"></div>
    <details><summary>${tr('Почему ограничен интернет','Why internet access is limited')}</summary>
      <div class="stack">
        <small>${tr('Первая действующая причина по правилам роутера. Доступность сайтов, VPN и состояние линии проверяйте отдельно.',
          'Shows the first active router rule. Check websites, VPN and uplink connectivity separately.')}</small>
        <div class="stack" name="restrictions"></div>
      </div>
    </details>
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
      ${check('ask',tr('Разрешить ребёнку просить ещё 30 минут','Let this child ask for 30 more minutes'))}
      <small>${tr('При лимите 1–1410 минут откройте на детском устройстве через защищённый домашний Wi-Fi',
        'With a 1–1410 minute limit, open this address on the child’s device over secured home Wi-Fi')}
        <strong name="childUrl" style="overflow-wrap:anywhere"></strong>.
        ${tr('Один запрос на профиль за 10 минут. Ответьте в этом разделе или дайте локальному серверу разрешение в разделе доступа.',
          'One request per profile every 10 minutes. Reply here or grant the local server permission in Access.')}</small>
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
      ${check('holiday',tr('Особые часы в праздники или каникулы','Use holiday or vacation hours'))}
      <div class="stack" name="range" hidden>
        <label>${tr('Первый день','First day')}<input required type="date" min="2024-01-01" max="2099-12-31" name="first"></label>
        <label>${tr('Последний день включительно','Last day, inclusive')}<input required type="date" min="2024-01-01" max="2099-12-31" name="last"></label>
        ${times('open','close')}
        <small>${tr('В выбранные даты эти часы заменяют недельное расписание группы. 22–07 означает 00–07 и 22–24 каждого дня. Совпадающие часы открывают весь день. Квоты сохраняются.',
          'These hours replace the group schedule on each selected date. 22–07 means 00–07 and 22–24 each day. Equal hours allow the entire day. Quotas still apply.')}</small>
      </div>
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
        ${num('count',tr('Сколько ваучеров напечатать','Number of vouchers to print'),8,1)}
        <small name="slots"></small>
        ${btn('issue',tr('Создать ваучеры','Issue vouchers'),'primary')}
        <div name="secret" class="stack" hidden><strong>${tr('Запишите код. Он появится один раз.','Save the code now. It is shown only once.')}</strong>
          <code name="code" aria-live="polite"></code>
          <small>${tr('QR содержит только одноразовый код. Скопируйте его сканером и вставьте на гостевой странице. Коды исчезнут через 5 минут.',
            'Each QR contains only a one-use code. Copy it with a scanner and paste it on the guest page. Codes disappear in 5 minutes.')}</small>
          <div name="cards" class="stack"></div>
          ${btn('print',tr('Напечатать только ваучеры','Print vouchers only'))}
          ${btn('hide',tr('Скрыть','Hide'))}</div>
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
  const dateValue=n=>n?String(n).replace(/(....)(..)(..)/,'$1-$2-$3'):'';
  const dateNumber=k=>+el(k).value.replaceAll('-','');
  function options(){
    const child=el('child').checked;
    el('ask').disabled=!child;
    if(!child)el('ask').checked=false;
    el('range').hidden=!el('holiday').checked;
  }
  el('child').onchange=el('holiday').onchange=options;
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
    el('ask').checked=!!p.ask;
    el('holiday').checked=!!p.vacation;
    el('first').value=dateValue(p.vacation?.first);
    el('last').value=dateValue(p.vacation?.last);
    setTime('open',p.vacation?.start??480);setTime('close',p.vacation?.end??1260);
    options();
    filter(p.categories||0);
    schedule(p.days||0,p.start||0,p.end||0);
    setTime('from',p.from||0);setTime('until',p.until||0);
    arrival();usage();problem('');
  }
  el('arrivals').onchange=arrival;
  el('slot').onchange=load;
  el('preset').onclick=()=>{
    el('child').checked=true;el('minutes').value=60;
    filter(3);schedule(127,480,1200);options();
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
    const extra={};
    if(el('ask').checked){
      if(+el('minutes').value<1||+el('minutes').value>1410)
        return problem(tr('Для запросов задайте от 1 до 1410 минут в день.','Set 1 to 1410 minutes per day for requests.'));
      extra.ask=true;
    }
    if(el('holiday').checked){
      for(const key of ['first','last','open','close'])if(!el(key).reportValidity())return;
      const first=dateNumber('first'),last=dateNumber('last');
      if(first>last)return problem(tr('Последний день раньше первого.','The end date is before the start.'));
      extra.vacation={first,last,start:minute('open'),end:minute('close')};
    }
    send('save',{id,name,macs,...extra,child:el('child').checked,arrivals:el('arrivals').checked,notify:el('notify').checked,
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
  el('count').value=1;
  let hideTimer,frame;
  const hide=()=>{
    clearTimeout(hideTimer);frame?.remove();frame=null;
    el('code').textContent='';el('cards').replaceChildren();el('secret').hidden=true;
  };
  el('hide').onclick=hide;
  function card(id,code,qr,minutes){
    if(!/^[1-8]$/.test(id)||!/^[2-9A-HJ-NP-Z]{16}$/.test(code)||!/^[a-f0-9]{111}$/.test(qr))return;
    const tile=document.createElement('div');
    tile.style.cssText='display:grid;justify-items:center;text-align:center;break-inside:avoid;padding:8px;color:#111;background:white;border:1px dashed #777;overflow-wrap:anywhere';
    const svg=document.createElementNS('http://www.w3.org/2000/svg','svg');
    svg.setAttribute('viewBox','-4 -4 29 29');svg.setAttribute('width','145');svg.setAttribute('height','145');
    const path=document.createElementNS(svg.namespaceURI,'path');
    let d='';
    for(let i=0;i<441;i++)if(parseInt(qr[i>>2],16)&(8>>(i%4)))d+='M'+i%21+' '+Math.floor(i/21)+'h1v1h-1z';
    path.setAttribute('d',d);path.setAttribute('fill','black');svg.append(path);
    const title=document.createElement('strong'),label=document.createElement('code'),url=document.createElement('span');
    title.textContent=tr('Гостевой Wi-Fi','Guest Wi-Fi')+' #'+id+' · '+minutes+' '+tr('мин','min');
    label.textContent=code;url.textContent=el('address').textContent;
    tile.append(title,svg,label,url);
    el('cards').append(tile);
  }
  el('issue').onclick=async()=>{
    if(!el('duration').reportValidity()||!el('count').reportValidity())return;
    const minutes=+el('duration').value,count=+el('count').value;
    hide();
    const result=await send('issue',{minutes,...(count>1?{count}:{})});
    if(!result?.code&&!result?.batch)return;
    if(result.code){
      el('code').textContent='#'+result.id+' · '+result.code;
      card(result.id,result.code,result.qr,minutes);
    }else{
      for(const line of result.batch.split('\n')){
        const [id,code,qr]=line.split(':');card(id,code,qr,minutes);
      }
    }
    el('print').hidden=!el('cards').childElementCount;
    el('secret').hidden=false;
    hideTimer=setTimeout(hide,300000);
  };
  el('print').onclick=()=>{
    // A dedicated same-origin document contains only the cards. Never print
    // the dashboard or send voucher codes to a remote QR service.
    frame?.remove();frame=document.createElement('iframe');
    frame.title=tr('Ваучеры для печати','Printable vouchers');
    frame.style.cssText='position:fixed;left:-10000px;width:1px;height:1px;border:0';
    frame.setAttribute('sandbox','allow-same-origin allow-modals');
    box.append(frame);
    const paper=frame.contentDocument;
    paper.title=frame.title;
    paper.body.style.cssText='font:14px system-ui;display:grid;grid-template-columns:1fr 1fr;gap:6mm;margin:0';
    for(const tile of el('cards').children)paper.body.append(tile.cloneNode(true));
    frame.contentWindow.print();
  };
  const reasons={
    paused:tr('Интернет приостановлен для всех','Internet paused for everyone'),
    mobile:tr('Отключена передача данных по мобильной сети','Mobile data blocked'),
    backup:tr('Нет в списке доступа к резервному каналу','Outside the backup uplink allowlist'),
    reserve:tr('Резерв пакета SIM для важных устройств','SIM data reserved for priority devices'),
    block:tr('Устройство заблокировано','Device blocked'),
    hours:tr('Вне индивидуального расписания','Outside device access hours'),
    daily:tr('Исчерпан дневной трафик устройства','Device daily quota reached'),
    monthly:tr('Исчерпан месячный трафик устройства','Device monthly quota reached'),
    speed:tr('Ограничена скорость устройства','Device speed limit'),
    clock:tr('Роутер ждёт синхронизации часов','Waiting for router clock sync'),
    storage:tr('Ошибка чтения правил или квот','Rule or quota storage error'),
    minutes:tr('Закончились минуты группы','Group minutes used up'),
    data:tr('Исчерпан дневной трафик группы','Group daily quota reached'),
    dataLow:tr('Остаток трафика меньше 1536 байт','Fewer than 1536 data bytes remain'),
    holiday:tr('Сейчас закрыто по расписанию каникул','Outside holiday access hours'),
    groupHours:tr('Вне расписания группы','Outside group access hours'),
    groupSpeed:tr('Действует ограничение скорости группы','Group speed limit active'),
    dns:tr('Действует фильтр сайтов группы','Group website filter active'),
    none:tr('Правила разрешают доступ','Allowed by router rules')
  };
  function restrictions(router,profiles){
    const devices=new Map();
    const add=(mac,reason,label='')=>devices.set(mac,{reason:reason||devices.get(mac)?.reason,label:label||devices.get(mac)?.label});
    for(const c of router.clients||[])add(c.mac,null,c.name);
    for(const s of data.signals||[])add(s.mac,s.reason);
    for(const p of router.policies||[])add(p.mac,p.reason||(p.blocked?'block':null));
    for(const p of profiles)p.macs?.forEach((mac,i)=>add(mac,p.reasons?.[i],
      p.name+(p.vacation?.active?tr(' · каникулы',' · holiday'):'')));
    const rows=[];
    for(const [mac,{label,reason}] of devices){
      const line=document.createElement('small');
      line.textContent=[label,mac,reasons[reason]||tr('Нет данных','No reading yet')].filter(Boolean).join(' · ');
      rows.push(line);
    }
    el('restrictions').replaceChildren(...rows);
    if(!rows.length)el('restrictions').textContent=tr('Нет устройств','No devices');
  }
  function requests(rows,profiles){
    el('requests').hidden=!rows.length;
    el('requests').replaceChildren(...rows.map(r=>{
      const tile=document.createElement('div'),title=document.createElement('strong');
      tile.className='tile stack';
      title.textContent=(profiles.find(p=>p.id===r.profile)?.name||'#'+r.profile)+
        tr(' просит +30 минут. Осталось ',' asks for 30 more minutes. Reply within ')+r.left+tr(' с',' s');
      tile.append(title);
      for(const approve of [true,false]){
        const button=document.createElement('button');
        button.type='button';button.className='btn '+(approve?'primary':'soft');
        button.name=(approve?'approve':'decline')+r.profile;
        button.textContent=approve?tr('Дать 30 минут','Grant 30 minutes'):tr('Отклонить','Decline');
        button.onclick=async()=>{if(await send('answer',{id:r.id,approve}))tile.remove();};
        tile.append(button);
      }
      return tile;
    }));
  }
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
    requests(data.requests||[],profiles);restrictions(router,profiles);
    const port=location.port?':'+location.port:'';
    el('childUrl').textContent=location.protocol+'//'+(router.apIp||'192.168.4.1')+port+'/child';
    if(first){first=false;el('enabled').checked=!!data.enabled;drawLogo(data.logo||'');}
    el('passes').hidden=!data.enabled;
    el('issue').disabled=passes.length>=8;
    el('count').max=Math.max(1,8-passes.length);
    el('slots').textContent=tr('Свободно мест — ','Free slots — ')+(8-passes.length);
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
},{enabled:true,profiles:[{id:1,name:'Alex',child:true,ask:true,vacation:{first:20270101,last:20270108,start:540,end:1260},reasons:['dns'],minutes:60,used:23,bonus:0,daily:1024,bytes:226492416,
  days:127,start:480,end:1200,from:1080,until:1200,down:4096,up:1024,categories:3,arrivals:true,macs:['02:12:34:56:78:90']}],
  requests:[{profile:1,id:'0000000000000001',minutes:30,left:315}],signals:[{mac:'02:12:34:56:78:90',vendor:'local',history:'-64,-62,-58,-59,-57,-51,-55,-54',age:7}],vouchers:[{id:1,minutes:30}]});
