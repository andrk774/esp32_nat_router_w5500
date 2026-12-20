RB.add('access','Доступ и безопасность','Access and security',(box,{tr,send,demo})=>{
  const button=(key,ru,en)=>'<button type="button" class="btn" data-'+key+'>'+tr(ru,en)+'</button>';
  box.innerHTML=`
    <div class="tile stack">
      <b data-summary></b>
      <strong data-expiry role="status" hidden></strong>
      <small>${tr('После пяти ошибок входа за минуту доступ с этого IP закрывается на 5 минут.','Five failed sign-ins in a minute block that IP for 5 minutes.')}</small>
      <label>${tr('Подтвердите действие паролем администратора','Confirm each change with your admin password')}
        <input type="password" name="admin" autocomplete="current-password" maxlength="63" required></label>
      <small data-warning></small>
    </div>
    <details><summary>${tr('Сеансы и IP-адреса','Sessions and IP addresses')}</summary><div class="stack">
      <div data-sessions class="timeline"></div>
      ${button('logout-all','Завершить все сеансы','End all sessions')}
      <label>${tr('Выход при бездействии, минут','Sign out after inactivity, minutes')}
        <input name="idle" type="number" min="1" max="120" value="30" required></label>
      <label>${tr('Разрешённые IPv4 через запятую','Allowed IPv4 addresses, comma-separated')}
        <textarea name="allow" rows="2" maxlength="160" spellcheck="false"></textarea></label>
      <small>${tr('До 8 адресов для всех ролей и сервера. Оставьте пустым, чтобы снять ограничение. Включите свой IP и закрепите его в DHCP. При смене адреса может понадобиться аппаратный сброс.',
        'Up to 8 addresses for all roles and the server. Leave empty to remove this limit. Include your IP and reserve it in DHCP. An address change may require a hardware reset.')}</small>
      ${button('security','Сохранить доступ','Save access rules')}
    </div></details>
    <details><summary>${tr('Сотрудники','Employees')}</summary><div class="stack">
      <small>${tr('У каждого свой пароль и доступ к состоянию сети. Изменение прав завершит сеансы выбранного сотрудника.',
        'Each employee has a separate password and can view network status. Changing permissions ends that employee’s sessions.')}</small>
      <label>${tr('Учётная запись','Account')}<select name="staffId">
        ${[1,2,3].map(id=>'<option value="'+id+'">'+tr('Сотрудник ','Staff ')+id+'</option>').join('')}
      </select></label>
      <small data-employee-state></small>
      <label>${tr('Новый пароль, 12–63 байта','New password, 12–63 bytes')}
        <input name="employee" type="password" maxlength="63" autocomplete="new-password"></label>
      <label><input type="checkbox" name="diagnose">${tr('Запуск диагностики','Run diagnostics')}</label>
      <label><input type="checkbox" name="restart">${tr('Перезапуск модема','Restart modem')}</label>
      <label><input type="checkbox" name="balance">${tr('Запрос баланса SIM','Check SIM balance')}</label>
      ${button('staff','Сохранить права','Save permissions')}
      ${button('staff-off','Удалить доступ сотрудника','Remove employee access')}
    </div></details>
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
      <small data-remaining></small>
      <small data-recovered hidden>${tr('После входа по резервному коду в течение 5 минут можно отключить TOTP или заменить коды, подтвердив пароль.',
        'For 5 minutes after recovery sign-in you can disable TOTP or replace recovery codes with your admin password.')}</small>
      ${button('recovery','Заменить резервные коды','Replace recovery codes')}
      <div class="tile stack" data-codes-box hidden>
        <strong>${tr('Запишите коды и храните отдельно от телефона. Каждый заменяет TOTP один раз. Через 2 минуты список исчезнет.',
          'Write down these codes and keep them away from your phone. Each replaces TOTP once. This list disappears in 2 minutes.')}</strong>
        <code data-codes style="white-space:pre-wrap;overflow-wrap:anywhere"></code>
        ${button('hide-codes','Скрыть коды','Hide codes')}
      </div>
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
      <small>${tr('Групповая установка прошивок требует закреплённого открытого ключа обновлений. Новый ключ сервера выключает это разрешение.',
        'Fleet installs require a pinned public update key. Issuing a new server token clears this permission.')}</small>
      ${button('fleet','Групповые обновления','Fleet installs')}
      <small>${tr('Отдельное разрешение позволяет серверу видеть номер детского профиля и отвечать на запросы +30 минут. Новый ключ сбрасывает разрешение.',
        'A separate permission lets the server see the child profile number and answer +30 minute requests. A new token resets this permission.')}</small>
      ${button('family','Детские запросы','Child requests')}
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
  const grants=['diagnose','restart','balance'];
  let roleSignature, ruleSignature, codeTimer;
  function updateStaff() {
    const id=Number(input('staffId').value);
    const account=(current.staff||[]).find(entry=>entry.id===id);
    el('employee-state').textContent=account ?
      tr('Активна. Не заполняйте пароль, чтобы сохранить прежний.','Active. Leave the password blank to keep the current password.') :
      tr('Свободна. Задайте отдельный пароль.','Available. Set a distinct password.');
    input('employee').required=!account;
    input('employee').value='';
    el('staff-off').hidden=!account;
    grants.forEach((name,i)=>input(name).checked=!!(account?.grants & (1<<i)));
  }
  input('staffId').onchange=updateStaff;
  el('staff').onclick=async()=>{
    const password=input('employee');
    const size=new TextEncoder().encode(password.value).length;
    password.setCustomValidity(size && (size<12 || size>63)?tr('Введите 12–63 байта','Enter 12–63 bytes'):'');
    if(!password.reportValidity()) return;
    const mask=grants.reduce((value,name,i)=>value | (input(name).checked<<i),0);
    if(await run('staff',{id:Number(input('staffId').value),grants:mask,password:password.value})) password.value='';
  };
  input('employee').oninput=e=>e.target.setCustomValidity('');
  el('staff-off').onclick=()=>confirm(tr('Отозвать доступ сотрудника?','Remove employee access?')) &&
    run('staffOff',{id:Number(input('staffId').value)});
  el('logout-all').onclick=async()=>{
    if(confirm(tr('Выйти на всех устройствах, включая это? Ключ сервера продолжит работать.',
                  'Sign out on all devices including this one? The server token stays active.')) &&
       await run('logoutAll')) location.replace('/?auth_required=1');
  };
  input('allow').oninput=e=>e.target.setCustomValidity('');
  el('security').onclick=async()=>{
    const field=input('allow');
    const allow=field.value.trim().split(/[\s,]+/).filter(Boolean);
    const valid=ip=>ip.split('.').length===4 && ip.split('.').every(n=>/^(0|[1-9]\d{0,2})$/.test(n) && Number(n)<256);
    const own=current.sessions?.find(s=>s.current)?.ip;
    const invalid=allow.length>8 || allow.some(ip=>!valid(ip)) || new Set(allow).size!==allow.length;
    field.setCustomValidity(invalid ? tr('Введите до 8 разных IPv4-адресов.','Enter up to 8 distinct IPv4 addresses.') :
      allow.length && own && !allow.includes(own) ? tr('Добавьте свой IP ','Include your IP ')+own : '');
    if(!field.reportValidity() || !input('idle').reportValidity()) return;
    if(allow.length && !confirm(tr('Доступ получат только указанные IP-адреса. Продолжить?',
                                    'Only the listed IP addresses will have access. Continue?'))) return;
    await run('security',{allow,idle:Number(input('idle').value)});
  };
  el('family').onclick=()=>{
    const enabled=!current.family;
    if(!enabled||confirm(tr('Разрешить локальному серверу одобрять или отклонять запросы детей?',
      'Allow the local server to approve or decline child requests?')))return run('family',{enabled});
  };
  el('fleet').onclick=()=>{
    const enabled=!current.fleet;
    if(!enabled || confirm(tr('Разрешить серверу запускать установку подписанной прошивки?',
                                'Allow the server to start signed firmware installs?'))) return run('fleet',{enabled});
  };
  function hideCodes(){
    el('codes').textContent='';
    el('codes-box').hidden=true;
  }
  el('hide-codes').onclick=hideCodes;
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
  for(const [name,op] of [['enable','totp'],['disable','totpOff'],['recovery','recovery']]) {
    el(name).onclick=async()=>{
      const code=input('code');
      if((op==='totp' || !current.recovered) && !code.reportValidity()) return;
      if(op==='recovery' && !confirm(tr('Заменить все предыдущие резервные коды?','Invalidate all previous recovery codes?'))) return;
      const result=await run(op,{code:code.value});
      if(!result) return;
      clearSecret();
      hideCodes();
      if(result.codes) {
        clearTimeout(codeTimer);
        el('codes').textContent=result.codes;
        el('codes-box').hidden=false;
        codeTimer=setTimeout(hideCodes,120000);
      }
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
    const accountState=JSON.stringify(data.staff||[]);
    if(accountState!==roleSignature) {
      roleSignature=accountState;
      updateStaff();
    }
    const rules=JSON.stringify([data.allow,data.idle]);
    if(rules!==ruleSignature) {
      ruleSignature=rules;
      input('idle').value=data.idle||30;
      input('allow').value=(data.allow||[]).join(', ');
    }
    const sessions=el('sessions');
    sessions.replaceChildren();
    for(const session of data.sessions||[]) {
      const row=document.createElement('div');
      const role=session.role==='admin'?tr('Администратор','Admin'):
        session.role==='observer'?tr('Наблюдатель','Observer'):tr('Сотрудник ','Staff ')+session.role.slice(-1);
      const name=document.createElement('b'),info=document.createElement('small');
      name.textContent=role+' · '+session.ip+(session.current?tr(' · этот сеанс',' · this session'):'');
      info.textContent=tr('В сети ','Connected ')+Math.floor(session.age/60)+tr(' мин · бездействие ',' min · idle ')+session.idle+tr(' с',' s');
      row.className='stack';row.append(name,info);sessions.append(row);
    }
    el('family').hidden=!data.token;
    el('family').textContent=data.family?tr('Отключить ответы сервера детям','Disable server answers to children'):
      tr('Разрешить серверу отвечать детям','Allow server answers to children');
    el('fleet').hidden=!data.token;
    el('fleet').textContent=data.fleet?tr('Запретить обновления с сервера','Disable fleet installs'):
      tr('Разрешить подписанные обновления с сервера','Allow signed fleet installs');
    el('remaining').hidden=!data.totp;
    el('remaining').textContent=tr('Осталось резервных кодов — ','Recovery codes left — ')+(data.remaining||0);
    el('recovery').hidden=!data.totp;
    el('recovered').hidden=!data.recovered;
    el('expiry').hidden=!data.tls || !data.certExpires;
    el('expiry').textContent=!data.clock ? tr('Ожидание синхронизации часов для проверки сертификата.','Waiting for clock sync to check the certificate.') :
      (data.certWarning?tr('⚠ Замените сертификат. ','⚠ Renew the certificate. '):'')+
      tr('Срок действия до ','Valid until ')+new Date(data.certExpires*1000).toLocaleDateString();

    const on=tr('вкл.','on'),off=tr('выкл.','off');
    el('summary').textContent=(data.tls?'HTTPS':'HTTP')+' · TOTP '+(data.totp?on:off);
    el('warning').hidden=!!data.tls;
    el('warning').textContent=tr('HTTP передаёт пароли и ключи открытым текстом. Для первичной настройки подключитесь к изолированной защищённой сети Wi-Fi роутера.','HTTP sends passwords and keys in clear text. Use only an isolated, secured router Wi-Fi network for initial setup.');
    el('http').hidden=!data.tls || !!data.token;
    el('clock').textContent=!data.clock ?
      tr('Ожидание точного времени.','Waiting for the clock to sync.') :
      tr('Для TOTP нужны точные часы. Резервные коды работают и без синхронизации.','TOTP needs a reliable clock. Recovery codes work before time sync.');
    el('begin').hidden=!!data.totp;
    el('begin').disabled=demo || !data.clock;
    el('disable').hidden=!data.totp;
    el('enable').hidden=data.totp || el('setup').hidden;
    el('prompt').hidden=!!data.recovered || (!data.totp && el('setup').hidden);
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
},{tls:true,totp:true,clock:true,observer:true,idle:30,remaining:6,token:true,family:false,
   sessions:[{role:'admin',ip:'192.0.2.8',current:true,age:120,idle:3}],
   staff:[{id:1,grants:1}],events:[{at:1767211200,event:'login',role:'admin',ip:'192.0.2.8'}]});
