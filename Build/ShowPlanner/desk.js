// Event calendar and shared warehouse. These records belong to the local user,
// independently of any active scene, undo stack, planning tab or Save As.
(function(root){
'use strict';
const esc=v=>String(v??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const uid=()=>crypto.randomUUID();
const count=v=>Number.isSafeInteger(v)&&v>=0;
const valid=v=>typeof v==='string'&&/^[1-9]\d{3}-\d\d-\d\dT\d\d:\d\d$/.test(v)&&Number.isFinite(Date.parse(v+'Z'))&&new Date(v+'Z').toISOString().slice(0,16)===v;
function validate(db){
  const textFields=(record,keys)=>keys.every(k=>record[k]==null||typeof record[k]==='string');
  const flag=v=>v==null||typeof v==='boolean';
  if(!db||!textFields(db,['selected']))throw Error('Invalid schedule backup.');
  function list(arr,key){
    const seen=new Set();
    if(!Array.isArray(arr))throw Error('Missing schedule records.');
    for(const r of arr){
      const k=r?.[key];
      if(typeof k!=='string'||!k.trim()||/[\x00-\x1f]/.test(k)||seen.has(k))throw Error('Missing or duplicate record ID.');
      seen.add(k);
    }
    return seen;
  }
  const stock=list(db.stock,'key');
  for(const p of db.stock){
    if(typeof p.name!=='string'||typeof p.category!=='string'||!textFields(p,['stockId','location','vendor'])||(p.owned!=null&&!count(p.owned))||
      !count(p.reserved??0)||!count(p.service??0))throw Error('Invalid warehouse product.');
  }
  list(db.shows,'id');
  for(const s of db.shows){
    if(!textFields(s,['start','end','project','venue','notes','stamp'])||!flag(s.legacy)||typeof s.name!=='string'||!s.name.trim()||((s.start||s.end)&&(!valid(s.start)||!valid(s.end)||s.start>=s.end)))
      throw Error('Set both checkout and return, with return after checkout. Leave both blank to plan without reserving.');
    list(s.items,'key');
    for(const i of s.items)if(!stock.has(i.key)||!count(i.qty)||!count(i.ordered)||!flag(i.manual)||
      !count(i.sourceQty??0)||!count(i.sourceOrdered??0))throw Error('Invalid reservation.');
    list(s.events,'id');
    for(const e of s.events){
      if(!valid(e.start)||!valid(e.end)||e.start>e.end||typeof e.title!=='string'||typeof e.type!=='string')throw Error('Invalid event schedule.');
      if(!flag(e.allDay)||(e.allDay&&(!e.start.endsWith('T00:00')||!e.end.endsWith('T00:00')||e.start===e.end))||
        !textFields(e,['people','location','vehicle','destination','reference','notes']))throw Error('Invalid event details.');
    }
  }
  for(const mod of [root.TSAVPlanning65,root.TSAVBroadcast65,root.TSAVAssets,root.TSAVRoster,root.TSAVFleet,root.TSAVOperations,root.TSAVBusiness,root.TSAVWarehouse,root.TSAVTeam,root.TSAVSheets,root.TSAVSeals,root.TSAVNetwork,root.TSAVTrace,root.TSAVLogistics,root.TSAVFieldTools,root.TSAVImpact,root.TSAVOffice,root.TSAVProductionTools,root.TSAVDelivery,root.TSAVPurchasing,root.TSAVWorkflow63,root.TSAVTour64,root.TSAVServer])mod?.validate?.(db);
  return db;
}
function legacyDevices(objects){
  const devices=[];
  for(const {kind,id,data:d={}} of objects){
    const add=(category,key,name,qty=1)=>devices.push({category,key,name,id,qty,x:0,y:0,z:0});
    if(kind==='TSAVCameraActor')d.type===3?add('Video','ptz-camera','PTZ camera'):add('Video','camera','Camera');
    if(kind==='TSAVVideoSwitcher')add('Video','switcher','Video switcher');
    if(kind==='TSAVAudioActor'&&d.modelId)add('Audio','pa:'+d.modelId,d.modelId,d.count||1);
    if(kind==='TSAVDMXFixture'&&d.properties?.FixtureDefinitionId){
      const model=d.properties.FixtureDefinitionId;add('Lighting','light:'+model,model);
    }
    if(kind==='TSAVEventScenery'&&d.count){
      if(['Seats','Chevron','Rounds','Communal','Cabaret','Classroom'].includes(d.kind))add('Furniture','seat','Chair',d.count);
      if(d.kind==='Classroom')add('Furniture','desk','Classroom desk',d.count);
      if(d.kind==='Communal')add('Furniture','banquet','Banquet table',Math.ceil(d.count/8));
      if(d.kind==='Rounds'||d.kind==='Cabaret')add('Furniture','round','Round table',Math.ceil(d.count/(d.kind==='Rounds'?8:6)));
      if(d.kind==='CameraRiser')add('Staging','set:4 x 4 ft camera riser','4 x 4 ft camera riser');
      if(d.kind==='OperatorDeck')add('Staging','set:4 x 4 ft operator deck','4 x 4 ft operator deck');
    }
  }
  return devices;
}
function readGear(payload,inventory){
  const legacy=!payload.scene;
  const scene=payload.scene||{devices:legacyDevices(payload.legacy)};
  const state={...payload.state};
  // Old rooms lack endpoint coordinates. Never estimate physical cable lengths
  // at the origin. The operator receives a persistent incomplete-count warning.
  if(legacy)delete state.cable;
  const ctx={state,scene,uid,esc};
  ctx.baseItems=()=>inventory.collect(ctx,false);
  ctx.items=()=>inventory.collect(ctx,true);
  const records=new Map((state.inventory?.list||[]).map(p=>[p.key,p]));
  const products=ctx.items().filter(r=>r.qty||records.has(r.key)).map(r=>{
    const p=records.get(r.key)||{};
    const owned=count(p.owned)?p.owned:null;
    const qty=Math.ceil(r.qty),ordered=Math.floor(r.ordered);
    if(!count(qty)||!count(ordered)||!r.key)throw Error('Check gear quantities in the saved show.');
    return {key:r.key,name:r.name,category:r.category,qty,ordered,owned,
      service:count(p.service)?p.service:0,reserved:count(p.reserved)?p.reserved:0,
      stockId:p.stockId||'',location:p.location||'',vendor:p.vendor||''};
  });
  const production=root.TSAVOperations?.snapshot(ctx,payload);
  return {products,legacy,production,stamp:payload.stamp,identity:payload.project.id,title:payload.project.name,leads:payload.leads||{}};
}
// Refresh only generated quantities. Local edits (including explicit zero)
// survive a changed design. One project's stock can never replace common stock.
function mergeGear(db,show,data,project){
  const products=new Map(db.stock.map(p=>[p.key,p]));
  const prior=new Map(show.items.map(i=>[i.key,i]));
  const items=[];
  for(const {qty,ordered,...p} of data.products){
    if(!products.has(p.key)){products.set(p.key,p);db.stock.push(p)}
    const old=prior.get(p.key);
    if(qty||ordered||old?.manual)items.push({...old,key:p.key,sourceQty:qty,sourceOrdered:ordered,
      qty:old?.manual?old.qty:qty,ordered:old?.manual?old.ordered:ordered});
    prior.delete(p.key);
  }
  for(const old of prior.values())if(old.manual)items.push({...old,sourceQty:0,sourceOrdered:0});
  // Only an uninterrupted request can retain its hold. Use copy-on-write
  // because the link preview shares the original booking's logistics.
  if(show.logistics?.holds?.length){
    const existing=new Set(show.items.filter(i=>i.qty>0).map(i=>i.key));
    const retained=new Set(items.filter(i=>i.qty>0&&existing.has(i.key)).map(i=>i.key));
    show.logistics={...show.logistics,holds:show.logistics.holds.filter(h=>retained.has(h.key))};
  }
  Object.assign(show,{project,stamp:data.stamp,identity:data.identity,legacy:data.legacy,items});
  if(data.production)show.production=root.TSAVOperations.mergeSnapshot(show.production,data.production);
}
function ics(show,now=new Date(),db){
  const lines=['BEGIN:VCALENDAR','VERSION:2.0','PRODID:-//Tenth Son//Event Production Planner//EN','CALSCALE:GREGORIAN'];
  const text=v=>String(v||'').replace(/\\/g,'\\\\').replace(/\r\n?|\n/g,'\\n').replace(/[,;]/g,'\\$&');
  const stamp=now.toISOString().slice(0,19).replace(/[-:]/g,'')+'Z';
  const dt=(name,v,day)=>{
    if(day)return name+';VALUE=DATE:'+v.slice(0,10).replace(/-/g,'');
    const utc=db&&root.TSAVRoster?.utc(db,v);
    return name+':'+(utc||v).replace(/[-:]/g,'')+(utc?'00Z':'00');
  };
  for(const e of [...show.events].sort((a,b)=>a.start.localeCompare(b.start))){
    const where=[e.location||show.venue,e.destination].filter(Boolean).join(' → ');
    const info=[e.people,e.vehicle,e.reference,e.notes].filter(Boolean).join('\n');
    lines.push('BEGIN:VEVENT','UID:'+text(show.id+'-'+e.id)+'@event-production-planner','DTSTAMP:'+stamp,
      dt('DTSTART',e.start,e.allDay),'SUMMARY:'+text(show.name+' / '+e.title));
    if(e.end>e.start)lines.push(dt('DTEND',e.end,e.allDay));
    if(where)lines.push('LOCATION:'+text(where));
    if(info)lines.push('DESCRIPTION:'+text(info));
    lines.push('END:VEVENT');
  }
  lines.push('END:VCALENDAR');
  // Wrap by UTF-8 octets without splitting a code point.
  const encoder=new TextEncoder();
  return lines.map(line=>{
    let n=0,r='';
    for(const ch of line){
      const size=encoder.encode(ch).length;
      if(n+size>75){r+='\r\n ';n=1}
      n+=size;r+=ch;
    }
    return r;
  }).join('\r\n')+'\r\n';
}
if(typeof module!=='undefined'){module.exports={legacyDevices,validate,readGear,mergeGear,ics};return}

const $=id=>document.getElementById(id),modal=$('modal'),work=$('work');
const [token,initial]=location.hash.slice(1).split('!');
root.TSAVNativeMic?.init(call);
let section=['inventory','network','trace','impact','crew69','join69'].includes(initial)?initial:'calendar',projects=[],tag='',scheduleStamp,pending,writing,failed,timer;
let session=null,base,ticket,checking=false,connecting=false;
let probing=false,queuedVersion=0;
function interrupted(){
  return !!(pending&&session?.id.startsWith('server:')&&(failed?.network||failed?.status===503));
}
function sealOffline(){
  const version=++queuedVersion;
  $('sync').textContent='Offline / saving draft';
  TSAVServer.cache(session.id,call,{base,tag,ticket,db:pending}).then(()=>{
    if(version===queuedVersion&&interrupted())$('sync').textContent='Offline / draft saved · auto retry';
  },()=>{
    if(version===queuedVersion&&interrupted())$('sync').textContent='Offline / memory only · export before closing';
  });
}
async function clearOffline(){
  ++queuedVersion;
  if(session?.id.startsWith('server:')){
    try{await TSAVServer.cache(session.id,call,null)}
    catch{toast('Could not clear an older offline draft. Check it at next sign-in.')}
  }
}
async function retryOffline(){
  const ready=()=>interrupted()&&!probing&&!writing&&!connecting&&!checking&&!TSAVTeam.busy&&
    !document.querySelector('dialog[open]')&&!document.activeElement?.matches('input,textarea,select,[contenteditable]');
  if(!ready())return;
  const active=session;
  probing=true;
  let issue;
  try{await TSAVTeam.job(call,{action:'poll',id:active.id})}
  catch(error){issue=error}
  finally{probing=false}
  if(active!==session||!ready())return;
  if(issue){if(issue.status===401)problem(issue);return}
  await flush();
}
const departments=[...document.querySelectorAll('[data-tabs]')];
const pages={...Object.fromEntries(['builder65','critical65','book65','optimize65','predict65'].map(k=>[k,root.TSAVPlanning65])),...Object.fromEntries(['ndi65','graphics65','director65','stream65','outputs65'].map(k=>[k,root.TSAVBroadcast65])),...(root.TSAVTour64?Object.fromEntries(['tour64','venues64','rider64','margin64','package64'].map(k=>[k,root.TSAVTour64])):{}),...(root.TSAVWorkflow63?Object.fromEntries(['flip63','standards63','lifecycle63','scores63'].map(k=>[k,root.TSAVWorkflow63])):{}),...(root.TSAVLive?{caller:root.TSAVLive}:{}),
  ...(root.TSAVDelivery?{strike:root.TSAVDelivery}:{}),...(root.TSAVPurchasing?{purchasing:root.TSAVPurchasing}:{}),
  ...(root.TSAVProductionTools?Object.fromEntries(['swaps','tiles','loadin','forecast','analytics'].map(k=>[k,root.TSAVProductionTools])):{}),impact:TSAVImpact,contacts:TSAVOffice,invoices:TSAVOffice,server:TSAVServer,crew69:TSAVServer,join69:TSAVServer,transfers:TSAVLogistics,docks:TSAVLogistics,handoff:TSAVLogistics,holds:TSAVLogistics,counts:TSAVLogistics,supplies:TSAVLogistics,rates:TSAVLogistics,claims:TSAVLogistics,
  looms:TSAVFieldTools,printers:TSAVFieldTools,access:TSAVFieldTools,racks:TSAVFieldTools,outage:TSAVFieldTools,returns:TSAVFieldTools,comms:TSAVFieldTools,lipsync:TSAVFieldTools,
  sheets:TSAVSheets,seals:TSAVSeals,network:TSAVNetwork,trace:TSAVTrace,team:TSAVTeam,messages:TSAVTeam,kits:TSAVWarehouse,orders:TSAVWarehouse,picking:TSAVWarehouse,maintenance:TSAVWarehouse,
  proposals:TSAVBusiness,timecards:TSAVBusiness,changes:TSAVBusiness,report:TSAVBusiness,calendar:TSAVCalendar,inventory:TSAVBooking,assets:TSAVAssets,rentals:TSAVAssets,roster:TSAVRoster,
  fleet:TSAVFleet,labels:TSAVFleet,ready:TSAVOperations,budget:TSAVOperations,mobile:TSAVOperations,history:TSAVOperations};
const ctx={validate,db:{shows:[],stock:[]},ui:{},show:null,esc,uid,save,select,editShow,go,toast,csv,pick,download,
  trace(id){ctx.ui.traceCable=id;go('trace')},
  network(id){ctx.ui.networkCable=id;go('network')},
  openDialog,confirmAction,call,refresh,link,list,ics,connect,commit,idle:()=>!writing&&!failed&&!pending&&!checking&&!connecting,get session(){return session},get projects(){return projects},get page(){return section}};
function toast(message){
  clearTimeout(timer);$('toast').textContent=message;$('toast').hidden=false;
  timer=setTimeout(()=>$('toast').hidden=true,4000);
}
async function call(path,payload){
  const opts={headers:{'X-TSAV':token}};
  if(payload){opts.method='POST';opts.headers['Content-Type']='application/json';opts.body=JSON.stringify(payload)}
  const res=await fetch('/api/'+path,opts);
  if(!res.ok)throw Object.assign(Error(res.status===409?'A newer copy exists. Check the saved version before making more edits.':
    res.status===422?'Unable to read the file or verify its format and size.':
    'Could not complete this operation. Check file access and available disk space.'),{status:res.status});
  return res.json();
}
async function pick(name){
  const reply=await call('pick',{name,tab:'desk'});
  if(reply.issue)throw Error(reply.issue);
  return reply.text==null?null:new Blob([reply.text]);
}
async function download(name,blob){
  try{
    const result=await call('export',{name,text:await blob.text()});
    toast('Saved '+result.file+' in Exports');
    return result.file;
  }catch(e){toast(e.message)}
}
function csv(name,rows){
  const cell=value=>{
    let s=String(value??'');
    if(typeof value==='string'&&/^[\s\x00-\x1f]*[=+@-]/.test(s))s="'"+s;
    return '"'+s.replaceAll('"','""')+'"';
  };
  return download(name,new Blob([rows.map(row=>row.map(cell).join(',')).join('\r\n')],{type:'text/csv'}));
}
function backup(){
  return download('Schedule-backup.json',new Blob([JSON.stringify({format:'tsav-operations-1',db:ctx.db})]));
}
function problem(err){
  if(!tag){
    failed=err;$('sync').textContent='Schedule unavailable';$('problem').hidden=false;
    $('problem').innerHTML=esc(err.message)+' <button id="retry">Retry</button>'+
      (err.status===422?'<button id="recover">Recover schedule</button>':'');
    $('retry').onclick=load;
    if($('recover'))$('recover').onclick=recover;
    return;
  }
  failed=err;$('sync').textContent='Changes not saved';$('problem').hidden=false;
  $('problem').innerHTML=esc(err.message)+' <button id="retry">Retry</button> <button id="recover">Export working copy</button> <button id="reload">Reload saved copy</button>';
  $('retry').onclick=()=>pending?flush():reloadSaved();
  if(interrupted())sealOffline();
  $('recover').onclick=backup;
  if(session&&pending&&err.status===409&&root.TSAVRecovery64){
    const review=document.createElement('button');
    review.textContent='Resolve fields';
    review.onclick=async()=>{
      const before=pending;
      try{
        await root.TSAVRecovery64.review(ctx,base,before,async(next,db,who)=>{
          if(session!==who||before!==pending||writing)throw Error('Local edits changed. Reopen the comparison.');
          const checked=validate(structuredClone(db));
          const latest=await TSAVTeam.job(call,{action:'poll',id:session.id});
          if(before!==pending||writing||next.tag!==latest.tag||next.ticket!==latest.ticket)throw Error('The saved revision changed. Compare again.');
          const selected=ctx.show?.id;
          modal.close();
          applySaved({...next,projects},selected);
          ctx.db=checked;ctx.show=checked.shows.find(x=>x.id===selected)||checked.shows[0]||null;
          save();
        });
      }catch(error){toast(error.message)}
    };
    $('problem').append(review);
  }
  if(err.status===401&&session?.id.startsWith('server:')){
    const change=document.createElement('button');
    change.id='renew';change.textContent='Replace access key';
    $('problem').append(change);
    change.onclick=()=>{
      const original=session;
      const form=openDialog('Replace access key','<p>'+esc(original.path)+'</p><p>Use your new planner or administrator key for this same server. Your unsaved edits will be retried under the new account.</p>'+
        '<label>Replacement key<input type="password" required autocomplete="off" spellcheck="false" name="key"></label>',
        'Sign in and retry',async values=>{
          const current=()=>modal.open&&form.isConnected&&session===original&&!writing&&!connecting;
          if(!await TSAVServer.renew(original,values.key,current))return;
          form.elements.key.value='';modal.close();
          $('sync').title=original.path;
          render();
          if(pending)await flush();else await reloadSaved();
        });
      modal.addEventListener('close',()=>{form.elements.key.value=''},{once:true});
    };
  }
  $('reload').onclick=()=>confirmAction('Reload saved copy?','Any unsaved edits in this window will be discarded. Export a working copy first to keep them.',reloadSaved,'Reload');
}
async function reloadSaved(){
  if(connecting||writing)return;
  connecting=true;
  try{
    const latest=session?{...await TSAVTeam.job(call,{action:'load',id:session.id}),projects}:await call('desk/load');
    applySaved(latest,ctx.show?.id);pending=null;await clearOffline();
  }catch(e){problem(e)}finally{connecting=false}
}
async function connect(action){
  if(writing||pending||failed||connecting||TSAVTeam.busy)throw Error('Finish saving before switching workspaces.');
  connecting=true;
  try{
    const old=session;
    const target=action==='leave'?null:await TSAVTeam.job(call,{action});
    if(target&&!target.id)return;
    const data=target?(action==='new'?{...await TSAVTeam.job(call,{action:'create',id:target.id,db:validate(ctx.db)}),db:ctx.db,projects}:
      {...await TSAVTeam.job(call,{action:'load',id:target.id}),projects}):await call('desk/load');
    if(target)validate(data.db);
    const draft=target?.id.startsWith('server:')?await TSAVServer.recover(target.id,call):null;
    if(draft){validate(draft.db);validate(draft.base)}
    session=target;ctx.ui={};TSAVTeam.reset();applySaved(data);
    if(draft){
      ctx.db=draft.db;TSAVImpact.prime(ctx.db);
      ctx.show=ctx.db.shows.find(s=>s.id===ctx.show?.id)||showList()[0]||null;
      tag=draft.tag;ticket=draft.ticket;base=draft.base;
      pending=JSON.parse(JSON.stringify(ctx.db));render();
      if(Number(data.tag)<Number(tag)||(tag===data.tag&&ticket!==data.ticket)){
        problem(Object.assign(Error('The server was restored. Export this offline copy before reloading.'),{status:412}));
      }else{
        toast('Reconnecting your saved offline draft.');
        await flush();
      }
    }
    $('team').textContent=session?'Team connected':'Team sync';
    $('sync').title=session?.path||'Local workspace';
    if(old)TSAVTeam.job(call,{action:'close',id:old.id}).catch(()=>{});
  }finally{connecting=false}
}
async function commit(){
  if(failed||pending||writing)throw Error('Finish saving before sending.');
  save();await writing;
  if(failed||pending)throw Error('Delivery paused. Resolve the unsaved changes first.');
}
// Serialize writes, retaining the latest full copy even on a failed revision check.
function guardEditors(locked){
  for(const el of document.querySelectorAll('#desk,.ops-bar button,.tm-groups,.ops-pages'))el.inert=locked;
}
// A three-way merge can replace the booking object. Do not let a form
// capture the pre-merge object and then silently submit to a detached copy.
document.addEventListener('click',e=>{
  if((session&&writing||connecting)&&e.target.closest?.('#desk,.ops-bar button,.tm-groups,.ops-pages')){
    e.stopImmediatePropagation();e.preventDefault();toast('Finishing shared changes. Try again when saved.');
  }
},true);
async function flush(){
  if(writing)return writing;
  failed=null;$('problem').hidden=true;
  if(session)guardEditors(true);
  writing=(async()=>{
    try{
      while(pending){
        const snapshot=pending;
        $('sync').textContent='Saving…';
        const result=session?await TSAVTeam.write(call,session.id,tag,snapshot,base,validate,ticket):await call('desk/save',{tag,db:validate(snapshot)});
        if(session){
          TSAVServer.accepted(session.id,result.tag);
          if(result.db!==snapshot){
            const merged=pending===snapshot?result.db:validate(TSAVTeam.merge(snapshot,pending,result.db));
            if(pending!==snapshot)pending=merged;
            const selected=ctx.show?.id;
            ctx.db=JSON.parse(JSON.stringify(merged));TSAVImpact.prime(ctx.db);ctx.show=ctx.db.shows.find(s=>s.id===selected)||ctx.db.shows[0]||null;
            render();toast('Merged edits from another operator.');
          }
          base=result.db;
        }
        tag=result.tag;ticket=result.ticket;scheduleStamp=result.scheduleStamp;if(pending===snapshot)pending=null;
      }
      await clearOffline();
      $('sync').textContent=session?'Shared / saved':'Saved locally';
    }catch(e){problem(e)}
  })();
  try{await writing}finally{writing=null;guardEditors(false)}
}
function save(message){
  TSAVImpact.track(ctx.db);
  if(!session?.id.startsWith('server:'))ctx.db.selected=ctx.show?.id||'';
  pending=JSON.parse(JSON.stringify(ctx.db));
  render();
  if(message)toast(message);
  if(!failed)flush();else if(interrupted())sealOffline();
}
function select(id){
  ctx.show=ctx.db.shows.find(s=>s.id===id)||null;
  render();
}
$('operations69').onclick=()=>go('calendar');
function go(key){
  if(!tag||session&&writing||connecting||document.querySelector('dialog[open]'))return;
  const before=section;
  section=Object.hasOwn(pages,key)?key:'calendar';
  if(['crew69','join69'].some(k=>k===section||k===before))void call('desk/title',{section}).catch(()=>{});
  render();
  window.scrollTo(0,0);
}
function showList(){
  return [...ctx.db.shows].sort((a,b)=>(a.start||'~').localeCompare(b.start||'~')||a.name.localeCompare(b.name));
}
function title(s){
  return s.name+' · '+(s.start?s.start.slice(0,10):'Dates pending');
}
function warnings(){
  const stale=[],partial=[],missing=[];
  for(const s of ctx.db.shows){
    if(!s.project)continue;
    const file=projects.find(p=>p.name===s.project);
    if(!file)missing.push(s.name);
    else if(file.stamp!==s.stamp)stale.push(s.name);
    if(s.legacy)partial.push(s.name);
  }
  const notes=[];
  if(missing.length)notes.push('Missing linked files for '+missing.join(', ')+'. Last recorded quantities still apply.');
  if(stale.length)notes.push('Saved design changed for '+stale.join(', ')+'. Choose each show and Refresh gear to recheck quantities.');
  if(partial.length)notes.push('Partial inventory for '+partial.join(', ')+'. Older saves omit assemblies and cable lengths. Open and save each room again, then Refresh gear.');
  const reduced=ctx.db.shows.filter(s=>s.items.some(i=>i.manual&&i.qty<i.sourceQty));
  if(reduced.length)notes.push('Manual pull below the saved design for '+reduced.map(s=>s.name).join(', ')+'. Check the reduced quantities before loading.');
  const unplanned=ctx.db.shows.filter(s=>!s.start&&s.items.some(i=>i.qty));
  if(unplanned.length)notes.push('No gear hold until dates are set for '+unplanned.map(s=>s.name).join(', ')+'.');
  const impact=ctx.show?TSAVImpact.review(ctx.db,ctx.show):null;
  $('impact').textContent='Change impact'+(impact?.roots.length?' ('+impact.roots.length+')':'');
  $('impact').classList.toggle('ops-attention',!!impact?.roots.length);
  if(impact?.roots.length)notes.push('Review '+impact.roots.length+' changed areas in Show & crew / Change impact.');
  $('warnings').textContent=notes.join(' ');$('warnings').hidden=!notes.length;
}
let heartbeatSession,stopBeat;
function render(){
  const {db,show}=ctx;
  if(heartbeatSession!==session?.id){
    stopBeat?.();heartbeatSession=session?.id;
    if(heartbeatSession)stopBeat=root.TSAVServer?.station?.(heartbeatSession,'Operations',()=>({revision:Number(tag),pending:pending?1:0,scope:'Workspace',sync:failed?'Error':pending||writing?'Pending':$('sync').textContent.slice(0,96)}),()=>call('station'));
  }
  root.TSAVServer?.setChannels?.(session?.id,show);
  document.body.classList.toggle('crew-focus',section==='crew69'||section==='join69');
  document.body.classList.toggle('crew-guest',section==='join69'||section==='crew69'&&!!root.TSAVRehearsal69?.visitor());
  document.querySelector('.ops-brand strong').textContent=section==='crew69'?'Crew':section==='join69'?'Join crew server':'Show operations';
  $('desk').hidden=false;
  for(const group of departments){
    const tabs=group.dataset.tabs.split(' '),active=tabs.includes(section);
    group.setAttribute('aria-pressed',String(active));
    for(const key of tabs)$(key==='team'?'openTeam':key).hidden=!active;
  }
  $('openTeam').setAttribute('aria-current',section==='team'?'page':'false');
  for(const key of Object.keys(pages))$(key).setAttribute('aria-current',key===section?'page':'false');
  $('show').innerHTML=showList().map(s=>'<option value="'+esc(s.id)+'">'+esc(title(s))+'</option>').join('')||'<option>No bookings yet</option>';
  if(show)$('show').value=show.id;
  $('show').disabled=!show;$('edit').hidden=!show;$('refresh').hidden=!show?.project;
  const gear=ctx.gearConflicts=TSAVBooking.conflicts(db);
  const shortage=gear.filter(c=>c.shortage!==null).length,unknown=gear.length-shortage;
  const crew=TSAVCalendar.conflicts(db).length;
  const details=[show?.venue,show?.project].filter(Boolean).join('  /  ')||(!show?'Create a show or link a saved design to start planning.':'Independent booking');
  $('summary').innerHTML='<span>'+esc(details)+'</span><div class="row"><span>All shows</span>'+
    '<button id="stockCount" class="'+(gear.length?'ops-attention':'')+'">'+shortage+' gear shortage'+(shortage===1?'':'s')+(unknown?' · '+unknown+' unverified':'')+'</button>'+
    '<button id="overlapCount" class="'+(crew?'ops-attention':'')+'">'+crew+' crew / vehicle overlaps</button>'+
    (show&&section==='calendar'?'<button id="ics" title="All entries for the selected show, with timed entries converted to UTC">Export ICS</button>':'')+'</div>';
  $('stockCount').onclick=()=>{go('inventory');work.querySelector('[data-bk="issues"]')?.click()};
  $('overlapCount').onclick=()=>{
    go('calendar');ctx.ui.calendar.all=true;render();
    const panel=work.querySelector('details.cal-alert');if(panel)panel.open=true;
  };
  if($('ics'))$('ics').onclick=()=>exportICS().catch(e=>toast(e.message));
  warnings();
  root.TSAVLive?.close(work);
  work.replaceChildren();
  work.onclick=null;work.onchange=null;work.oninput=null;work.onsubmit=null;work.onkeydown=null;
  pages[section].render(ctx,work,section);
  root.TSAVWorkspace65?.mount(ctx,'desk',section);
}
function exportICS(){
  const s=ctx.show;
  if(!s?.events.length){toast('Add schedule entries to this show before exporting.');return}
  return download('Event-schedule.ics',new Blob([ics(s,new Date(),ctx.db)],{type:'text/calendar'}));
}
function openDialog(title,body,action,submit,extra=''){
  modal.innerHTML='<form><h2>'+esc(title)+'</h2>'+body+'<output role="alert"></output><footer>'+extra+
    '<button type="button" id="cancel">'+(action?'Cancel':'Done')+'</button>'+
    (action?'<button class="primary" type="submit">'+esc(action)+'</button>':'')+'</footer></form>';
  const form=modal.querySelector('form');
  $('cancel').onclick=()=>modal.close();
  form.onsubmit=async e=>{
    e.preventDefault();
    if(!submit)return;
    const button=form.querySelector('[type="submit"]');
    if(button.disabled)return;
    button.disabled=true;
    try{await submit(Object.fromEntries(new FormData(form)))}
    catch(error){form.querySelector('output').textContent=error.message}
    finally{button.disabled=false}
  };
  if(!modal.open)modal.showModal();
  modal.scrollTop=0;return form;
}
function confirmAction(title,copy,action,label){
  openDialog(title,'<p>'+esc(copy)+'</p>',label,()=>{modal.close();action()});
}
function blank(){return {id:uid(),name:'',venue:'',start:'',end:'',project:'',items:[],events:[]}}
function gearTable(db,after,before){
  const names=new Map(db.stock.map(p=>[p.key,p.name]));
  const original=TSAVBooking.linesFor(before);
  const target=TSAVBooking.linesFor(after);
  const keys=[...new Set([...target.keys(),...original.keys()])];
  if(!keys.length)return '<p>No product lines found. Add products in Inventory.</p>';
  const line=key=>{
    const old=original.get(key),next=target.get(key);
    return '<tr><td>'+esc(names.get(key))+(next?.manual?' <small>Manual quantity retained</small>':'')+'</td><td>'+
      (old?.qty||0)+'</td><td>'+(next?.sourceQty||0)+'</td><td>'+(next?.qty||0)+'</td><td>'+(next?.ordered||0)+'</td></tr>';
  };
  return '<details><summary>Review '+keys.length+' product lines</summary><div class="scroll" style="max-height:240px">'+
    '<table><thead><tr><th>Product</th><th>Prior pull</th><th>Design</th><th>New pull</th><th>Rented</th></tr></thead><tbody>'+
    keys.map(line).join('')+'</tbody></table></div></details>';
}
function editShow(id,source){
  const current=ctx.db.shows.find(s=>s.id===id);
  const original=current||blank(),s={...original};
  if(source&&!current)s.name=source.data.title;
  const field=(title,name,type='text')=>'<label>'+title+'<input name="'+name+'" type="'+type+'" maxlength="130" value="'+esc(s[name])+'"'+(name==='name'?' autofocus required':'')+'></label>';
  const info=source?'<p>'+esc(source.name)+' · '+source.data.products.filter(p=>p.qty).length+' product lines. Existing warehouse counts and manual edits stay in place.</p>'+
    (source.data.legacy?'<div class="ops-note">Partial list from an older show. Open and save the design again to include complete assemblies and cable lengths.</div>':''):'';
  const preview={...ctx.db,stock:[...ctx.db.stock],shows:ctx.db.shows.filter(x=>x!==current)};
  const candidate={...s};
  if(source)mergeGear(preview,candidate,source.data,source.name);
  preview.shows.push(candidate);
  const changes=source?gearTable(preview,candidate,original)+TSAVImpact.preview(preview,original,candidate):'';
  const calls=source?Object.entries(source.data.leads).filter(([,v])=>valid(v?.call?.replace?.(' ','T'))):[];
  const control=current&&!source?'<button type="button" class="danger ops-left" id="remove">Remove booking</button>':'';
  const form=openDialog(source?(current?'Refresh linked gear':'Link saved show'):current?'Edit show':'New show',info+
    field('Show name','name')+field('Venue','venue')+
    '<div class="ops-two">'+field('Gear checkout / prep','start','datetime-local')+field('Checked back in','end','datetime-local')+'</div>'+
    '<p>Use warehouse time. Reserve through the return, including travel and strike. Leave both dates blank for a tentative show. Changing these dates leaves existing schedule entries in place.</p>'+
    '<div class="ops-preview" aria-live="polite"></div>'+changes+
    (calls.length?'<label class="ops-check"><input type="checkbox" name="calls"> Add '+calls.length+' dated crew calls from this show</label>':'')+
    '<label>Production notes<textarea name="notes" rows="2" maxlength="5000">'+esc(s.notes)+'</textarea></label>',
    source?'Save and link':'Save show',values=>{
      Object.assign(s,{name:values.name.trim(),venue:values.venue.trim(),start:values.start,end:values.end,notes:values.notes.trim()});
      if(!s.name)throw Error('Enter a show name.');
      validate({...ctx.db,shows:[...ctx.db.shows.filter(x=>x!==current),{...candidate,...s,items:candidate.items}],stock:preview.stock});
      if(source&&new Blob([JSON.stringify(preview)]).size>39000000)throw Error('These details would exceed the 40 MB calendar limit. Back up completed bookings first.');
      if(source){
        if(values.syncLinked){
          const choice=TSAVImpact.costs(preview,candidate,uid);
          s.budget=choice.budget;
        }
        mergeGear(ctx.db,s,source.data,source.name);
        if(values.calls)for(const [department,v] of calls){
          const start=v.call.replace(' ','T'),title=department+' crew call';
          if(!s.events.some(e=>e.type==='call'&&e.title===title&&e.start===start))
            s.events.push({id:uid(),type:'call',title,start,end:start,people:v.lead||'',location:s.venue});
        }
      }
      if(!current)ctx.db.shows.push(s);else Object.assign(current,s);
      ctx.show=current||s;
      if(s.start!==form.elements.start.defaultValue)delete ctx.ui.calendar;
      modal.close();save('Show updated. Review the availability checks above.');
    },control);
  const checkDates=()=>{
    candidate.start=form.elements.start.value;candidate.end=form.elements.end.value;
    const result=form.querySelector('.ops-preview');
    if(!candidate.items.length||!valid(candidate.start)||!valid(candidate.end)||candidate.end<=candidate.start){result.innerHTML='';return}
    const issues=TSAVBooking.conflicts(preview).filter(i=>i.ids.includes(candidate.id));
    const shorts=issues.filter(i=>i.shortage!==null);
    const detail=shorts.slice(0,4).map(i=>esc(i.name)+' · short '+i.shortage+' on '+esc(i.start.replace('T',' '))+
      ' – '+esc(i.end.replace('T',' '))).join('<br>');
    result.innerHTML=issues.length?'<div class="ops-note"><strong>'+shorts.length+' shortages · '+(issues.length-shorts.length)+
      ' unverified stock counts</strong> for these dates. Saving keeps the booking open for review.'+(detail?'<br>'+detail:'')+'</div>':
      '<p>Warehouse stock covers these reserved quantities.</p>';
  };
  form.elements.start.onchange=form.elements.end.onchange=checkDates;
  checkDates();
  if($('remove'))$('remove').onclick=()=>{
    if(current.invoices?.length||current.vendorBills?.length){
      form.querySelector('output').textContent='Preserve this booking for its invoices and bills.';return
    }
    if(current.logistics?.claims?.length||current.logistics?.usage?.length){
      form.querySelector('output').textContent='Preserve this booking for claims and consumable history.';return
    }
    if(current.seals?.some(row=>['sealed','out'].includes(row.status))){form.querySelector('output').textContent='Return or break active seals in Sealed cases before removing this show.';return}
    if(!TSAVAssets.canRemove(ctx.db,current)){form.querySelector('output').textContent='Check in outstanding assets and close rentals before removing this show.';return}
    confirmAction('Remove this booking?',
    'Remove '+s.name+', its schedule and reservations from this calendar? The saved room and warehouse stock stay intact.',()=>{
      ctx.db.shows=ctx.db.shows.filter(x=>x.id!==id);
      ctx.show=showList()[0]||null;save('Booking removed.');
    },'Remove booking')};
}

async function list(background=false){
  const original=tag,originalTicket=ticket,connected=session;
  // A server heartbeat needs only a revision. Local room file scans still
  // run on project events, window focus and explicit refreshes.
  let result;
  if(!background||!connected?.id.startsWith('server:')){
    result=await call('desk/list');
    projects=result.projects;warnings();
  }
  // A hidden calendar can outlive edits made in another instance. Never
  // redraw over an editor or discard a pending local change.
  const idle=()=>connected===session&&!connecting&&original===tag&&originalTicket===ticket&&!writing&&!pending&&!failed&&!TSAVTeam.busy&&!document.querySelector('dialog[open]');
  if(connected){
    if(!idle()||checking)return;
    checking=true;
    try{
      const remote=await TSAVTeam.job(call,{action:'poll',id:connected.id});
      if(!idle())return;
      if(remote.tag===tag&&remote.ticket===ticket){$('sync').textContent='Shared / saved';return}
      const editing=()=>work.contains(document.activeElement)&&document.activeElement.matches('input,textarea,select,[contenteditable]');
      if(editing()){$('sync').textContent='Shared / update waiting';return}
      const latest=await TSAVTeam.job(call,{action:'load',id:connected.id,...(ticket?{base,ticket}:{})});
      if(!idle()||editing())return;
      applySaved({...latest,projects},ctx.show?.id);
      toast('Shared changes received.');
    }catch(error){if(idle())$('sync').textContent='Shared / connection interrupted';throw error}
    finally{checking=false}
    return;
  }
  if(!original||!idle()||result.scheduleStamp===scheduleStamp)return;
  const latest=await call('desk/load');
  if(!idle())return;
  if(latest.tag===tag){scheduleStamp=latest.scheduleStamp;return}
  if(!latest.db)throw Error('The schedule file is missing. Check Operations before making changes.');
  applySaved(latest,ctx.show?.id);
  toast('Loaded changes from another window.');
}
async function source(name){
  const response=await call('desk/gear',{name});
  return {name,data:readGear(response,TSAVInventory)};
}
async function link(){
  try{
    await list();
    if(!projects.length)return openDialog('Link saved show','<p>No projects found. Save a room in Event Production Planner first, or use New show to plan independently.</p>');
    const choice=ctx.show&&!ctx.show.project?'<option value="'+esc(ctx.show.id)+'">Link to '+esc(ctx.show.name)+'</option>':'';
    const form=openDialog('Link saved show','<p>Read the equipment list from a saved design. This leaves the original file unchanged.</p>'+
      '<label>Saved project<select name="file">'+projects.map(p=>'<option>'+esc(p.name)+'</option>').join('')+'</select></label>'+
      '<label>Booking<select name="destination"><option value="">Create a new booking</option>'+choice+'</select></label><p id="linked"></p>',
      'Review gear',async values=>{
        const selected=await source(values.file);
        if(modal.open&&form.isConnected)editShow(values.destination,selected);
      });
    form.elements.file.onchange=()=>{
      const used=ctx.db.shows.filter(s=>s.project===form.elements.file.value);
      $('linked').textContent=used.length?'Already used by '+used.map(title).join(', ')+'. To revise an existing booking, select it and choose Refresh gear. A new booking reserves equipment again.':'';
    };
    form.elements.file.onchange();
  }catch(e){toast(e.message)}
}
async function refresh(){
  const s=ctx.show;
  try{
    await list();
    if(!projects.some(p=>p.name===s.project))throw Error('Return the saved file to TSAV Projects before refreshing.');
    const selected=await source(s.project);
    if(ctx.show!==s||modal.open)return;
    if(s.identity&&s.identity!==selected.data.identity)throw Error('This filename now belongs to a different show. Restore the original file to refresh this booking.');
    if(!s.legacy&&selected.data.legacy)throw Error('Open this older room and save it again before refreshing its inventory.');
    editShow(s.id,selected);
  }catch(e){toast(e.message)}
}
async function readBackup(){
  const file=await pick('json');if(!file)return;
  const data=JSON.parse(await file.text());
  if(data.format!=='tsav-operations-1')throw Error('Choose a schedule backup from Files & exports.');
  return validate(data.db);
}
async function recover(){
  const button=$('recover');button.disabled=true;
  try{
    const prior=await call('desk/previous');
    if(!button.isConnected||tag)return;
    let previous;
    try{previous=validate(prior.db)}catch{}
    const describe=db=>db.shows.length+' shows and '+db.stock.length+' products';
    let form=openDialog('Recover schedule','<p>Recovery keeps the damaged file in Operations and leaves the automatic backup in place.</p>'+
      (previous?'<p>The automatic backup contains '+describe(previous)+'.</p>':'<p>No usable automatic backup was found.</p>')+
      '<button id="chooseBackup" type="button">Choose exported backup</button>',
      previous?'Restore previous copy':'',()=>restore(previous));
    async function restore(db){
      try{
        const result=await call('desk/save',{tag:prior.tag,db});
        modal.close();await load();
        if(tag===result.tag)toast('Schedule recovered.');
      }catch(e){form.querySelector('output').textContent=e.message+' Close this dialog and retry loading the schedule.'}
    }
    $('chooseBackup').onclick=async()=>{
      try{
        const db=await readBackup();if(!db||!modal.open||!form.isConnected)return;
        form=openDialog('Recover from exported backup?','<p>Restore '+describe(db)+' and keep the damaged file in Operations?</p>','Restore',()=>restore(db));
      }catch(e){form.querySelector('output').textContent=e.message}
    };
  }catch(e){toast(e.message)}finally{button.disabled=false}
}
function files(){
  openDialog('Files & exports','<p>Schedules and warehouse counts are stored locally for this Windows account in TSAV Projects / Operations. A schedule backup includes all bookings and stock, separately from room files.</p>'+
    '<div class="ops-files"><button id="backupDb" type="button">Export backup</button><button type="button" id="restoreDb">Restore backup</button>'+
    '<button type="button" id="openFolder">Exports folder</button></div>'+
    '<p>Export ICS includes the full selected show. Timed entries adjust to your calendar’s local zone. Export CSV in Calendar follows your filters. Inventory has stock and pull list exports.</p>');
  $('backupDb').onclick=()=>{modal.close();backup()};
  $('openFolder').onclick=()=>{modal.close();call('folder',{}).catch(e=>toast(e.message))};
  if(session){
    $('restoreDb').disabled=true;
    modal.querySelector('p').textContent='Back up the shared team database to this PC. To restore it, open a local workspace and create a new share.';
  }
  $('restoreDb').onclick=async()=>{
    try{
      const fresh=await readBackup();if(!fresh)return;
      confirmAction('Restore schedule backup?','Replace the current warehouse and calendar with '+fresh.shows.length+' shows and '+fresh.stock.length+' products? The existing schedule will be backed up first.',()=>{
        ctx.db=fresh;ctx.ui={};ctx.show=fresh.shows[0]||null;save('Backup restored.');
      },'Restore');
    }catch(e){modal.querySelector('output').textContent=e.message}
  };
}
$('files').onclick=files;$('files').disabled=true;
for(const key of Object.keys(pages))$(key).onclick=()=>go(key);
for(const group of departments)group.onclick=()=>go(group.dataset.tabs.split(' ')[0]);
$('openTeam').onclick=()=>go('team');
setInterval(()=>TSAVTeam.tick(ctx),11000);
setInterval(retryOffline,2000);
root.addEventListener('online',retryOffline);
function schedulePoll(){
  setTimeout(()=>{schedulePoll();if(session&&!checking&&!connecting&&!failed&&!writing&&!pending&&!document.querySelector('dialog[open]'))list(true).catch(()=>{})},
    Math.max(1000,Math.min(8000,root.TSAVChannels?.syncInterval?.(2000)||2000)));
}
schedulePoll();
$('new').onclick=()=>editShow();$('edit').onclick=()=>editShow(ctx.show.id);
$('link').onclick=link;$('refresh').onclick=refresh;
$('show').onchange=e=>select(e.target.value);
root.addEventListener('tsavsection',e=>{if(e.detail==='search65')root.TSAVWorkspace65?.search();else go(e.detail);list().catch(e=>toast(e.message))});
root.addEventListener('tsavprojects',()=>list().catch(e=>toast(e.message)));
root.addEventListener('focus',()=>{if(tag)list().catch(e=>toast(e.message))});
TSAVUnits.enableMath(document,toast);
function applySaved(result,selected){
  let db;
  try{db=validate(result.db??{shows:[],stock:[]})}catch(e){throw Object.assign(e,{status:422})}
  ctx.db=db;TSAVImpact.prime(db);base=session?JSON.parse(JSON.stringify(db)):undefined;projects=result.projects;tag=result.tag;ticket=result.ticket;scheduleStamp=result.scheduleStamp;
  if(session)TSAVServer.accepted(session.id,tag);
  ctx.show=ctx.db.shows.find(s=>s.id===(selected||db.selected))||showList()[0]||null;
  failed=null;$('problem').hidden=true;$('files').disabled=false;$('sync').textContent=session?'Shared / saved':'Saved locally';
  render();
}
async function load(){
  try{
    const result=await call('desk/load');
    applySaved(result);
    if(result.review)await review();
  }catch(error){console.error(error.message,error.stack);problem(error)}
}
// This flag is set only in an unattended Development build using ScheduleQA.
// Exercise the native file bridge, form controls and stale-writer rejection.
async function review(){
  const check=(ok,msg)=>{if(!ok)throw Error(msg)};
  const info=await source('Production check.tsav');
  check(!info.data.legacy&&info.data.products.some(p=>p.key==='seat'&&p.qty===96),'Missing saved project quantities');
  const old=tag;
  editShow(null,info);
  const form=modal.querySelector('form');
  const today=new Date(),day=new Date(Date.UTC(today.getFullYear(),today.getMonth(),15)).toISOString().slice(0,10);
  const rows=TSAVCalendar.template(day);
  form.elements.name.value='Ballroom';form.elements.venue.value='Convention Center';
  form.elements.start.value=rows[0].start;form.elements.end.value=rows.at(-1).end;
  form.requestSubmit();
  await writing;
  check(!failed&&tag!==old,'Booking did not persist');
  go('inventory');
  TSAVBooking.review(ctx,work);
  TSAVAssets.review(ctx,work);
  TSAVFleet.review(ctx,work);
  TSAVRoster.review(ctx,work);
  TSAVWarehouse.review(ctx,work);
  for(const tool of [TSAVSheets,TSAVSeals,TSAVNetwork,TSAVTrace])await tool.review(ctx,work);
  console.log('TSAV_FIELD_PASS revision packets, sealed cases, network and cable tracing');
  for(const tool of [TSAVLogistics,TSAVFieldTools])await tool.review(ctx,work);
  console.log('TSAV_WORKFLOW_PASS hold, supply and field tool checks');
  TSAVBusiness.review(ctx,work);
  await TSAVOffice.review(ctx,work);
  go('impact');check(work.querySelector('.im'),'Change impact did not render.');
  go('server');check(work.querySelector('h2'),'Server setup did not render.');
  console.log('TSAV_PROJECT_REVIEW_PASS');
  await TSAVTeam.review(ctx);
  console.log('TSAV_TEAM_PASS shared edits, mail helper, warehouse and show finances');
  const versions=(await call('desk/history',{action:'list',name:info.name})).versions;
  check(versions.length>1&&versions[1].id.endsWith('.rev'),'Missing project revision');
  const archived={name:info.name,id:versions[1].id};
  const priorRoom=await call('desk/history',{...archived,action:'read'});
  const copy=await call('desk/history',{...archived,action:'restore'});
  const cloned=await call('desk/history',{action:'read',name:copy.file,id:'current'});
  check(copy.file!==info.name&&priorRoom.objects.length&&!TSAVOperations.differences(priorRoom,cloned).length,'Revision recovery mismatch');
  check(info.data.production.checks.lights>0,'Missing patch readiness');
  for(const page of ['ready','budget','mobile']){go(page);check(work.querySelector('h2'),'Missing '+page)}
  const phone=TSAVOperations.mobileData(ctx.db,ctx.show);
  check((await call('export',{name:'Field-guide.html',offline:true,text:JSON.stringify(phone)})).file,'Offline field export failed');
  console.log('TSAV_OPERATIONS_PASS assets, rentals, fleet, crew, budget, readiness, field guide and restored room');
  go('calendar');
  TSAVCalendar.review(ctx,work);
  const s=ctx.show;
  for(const p of ctx.db.stock)p.owned=10000;
  s.events=rows.map(r=>({...r,id:uid()}));
  s.events.find(r=>r.type==='truck').vehicle='Truck 02';
  s.production.tasks.push({id:'qa-task',name:'Patch confidence video',department:'Video',who:'QA',due:'Prep',requires:[],done:false});
  s.production.cables.push({id:'QA-001',from:'Switcher',to:'Confidence',media:'SDI',department:'Video',fingerprint:'qa-line'});
  TSAVAssets.register(ctx.db,{key:'seat',barcode:'QA-CHAIR-1',serial:'QA-SEAT-1',home:'Shop'},{id:'qa-unit'});
  Object.assign(ctx.ui.calendar,{day,view:'month',all:true});
  save();
  await writing;
  const persisted=await call('desk/load');
  check(!failed&&persisted.db.shows[0].events.length===rows.length&&persisted.tag===tag,'Reload failed');
  // Compare the exported packet with the records on disk, independently of
  // the field reader. The native exporter numbers repeated filenames.
  const booking=persisted.db.shows.find(x=>x.id===s.id);
  const ids=items=>items.map(x=>x.id);
  const keys=new Set(booking.items.filter(x=>x.qty).map(x=>x.key));
  const index={id:booking.id,events:ids(booking.events),trips:ids(booking.events.filter(e=>e.type==='truck')),
    cables:ids([...booking.production.cables,...(booking.fleet?.lines||[])]),tasks:ids(booking.production.tasks),
    units:ids(persisted.db.assets.filter(a=>!a.sealId&&keys.has(a.key)&&a.condition==='ready'&&!a.showId))};
  const populated=TSAVOperations.mobileData(persisted.db,booking);
  for(const k of ['events','trips','cables','tasks','units']){
    check(index[k].length&&JSON.stringify([...index[k]].sort())===JSON.stringify(ids(populated[k]).sort()),'Missing field data for '+k);
  }
  check((await call('export',{name:'Field-index.json',text:JSON.stringify(index)})).file,'Field index export failed');
  check((await call('export',{name:'Field-guide.html',offline:true,text:JSON.stringify(populated)})).file,'Populated field export failed');
  const previous=await call('desk/previous');
  check(previous.tag.startsWith('recover-')&&validate(previous.db).shows[0].name==='Ballroom','Automatic backup missing');
  const recovered=await call('desk/save',{tag:previous.tag,db:previous.db});
  check((await call('desk/load')).db.shows[0].events.length===previous.db.shows[0].events.length,'Recovery failed');
  let rejected=false;
  try{await call('desk/save',{tag:previous.tag,db:previous.db})}catch(e){rejected=e.status===409}
  check(rejected,'Stale recovery must not overwrite a newer copy');
  tag=recovered.tag;save();await writing;
  check(!failed&&(await call('desk/load')).db.shows[0].events.length===rows.length,'Failed to resume saving');
  let stale=false;
  try{await call('desk/save',{tag:old,db:ctx.db})}catch(e){stale=e.message.includes('newer copy')}
  check(stale,'Expected stale write rejection');
  check(document.body.scrollWidth<=innerWidth+2,'Calendar viewport overflow');
  check(await exportICS(),'Calendar export failed');
  $('toast').hidden=true;
  console.log('TSAV_SCHEDULE_PASS linked, saved, conflicts, calendar, stock, recovery, stale edits and ICS');
}
load();
})(globalThis);

