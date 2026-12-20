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

const reports = $('#reports');
$('#closeReports').onclick = () => reports.close();
reports.onclose = () => {
  $('#reportsName').textContent = '';
  $('#caseList').replaceChildren();
};

async function historyFor(name) {
  const title = t('Отчёты об авариях', 'Incident reports');
  $('#reportsName').textContent = name + ' · ' + title;
  const holder = $('#caseList');
  holder.replaceChildren();
  const list = add(holder, 'div', t('Загрузка…', 'Loading…'));
  reports.showModal();
  try {
    const response = await fetch('/reports/' + name, {
      headers: {Authorization: 'Bearer ' + token}, cache: 'no-store'
    });
    if (!response.ok) throw Error();
    const rows = await response.json();
    if (!list.isConnected || !reports.open) return;
    list.textContent = rows.length ? '' : t('Пока нет отчётов.', 'No reports yet.');
    for (const row of rows) {
      const item = add(list, 'section');
      const date = new Date(row.opened * 1000).toLocaleString(english ? 'en' : 'ru');
      const status = row.snapshot ? t('Диагностика', 'Diagnostics') :
        row.closed == null ? t('Не закрыто', 'Open') :
        t('До восстановления ', 'Recovery in ') + Math.max(0, row.closed-row.opened) + t(' с', ' s');
      add(item, 'small', date + ' · ' + status);
      add(item, 'p', row.text);
      if (row.snapshot) {
        const detail = add(item, 'details');
        add(detail, 'summary', t('Показатели в JSON', 'Measurements in JSON'));
        add(detail, 'pre', JSON.stringify(row.snapshot, null, 2));
      }
    }
  } catch {
    list.textContent = t('Не удалось получить отчёты.', 'Could not load reports.');
  }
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
    function showReports() {
      if (s.reports) {
        add(card, 'button', t('Отчёты об авариях', 'Incident reports')).onclick = () => historyFor(name);
      }
    }
    if (!s.online) {
      add(head, 'b', t('Нет ответа','Offline'), 'down');
      add(card, 'small', t('Проверьте связь, сертификат и токен устройства.', 'Check connectivity, certificate and device token.'));
      showReports();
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
    showReports();
    add(card, 'footer', s.version + ' · ' + Math.floor(s.uptime / 60) + t(' мин в работе · обновлено ',' min uptime · updated ') + time(s.at));
  }
}

function lock() {
  reports.close();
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
