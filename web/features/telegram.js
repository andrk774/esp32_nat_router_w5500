RB.add('telegram','Управление через Telegram','Telegram control',(box,{tr,send,demo})=>{
  box.innerHTML=`
    <strong role="status"></strong>
    <small>${tr('Сначала включите уведомления Telegram в настройках. Для роутера нужен отдельный бот без webhook. Изменение доступа перезагрузит роутер. Подтвердите настройки и отправьте боту /start в личном чате.',
               'Enable Telegram alerts in Settings first. Use a dedicated bot without a webhook. Changing access restarts the router. Confirm settings and send /start in a private chat with the bot.')}</small>
    <label class="private">${tr('ID администраторов Telegram','Telegram administrator IDs')}
      <input name="admins" type="text" autocomplete="off" autocapitalize="off" spellcheck="false" maxlength="96" dir="ltr" required>
    </label>
    <small>${tr('Введите от 1 до 4 числовых ID пользователей через запятую. Список заменит прежний. Каждый получит доступ к статистике, балансу и перезапуску. Для перезапуска и снятия лимита нужно подтверждение в течение 45 с.',
               'Enter 1–4 numeric user IDs separated by commas. This replaces the current list. Each user gets access to statistics, balance and restarts. Restarts and quota overrides require confirmation within 45 seconds.')}</small>
    <div class="row wrapline">
      <button type="button" class="btn primary"></button>
      <button type="button" class="btn soft">${tr('Отключить управление','Disable control')}</button>
    </div>`;
  const [save,clear]=box.querySelectorAll('button');
  const status=box.querySelector('strong'), input=box.querySelector('input');
  const states={
    off:tr('Управление выключено','Control is off'),
    waiting:tr('Ожидание подключения','Waiting for connection'),
    online:tr('Бот на связи','Bot online'),
    failed:tr('Нет ответа. Проверьте токен и webhook.','No response. Check the token and webhook.')
  };
  input.oninput=()=>input.setCustomValidity('');
  save.onclick=async()=>{
    const ids=input.value.split(',').map(id=>id.trim());
    const valid=ids.length<=4 && ids.every(id=>/^[1-9][0-9]{0,15}$/.test(id) && Number(id)<=4503599627370495)
      && new Set(ids).size===ids.length;
    input.setCustomValidity(valid?'':tr('Введите 1–4 разных положительных ID через запятую.',
                                      'Enter 1–4 distinct positive IDs separated by commas.'));
    if(input.reportValidity() && await send('save',{enabled:true,admins:ids.join(',')})) input.value='';
  };
  clear.onclick=async()=>{
    if(await send('save',{enabled:false})) input.value='';
  };
  return d=>{
    const count=d.enabled ? ' · '+tr('Администраторов','Administrators')+' '+d.count : '';
    status.textContent=(d.alerts ? states[d.state] : tr('Уведомления Telegram выключены','Telegram alerts are off'))+count;
    save.textContent=d.enabled ? tr('Заменить список','Replace list') : tr('Включить управление','Enable control');
    input.disabled=save.disabled=demo || !d.alerts;
    clear.hidden=!d.enabled;
    clear.disabled=demo || !d.enabled;
  };
},{enabled:false,alerts:false,count:0,state:'off'});
