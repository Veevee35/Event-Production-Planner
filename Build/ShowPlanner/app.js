'use strict';
(()=>{
const $=id=>document.getElementById(id), page=$('page'), nav=$('sections');
const [token,windowKey='']=location.hash.slice(1).split('!');
const esc=v=>String(v??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const uid=()=>crypto.randomUUID();
const maxPlanBytes=40000000;
async function pick(ext){
 if(ctx.embedded){
  const {text,issue}=await call('pick',{name:ext,tab:windowKey});
  if(issue)throw Error(issue);
  return text==null?null:new Blob([text]);
 }
 return new Promise(resolve=>{
  const i=document.createElement('input');i.type='file';i.accept='.'+ext;
  i.onchange=()=>resolve(i.files[0]);i.oncancel=()=>resolve(null);i.click();
 });
}
async function download(name,blob){
 if(ctx.embedded){
  try{
   const result=await call('export',{name,text:await blob.text()});
   toast('Saved '+result.file+' in Exports');
   return result.file;
  }catch(e){toast('Export failed. Check disk space, file size and folder permissions.');return}
 }
 const url=URL.createObjectURL(blob),a=document.createElement('a'); a.href=url;a.download=name;a.click();setTimeout(()=>URL.revokeObjectURL(url),30000);
}
function csv(filename,rows){
 const cell=v=>{let s=String(v??'');if(typeof v==='string' && /^[\s\x00-\x1f]*[=+@-]/.test(s))s="'"+s;return '"'+s.replaceAll('"','""')+'"'};
 download(filename,new Blob(['\ufeff',rows.map(row=>row.map(cell).join(',')).join('\r\n')],{type:'text/csv;charset=utf-8'}));
}
let timer;
function toast(msg){$('toast').textContent=msg;$('toast').hidden=false;clearTimeout(timer);timer=setTimeout(()=>$('toast').hidden=true,3600)}
window.TSAVUnits?.enableMath(document,(message,field)=>{
 const dialog=field.closest('dialog');
 if(!dialog)return toast(message);
 dialog.querySelector('[data-calculation-error]')?.remove();
 const error=document.createElement('output');
 error.setAttribute('data-calculation-error','');
 error.setAttribute('role','alert');
 error.textContent=message;
 dialog.append(error);
 setTimeout(()=>error.remove(),3600);
});
const tabs={overview:'Show overview',inventory:'Inventory',cable:'Cable paths',coverage:'PA coverage',pa:'PA loads',rigging:'Truss & motors',power:'Power',truck:'Truck pack',crew:'Crew packets',floor:'Floor plan',engineering:'Engineering',impact:'Change impact',analysis:'Design checks'};
const detached=new Set();
const here=key=>windowKey?windowKey===key:!detached.has(key);
let stateBase={},renderBase={};
const snapshot=state=>Object.fromEntries(Object.keys(state).map(k=>[k,JSON.stringify(state[k])]));
let cableBase,readingWires=false,wireQueued=false;
let session,revision,active='overview',cleanup,pending=false,sending=false,halt=false,loaded=false,scheduled,dirty;
const ctx={studio65:options=>call("studio65",{...options,session}),state:{},scene:{devices:[]},toast,uid,esc,csv,go,save,download,pick,
  field:async page=>{
    try{const result=await call('field',{session,page});toast(result.message)}
    catch{toast('Open Show Operations from the main window to review the saved booking.')}
  },
  planWall:options=>call("wall",{...options,session}),
  venueTrace:options=>call("sightlines",{...options,session}),
  applyCoverage,
  readStation:()=>call("station"),
  studioCall:(path,options)=>call(path,{...options,session}),
  setLock:locked=>{
    ctx.locked=locked;document.body.classList.toggle('sd-locked',locked);page.inert=locked;
    status();
  },
  setStudioCable:async value=>{
    const before=ctx.state.cable;
    try{
      if(value)ctx.state.cable=value;else delete ctx.state.cable;
      TSAVCable.paths(ctx);
    }catch(err){ctx.state.cable=before;throw err}
    save();await flush();
    if(halt||pending)throw Error('Cable changes have not synced. Save a backup before reloading.');
    go(active);
  },
  variant:async options=>{
    await flush();
    if(halt||sending||pending||checking||readingWires||applying)throw Error('Wait for room sync and retry.');
    const result=await call('variant',{...options,session,revision});
    if(!result.ok)throw Error(result.error||'Refresh room first.');
    if(options.op==='apply'||options.op==='studioApply')await refresh(true);
    return result;
  },
  baseItems:()=>TSAVInventory.collect(ctx,false),
  items:()=>TSAVInventory.collect(ctx,true)};
const banner=(msg='')=>{$('notice').hidden=!msg;$('notice').textContent=msg};
function status(msg){if(ctx.locked){$('sync').textContent='Show locked';return}$('sync').textContent=msg||((sending||pending)?'Syncing changes…':dirty?'Synced • Save in Event Production Planner':'Synced with saved event')}
async function call(path,payload){
 const opts={headers:{'X-TSAV':token}};
 if(payload){opts.method='POST';opts.headers['Content-Type']='application/json';opts.body=JSON.stringify(payload)}
 const res=await fetch('/api/'+path,opts);
 if(!res.ok)throw Object.assign(Error(res.status===423?'Show locked. Rejoin the same booking and ask an administrator to unlock it.':res.status===409?'The open project or its plan changed. Export this tab as a backup, then reload to read the active project.':'Cannot connect to Event Production Planner. Keep the app open and launch Show planner from the event.'),{status:res.status});
 return res.json();
}
// An array change is a native, undoable event edit. Keep it separate
// from the planner's autosaved ear height, zones and beam assumptions.
let applying=false;
async function applyCoverage(change){
 if(applying||halt)throw Error('Wait for the planner to sync and try again.');
 applying=true;
 try{
  for(let n=0;n<60&&(sending||pending||readingWires||checking)&&!halt;n++){
   if(pending)await flush();
   await new Promise(resolve=>setTimeout(resolve,50));
  }
  if(halt||sending||pending||readingWires||checking)throw Error('Wait for the planner to sync and try again.');
  const result=await call('coverage',{...change,session,revision});
  if(!result.ok)throw Error(result.error||'Could not update this stack. Refresh the room and check its lock.');
  delete ctx.coverageDraft;
  await refresh(true);
  if(!halt)toast('Applied to the room. Undo in Event Production Planner to restore the previous angles.');
 }finally{applying=false}
}
function stop(e){halt=true;status('Changes not synced');banner(e.message||'Connection lost. Export a plan backup.')}
function save(){if(ctx.locked){toast('Show locked.');return}pending=true;if(!halt)status();clearTimeout(scheduled);scheduled=setTimeout(flush,140)}
// A concurrent edit in another window can advance the revision while a field
// is focused. Rebase only independent departments. Never guess between two
// changes to the same data or copy edits into a newly opened event.
async function rebase(error){
 const next=await call('load');
 if(next.session!==session || next.revision<=revision)throw error;
 const fresh=next.plan.state||{},incoming=snapshot(fresh),local=snapshot(ctx.state);
 const accept=[];
 for(const k of new Set([...Object.keys(stateBase),...Object.keys(incoming)])){
  if(stateBase[k]===incoming[k]||local[k]===incoming[k])continue;
  if(stateBase[k]!==local[k]&&local[k]!==renderBase[k])throw error;
  accept.push(k);
 }
 for(const k of accept){
  if(Object.hasOwn(fresh,k))Object.defineProperty(ctx.state,k,{value:fresh[k],writable:true,enumerable:true,configurable:true});
  else delete ctx.state[k];
 }
 ctx.scene=next.scene;revision=next.revision;stateBase=incoming;cableBase=incoming.cable;renderBase={};
}
async function flush(attempt=0){
 if(halt||sending||!pending||!loaded)return;
 sending=true;pending=false;status();
 try{
  const sent=snapshot(ctx.state),cableSent=sent.cable;
  const body={session,revision,cableEdited:cableSent!==cableBase,plan:{state:ctx.state,paths:TSAVCable.paths(ctx)}};
  if(new Blob([JSON.stringify(body)]).size>maxPlanBytes)throw Error('Plan exceeds 40 MB. Export a backup and remove older crew revisions or unused inventory.');
  const reply=await call('save',body);revision=reply.revision;dirty=reply.dirty;
  stateBase=sent;cableBase=cableSent;renderBase={};
  if(reply.cable){
   if(JSON.stringify(ctx.state.cable)!==cableSent)throw Error('Both windows changed the cable plan. Export a copy and refresh.');
   ctx.state.cable=reply.cable;stateBase.cable=cableBase=JSON.stringify(reply.cable);go(active);
  }
 }catch(e){
  pending=true;
  if(e.status===409&&ctx.embedded&&attempt<3){
   try{await rebase(e);attempt++}catch(conflict){stop(conflict)}
  }else stop(e);
 }
 finally{sending=false;if(!halt){status();if(pending)await flush(attempt)}}
}
window.addEventListener('beforeunload',e=>{if(pending||sending){e.preventDefault();e.returnValue=''}})
document.addEventListener('visibilitychange',()=>{if(document.hidden)flush();else if(loaded&&!halt)refresh(false)});
// A native click commits immediately. Read the matching revision and keep the
// active planner department, including the selected leg on the top-down map.
function editingWireForm(){
 return document.querySelector('dialog[open]') || (document.hasFocus() && document.activeElement?.matches('input,textarea,select'));
}
function retryWires(){
 clearTimeout(readWires.wait);readWires.wait=setTimeout(readWires,250);
}
async function readWires(){
 if(!loaded||halt)return;
 if(readingWires){wireQueued=true;return}
 if(pending||sending){flush();retryWires();return}
 if(editingWireForm()){retryWires();return}
 readingWires=true;
 try{
  const next=await call('load');
  if(pending||sending){wireQueued=true;return}
  if(next.session!==session){location.reload();return}
  if(next.revision>revision){
   if(editingWireForm()){retryWires();return}
   ctx.scene=next.scene;ctx.state=next.plan.state||{};stateBase=snapshot(ctx.state);renderBase={};
   revision=next.revision;dirty=next.dirty;cableBase=JSON.stringify(ctx.state.cable);
   status();banner();go(active);
  }
 }catch(e){stop(e)}finally{readingWires=false;if(wireQueued){wireQueued=false;readWires()}}
}
window.addEventListener('tsavwire',e=>{
 if(e.detail&&e.detail<=revision)return;
 readWires();
});
// A display change never edits the plan. Let a dialog finish saving with
// its original conversion factors, then repaint it in the new system.
let checking=false,unitQueued=false,unitsTimer;
function queueUnits(){
 unitQueued=true;
 clearTimeout(unitsTimer);
 unitsTimer=setTimeout(applyUnits,35);
}
async function applyUnits(){
 if(!unitQueued||!loaded||halt)return;
 const dialog=document.querySelector('dialog[open]');
 if(dialog){
  banner('Units changed in Event Production Planner. Finish this form in its displayed units to update the planner.');
  // A tool may replace the dialog when committing an edit. A removed
  // element is not guaranteed to dispatch a close event.
  unitsTimer=setTimeout(applyUnits,160);
  return;
 }
 const field=document.activeElement;
 if(field?.matches('input,textarea,select'))field.blur();
 if(sending||pending||checking||readingWires){
  if(pending)flush();
  unitsTimer=setTimeout(applyUnits,150);return;
 }
 unitQueued=false;
 await refresh(false);
}
window.addEventListener('tsavunits',queueUnits);
async function refresh(explicit){
 if(!loaded||checking||sending||pending||halt)return;
 checking=true;
 try{
 const fresh=await call('scene');
 if(fresh.session===session&&fresh.showLocked!=null)ctx.setLock(fresh.showLocked);
 if(sending||pending)return;
 if(fresh.session===session&&fresh.revision<revision)return;
 if(fresh.session===session&&fresh.revision>revision){await readWires();return}
 if(fresh.session!==session||fresh.revision!==revision){
  if(!pending&&!sending){location.reload();return}
  throw Error('The active event changed. Back up any edits and choose Refresh room.');
 }
 dirty=fresh.dirty;status();
 if(JSON.stringify(ctx.scene)!==JSON.stringify(fresh.scene)){
  const switching=fresh.scene.imperial!==ctx.scene.imperial;
  if(switching&&document.querySelector('dialog[open]')){queueUnits();return}
  if(!explicit && !switching && (document.activeElement?.matches('input,select,textarea')||document.querySelector('dialog[open]'))){
    banner('Room changes are waiting. Finish editing and click Refresh room.');return;
  }
  ctx.scene=fresh.scene;banner();go(active);
  if(!switching && ctx.state.cable)save();
  toast(switching?(ctx.scene.imperial?'Feet, inches and pounds':'Metric units'):'Updated from Event Production Planner. Check affected routes and quantities.');
 }else if(explicit){go(active);toast('Room is up to date')}
 }catch(e){stop(e)}finally{checking=false}
}
$('refresh').onclick=()=>{if(halt){if(!pending||confirm('Unsynced changes will be lost. Export first if needed. Reload?')){pending=false;location.reload()}return;}refresh(true)};
$('backup').onclick=()=>{if(loaded)download('Show-plan.json',new Blob([JSON.stringify({format:'tsav-plan-1',name:ctx.scene.name,state:ctx.state})],{type:'application/json'}))};
let windowBusy=false;
async function manage(action,tab,point){
 if(windowBusy||!ctx.embedded||!Object.hasOwn(tabs,tab))return;
 if((action==='detach'||action==='tab')&&detached.size>=Object.keys(tabs).length-1){toast('Keep one tab in Show planner.');return}
 if(document.querySelector('dialog[open]')){toast('Finish the open form first.');return}
 windowBusy=true;
 try{
  document.activeElement?.blur();
  await flush();
  for(let i=0;i<100&&(sending||applying||(!halt&&pending));i++)await new Promise(resolve=>setTimeout(resolve,40));
  if(halt||pending||sending||applying){toast('Wait for sync or resolve unsaved changes before moving a tab.');return}
  await call('window',{action,tab,session,...point});
 }catch(e){toast(e.message)}
 finally{windowBusy=false}
}
function tabBar(){
 const move=ctx.embedded&&!windowKey?'data-movable title="Drag to a window tab bar or release outside it to open a new window"':'';
 const controls=ctx.workbench&&!windowKey&&detached.size<Object.keys(tabs).length-1?
  '<button data-host-tab title="Open '+tabs[active]+' on the top tab bar">Open as tab</button><button data-popout title="Open '+tabs[active]+' in a separate window">New window</button>':'';
 const labels=ctx.workbench&&windowKey?'<span class="muted" data-host-hint>Drag the tab above to move this department.</span>':
  Object.keys(tabs).filter(here).map(k=>'<button data-tab="'+k+'" '+move+' '+(active===k?'aria-current="page"':'')+'>'+tabs[k]+'</button>').join('');
 nav.innerHTML=labels+(windowKey?'<button data-dock>Return to planner</button>':controls);
 nav.querySelector('[aria-current]')?.scrollIntoView({block:'nearest',inline:'nearest'});
}
let drag,skipClick=false;
function clearDrag(){
 if(!drag)return;
 const {button,id,ghost}=drag;
 drag=null;
 button.removeAttribute('data-dragging');
 ghost?.remove();
 if(button.hasPointerCapture(id))button.releasePointerCapture(id);
}
function outside(e){
 const r=nav.getBoundingClientRect();
 return e.clientY<r.top-8||e.clientY>r.bottom+8||e.clientX<r.left-8||e.clientX>r.right+8;
}
nav.onpointerdown=e=>{
 skipClick=false;
 const button=e.target.closest('[data-movable]');
 if(!button||e.button!==0||drag)return;
 button.setPointerCapture(e.pointerId);
 drag={button,id:e.pointerId,x:e.clientX,y:e.clientY,key:button.dataset.tab};
};
nav.onpointermove=e=>{
 if(!drag||drag.id!==e.pointerId)return;
 if(!drag.ghost){
  if(Math.hypot(e.clientX-drag.x,e.clientY-drag.y)<7)return;
  drag.button.setAttribute('data-dragging','');
  drag.ghost=document.createElement('div');drag.ghost.id='tab-drag';
  document.body.append(drag.ghost);
 }
 const el=drag.ghost,ready=outside(e);
 el.textContent=tabs[drag.key]+(ready?' / Release on a tab bar or open a new window':'');
 el.classList.toggle('ready',ready);
 el.style.left=(e.clientX+12)+'px';el.style.top=(e.clientY+14)+'px';
};
nav.onpointerup=e=>{
 if(!drag||drag.id!==e.pointerId)return;
 const {ghost,key}=drag;
 clearDrag();
 if(ghost){
  skipClick=true;
  if(outside(e)){
   // Record the pointer before waiting for autosave. Relative coordinates work
   // with CEF's off-screen rendering and different display scaling factors.
   const point=window.innerWidth&&window.innerHeight?{dropX:e.clientX/window.innerWidth,dropY:e.clientY/window.innerHeight}:undefined;
   manage('detach',key,point);
  }
 }
};
nav.onpointercancel=nav.onlostpointercapture=clearDrag;
window.addEventListener('keydown',e=>{if(e.key==='Escape'&&drag){skipClick=true;clearDrag()}});
window.addEventListener('blur',clearDrag);
window.addEventListener('tsavdock',()=>windowKey?manage('dock',windowKey):manage('close',active));
window.addEventListener('tsavtabout',e=>{
 detached.add(e.detail);
 if(!here(active))go(Object.keys(tabs).find(here));else tabBar();
});
window.addEventListener('tsavtabin',async e=>{
 detached.delete(e.detail);tabBar();
 if(halt||editingWireForm())return;
 await refresh(false);go(e.detail);
});
function go(key){
 if(!loaded)return;
 if(!here(key)){manage('focus',key);return}
 clearDrag();
 if(cleanup)cleanup();cleanup=null;active=key;
 $('title').textContent=ctx.scene.name||'Untitled';
 document.title=$('title').textContent+' · '+tabs[key];
 $('units').textContent=ctx.scene.imperial?'ft / in / lb':'m / cm / kg';
 tabBar();
 page.replaceChildren();
 // A fresh container keeps event listeners on the previous department isolated.
 const el=document.createElement('section');page.append(el);
 window.TSAVWorkspace65?.mount(ctx,'planner',active,tabs);
 const module={inventory:window.TSAVInventory,coverage:window.TSAVCoverage,pa:window.TSAVPA,rigging:window.TSAVRigging,cable:window.TSAVCable,power:window.TSAVPower,truck:window.TSAVTruck,crew:window.TSAVCrew,floor:window.TSAVFloor,engineering:window.TSAVEngineering,impact:window.TSAVImpact.planner,analysis:window.TSAVAnalysis}[key];
 const before=snapshot(ctx.state);
 if(key==='overview')overview(el);
 else {const fn=module.render(el,ctx);if(typeof fn==='function')cleanup=fn}
 // Rendering some departments lazily supplies default fields. These are
 // not operator edits and must not win over a concurrent edit.
 const after=snapshot(ctx.state),defaults=Object.create(null);
 for(const k of Object.keys(after))if(after[k]!==stateBase[k]&&(before[k]===stateBase[k]||before[k]===renderBase[k]))defaults[k]=after[k];
 renderBase=defaults;
}
nav.onclick=e=>{
 if(skipClick&&e.detail){skipClick=false;return}
 if(e.target.closest('[data-dock]'))return manage('dock',windowKey);
 if(e.target.closest('[data-host-tab]'))return manage('tab',active);
 if(e.target.closest('[data-popout]'))return manage('detach',active);
 const k=e.target.closest('[data-tab]')?.dataset.tab;if(k){go(k);window.scrollTo(0,0)}
};
// A portable backup is external input. Do not let the normal rendering
// fallbacks silently replace broken lists with empty ones on the next save.
// Check present sections only, retaining older plans and unrelated additions.
function checkBackup(state){
 const fail=key=>{throw Error('Invalid '+key+' in this plan.')};
 const object=(v,key)=>{if(!v||typeof v!=='object'||Array.isArray(v))fail(key);return v};
 const array=(v,key)=>{if(!Array.isArray(v))fail(key);return v};
 const records=(v,key,id)=>{
   const seen=new Set();
   for(const entry of array(v,key)){
     object(entry,key);
     if(!id)continue;
     const value=entry[id];
     if(typeof value!=='string'||!value.trim()||seen.has(value))fail(key+' '+id);
     seen.add(value);
   }
   return v;
 };
 const lists=(v,keys,prefix)=>{
   for(const key of keys.split(' '))if(Object.hasOwn(v,key))records(v[key],prefix+'.'+key);
 };
 for(const key of ['floor','inventory','cable','coverage','rigging','power','truck','crew','engineering','impact','designChecks','studio65'])
   if(Object.hasOwn(state,key))object(state[key],key);
 if(state.floor)TSAVFloor.reconcile(ctx.scene,state.floor);
 if(state.inventory)for(const item of records(state.inventory.list,'inventory.list','key')){
   for(const k of ['owned','service','reserved','extra','ordered']){
     if(item[k]!=null&&(!Number.isSafeInteger(item[k])||item[k]<0))fail('inventory '+k);
   }
   if(item.owned!=null&&(item.reserved||0)+(item.service||0)>item.owned)fail('inventory counts');
 }
 if(state.pa!==undefined)for(const a of records(state.pa,'PA loads','id'))if(a.shares!==undefined)object(a.shares,'PA cable shares');
 if(state.coverage?.beams!==undefined)object(state.coverage.beams,'coverage.beams');
 if(state.rigging){
   records(state.rigging.links,'rigging.links','id');
   records(state.rigging.points,'rigging.points');
 }
 const cable=state.cable;
 if(cable){
   if(cable.stock!==undefined)array(cable.stock,'cable.stock');
   if(cable.ports!==undefined)records(cable.ports,'cable.ports','id');
   if(cable.runs!==undefined)for(const run of records(cable.runs,'cable.runs','id')){
     object(run.from,'cable origin');object(run.to,'cable destination');
     if(run.via!==undefined)records(run.via,'cable bends');
     for(const line of records(run.cables,'cable lines'))if(line.crewIds!==undefined)array(line.crewIds,'crew cable IDs');
   }
 }
 if(state.power){
   lists(state.power,'services panels ratings assignments led','power');
   for(const panel of state.power.panels||[])records(panel.branches,'power branches','id');
   for(const wall of state.power.led||[])if(wall.panels!==undefined)records(wall.panels,'LED ratings','id');
 }
 if(state.truck){
   if(state.truck.vehicle!==undefined)object(state.truck.vehicle,'truck.vehicle');
   lists(state.truck,'cases','truck');
   for(const box of state.truck.cases||[])if(box.contents!==undefined)records(box.contents,'case contents');
 }
 const crew=state.crew;
 if(crew){
   lists(crew,'versions scans','crew');
   for(const k of ['next','leads','marks'])if(crew[k]!==undefined)object(crew[k],'crew.'+k);
   for(const sheet of [crew,...(crew.versions||[])]){
     lists(sheet,'cases runs gear','crew packet');
     if(sheet.tasks===undefined)continue;
     for(const task of records(sheet.tasks,'crew tasks','id')){
       if(task.requires!==undefined&&!array(task.requires,'crew prerequisites').every(v=>typeof v==='string'))fail('crew prerequisite ID');
     }
     TSAVCrew.taskPlan(sheet.tasks);
   }
 }
 if(state.engineering)lists(state.engineering,'speakers zones rigs circuits routes notes designs surveys projection radio measurements adjustments videoPlans cameraPlans traces faultStudies shots receivers64 blend64 fiber64 sync64 heat64','engineering');
 if(state.studio65){
   for(const key of ['looks','queue','audienceCues'])records(state.studio65[key],'studio65.'+key);
   for(const job of state.studio65.queue)object(job.from,'render queue camera');
   lists(state.studio65,'options','studio65');
 }
 if(state.impact)TSAVImpact.validate({shows:[{production:{model:object(state.impact.reference,'change reference')}}]});
}
function overview(el){
 const all=ctx.items().filter(i=>i.qty>0), shortage=all.filter(i=>i.shortage>0);
 const paths=TSAVCable.paths(ctx), rig=TSAVPA.loads(ctx);
 const problems={inventory:ctx.scene.devices.filter(d=>d.review).map(d=>({level:'warn',message:d.name+' / '+d.review})),cable:TSAVCable.issues(ctx),pa:TSAVPA.issues(ctx),rigging:TSAVRigging.issues(ctx),engineering:TSAVEngineering.issues(ctx),power:TSAVPower.issues(ctx),truck:TSAVTruck.issues(ctx)};
 const detail={inventory:'Match the build against available stock and resolve cross-rentals.',cable:'Trace the route, select runs and check lengths.',coverage:'Check aim and splay from the audience. Preview changes before applying.',pa:'Check each array, bumper and estimated cable load.',rigging:'Connect equipment to F34 and review motor loads.',power:'Assign loads, confirm breakers and check each leg.',truck:'Assign equipment to cases and fit the vehicle.',crew:'Issue numbered crew packets, print cable labels and scan cases.',floor:'Set out the room and resolve guest assignments.',engineering:'Review acoustic, rigging, electrical and routing calculations.',impact:'Trace design changes from equipment to crew and costs.',analysis:'Check sightlines, trim, delay and swaps. Print LED processor packets.'};
 let html='<div class="spread"><div><small class="eyebrow">PRODUCTION &nbsp; / &nbsp; '+esc(ctx.scene.name)+'</small><h1>From room to load-in</h1></div><div class="row"><button id="restore">Import plan</button><button class="primary" id="pull">Export pull list</button></div></div>';
 html+='<div class="metrics">'+[['Equipment lines',all.length,'Room and additions'],['Shortages',shortage.length,'Product lines to source'],['Cable paths',paths.length,'Including multi-line runs'],['PA groups',rig.length,'Flown or stacked']].map(([title,n,sub])=>'<div class="card"><span class="muted">'+title+'</span><strong>'+n+'</strong><small>'+sub+'</small></div>').join('')+'</div>';
 html+='<div class="grid2"><div class="card"><h2>Plan the show</h2>';
 for(const [key,txt] of Object.entries(detail)){
 const issues=problems[key]||shortage;
 html+='<div class="spread steps"><div><strong>'+tabs[key]+'</strong><p class="muted">'+txt+'</p></div><button data-go="'+key+'">Open &nbsp; →</button></div>';
 }
 html+='</div><div class="card"><h2>Check before load-in</h2><p class="muted">Counts come from the active room. Enter your stock, nameplate data and vehicle limits. Missing ratings need review.</p>';
 let count=0;
 for(const [key,list] of Object.entries(problems)){
 if(!list.length)continue;count+=list.length;
 html+='<div class="steps"><button class="small" data-go="'+key+'">'+tabs[key]+' · '+list.length+'</button>'+list.slice(0,3).map(i=>'<p class="'+(i.level==='error'?'bad':'warn')+' wrap">'+esc(i.message)+'</p>').join('')+'</div>';
 }
 if(!count) html+='<p>No additional flags from configured checks. Confirm equipment, loads and site constraints.</p>';
 html+='</div></div><p class="space muted">This window syncs to the open event on this computer. Choose Save in Event Production Planner to update the .tsav file. Export plan saves a portable planning backup. The backup needs its original room for device links.</p>';
 el.innerHTML=html;
 el.querySelectorAll('[data-go]').forEach(b=>b.onclick=()=>go(b.dataset.go));
 $('pull').onclick=()=>TSAVInventory.exportItems(ctx);
 $('restore').onclick=async()=>{
   try{const f=await pick('json');if(!f)return;if(f.size>maxPlanBytes)throw Error('Choose a plan under 40 MB.');
   const p=JSON.parse(await f.text(),(k,v)=>['__proto__','constructor','prototype'].includes(k)?undefined:v);
   if(p.format!=='tsav-plan-1'||!p.state||Array.isArray(p.state)||typeof p.state!=='object')throw Error('Choose an exported Show-plan.json.');
   checkBackup(p.state);
   const imported={session,revision,cableEdited:true,plan:{state:p.state,paths:TSAVCable.paths({...ctx,state:p.state})}};
   if(new Blob([JSON.stringify(imported)]).size>maxPlanBytes)throw Error('The restored plan and its cable paths exceed 40 MB.');
   if(!confirm('Replace the planning data in this room with '+String(p.name)+'? Check that device links match.'))return;
   const prev=ctx.state;
   try{
     ctx.state=p.state;
     delete ctx.crewView;go('overview');save();
   }catch(e){ctx.state=prev;go('overview');throw e}
   }catch(e){toast('Plan import failed. '+e.message)}

 };
}
(async()=>{
 try{
 const reply=await call('load');
 ctx.nova=reply.nova;ctx.audio=reply.audio||[];ctx.scene=reply.scene;ctx.state=reply.plan.state||{};session=reply.session;revision=reply.revision;dirty=reply.dirty;
 stateBase=snapshot(ctx.state);
 for(const key of reply.detached||[])detached.add(key);
 cableBase=JSON.stringify(ctx.state.cable);
 ctx.embedded=!!reply.embedded;
 ctx.workbench=ctx.embedded&&!!reply.workbench;
 if(ctx.embedded)document.addEventListener('click',e=>{
  const a=e.target.closest('a[href]');
  if(!a||!/^https?:/i.test(a.href))return;
  e.preventDefault();
  const field=document.createElement('textarea');field.value=a.href;
  (document.querySelector('dialog[open]')||document.body).append(field);field.select();
  if(document.execCommand('copy'))toast('Reference address copied');
  else alert('Reference link\\n'+a.href);
  field.remove();
 });
 $('exports').hidden=!ctx.embedded;
 $('exports').onclick=()=>call('folder',{}).catch(e=>toast(e.message));
 window.addEventListener('tsavopen',async ev=>{
  if(halt)return;
  if(ev.detail==='coverage')delete ctx.lastCoverageSelection;
  await flush();await refresh(false);
  if(Object.hasOwn(tabs,ev.detail)){go(ev.detail);window.scrollTo(0,0)}
 });
 window.addEventListener('blur',()=>flush());
 loaded=true;
 ctx.setLock(!!reply.showLocked);
 if(!windowKey)window.TSAVCollab?.mount(ctx,options=>{
   if(halt)throw Error('The room has changed. Reopen Show planner.');
   return call('collab',{...options,session});
 });
 status();go(Object.hasOwn(tabs,reply.initialTab)&&here(reply.initialTab)?reply.initialTab:Object.keys(tabs).find(here));
 if(unitQueued)queueUnits();
 if(ctx.embedded&&reply.windowTest&&!reply.mapTest&&windowKey==='inventory'){
  if(active!=='inventory'||!page.querySelector('button')||!nav.querySelector('[data-dock]'))throw Error('Detached inventory failed');
  ctx.state.detachedCheck=true;save();await flush();
  nav.querySelector('[data-dock]').click();
 }
 if(ctx.embedded&&reply.windowTest&&!windowKey){
  try{
   if(active!=='power')throw Error('Power shortcut failed');
   for(const key of Object.keys(tabs)){
    go(key);
    if(!page.querySelector('button'))throw Error('No controls in '+key);
    if(key==='analysis')window.TSAVAnalysis.review(page);
    if(key==='crew')window.TSAVCrew.review(page,ctx);
    if(key==='floor')window.TSAVFloor.review(page,ctx);
    if(key==='engineering')await window.TSAVEngineering.review(page,ctx);
    if(key==='impact')window.TSAVImpact.planner.review(page,ctx);
   }
   go('overview');
   const file=await download('Check-test.csv',new Blob(['Name,Quantity\r\nTest,3']));
   if(!file)throw Error('Native export failed');
   $('toast').hidden=true;
   if(!reply.mapTest){
    await manage('detach','inventory');
    for(let n=0;n<400&&(active!=='inventory'||!ctx.state.detachedCheck||detached.has('inventory'));n++)
     await new Promise(resolve=>setTimeout(resolve,70));
    if(active!=='inventory'||!ctx.state.detachedCheck||detached.has('inventory'))throw Error('Department return or synchronization failed');
    console.log('TSAV_DEPARTMENT_WINDOW_PASS');
    go('overview');
   }
   ctx.state.windowTest=true;save();await flush();console.log('All tabs rendered');
   if(reply.unitTest){
    const verifyUnits=setInterval(()=>{
     if(!ctx.state.mapTest||sending||pending||page.querySelectorAll('[data-plan] polyline').length<2)return;
     if(!ctx.scene.imperial&&!ctx.state.metricSeen&&$('units').textContent==='m / cm / kg'){
      ctx.state.metricSeen=true;save();flush();
     }else if(ctx.scene.imperial&&ctx.state.metricSeen&&$('units').textContent==='ft / in / lb'){
      clearInterval(verifyUnits);ctx.state.imperialSeen=true;save();flush();
     }
    },100);
   }
   if(reply.mapTest){
    const verify=setInterval(()=>{
     const c=ctx.state.cable;
     if(c?.runs?.length!==2 || c.ports?.length!==4 || c.runs[0].via?.length!==2)return;
     go('cable');
     const ids=new Set(c.ports.map(p=>p.id));
     if(page.querySelectorAll('[data-plan] polyline').length<2 ||
        !c.runs.every(r=>r.cables.every(w=>ids.has(w.fromPortId)&&ids.has(w.toPortId))) ||
        c.runs[0].cables[0].fromPort!=='Universe 1')return;
     clearInterval(verify);ctx.state.mapTest=true;save();flush();
    },150);
   }
  }catch(err){console.error('Window check: '+active+' / '+String(err.stack||err).replace(/[\r\n]+/g,' | '))}
 }
 setInterval(()=>{if(!document.hidden&&!halt)refresh(false)},6500);
 }catch(e){console.error(e.stack);stop(e)}
})();
})();
