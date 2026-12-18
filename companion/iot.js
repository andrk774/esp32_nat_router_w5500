'use strict';

const $ = selector => document.querySelector(selector);
let token = '', english = false, state = null, tab = 'live', activity = 0;
let session = 0, pending = 0, busy = false;
const t = (ru, en) => english ? en : ru;
const time = n => new Date(n * 1000).toLocaleString(t('ru','en'), {dateStyle:'short',timeStyle:'short'});
const number = n => n == null ? '—' : n.toLocaleString(t('ru','en'),{maximumFractionDigits:6});
const messages = {
  log:['Записать событие','Log event'], notify:['Оповестить получателей','Notify recipients'],
  mqtt:['Опубликовать в MQTT','Publish to MQTT'], start:['Начать запись маршрута','Start recording'],
  stop:['Завершить запись маршрута','Stop recording'], on:['Включить','Switch on'], off:['Выключить','Switch off'],
  pause:['Приостановить','Pause'], resume:['Возобновить','Resume'], delete:['Удалить','Delete'],
  ok:['Выполнено','Done'], error:['Ошибка','Error'], dropped:['Очередь заполнена','Queue full'],
  skipped:['Пропущено','Skipped'], clear:['Остановить и стереть','Stop and erase']
};
const labels = {
  ambientC:['Температура','Temperature'], humidityPct:['Влажность','Humidity'],
  chargePct:['Заряд','Charge'], mains:['Питание от сети','Mains power'], caseOpen:['Корпус открыт','Case open'],
  batteryMv:['Напряжение АКБ','Battery voltage'], powerW:['Мощность','Power'], wh:['Энергия','Energy'],
  runtimeMin:['Остаток работы','Time left'], sag:['Просадка','Voltage sag'], sagCount:['Просадки','Voltage sags'],
  internet:['Интернет','Internet'], remainingMiB:['Остаток SIM','SIM remaining'], speedKmh:['Скорость','Speed'],
  mv:['Напряжение','Voltage'], ma:['Ток','Current'], rssi:['RSSI','RSSI'], rtuValue:['Регистр RTU','RTU register'],
  value:['Регистр TCP','TCP register'], currentA:['Ток','Current'], voltageV:['Напряжение','Voltage'], kWh:['Энергия','Energy'],
  relayOn:['Реле включено','Relay on']
};
function label(field) {
  const sensor = field.match(/^(esp|ble)(C|HumidityPct|BatteryPct)$/);
  if (sensor) {
    const key = {C:'ambientC',HumidityPct:'humidityPct',BatteryPct:'chargePct'}[sensor[2]];
    return (sensor[1]==='esp' ? 'ESP-NOW' : 'BLE')+' · '+t(...labels[key]);
  }
  return labels[field] ? t(...labels[field]) : field;
}

function describe(action) {
  const [op, target] = action.split(':');
  return (messages[op] ? t(...messages[op]) : op)+(target ? ' · '+target : '');
}

function add(parent, tag, text = '', className = '') {
  const el = document.createElement(tag);
  el.textContent = text;
  el.className = className;
  parent.append(el);
  return el;
}

function options(el, items, describeOption) {
  const selected = el.value;
  const next = items.map(value => new Option(describeOption(value),value));
  el.replaceChildren(...next);
  if (items.includes(selected)) el.value = selected;
}

function lock() {
  session++;
  token = '';
  state = null;
  busy = false;
  tab = 'live';
  $('#board').hidden = $('#lock').hidden = true;
  $('#login').hidden = false;
  $('#key').value = '';
  $('#editor').reset();
  for (const id of ['services','note','sensors','relays','rulesList','events','preview','meters',
    'sensor','action','vehicle','distance','credit','lastFix','record']) $('#'+id).replaceChildren();
  resetRoute();
}

async function api(path, body, binary = false) {
  const current = session;
  const headers = {Authorization:'Bearer '+token};
  const params = {headers,signal:AbortSignal.timeout(12000)};
  if (body) {
    headers['Content-Type'] = 'application/json';
    params.method = 'POST';
    params.body = JSON.stringify({...body, confirmed:true});
  }
  const response = await fetch('/iot/'+path,params);
  if (current !== session) throw Error();
  if (response.status===401) {
    lock();
    $('#note').textContent = t('Проверьте токен панели.','Check the panel token.');
  }
  if (!response.ok) throw Error();
  const result = await (binary ? response.blob() : response.json());
  if (current !== session) throw Error();
  return result;
}

function failure(current) {
  if (current!==session) return;
  if (!state) lock();
  $('#note').textContent = t('Не удалось выполнить запрос. Проверьте настройки IoT и подключение.',
    'Request failed. Check IoT settings and connectivity.');
}

async function refresh() {
  if (!token) return;
  if (Date.now()-activity > 900000) return lock();
  const current = session, request = ++pending;
  try {
    const data = await api('state');
    if (request!==pending || current!==session) return;
    const initial = !state;
    state = data;
    $('#login').hidden = true;
    $('#board').hidden = $('#lock').hidden = false;
    $('#note').textContent = '';
    render(initial);
  } catch {
    failure(current);
  }
}

async function change(path, body, what) {
  if (busy || !confirm(what+'?')) return;
  const current = session;
  busy = true;
  try {
    await api(path,body);
    if (path==='gps' && body.op==='clear') resetRoute();
    await refresh();
    if (current===session && path==='switch') $('#note').textContent = what+' · '+describe('ok');
  } catch {
    failure(current);
  } finally {
    if (current===session) busy = false;
  }
}

function download(blob, filename) {
  const anchor = document.createElement('a');
  anchor.href = URL.createObjectURL(blob);
  anchor.download = filename;
  anchor.click();
  setTimeout(()=>URL.revokeObjectURL(anchor.href),30000);
}

function readings() {
  const root = $('#sensors');
  root.replaceChildren();
  const devices = new Map();
  for (const key of Object.keys(state.sensors).sort()) {
    const [name, field] = key.split('.'), sample = state.sensors[key];
    if (!devices.has(name)) {
      const group = add(root,'article');
      add(group,'h2',name);
      devices.set(name,add(group,'div','','grid'));
    }
    const button = add(devices.get(name),'button','','reading');
    add(button,'span',label(field));
    add(button,'b',(number(sample.value)+' '+sample.unit).trim());
    add(button,'small',time(sample.at));
    button.title = key;
    button.onclick = () => {
      $('#sensor').value = key;
      $('#limit').value = sample.value;
      show('rules');
      $('#limit').focus();
    };
  }
  if (!devices.size) add(root,'p',t('Ожидание свежих показаний','Waiting for fresh readings'));
  $('#relays').replaceChildren();
  for (const action of state.actions) {
    const [op,name] = action.split(':');
    if (!['on','off'].includes(op)) continue;
    const text = describe(action);
    add($('#relays'),'button',text).onclick = () => change('switch',{name,on:op==='on'},text);
  }
}

function draft() {
  return {key:$('#sensor').value, cmp:$('#comparison').value, limit:$('#limit').valueAsNumber,
    action:$('#action').value, cooldown:$('#cooldown').valueAsNumber};
}

function summary(rule) {
  const [name,field] = rule.key.split('.');
  const value = Number.isFinite(rule.limit) ? number(rule.limit) : '…';
  return [name,'·',label(field),rule.cmp,value,state.catalog[rule.key] || '','→',describe(rule.action)].join(' ');
}

function preview() {
  if (state) $('#preview').textContent = summary(draft());
}

function rules() {
  const root = $('#rulesList');
  root.replaceChildren();
  if (!state.rules.length) add(root,'small',t('Правил пока нет','No rules yet'));
  for (const rule of state.rules) {
    const row = add(root,'div','','entry');
    const text = summary({...rule,limit:rule.threshold});
    add(row,'b',text);
    add(row,'small',[rule.key,rule.cooldown+t(' с',' s'),rule.enabled ? t('Активно','Active') :
      t('Приостановлено','Paused'),rule.last ? time(rule.last) : ''].filter(Boolean).join(' · '));
    const actions = add(row,'div','','row');
    for (const op of [rule.enabled ? 'pause':'resume','delete']) {
      add(actions,'button',describe(op),op==='delete'?'down':'').onclick = () =>
        change('rules',{op,id:rule.id},describe(op)+' · '+text);
    }
  }
  const events = $('#events');
  events.replaceChildren();
  if (!state.events.length) add(events,'small',t('Пока без событий','No events yet'));
  for (const e of state.events) {
    const row = add(events,'div','','entry');
    add(row,'b',e.key+' = '+number(e.value)+' → '+describe(e.action));
    add(row,'small',time(e.at)+' · '+describe(e.result),e.result==='ok'?'':'down');
  }
}

function meters() {
  const root = $('#meters');
  const opened = new Set([...root.querySelectorAll('details[open]')].map(el=>el.id));
  root.replaceChildren();
  if (!Object.keys(state.meters).length) add(root,'p',t('Добавьте счётчики в iot.meters.','Configure meters in iot.meters.'));
  for (const [name,meter] of Object.entries(state.meters)) {
    const card = add(root,'article');
    const head = add(card,'div','','row');
    add(head,'h2',name);
    add(head,'button','CSV').onclick = async () => {
      const current = session;
      try {
        download(await api('meter/'+name,null,true),name+'.csv');
      } catch {
        failure(current);
      }
    };
    add(card,'small',meter.source);
    if (!meter.rows.length) {
      add(card,'p',t('Ожидание показаний','Waiting for readings'));
      continue;
    }
    const latest = meter.rows[0];
    add(card,'b',number(latest.value)+' '+meter.unit,'total');
    add(card,'small',time(latest.at));
    const details = add(card,'details');
    details.id = 'meter-'+name;
    details.open = opened.has(details.id);
    add(details,'summary',t('Журнал','Log')+' · '+meter.rows.length);
    const table = add(details,'table');
    const row = add(table,'tr');
    for (const title of [t('Время','Time'),meter.unit,'Δ']) add(row,'th',title);
    for (const sample of meter.rows) {
      const tr = add(table,'tr');
      add(tr,'td',time(sample.at));
      add(tr,'td',number(sample.value));
      add(tr,'td',sample.reset ? t('Сброс','Reset') : number(sample.delta),sample.reset ? 'down':'');
    }
  }
}

function render(initial) {
  const services = $('#services');
  services.replaceChildren();
  for (const [name,online] of Object.entries(state.services)) {
    add(services,'b',name.toUpperCase()+' · '+(online ? t('запущен','running') : t('сбой','failed')),online?'ok':'down');
  }
  if (initial) {
    const keys = Object.keys(state.catalog).sort();
    options($('#sensor'),keys,key=>key+' · '+label(key.split('.')[1]));
    options($('#action'),state.actions,describe);
    options($('#vehicle'),Object.keys(state.gps),name=>name);
  }
  readings();
  rules();
  meters();
  show(tab);
}

function show(name) {
  tab = name;
  for (const button of document.querySelectorAll('[data-tab]')) {
    const active = button.dataset.tab===name;
    $('#'+button.dataset.tab).hidden = !active;
    button.setAttribute('aria-pressed',String(active));
  }
  if (name==='rules') preview();
  if (name==='route') loadRoute();
}

// A local XYZ / Web Mercator chart. Unwrap longitudes to fit tracks crossing ±180°.
const canvas = $('#map'), ctx = canvas.getContext('2d');
const radians = Math.PI/180;
let points = [], projected = [], gaps = new Set(), view = null, drag = null, redraw = 0, trackVersion = 0;
function resetRoute() {
  points = [];
  projected = [];
  gaps.clear();
  view = drag = null;
  trackVersion++;
  redraw++;
  $('#distance').textContent = $('#lastFix').textContent = '';
  $('#gpx').disabled = true;
  ctx.clearRect(0,0,canvas.width,canvas.height);
}
function projectRoute() {
  let last, km = 0;
  projected = [];
  for (const [i,point] of points.entries()) {
    const [,lat,lon] = point;
    let x = (lon+180)/360;
    const y = (1-Math.asinh(Math.tan(Math.max(-85.051129,Math.min(85.051129,lat))*radians))/Math.PI)/2;
    if (last) x += Math.round(projected.at(-1).x-x);
    if (last && !gaps.has(i)) {
      const a = Math.sin((lat-last[1])*radians/2)**2 +
        Math.cos(lat*radians)*Math.cos(last[1]*radians)*Math.sin((lon-last[2])*radians/2)**2;
      km += 12742*Math.asin(Math.sqrt(Math.min(1,a)));
    }
    projected.push({x,y});
    last = point;
  }
  $('#distance').textContent = points.length+t(' точек · ',' points · ')+km.toFixed(2)+t(' км',' km');
  $('#lastFix').textContent = last ? time(last[0])+' · '+last[1].toFixed(5)+', '+last[2].toFixed(5) : '';
}

function fit() {
  if (!projected.length) return;
  const xs = projected.map(p=>p.x), ys = projected.map(p=>p.y);
  const left = Math.min(...xs), top = Math.min(...ys);
  const width = Math.max(...xs)-left, height = Math.max(...ys)-top;
  const scale = Math.min((canvas.clientWidth-60)/width,(canvas.clientHeight-94)/height);
  view = {x:left+width/2,y:top+height/2,z:Math.max(0,Math.min(17,Math.floor(Math.log2(scale/256)))),fit:true};
}

async function tile(z,x,y,left,top,version) {
  const n = 2**z;
  if (y<0 || y>=n) return;
  try {
    const blob = await api('tile/'+z+'/'+((x%n+n)%n)+'/'+y,null,true);
    const bitmap = await createImageBitmap(blob);
    if (version===redraw) {
      ctx.save();
      ctx.globalCompositeOperation = 'destination-over';
      ctx.drawImage(bitmap,left,top,256,256);
      ctx.restore();
    }
    bitmap.close();
  } catch {
    // Gaps in a local tile set leave the coordinate grid visible.
  }
}

function draw() {
  if (!state || tab!=='route' || !canvas.clientWidth) return;
  const width = canvas.clientWidth, height = canvas.clientHeight, dpi = Math.min(devicePixelRatio,2);
  canvas.width = width*dpi;
  canvas.height = height*dpi;
  ctx.scale(dpi,dpi);
  const version = ++redraw;
  ctx.font = '13px system-ui';
  ctx.fillStyle = '#25464e';
  if (!projected.length) {
    ctx.fillText(t('Нет записанных точек','No recorded points'),18,height/2);
    return;
  }
  if (!view || view.fit) fit();
  const world = 256*2**view.z, originX = Math.round(view.x*world-width/2), originY = Math.round(view.y*world-height/2);
  const xy = p => [p.x*world-originX,p.y*world-originY];
  if (state.tiles && !drag) {
    for (let x=Math.floor(originX/256); x*256<originX+width; x++) {
      for (let y=Math.floor(originY/256); y*256<originY+height; y++)
        tile(view.z,x,y,x*256-originX,y*256-originY,version);
    }
  }
  ctx.strokeStyle = '#31596135';
  ctx.lineWidth = 1;
  ctx.beginPath();
  for (let x=0;x<=width;x+=100) {
    ctx.moveTo(x,0);
    ctx.lineTo(x,height);
    const lon = (x+originX)/world;
    ctx.fillText(((lon-Math.floor(lon))*360-180).toFixed(4)+'°',x+6,height-10);
  }
  for (let y=0;y<height-40;y+=80) {
    ctx.moveTo(0,y);
    ctx.lineTo(width,y);
    const lat = Math.atan(Math.sinh(Math.PI*(1-2*(y+originY)/world)))/radians;
    ctx.fillText(lat.toFixed(4)+'°',6,y+16);
  }
  ctx.stroke();
  ctx.beginPath();
  ctx.lineJoin = 'round';
  for (const [i,point] of projected.entries()) {
    if (i===0 || gaps.has(i)) ctx.moveTo(...xy(point));
    else ctx.lineTo(...xy(point));
  }
  for (const [color,size] of [['white',7],['#007960',4]]) {
    ctx.lineWidth = size;
    ctx.strokeStyle = color;
    ctx.stroke();
  }
  for (const [point,color] of [[projected[0],'#007960'],[projected.at(-1),'#c4551c']]) {
    ctx.beginPath();
    ctx.arc(...xy(point),7,0,Math.PI*2);
    ctx.lineWidth = 3;
    ctx.strokeStyle = 'white';
    ctx.stroke();
    ctx.fillStyle = color;
    ctx.fill();
  }
}

async function loadRoute() {
  const name = $('#vehicle').value, current = session, request = ++trackVersion;
  $('#noGps').hidden = !!name;
  $('#mapCard').hidden = !name;
  if (!name) return;
  const recording = state.gps[name].recording;
  $('#record').textContent = describe(recording ? 'stop':'start');
  $('#record').classList.toggle('active',recording);
  $('#credit').textContent = [t('Начало зелёным, конец оранжевым.','Start in green, end in orange.'),
    state.tiles ? state.attribution : t('Координатная сетка без подложки.','Coordinate grid without basemap.')].join(' ');
  try {
    const data = await api('track/'+name);
    if (trackVersion!==request || session!==current) return;
    points = data.points;
    gaps = new Set(data.breaks);
    $('#gpx').disabled = !points.length;
    projectRoute();
    draw();
  } catch {
    failure(current);
  }
}

function zoom(amount) {
  if (!view) return;
  view.fit = false;
  view.z = Math.min(20,Math.max(0,view.z+amount));
  draw();
}

canvas.onpointerdown = event => {
  if (!view) return;
  canvas.setPointerCapture(event.pointerId);
  drag = {x:event.clientX,y:event.clientY,startX:view.x,startY:view.y};
};
canvas.onpointermove = event => {
  if (!drag) return;
  view.fit = false;
  const scale = 256*2**view.z;
  view.x = drag.startX+(drag.x-event.clientX)/scale;
  view.y = Math.max(0,Math.min(1,drag.startY+(drag.y-event.clientY)/scale));
  draw();
};
canvas.onlostpointercapture = () => {drag = null; draw();};
$('#vehicle').onchange = () => {resetRoute(); loadRoute();};
$('#zoomIn').onclick = () => zoom(1);
$('#zoomOut').onclick = () => zoom(-1);
$('#fit').onclick = () => {fit(); draw();};
$('#gpx').onclick = () => {
  if (!points.length || !confirm(t('Скачать незашифрованный маршрут с координатами и временем?',
    'Download an unencrypted route with positions and timestamps?'))) return;
  const lines = points.map(([at,lat,lon],i)=>(gaps.has(i) ? '</trkseg><trkseg>' : '')+'<trkpt lat="'+lat+'" lon="'+lon+'"><time>'+
    new Date(at*1000).toISOString()+'</time></trkpt>');
  const xml = '<gpx version="1.1" creator="RouterBox" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg>'+
    lines.join('')+'</trkseg></trk></gpx>';
  download(new Blob([xml],{type:'application/gpx+xml'}),$('#vehicle').value+'.gpx');
};
for (const button of ['record','clear']) $('#'+button).onclick = () => {
  const name = $('#vehicle').value;
  const op = button==='clear' ? 'clear' : state.gps[name].recording ? 'stop' : 'start';
  change('gps',{name,op},describe(op)+' · '+name);
};
window.addEventListener('resize',draw);
for (const button of document.querySelectorAll('[data-tab]')) button.onclick = () => show(button.dataset.tab);
$('#editor').oninput = preview;
$('#editor').onsubmit = e => {
  e.preventDefault();
  const rule = draft();
  change('rules',{op:'add',...rule},summary(rule)+' · '+rule.cooldown+t(' с',' s'));
};
$('#lang').onclick = () => {
  english = !english;
  document.documentElement.lang = t('ru','en');
  $('#lang').textContent = t('EN','RU');
  for (const el of document.querySelectorAll('[data-en]')) {
    el.dataset.ru ??= el.textContent;
    el.textContent = t(el.dataset.ru,el.dataset.en);
  }
  if (state) render(true);
};
$('#lock').onclick = lock;
$('#login').onsubmit = e => {
  e.preventDefault();
  activity = Date.now();
  session++;
  token = $('#key').value;
  $('#key').value = '';
  refresh();
};
for (const name of ['keydown','pointerdown']) window.addEventListener(name,()=>activity=Date.now());
window.addEventListener('pagehide',lock);
setInterval(refresh,10000);
