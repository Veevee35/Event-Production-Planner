(() => {
'use strict';
const $=id=>document.getElementById(id);
const esc=x=>String(x??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const joined=(...items)=>items.filter(Boolean).map(esc).join(' • ');
const stamp=value=>new Date(value).toLocaleString();
const money=value=>Number(value).toLocaleString('en-US',{currency:'USD',style:'currency'});
const msg=value=>{$('status').textContent=value};
const on=(el,event,fn)=>el.addEventListener(event,async e=>{try{await fn(e)}catch(error){msg(error.message)}});
let auth=null,packet=null,submitting=false,busy=false,query='',tab='tasks',limit=70;
const api=request=>{
  const current=auth;
  return window.TSAVStations.connect(current,request,base=>current&&current===auth?
      queryServer(request,base):Promise.reject(Error('Sign in again.')));
};
const queryServer=async(request,base)=>{
  const started=performance.now(),current=auth,controller=new AbortController(),cancel=setTimeout(()=>controller.abort(),request.op==='ping'?1100:request.action==='station'?4500:18000);
  try{
    let response,result;
    try{
      response=await fetch(base+'/api',{method:'POST',signal:controller.signal,redirect:'error',credentials:'omit',
        headers:{'Content-Type':'application/json','Authorization':'Bearer '+current.key},body:JSON.stringify({...request,clientRtt:current.rtt})});
      result=await response.json();
    }catch{throw Object.assign(Error('Connection unavailable. Check the network and retry.'),{network:true})}
    if(current!==auth)throw Error('Sign in again.');
    current.rtt=Math.round(performance.now()-started);
    if(!response.ok)throw Object.assign(Error(result.error||'The server did not accept this operation.'),{status:response.status});
    return result;
  }finally{clearTimeout(cancel)}
};
// A private device can keep unsigned field changes through a browser restart.
// The account key is never written to storage. Reconnect with the same key.
function local(mode,fn){
  return new Promise((resolve,reject)=>{
    const open=indexedDB.open('planner-field-queue',1);
    const fail=()=>reject(Error('Browser storage unavailable. Allow site data before saving field reports.'));
    open.onupgradeneeded=()=>open.result.createObjectStore('outbox',{keyPath:'id'}).createIndex('owner','owner');
    open.onerror=fail;
    open.onsuccess=()=>{
      const db=open.result,tx=db.transaction('outbox',mode),r=fn(tx.objectStore('outbox'));
      tx.oncomplete=()=>{db.close();resolve(r.result)};
      tx.onabort=tx.onerror=()=>{db.close();fail()};
    };
  });
}
const list=()=>local('readonly',store=>store.index('owner').getAll(auth.user.id)).then(rows=>rows.sort((a,b)=>a.at-b.at));
async function outbox(){
  const current=auth;
  if(!current||current.user.role==='client')return;
  const rows=await list();
  if(current!==auth)return;
  $('queue').innerHTML=rows.length?'<div class="card"><div class="row"><h2>'+rows.length+' unsent</h2><button id="retry">Retry sending</button></div>'+
    rows.map(x=>'<div class="entry row"><div>'+esc(x.label)+'<small>'+esc(stamp(x.at))+' • '+esc(x.error||'Queued on this device')+'</small></div>'+
      '<button class="warn" data-drop="'+esc(x.id)+'">Discard</button></div>').join('')+'</div>':'';
}
let retryTimer;
async function sendQueued(){
  if(!auth||!auth.user||auth.user.role==='client'||busy)return;
  busy=true;
  clearTimeout(retryTimer);
  const current=auth;
  let sent=0;
  try{
    for(const job of await list()){
      if(current!==auth)break;
      try{
        const answer=await api(job.payload);
        if(answer.accepted!==job.id)throw Error('Confirmation missing. Retry this report.');
        await local('readwrite',store=>store.delete(job.id));sent++;
      }catch(error){
        if(current!==auth)break;
        job.error=error.message;
        await local('readwrite',store=>store.put(job));
        // A host can fail over while Wi-Fi remains connected, so the
        // browser may never dispatch an online event. Retry transport errors
        // only. Rejected reports need review and retain their original ID.
        if(!error.status||error.status>=500){
          retryTimer=setTimeout(()=>{
            if(auth===current&&navigator.onLine)sendQueued().catch(err=>msg(err.message));
          },4000);
          break;
        }
        if(!navigator.onLine)break;
      }
    }
    if(sent&&current===auth)msg(sent+' report(s) received. Pending desk review.');
  }finally{
    busy=false;
    if(current===auth)await outbox();
  }
}
async function refresh(){
  if(!auth||$('action').open||submitting)return;
  const current=auth;
  const result=await api({action:'packet'});
  if(current!==auth||$('action').open)return;
  packet=result.packet;
  const d=packet?.data;
  window.TSAVSheets62?.field($('drawings'),d&&auth.user,request=>api({...request,action:'studio',show:current.user.assignment}),bitmap);
  window.TSAVLive?.field($('show-live'),auth.user,d,request=>api({...request,action:'live',show:current.user.assignment}));
  window.TSAVChannels?.set(auth,d&&{id:auth.user.assignment,name:d.show});
  $('show').textContent=d?.show||'Waiting for your production lead';
  $('edition').textContent=d?[d.venue,'Issued '+stamp(packet.at)].filter(Boolean).join(' • '):'No published copy is available. Refresh after it is issued.';
  $('panel').replaceChildren();$('recent').replaceChildren();
  if(packet){
    if(auth.user.role==='client')client(d);
    else field(d);
  }
  await outbox();
}
let stopHeart,closeView;
function signout(){
  stopHeart?.();closeView?.();closeView=null;
  window.TSAVStations.stopGateway(auth);$('gateway65').textContent='';
  clearTimeout(retryTimer);
  window.TSAVLive?.close($('show-live'));
  window.TSAVChannels?.set(null);
  window.TSAVSheets62?.field($('drawings'),null);
  auth=null;packet=null;tab='tasks';query='';limit=70;
  $('booking').hidden=$('exit').hidden=true;$('login').hidden=false;$('key').value='';
  for(const id of ['who','show','edition','panel','queue','recent','action'])$(id).replaceChildren();
  $('action').close();msg('');
}
on($('login'),'submit',async e=>{
  e.preventDefault();const b=e.target.querySelector('button');
  b.disabled=true;auth={key:$('key').value.trim()};
  try{
    msg('Opening booking…');
    const {user,gateways65}=await api({action:'login'});
    const planner=['admin','planner'].includes(user.role);
    auth.user=user;
    if($('pair65').checked&&gateways65){
      try{await window.TSAVStations.pair(auth,'',gateways65)}
      catch(error){signout();throw error}
      window.TSAVStations.gatewayLabel(auth,$('gateway65'));
    }
    $('key').value='';$('who').textContent=user.name+' / '+user.role;
    $('booking').hidden=$('exit').hidden=false;$('login').hidden=true;msg('');
    if(user.role!=='client')stopHeart=window.TSAVStations?.start(planner?'Web planner':'Web crew',api,()=>auth&&({sync:navigator.onLine?'Connected':'Offline',rtt:auth.rtt}));
    if(planner){
      $('booking').hidden=true;
      const active=auth;
      closeView=window.TSAVCompanion.open($('companion'),auth,req=>active===auth?api(req):Promise.reject(Error('Sign in again.')),msg,esc);
      return;
    }
    await refresh();await sendQueued();
  }catch(error){
    if(!auth?.user)signout();
    throw error;
  }finally{b.disabled=false}
});
on($('exit'),'click',signout);
on($('refresh'),'click',async()=>{msg('');await refresh();await sendQueued()});
on($('queue'),'click',async e=>{
  if(e.target.id==='retry')return sendQueued();
  if(!busy&&e.target.dataset.drop&&confirm('Discard this unsent report and attachment?')){
    await local('readwrite',store=>store.delete(e.target.dataset.drop));await outbox();
  }
});
on(window,'online',()=>{if(!closeView)return sendQueued()});
on(window,'offline',()=>{if(auth)msg('Offline. Leave this tab open. Field reports will queue until you reconnect.')});
function client(d){
  const lines=d.lines.map(l=>'<div class="entry"><div class="row"><b>'+esc(l.name)+'</b><span>'+esc(l.qty)+' × '+money(l.price)+'</span></div>'+
    '<p>'+esc(l.detail)+'</p><small>'+esc(l.option==='optional'?'Optional • excluded from total':l.option==='selected'?'Selected upgrade':'Included')+'</small></div>').join('');
  $('panel').innerHTML='<section class="card"><div class="eyebrow">'+joined(d.company,d.ref)+'</div><h2>'+joined(d.tier,d.client)+'</h2>'+
    (d.image?'<img src="'+esc(d.image)+'" alt="Proposed design">':'')+'<p>'+esc(d.design)+'</p>'+lines+
    '<div class="row"><strong>Proposed total</strong><strong class="total">'+money(d.amount)+'</strong></div><p>'+esc(d.terms)+'</p>'+
    (d.expires?'<small>Expires '+esc(d.expires)+' UTC</small>':'')+'</section>'+
    '<section class="card"><h2>'+esc(packet.stage)+'</h2><p>'+esc(packet.note||'')+'</p>'+
    (packet.stage==='Pending'?'<label>Review notes<textarea id="note" maxlength="2000" placeholder="Required for changes"></textarea></label>'+
      '<div class="row"><button data-decision="Changes requested">Request changes</button><button class="go" data-decision="Approved">Approve design & estimate</button></div>':
      '<small>Contact the production lead for another revision.</small>')+'</section>';
}
async function decide(kind){
  const note=$('note').value.trim();
  if(kind!=='Approved'&&!note)throw Error('Describe the requested changes.');
  if(!confirm(kind==='Approved'?'Approve this design and '+money(packet.data.amount)+' estimate? Your decision will be recorded.':'Send this change request for review?'))return;
  submitting=true;
  try{
    await api({action:'reply',packet:packet.id,id:crypto.randomUUID(),kind,note});
    msg('Review delivered.');
  }finally{submitting=false}
  await refresh();
}
function field(d){
  $('panel').innerHTML='<nav>'+[['tasks','Tasks'],['schedule','Schedule'],['trips','Trucks'],['cables','Lines'],
    ...(auth.user.role==='warehouse'?[['units','Gear']]:[])].map(([k,label])=>'<button data-tab="'+k+'">'+label+'</button>').join('')+'</nav>'+
    '<div id="find"><input id="query" type="search" placeholder="Search or type a tag" aria-label="Search this page" value="'+esc(query)+'">'+
    '<label class="camera">Scan QR<input type="file" id="scan" hidden accept="image/*" capture="environment"></label></div>'+
    '<div class="row topline"><small id="count"></small><button data-note="yes">Add note or photo</button></div><div id="rows"></div>';
  $('recent').innerHTML='<h2>My recent reports</h2>'+packet.activity.map(r=>'<p>'+esc(stamp(r.at))+' • '+esc(r.status)+' • '+esc(r.id.slice(-6))+'</p>').join('');
  on($('query'),'input',event=>{query=event.target.value;limit=70;draw()});
  on($('scan'),'change',async event=>{
    const file=event.target.files[0];event.target.value='';
    if(!file)return;
    const c=await bitmap(file,1400);
    const pixels=c.getContext('2d').getImageData(0,0,c.width,c.height);
    const code=window.jsQR(pixels.data,c.width,c.height)?.data;
    if(!code)throw Error('No QR code detected. Try another photo or type the tag.');
    const d=packet.data;
    const unit=d.units.find(u=>u.code===code||u.barcode===code);
    const line=d.cables.find(l=>l.qrA===code||l.qrB===code);
    if(!unit&&!line)throw Error('That QR code is not in this guide.');
    tab=unit?'units':'cables';query=code;$('query').value=code;draw();
    report(unit?'unit':'line',unit||line);
  });
  draw();
}
function draw(){
  const d=packet.data,q=query.trim().toLowerCase();
  for(const b of document.querySelectorAll('[data-tab]'))b.setAttribute('aria-pressed',String(b.dataset.tab===tab));
  const rows=(tab==='schedule'?d.events:d[tab]).map((v,i)=>[v,i]).filter(([v])=>!q||JSON.stringify(v).toLowerCase().includes(q));
  $('count').textContent=rows.length+' matches • '+d.warehouse;
  const button=(i,t)=>'<button data-index="'+i+'">'+t+'</button>';
  $('rows').innerHTML=rows.slice(0,limit).map(([v,i])=>{
    if(tab==='trips')return '<details><summary>'+joined(v.title,v.vehicle,v.driver,v.start)+'</summary><p>'+joined(v.origin,v.destination)+'</p>'+
      v.cases.map(item=>'<div class="entry"><b>'+joined(item.id,item.name,item.status)+'</b><p>'+joined(item.destination,item.position,item.weight,item.contents)+'</p></div>').join('')+'</details>';
    let title,info,action='';
    if(tab==='schedule'){title=joined(v.title,v.location);info=joined(v.start,v.end,v.people,v.vehicle,v.destination)}
    if(tab==='units'){title=joined(v.name,v.barcode);info=joined(v.serial,v.location,v.out?'Out':'Available');action=button(i,v.out?'Return':'Check out')}
    if(tab==='tasks'){title=esc(v.name);info=joined(v.department,v.who,v.due,v.requires?.length&&'Requires '+v.requires.map(id=>d.tasks.find(t=>t.id===id)?.name||id).join(', '));action=v.done?'Complete':button(i,'Complete')}
    if(tab==='cables'){title=joined(v.id,v.signal,v.status);info=joined(v.from,'→',v.to,v.department,v.flag);action=button(i,'Test')}
    if(['cables','tasks','units'].includes(tab))action+='<button data-incident="'+i+'">Incident</button>';
    return '<article class="card"><div class="row"><strong>'+title+'</strong>'+action+'</div><small>'+info+'</small></article>';
  }).join('')+(limit<rows.length?'<button id="more">Show more</button>':'');
}
async function bitmap(file,max){
  if(!file||!file.type.startsWith('image/')||file.size>25000000)throw Error('Choose an image under 25 MB.');
  const image=await createImageBitmap(file);
  const scale=Math.min(1,max/Math.max(image.width,image.height)),c=document.createElement('canvas');
  c.width=Math.max(1,Math.round(image.width*scale));c.height=Math.max(1,Math.round(image.height*scale));
  c.getContext('2d').drawImage(image,0,0,c.width,c.height);image.close();
  return c;
}
function report(kind,item={}){
  const dlg=$('action'),current=packet;
  const actions=kind==='line'?['Pass','Fault']:kind==='unit'?(item.out?(item.seal?['return']:['return','damaged']):['checkout']):[];
  const name=kind==='line'?item.id:kind==='unit'?joined(item.name,item.barcode):esc(item.name||'Field note');
  const end=kind==='line'&&[item.qrA,item.qrB].find(e=>e.toLowerCase()===query.trim().toLowerCase())||'';
  dlg.innerHTML='<form><h2>'+(kind==='line'?esc(name):name)+'</h2>'+
    (end?'<small>Scanned '+esc(end)+'</small>':'')+
    (actions.length?'<label>Result<select name="status">'+actions.map(a=>'<option>'+a+'</option>').join('')+'</select></label>':'')+
    '<label>Note<textarea name="note" maxlength="400"></textarea></label><label>Photo (optional)<input name="file" type="file" accept="image/*" capture="environment"></label>'+
    '<output></output><div class="row"><button type="button" id="cancel">Cancel</button><button class="go">Send report</button></div></form>';
  $('cancel').onclick=()=>dlg.close();
  dlg.querySelector('form').onsubmit=async e=>{
    e.preventDefault();
    if(submitting)return;
    submitting=true;
    try{
      const form=e.currentTarget,values=new FormData(form),file=values.get('file');
      const note=values.get('note').trim(),image=file?.size?(await bitmap(file,1200)).toDataURL('image/jpeg',.76):'';
      if(image.length>1850000)throw Error('Choose a smaller image.');
      if(kind==='note'&&!image&&!note)throw Error('Add a note or photo.');
      const id=crypto.randomUUID();
      const payload={id,action:'reply',kind,item:kind==='line'?item.code:item.id,
        status:values.get('status'),packet:current.id,note,image,end};
      await local('readwrite',store=>store.add({id,payload,owner:auth.user.id,at:Date.now(),label:item.name||item.id||note||'Field photo'}));
      dlg.close();msg('Queued on this device. Sending…');await sendQueued();await outbox();
    }catch(error){
      if(dlg.open)dlg.querySelector('output').textContent=error.message;
      else msg(error.message);
    }finally{submitting=false}
  };
  dlg.showModal();
}
on($('panel'),'click',async e=>{
  const b=e.target.closest('button');
  if(!b||submitting)return;
  if(b.dataset.incident!=null){
    const item=packet.data[tab][Number(b.dataset.incident)],live=$('show-live');
    if(!item||live.hidden)return;
    if(live.querySelector('[data-lv=body]').hidden)live.querySelector('[data-live=toggle]').click();
    const form=live.querySelector('[data-lv=report]');
    form.elements.namedItem('item').value=[item.barcode||item.id,item.name].filter(Boolean).join(' / ').slice(0,140);
    form.scrollIntoView({block:'center'});form.elements.title.focus();return;
  }
  if(b.dataset.decision)return decide(b.dataset.decision);
  if(b.dataset.tab){
    tab=b.dataset.tab;query='';limit=70;$('query').value='';draw();
  }else if(b.id==='more'){limit+=70;draw()}
  else if(b.dataset.note)report('note');
  else if(b.dataset.index!=null)report(({tasks:'task',units:'unit',cables:'line'})[tab],packet.data[tab][Number(b.dataset.index)]);
});
if('serviceWorker' in navigator)navigator.serviceWorker.register('/sw.js').catch(()=>{});
})();
