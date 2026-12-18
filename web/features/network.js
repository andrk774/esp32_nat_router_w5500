RB.add('network','DNS и локальная сеть','DNS and local network',(box,{tr,send})=>{
  const categories=[
    tr('Контент 18+','Adult content'),tr('Азартные игры','Gambling'),
    tr('Соцсети','Social networks'),tr('Онлайн-игры','Online games'),tr('Видео','Streaming video')
  ];
  const ddns={
    off:tr('выключен','off'), waiting:tr('ожидание сети, времени или подтверждения','waiting for network, clock or confirmation'),
    updating:tr('обновление','updating'), ok:tr('обновлено','updated'), failed:tr('ошибка обновления','update failed')
  };
  box.innerHTML=`
    <label>DNS-over-HTTPS
      <select name="provider">
        <option value="0">${tr('Выкл. · обычный DNS','Off · standard DNS')}</option>
        <option value="1">Cloudflare · 1.1.1.1</option>
        <option value="2">Google · 8.8.8.8</option>
        <option value="3">Quad9 · 9.9.9.9</option>
        <option value="4">Cloudflare Family · 1.1.1.3</option>
      </select>
      <small>${tr('Шифрует запросы от роутера до выбранного сервера. При сбое или до синхронизации часов запросы завершаются ошибкой.','Encrypts queries from the router to the selected provider. Queries fail if HTTPS fails or until the clock syncs.')}</small>
    </label>
    <small data-doh></small>
    <h3 class="rule">${tr('Родительский контроль','Parental controls')}</h3>
    <label>${tr('Возрастной профиль','Age preset')}
      <select name="age">
        <option value="0">${tr('Без ограничений по категориям','No category restrictions')}</option>
        <option value="31">${tr('До 7 лет','Under 7')}</option>
        <option value="7">${tr('7–12 лет','Ages 7–12')}</option>
        <option value="3">${tr('13–17 лет','Ages 13–17')}</option>
        <option value="-1" disabled>${tr('Свой набор','Custom selection')}</option>
      </select>
    </label>
    <small>${tr('Блокировать категории для всех клиентов DNS роутера. Встроенные списки неполные. Собственный DNS клиента может обойти фильтр.','Block categories for all clients using router DNS. Built-in lists are limited and devices using another DNS can bypass the filter.')}</small>
    ${categories.map((text,i)=>`<label class="row">${text}<input type="checkbox" data-bit="${1<<i}"></label>`).join('')}
    <small data-parental></small>
    <label class="row rule">DuckDNS<input type="checkbox" name="duckdns"></label>
    <div class="stack" data-duck hidden>
      <small>${tr('Раз в 5 минут сервис получает ваш внешний IPv4. При отключении сохранённый токен удаляется. Вводите его только в доверенной сети.','The service receives your public IPv4 every 5 minutes. Disabling it clears the saved token. Enter it only on a trusted network.')}</small>
      <label>${tr('Имя без .duckdns.org','Name without .duckdns.org')}
        <input name="label" required maxlength="63" autocapitalize="none" spellcheck="false" pattern="[a-zA-Z0-9]([a-zA-Z0-9\\x2D]{0,61}[a-zA-Z0-9])?" placeholder="my-home">
      </label>
      <label>${tr('Токен DuckDNS','DuckDNS token')}
        <input name="token" type="password" autocomplete="new-password" maxlength="36" pattern="[a-fA-F0-9]{8}(-[a-fA-F0-9]{4}){3}-[a-fA-F0-9]{12}" placeholder="xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx">
        <small>${tr('Пустое поле сохраняет токен для прежнего имени.','Leave blank to keep the token for the same name.')}</small>
      </label>
    </div>
    <small data-state></small>
    <button type="button" class="btn primary" data-save>${tr('Сохранить DNS и перезапустить','Save DNS and restart')}</button>
    <h3 class="rule">Wake-on-LAN</h3>
    <label>${tr('MAC-адрес устройства в сети точки доступа','Device MAC on the access point network')}
      <input name="mac" autocomplete="off" required maxlength="17" pattern="[a-fA-F0-9][02468aAcCeE](:[a-fA-F0-9]{2}){5}" placeholder="02:12:34:56:78:9A">
    </label>
    <button type="button" class="btn soft" data-wake>${tr('Отправить пакет пробуждения','Send wake packet')}</button>
    <small data-wake-result></small>`;
  const item=name=>box.querySelector(`[name="${name}"]`);
  const bits=[...box.querySelectorAll('[data-bit]')];
  const mask=()=>bits.reduce((n,c)=>c.checked?n|Number(c.dataset.bit):n,0);
  const showAge=()=>{item('age').value=[0,3,7,31].includes(mask())?mask():-1;};
  const select=n=>{bits.forEach(c=>c.checked=!!(n&Number(c.dataset.bit)));showAge();};
  const showDuck=()=>{box.querySelector('[data-duck]').hidden=!item('duckdns').checked;};
  item('age').onchange=()=>select(Number(item('age').value));
  bits.forEach(c=>c.onchange=showAge);
  item('duckdns').onchange=showDuck;
  let first=true, saved='';
  box.querySelector('[data-save]').onclick=async()=>{
    const duckdns=item('duckdns').checked;
    const label=item('label'), token=item('token');
    token.required=label.value!==saved||!saved;
    if(duckdns&&(!label.reportValidity()||!token.reportValidity()))return;
    if(await send('save',{provider:Number(item('provider').value),categories:mask(),duckdns,
      label:duckdns?label.value:'',token:duckdns?token.value:''}))token.value='';
  };
  box.querySelector('[data-wake]').onclick=async()=>{
    const mac=item('mac');
    const result=box.querySelector('[data-wake-result]');
    result.textContent='';
    if(mac.reportValidity()&&await send('wake',{mac:mac.value})){
      result.textContent=tr('Пакет отправлен. Устройство должно поддерживать пробуждение по сети.','Packet sent. The device must support network wake.');
    }
  };
  return data=>{
    if(first){
      first=false;
      item('provider').value=data.provider||0;
      select(data.categories||0);
      item('duckdns').checked=!!data.duckdns;
      item('label').value=saved=data.label||'';
      showDuck();
    }
    box.querySelector('[data-doh]').textContent=!data.provider?'':!data.tlsReady?
      tr('Ожидание синхронизации часов','Waiting for clock sync'):
      tr('Ответы DoH','DoH answers')+' '+data.answered+' · '+tr('ошибки','errors')+' '+data.errors;
    box.querySelector('[data-parental]').textContent=tr('Заблокировано по категориям','Blocked by categories')+' '+(data.parental||0);
    box.querySelector('[data-state]').textContent='DuckDNS · '+(ddns[data.ddnsState]||ddns.off);
  };
},{provider:4,categories:7,duckdns:false,ddnsState:'off',tlsReady:true,parental:17,answered:942,errors:0});
