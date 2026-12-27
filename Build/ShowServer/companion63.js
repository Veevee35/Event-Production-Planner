// Mobile planning view shares the authenticated field shell. No keys in URLs or storage.
(function(root){
'use strict';
function download(name,rows){
 const csv=rows.map(row=>row.map(v=>'"'+String(v??'').replace(/^[=+@-]/,"'$&").replaceAll('"','""')+'"').join(',')).join('\r\n');
 const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));
 a.download=name;a.click();setTimeout(()=>URL.revokeObjectURL(a.href),5000);
}
function pick(){
 return new Promise(resolve=>{
  const i=document.createElement('input');i.type='file';i.accept='.txt';i.onchange=()=>resolve(i.files[0]);i.oncancel=()=>resolve(null);i.click();
 });
}
function open(host,auth,api,msg,e){
 let current='',epoch=0,view='Schedule',state,closed=false,filter='',angle=32,mode='Top',liveOn=false;
 const admin=auth.user.role==='admin';
 const tabs=['Schedule','Inventory','Drawing','Show caller',...(admin?['Workstations']:[])];
 host.hidden=false;
 host.innerHTML='<div class="cp-top"><div><div class="eyebrow">Production companion</div><h1>Show desk</h1></div><label>Booking<select data-room></select></label><button data-sync>Refresh</button></div>'+
  '<div data-cp-info></div><nav class="cp-tabs">'+tabs.map(t=>'<button data-page="'+t+'">'+t+'</button>').join('')+'</nav><div data-cp-area></div><section data-cp-live hidden></section>';
 const get=q=>host.querySelector(q),room=get('[data-room]'),area=get('[data-cp-area]'),live=get('[data-cp-live]'),info=get('[data-cp-info]');
 const leave=()=>{if(liveOn)root.TSAVLive.close(live);liveOn=false;live.replaceChildren();live.hidden=true};
 const run=fn=>async()=>{try{await fn()}catch(err){if(!closed)msg(err.message)}};
 const no=t=>'<div class="card">'+e(t)+'</div>';
 const list=(rows,html,empty)=>rows.length?rows.map(html).join(''):no(empty);
 function gear(){
  const rows=state.items.filter(x=>[x.name,x.category,x.key,x.location].join(' ').toLowerCase().includes(filter.toLowerCase()));
  get('[data-stock]').innerHTML=list(rows,x=>'<article><b>'+e(x.qty)+' × '+e(x.name||x.key)+'</b><span>'+e(x.category)+' · '+e(x.location||'No location')+'</span><small>Owned '+e(x.owned??'—')+' · Service '+e(x.service??'—')+' · Ordered '+e(x.ordered??0)+'</small></article>','No matching equipment.');
 }
 async function paint(){
  const key=++epoch;
  for(const btn of host.querySelectorAll('[data-page]'))btn.setAttribute('aria-pressed',String(btn.dataset.page===view));
  if(!state||!current)return;
  area.hidden=view==='Show caller';
  live.hidden=!area.hidden;
  const show=state.shows.find(r=>r.id===current);
  if(!show)return;
  if(view==='Show caller'){
   area.replaceChildren();
   if(!liveOn){
    liveOn=true;const id=current;
    const ctx={show:{...show,events:state.events},ui:{station:'Director'},csv:download,pick,web:true,db:{shows:state.shows},toast:msg};
    await root.TSAVLive.mount(live,auth.user,r=>id===current&&!closed?api({...r,action:'live',show:id}):Promise.reject(Error('Booking changed.')),state.items.map(i=>i.name||i.key),ctx);
   }
  }else if(view==='Schedule'){
   area.innerHTML='<div class="cp-list">'+list([...state.events].sort((a,b)=>String(a.start).localeCompare(String(b.start))),x=>
    '<article><time>'+e((x.start||'').replace('T',' '))+' – '+e((x.end||'').replace('T',' '))+'</time><b>'+e(x.title)+'</b><small>'+e([x.location,x.people].filter(Boolean).join(' · '))+'</small></article>','No schedule yet. Add entries in the Windows calendar.')+'</div>';
  }else if(view==='Inventory'){
   area.innerHTML='<label>Find equipment<input type="search" value="'+e(filter)+'" data-filter></label><div class="cp-list" data-stock></div>';
   get('[data-filter]').oninput=event=>{filter=event.target.value;gear()};gear();
  }else if(view==='Drawing'){
   const d=state.sheet;
   if(!d){area.innerHTML=no('Issue a field drawing from Share layout to make it available here.');return}
   area.innerHTML='<h2>'+e(d.title)+'</h2><div class="cp-tabs">'+['Top','Front','Side','3D'].map(t=>'<button data-plane="'+t+'" aria-pressed="'+(mode===t)+'">'+t+'</button>').join('')+'</div><div data-view></div>'+
     (mode==='3D'?'<label>Rotate<input type="range" min="0" max="360" value="'+angle+'" data-angle></label>':'')+
     '<details><summary>Equipment key</summary>'+d.objects.map((o,i)=>'<p>'+(i+1)+' · '+e(o.name)+'</p>').join('')+'</details>';
   const draw=()=>get('[data-view]').innerHTML=root.TSAVSheets62.drawing(d.objects,mode,0,'',angle);
   if(get('[data-angle]'))get('[data-angle]').oninput=event=>{angle=+event.target.value;draw()};draw();
   for(const b of area.querySelectorAll('[data-plane]'))b.onclick=run(()=>{mode=b.dataset.plane;return paint()});
  }else if(admin&&view==='Workstations'){
   area.innerHTML=no('Checking stations…');
   const stats=await api({action:'health'});if(key!==epoch||closed)return;
   area.innerHTML=root.TSAVStations.table(stats.stations,e);
   root.TSAVStations.mount(area,api,e);
  }
 }
 async function load(id){
  const serial=++epoch;
  msg('Refreshing…');
  const data=await api({action:'companion',show:id});
  if(serial!==epoch||closed)return;
  msg('');
  room.innerHTML=data.shows.map(r=>'<option value="'+e(r.id)+'">'+e(r.name)+'</option>').join('');
  if(!data.shows.length){leave();current='';state=null;area.hidden=false;info.textContent='';area.innerHTML=no('Create a booking on the Windows desk.');root.TSAVChannels?.set(null);return}
  if(!id)return load(data.shows[0].id);
  const r=data.shows.find(s=>s.id===id);
  if(id!==current){leave();root.TSAVChannels?.set(auth,r)}
  current=id;room.value=id;state=data;
  info.textContent=[r.venue,data.events.length+' schedule entries',data.items.length+' products','Revision '+data.tag,'Updated '+new Date().toLocaleTimeString()].filter(Boolean).join(' · ');
  await paint();
 }
 room.onchange=run(async()=>{leave();root.TSAVChannels?.set(null);current='';state=null;area.replaceChildren();info.textContent='';await load(room.value)});
 get('[data-sync]').onclick=run(()=>load(current));
 for(const btn of host.querySelectorAll('[data-page]'))btn.onclick=run(()=>{if(btn.dataset.page!==view)leave();view=btn.dataset.page;return paint()});
 run(()=>load(''))();
 return ()=>{closed=true;epoch++;leave();host.replaceChildren();host.hidden=true};
}
root.TSAVCompanion={open};
})(window);
