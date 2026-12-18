RB.add('access','Доступ и безопасность','Access and security',(box,{tr,send,demo})=>{
  const button=(key,ru,en)=>'<button type="button" class="btn" data-'+key+'>'+tr(ru,en)+'</button>';
  box.innerHTML=`
    <div class="tile stack">
      <b data-security></b>
      <small>${tr('После пяти ошибок входа за минуту доступ с этого IP закрывается на 5 минут.','Five failed sign-ins in a minute block that IP for 5 minutes.')}</small>
      <label>${tr('Подтвердите действие паролем администратора','Confirm each change with your admin password')}
        <input type="password" name="admin" autocomplete="current-password" maxlength="63" required></label>
      <small data-warning></small>
    </div>
    <details><summary>HTTPS</summary><div class="stack">
      <small>${tr('Нужны сертификат с адресом роутера в SAN и соответствующий закрытый ключ PEM без пароля. Рекомендуется P-256. После перезагрузки используйте HTTPS.','Supply a certificate with the router address in SAN and its unencrypted PEM key. P-256 is recommended. Use HTTPS after restart.')}</small>
      <label>${tr('Сертификат PEM','PEM certificate')}<input name="cert" type="file" accept=".pem,.crt,.cer"></label>
      <label>${tr('Закрытый ключ PEM','PEM private key')}<input name="key" type="file" accept=".pem,.key"></label>
      ${button('tls','Применить HTTPS и перезапустить','Apply HTTPS and restart')}
      ${button('http','Вернуть HTTP и перезапустить','Switch to HTTP and restart')}
      <small data-tls-note></small>
    </div></details>
    <details><summary>${tr('Код входа TOTP','TOTP sign-in')}</summary><div class="stack">
      <small data-clock></small>
      ${button('begin','Создать секрет TOTP','Generate TOTP secret')}
      <div class="tile stack" data-setup hidden>
        <small>${tr('В течение 5 минут добавьте ключ в приложение аутентификации и введите код. Выберите SHA-1, 6 цифр, 30 секунд.','Add this key to your authenticator within 5 minutes and enter its code. Choose SHA-1, 6 digits, 30 seconds.')}</small>
        <code data-secret style="overflow-wrap:anywhere"></code>
      </div>
      <label data-prompt>${tr('Новый шестизначный код','Fresh six-digit code')}
        <input name="code" inputmode="numeric" pattern="[0-9]{6}" maxlength="6" required autocomplete="one-time-code"></label>
      ${button('enable','Включить TOTP','Enable TOTP')}
      ${button('disable','Отключить TOTP','Disable TOTP')}
    </div></details>
    <details><summary>${tr('Наблюдатель','Observer')}</summary><div class="stack">
      <small data-role></small>
      <label>${tr('Отдельный пароль наблюдателя, 12–63 байта','Distinct observer password, 12–63 bytes')}
        <input name="observer" type="password" required maxlength="63" autocomplete="new-password"></label>
      ${button('set','Задать пароль наблюдателя','Set observer password')}
      ${button('remove','Удалить доступ наблюдателя','Remove observer access')}
    </div></details>
    <details><summary>${tr('Ключ для локального сервера','Local server token')}</summary><div class="stack">
      <small data-api></small>
      <small>${tr('Доступ к состоянию и клиентам, блокировке устройств, диагностике, балансу, управлению модемом и трафиком, перезагрузке и зашифрованной копии настроек с паролями. Храните ключ как пароль администратора.','Grants status, clients, device blocking, diagnostics, balance, modem and traffic control, restart and encrypted backups containing passwords. Protect this token like the admin password.')}</small>
      ${button('issue','Выпустить новый ключ','Issue new token')}
      <div class="tile stack" data-output hidden><small>${tr('Скопируйте сейчас. Через минуту ключ исчезнет.','Copy now. This token disappears in one minute.')}</small>
      <code data-token style="overflow-wrap:anywhere"></code></div>
      ${button('revoke','Отозвать ключ','Revoke token')}
    </div></details>
    <h3>${tr('Журнал панели','Panel activity')}</h3>
    <small data-audit></small>
    <div data-log class="timeline"></div>
  `;
  const el=name=>box.querySelector('[data-'+name+']');
  const input=name=>box.querySelector('[name='+name+']');
  let current={}, setupTimer, tokenTimer;
  const run=async(op,fields={})=>{
    const admin=input('admin');
    if(demo || !admin.reportValidity()) return null;
    const password=admin.value;
    admin.value='';
    return send(op,{...fields,admin:password});
  };
  function clearSecret(){
    el('secret').textContent='';el('setup').hidden=true;
    el('enable').hidden=true;el('prompt').hidden=!current.totp;
    input('code').value='';
  }
  function clearToken(){el('token').textContent='';el('output').hidden=true;}
  el('begin').onclick=async()=>{
    const result=await run('begin');
    if(!result?.secret) return;
    clearTimeout(setupTimer);
    el('secret').textContent=result.secret;
    el('setup').hidden=el('prompt').hidden=el('enable').hidden=false;
    setupTimer=setTimeout(clearSecret,300000);
  };
  for(const [name,op] of [['enable','totp'],['disable','totpOff']]) {
    el(name).onclick=async()=>{
      const code=input('code');
      if(!code.reportValidity()) return;
      if(await run(op,{code:code.value})) clearSecret();
    };
  }
  el('set').onclick=async()=>{
    const password=input('observer');
    const size=new TextEncoder().encode(password.value).length;
    password.setCustomValidity(size<12 || size>63?tr('Введите 12–63 байта','Enter 12–63 bytes'):'');
    if(password.reportValidity() && await run('observer',{password:password.value})) password.value='';
  };
  input('observer').oninput=e=>e.target.setCustomValidity('');
  el('remove').onclick=()=>confirm(tr('Отозвать доступ наблюдателя?','Revoke observer access?')) && run('observerOff');
  el('tls').onclick=async()=>{
    const cert=input('cert').files[0],key=input('key').files[0];
    const error=msg=>el('tls-note').textContent=msg;
    if(!cert || !key || cert.size>2047 || key.size>1855)
      return error(tr('Выберите сертификат до 2047 байт и ключ до 1855 байт.','Select a certificate up to 2047 bytes and key up to 1855 bytes.'));
    if(!input('admin').reportValidity() ||
        !confirm(tr('Перейти на HTTPS? Проверьте доверие к сертификату. Восстановление при потере доступа потребует аппаратного сброса.',
        'Switch to HTTPS? Verify certificate trust. Loss of access may require a hardware reset.'))) return;
    try {
      const pair={cert:await cert.text(),key:await key.text()};
      input('key').value='';
      if(new TextEncoder().encode(JSON.stringify({...pair,module:'access',op:'tls',admin:input('admin').value})).length>4096)
        return error(tr('Выберите более короткую пару PEM.','Choose a smaller PEM pair.'));
      if(!await run('tls',pair))
        error(tr('Проверьте пароль, сертификат и закрытый ключ.','Check the password, certificate and private key.'));
    } catch { error(tr('Не удалось прочитать файлы.','Unable to read the files.')); }
  };
  el('http').onclick=()=>confirm(tr('Передавать данные панели по HTTP без шифрования?','Send panel data over unencrypted HTTP?')) && run('tlsOff');
  el('issue').onclick=async()=>{
    if(!confirm(tr('Создать ключ и отозвать предыдущий?','Create a token and invalidate any previous token?'))) return;
    const result=await run('token');
    if(!result?.token) return;
    clearTimeout(tokenTimer);
    el('token').textContent=result.token;
    el('output').hidden=false;
    tokenTimer=setTimeout(clearToken,60000);
  };
  el('revoke').onclick=async()=>{
    if(confirm(tr('Отозвать ключ сервера?','Revoke the server token?')) && await run('revoke')) clearToken();
  };
  return data=>{
    current=data;
    const on=tr('вкл.','on'),off=tr('выкл.','off');
    el('security').textContent=(data.tls?'HTTPS':'HTTP')+' · TOTP '+(data.totp?on:off);
    el('warning').hidden=!!data.tls;
    el('warning').textContent=tr('HTTP передаёт пароли и ключи открытым текстом. Для первичной настройки подключитесь к изолированной защищённой сети Wi-Fi роутера.','HTTP sends passwords and keys in clear text. Use only an isolated, secured router Wi-Fi network for initial setup.');
    el('http').hidden=!data.tls || !!data.token;
    el('clock').textContent=!data.clock ?
      tr('Ожидание точного времени.','Waiting for the clock to sync.') :
      tr('После холодного старта вход требует синхронизации времени или настроенных часов RTC. Каждый код действует один раз.','After cold boot sign-in requires time sync or a configured RTC. Each code is single-use.');
    el('begin').hidden=!!data.totp;
    el('begin').disabled=demo || !data.clock;
    el('disable').hidden=!data.totp;
    el('enable').hidden=data.totp || el('setup').hidden;
    el('prompt').hidden=!data.totp && el('setup').hidden;
    el('role').textContent=(data.observer?on:off)+' · '+tr('После входа доступны состояние сети, уровень сигнала и объём трафика.','After sign-in, observers see network status, signal and traffic totals.');
    el('remove').hidden=!data.observer;
    el('api').textContent=data.tls?(data.token?tr('Ключ активен. Отзовите перед отключением HTTPS.','Token active. Revoke before turning HTTPS off.'):tr('Ключ не задан.','No token issued.')):tr('Сначала включите HTTPS.','Enable HTTPS first.');
    el('issue').disabled=demo || !data.tls;
    el('revoke').hidden=!data.token;
    el('audit').textContent=data.auditError ? tr('Ошибка сохранения журнала.','Could not persist the log.') :
      tr('Последние 20 событий. Ошибки входа хранятся в памяти до следующей записи.','Latest 20 events. Failed attempts stay in memory until the next write.');
    const log=el('log');
    log.replaceChildren();
    for(const e of data.events||[]) {
      const row=document.createElement('div');
      const at=e.at?new Date(e.at*1000).toLocaleString():tr('Без времени','Clock unset');
      const title=document.createElement('b'),info=document.createElement('small');
      title.textContent=e.event;
      info.textContent=at+' · '+e.role+' · '+e.ip;
      row.className='stack';row.append(title,info);log.append(row);
    }
    if(!log.childElementCount) log.textContent=tr('Событий пока нет.','No events yet.');
    if(demo) box.querySelectorAll('button,input').forEach(x=>x.disabled=true);
  };
},{tls:true,totp:true,clock:true,observer:true,events:[{at:1767211200,event:'login',role:'admin',ip:'192.0.2.8'}]});
