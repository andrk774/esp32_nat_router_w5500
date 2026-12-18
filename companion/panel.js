'use strict';
const $ = selector => document.querySelector(selector);
let english = false;
let token = '';
let data = {};
let lastActivity = 0;
const t = (ru, en) => english ? en : ru;
const bytes = n => n == null ? '—' : (n / 1048576).toFixed(1) + t(' МиБ', ' MiB');
const time = n => new Date(n * 1000).toLocaleTimeString(english ? 'en' : 'ru');
const flag = value => value == null ? '—' : value ? t('Да','Yes') : t('Нет','No');

function add(parent, tag, text = '', className = '') {
  const el = document.createElement(tag);
  el.textContent = text;
  el.className = className;
  parent.append(el);
  return el;
}

function control(parent, router, command, text, address) {
  const button = add(parent, 'button', text);
  button.onclick = async () => {
    if (command !== 'check' && !confirm([router, text, address].filter(Boolean).join(' · ') + '?')) return;
    const current = token;
    button.disabled = true;
    try {
      const result = await fetch('/action', {
        method: 'POST', headers: {Authorization: 'Bearer ' + token, 'Content-Type': 'application/json'},
        body: JSON.stringify({router, command, address, confirmed: true})
      });
      if (!result.ok) throw Error();
      if (current === token) $('#note').textContent = router + t(' · Команда принята. Дождитесь обновления.',
        ' · Command accepted. Waiting for the next update.');
    } catch {
      if (current === token) $('#note').textContent = t('Не удалось выполнить команду.', 'Command failed.');
    } finally {
      button.disabled = false;
    }
  };
}

function render() {
  const total = Object.keys(data).length;
  $('#count').textContent = Object.values(data).filter(s => s.online).length + ' / ' + total + t(' доступны', ' online');
  const opened = new Set(Array.from(document.querySelectorAll('details[open]'), el => el.id));
  const root = $('#routers');
  root.replaceChildren();
  for (const [name, s] of Object.entries(data)) {
    const card = add(root, 'article');
    const head = add(card, 'div', '', 'row');
    add(head, 'h2', name);
    if (!s.online) {
      add(head, 'b', t('Нет ответа','Offline'), 'down');
      add(card, 'small', t('Проверьте связь, сертификат и токен устройства.', 'Check connectivity, certificate and device token.'));
      continue;
    }
    add(head, 'b', s.internet == null ? t('Проверка WAN','Checking WAN') :
      s.internet ? t('В сети','Online') : t('Нет интернета','No internet'), s.internet === false ? 'down' : 'ok');
    const dl = add(card, 'dl');
    for (const [label, value] of [
      ['WAN', s.mode], ['RSSI', s.rssi == null ? '—' : s.rssi + t(' дБм',' dBm')],
      [t('Питание от сети','Mains power'), flag(s.mains)],
      [t('Сегодня ↓','Today ↓'), bytes(s.day.rx)], [t('Сегодня ↑','Today ↑'), bytes(s.day.tx)],
      [t('SIM за период','SIM this cycle'), bytes(s.mobile)]
    ]) {
      const pair = add(dl, 'div');
      add(pair, 'dt', label);
      add(pair, 'dd', value);
    }
    const list = add(card, 'details');
    list.id = 'clients-' + name;
    list.open = opened.has(list.id);
    add(list, 'summary', t('Клиенты Wi-Fi','Wi-Fi clients') + ' · ' + s.count);
    for (const [address, c] of Object.entries(s.clients)) {
      const row = add(list, 'div', '', 'row');
      const info = add(row, 'div', address);
      add(info, 'br');
      add(info, 'small', c.connected ? '↓ ' + bytes(c.rx) + '  ↑ ' + bytes(c.tx) : t('Вне сети','Disconnected'));
      control(row, name, c.blocked ? 'unblock' : 'block', c.blocked ?
        t('Разблокировать','Unblock') : t('Блокировать','Block'), address);
    }
    const actions = add(card, 'div', '', 'row actions');
    control(actions, name, 'check', t('Проверить связь','Diagnose'));
    control(actions, name, 'reset', t('Перезапуск модема','Restart modem'));
    control(actions, name, 'reboot', t('Перезагрузка','Reboot'));
    add(card, 'footer', s.version + ' · ' + Math.floor(s.uptime / 60) + t(' мин в работе · обновлено ',' min uptime · updated ') + time(s.at));
  }
}

function lock() {
  token = '';
  data = {};
  $('#routers').replaceChildren();
  $('#note').textContent = $('#key').value = '';
  $('#login').hidden = false;
  $('#summary').hidden = $('#lock').hidden = $('#extensions').hidden = true;
}

async function refresh() {
  if (!token) return;
  if (Date.now() - lastActivity > 900000) return lock();
  const current = token;
  try {
    const response = await fetch('/routers', {headers: {Authorization: 'Bearer ' + current}});
    if (token !== current) return;
    if (response.status === 401) {
      lock();
      $('#note').textContent = t('Проверьте токен панели.', 'Check your panel token.');
      return;
    }
    if (!response.ok) throw Error();
    const next = await response.json();
    if (token !== current) return;
    if(!$('#login').hidden) {
      fetch('/extensions',{headers:{Authorization:'Bearer '+current}}).then(r=>r.json()).then(names=>{
        if(current!==token || !Array.isArray(names)) return;
        for (const a of document.querySelectorAll('#extensions a'))
          a.hidden=!names.includes(a.pathname.slice(1,-5));
        $('#extensions').hidden=!names.length;
      }).catch(()=>{});
    }
    $('#login').hidden = true;
    $('#summary').hidden = $('#lock').hidden = false;
    if (JSON.stringify(data) !== JSON.stringify(next)) {
      data = next;
      $('#note').textContent = '';
      render();
    }
  } catch {
    if (token === current) {
      lock();
      $('#note').textContent = t('Сервис недоступен.', 'Service unavailable.');
    }
  }
}

$('#lang').onclick = () => {
  english = !english;
  document.documentElement.lang = t('ru','en');
  $('#lang').textContent = t('EN','RU');
  document.querySelectorAll('[data-en]').forEach(el => {
    el.dataset.ru ??= el.textContent;
    el.textContent = t(el.dataset.ru,el.dataset.en);
  });
  render();
};
$('#lock').onclick = lock;
$('#login').onsubmit = e => {
  e.preventDefault();
  lastActivity = Date.now();
  token = $('#key').value;
  $('#key').value = '';
  refresh();
};
for (const name of ['keydown','pointerdown']) window.addEventListener(name, () => lastActivity = Date.now());
window.addEventListener('pagehide', lock);
setInterval(refresh, 10000);
