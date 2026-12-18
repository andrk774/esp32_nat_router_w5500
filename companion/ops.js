'use strict';
const $=s=>document.querySelector(s),el=(p,t,s='')=>{const e=document.createElement(t);e.textContent=s;p.append(e);return e};
const fmt=n=>new Intl.NumberFormat('ru-RU',{maximumFractionDigits:2}).format(n);
let token='',timer,epoch=0,seq=0,period='',activity=0;
const now=new Date();
$('#month').value=now.getFullYear()+'-'+String(now.getMonth()+1).padStart(2,'0');
const failure=()=>$('#note').textContent='Запрос отклонён. Проверьте токен, версию и разрешения роутеров.';
async function api(path,post,pdf=false){
  const start=epoch;
  const r=await fetch('/ops/'+path,{headers:{Authorization:'Bearer '+token,'Content-Type':'application/json'},
    cache:'no-store',method:post?'POST':'GET',body:post?JSON.stringify(post):undefined});
  if(!r.ok) throw Error();
  const value=await (pdf?r.blob():r.json());
  if(epoch!==start) throw Error();
  return value;
}
function table(title,cols,rows){
  const a=el($('#tables'),'article');el(a,'h2',title);
  if(!rows.length){el(a,'small','Нет данных за этот период');return}
  const t=el(a,'table'),tr=el(t,'tr');
  cols.forEach(h=>el(tr,'th',h));
  for(const row of rows){const line=el(t,'tr');row.forEach(v=>el(line,'td',v))}
}
async function report(month){
  const id=++seq;
  const d=await api('report/'+$('#device').value+'/'+month);
  if(id!==seq)return;
  period=month;
  $('#note').textContent='';
  $('#totals').textContent=(month==='year'?'365 дней':month)+' · '+(d.seen?fmt(100-100*d.down/d.seen)+' % · '+fmt(d.down/60)+' мин простоя из '+fmt(d.seen/3600)+' ч наблюдения':'Нет замеров');
  const plot=$('#plot');plot.replaceChildren();
  const size=Math.max(1,Math.ceil(d.history.length/64));
  for(let i=0;i<d.history.length;i+=size){
    const rows=d.history.slice(i,i+size),total=rows.reduce((s,r)=>s+r.seen,0);
    const loss=rows.reduce((s,r)=>s+r.down,0);
    const bar=el(plot,'i');bar.title=new Date(1000*rows[0].bucket).toLocaleString()+' · '+fmt(loss/60)+' мин';
    if(loss && total){bar.className='loss';bar.style.height=100*loss/total+'%'}
  }
  $('#tables').replaceChildren();
  for(const [key,title,label] of [['providers','Провайдеры','mode'],['weekdays','Дни недели','day'],['versions','Версии прошивки','version']]){
    table(title,['Группа','Связь, %','Простой, мин','RTT, мс'],d[key].map(r=>[
      label==='day'?['Пн','Вт','Ср','Чт','Пт','Сб','Вс'][r.day]:r[label],r.seen?fmt(100-100*r.down/r.seen):'—',fmt(r.down/60),r.latency??'—']));
  }
  table('Расход трафика',['Устройство','МиБ'],d.clients.map(c=>[c.mac,fmt(c.bytes/1048576)]));
  table('Всплески трафика',['Время','МиБ за час'],d.alerts.map(c=>[new Date(1000*c.bucket).toLocaleString(),fmt(c.total/1048576)]));
}
function progress(job){
  const names={idle:'Нет заданий',ready:'Готово к запуску',waiting:'Проверка',stopped:'Остановлено',done:'Завершено'};
  $('#progress').textContent=[names[job.phase],job.tag,job.routers?.[job.index]].filter(Boolean).join(' · ');
  $('#deploy').disabled=['ready','waiting'].includes(job.phase);
  $('#stop').disabled=!$('#deploy').disabled;
}
function logout(){
  clearInterval(timer);token='';epoch++;seq++;
  $('#board').hidden=$('#exit').hidden=true;
  $('#login').hidden=false;$('#login').reset();
  for(const id of ['device','targets','tables','totals','plot','progress','note'])$('#'+id).replaceChildren();
}
$('#login').onsubmit=async e=>{
  e.preventDefault();
  token=$('#token').value;$('#login').reset();epoch++;
  try{
    const s=await api('status');
    $('#login').hidden=true;$('#board').hidden=$('#exit').hidden=false;
    for(const n of s.names){
      el($('#device'),'option',n);
      const item=el($('#targets'),'label'),c=el(item,'input');c.type='checkbox';c.value=n;
      item.append(n);
    }
    $('#fleet').hidden=!s.fleet;progress(s.job);
    await report($('#month').value);
    timer=setInterval(async()=>{
      if(Date.now()-activity>900000)return logout();
      if(document.hidden)return;
      try{progress((await api('status')).job)}catch{logout();failure()}
    },10000);
  }catch{logout();failure()}
};
for(const event of ['keydown','pointerdown','submit']) document.addEventListener(event,()=>activity=Date.now());
$('#exit').onclick=logout;
$('#device').onchange=()=>report(period).catch(failure);
$('#month').onchange=()=>report($('#month').value).catch(failure);
$('#year').onclick=()=>report('year').catch(failure);
$('#pdf').onclick=async()=>{
  const file=$('#device').value+'/'+$('#month').value;
  try{
    const url=URL.createObjectURL(await api('pdf/'+file,null,true));
    const link=document.createElement('a');link.href=url;link.download=file.replace('/','-')+'.pdf';link.click();
    setTimeout(()=>URL.revokeObjectURL(url),5000);
  }catch{failure()}
};
$('#deploy').onclick=async()=>{
  const routers=Array.from(document.querySelectorAll('#targets input:checked'),c=>c.value),tag=$('#tag').value.trim();
  if(!routers.length || !tag)return failure();
  if(confirm('Установить '+tag+' по очереди? '+routers.join(' → '))){
    try{progress(await api('deploy',{routers,tag,confirm:true}))}catch{failure()}
  }
};
$('#stop').onclick=async()=>{
  if(confirm('Остановить следующие обновления?'))try{progress(await api('stop',{confirm:true}))}catch{failure()}
};
