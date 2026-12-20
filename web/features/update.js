RB.add('update','Обновление прошивки','Firmware update',(box,{tr,send,demo})=>{
  box.innerHTML =
    '<div class="row wrapline"><b data-version></b><span data-stage role="status"></span></div>'+
    '<small data-policy></small><small data-fingerprint style="overflow-wrap:anywhere"></small>'+
    '<label>'+tr('Тег релиза GitHub, например v3.0.0-rc2','GitHub release tag, e.g. v3.0.0-rc2')+
    '<input name="tag" autocomplete="off" autocapitalize="off" maxlength="29" spellcheck="false" placeholder="'+
    tr('Последний стабильный релиз','Latest stable release')+'"></label>'+
    '<small>'+tr('Источник — andrk774/esp32_nat_router_w5500. Роутер проверит SHA-256, сохранит настройки и перезапустится. Не отключайте питание.',
    'Source is andrk774/esp32_nat_router_w5500. The router will verify SHA-256, back up settings and reboot. Keep power connected.')+'</small>'+
    '<small>'+tr('При обрыве связи роутер попробует докачать файл с GitHub до 4 раз. После перезапуска начните заново.',
    'If disconnected, the router will try to resume from GitHub up to 4 times. Start again after a restart.')+'</small>'+
    '<small data-ota-power role="status" hidden>'+tr('Обновления приостановлены. Проверьте питание и датчики, затем дождитесь стабильных показаний.',
    'Updates paused. Check power and sensors, then wait for stable readings.')+'</small>'+
    '<button type="button" class="btn primary" data-install>'+tr('Установить с GitHub','Install from GitHub')+'</button>'+
    '<small data-copy></small><button type="button" class="btn soft" data-restore>'+tr('Восстановить настройки до OTA','Restore pre-OTA settings')+'</button>'+
    '<details><summary>'+tr('Включить проверку подписи','Require digital signatures')+'</summary><div class="stack">'+
    '<small>'+tr('Сверьте открытый ключ автора по независимому каналу. После привязки все обновления, включая ручные, требуют файл .signed.bin. Сброс настроек кнопкой или полное стирание NVS удалит ключ.',
    'Check the publisher’s public key through an independent channel. After enrollment all updates, including manual uploads, require a .signed.bin file. A physical factory reset or a full NVS erase clears this key.')+'</small>'+
    '<label>'+tr('Открытый ключ P-256, SPKI DER, 182 шестнадцатеричных знака','Public P-256 key, SPKI DER, 182 hex digits')+
    '<textarea name="key" rows="4" autocomplete="off" autocapitalize="off" spellcheck="false" maxlength="182"></textarea></label>'+
    '<button type="button" class="btn" data-enroll>'+tr('Закрепить открытый ключ','Pin public key')+'</button></div></details>';
  const el = selector => box.querySelector(selector);
  const messages = {
    idle:tr('Ожидание','Idle'),metadata:tr('Проверка релиза…','Checking release…'),
    download:tr('Загрузка','Downloading'),verify:tr('Проверка файла…','Verifying image…'),
    retry:tr('Повтор подключения','Connection retry'),
    powerError:tr('Обновление отменено из-за питания','Update canceled due to power conditions'),
    backup:tr('Сохранение настроек…','Backing up settings…'),install:tr('Установка','Installing'),
    reboot:tr('Перезагрузка…','Rebooting…'),
    releaseError:tr('Нет подходящего нового релиза. Проверьте тег, подключение, подпись и наличие SHA-256.',
      'No eligible newer release. Check tag, connection, signing policy and SHA-256 availability.'),
    transferError:tr('Ошибка загрузки','Download failed'),memoryError:tr('Недостаточно памяти','Insufficient memory'),
    hashError:tr('SHA-256 не совпадает','SHA-256 mismatch'),signatureError:tr('Подпись не подтверждена','Signature rejected'),
    imageError:tr('Несовместимый образ или версия','Incompatible image or version'),
    backupError:tr('Не удалось сохранить настройки. Установка отменена.','Backup failed. Installation canceled.'),
    installError:tr('Ошибка записи или проверки OTA','OTA writing or validation failed')
  };
  let state = {};
  el('[data-install]').onclick = async ()=>{
    const tag = el('[name=tag]').value.trim();
    const allowUnsigned = state.policy === 'open';
    const release = tag || tr('последний стабильный релиз','latest stable release');
    const question = allowUnsigned ?
      tr('Подпись не проверяется. Доверять GitHub и установить без подписи','No signature check. Trust GitHub and install unsigned firmware') :
      tr('Установить подписанную прошивку','Install signed firmware');
    if(confirm(question+' ('+release+')?')) await send('install',{tag,allowUnsigned});
  };
  el('[data-restore]').onclick = async ()=>{
    if(confirm(tr('Заменить все настройки, включая пароль администратора, и перезагрузиться? Подтвердите настройки в течение 3 минут.',
      'Replace all settings including the admin password and reboot? Confirm the settings within 3 minutes.')))
      await send('restore',{confirmed:true});
  };
  el('[data-enroll]').onclick = async ()=>{
    const input = el('[name=key]');
    const publicKey = input.value.trim();
    if(!/^[a-fA-F0-9]{182}$/.test(publicKey)){
      input.setCustomValidity(tr('Нужно 182 шестнадцатеричных знака','Enter 182 hex digits'));
      input.reportValidity();
      return;
    }
    if(confirm(tr('Ключ проверен? Убедитесь, что можете получить новые подписанные прошивки. Для отмены нужен аппаратный сброс.',
      'Have you verified this key and access to signed updates? Reversing this requires a physical factory reset.')) &&
      await send('enroll',{publicKey,confirmed:true})) input.value = '';
  };
  el('[name=key]').oninput = e=>e.target.setCustomValidity('');
  return data=>{
    state = data;
    const open = data.policy === 'open', pinned = data.policy === 'signed';
    el('[data-version]').textContent = data.version || '—';
    const pct = ['download','retry','install'].includes(data.stage) ? ' '+(data.progress || 0)+'%' : '';
    const retry = data.stage === 'retry' ? ' '+(data.retries || 1)+'/4 ·' : '';
    el('[data-stage]').textContent = (messages[data.stage] || messages.idle)+retry+pct;
    el('[data-ota-power]').hidden = data.powerOk !== false;
    el('[data-policy]').textContent = pinned ?
      tr('Требуется подпись P-256 для всех OTA. Отпечаток ключа SHA-256','P-256 signatures required for all OTA. Key fingerprint (SHA-256)') :
      open ? tr('Ключ не задан. Проверка подписи выключена.','No key enrolled. Signature verification is off.') :
      tr('Ошибка чтения ключа. Обновления заблокированы.','Key read failed. Updates blocked.');
    el('[data-fingerprint]').textContent = pinned ? data.fingerprint || '—' : '';
    el('[data-fingerprint]').hidden = !pinned;
    el('details').hidden = !open;
    el('[data-copy]').textContent = data.backup ?
      tr('На роутере есть копия настроек до OTA.','A pre-OTA settings backup is stored on the router.') :
      tr('Копии до OTA пока нет.','No pre-OTA backup yet.');
    el('[data-install]').disabled = demo || data.busy || data.powerOk === false || !(open || pinned);
    el('[data-restore]').disabled = demo || data.busy || !data.backup;
    el('[data-enroll]').disabled = demo || data.busy || !open;
  };
},{version:'3.0.0-rc1',policy:'open',stage:'idle',powerOk:true,retries:0,backup:false});
