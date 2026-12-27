// Same operator surface for a server-connected desk and an issued field guide.
// Live commands never enter the offline outbox. Never replay a stale GO.
(function(root){
'use strict';
const roles={
 Director:['Call the show','Show caller','ready','roster','calendar','impact'],
 Stage:['Standbys and stage moves','Stage manager','roster','transfers','loadin','handoff'],
 Camera:['Shots and camera returns','Camera operator','returns','trace','lipsync','comms'],
 Audio:['Inputs and system checks','Audio engineer','looms','trace','returns','comms'],
 Lighting:['Patch and power checks','Lighting operator','racks','labels','outage','handoff'],
 Video:['Sources and screens','Video engineer','tiles','network','trace','lipsync'],
 Warehouse:['Equipment and dispatch','Warehouse technician','picking','seals','inventory','loadin']
};
const departments=Object.keys(roles);
const esc=x=>String(x??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const time=ms=>new Date(ms).toLocaleTimeString('en-US',{hour12:false,hourCycle:'h23'});
const pad=n=>String(n).padStart(2,'0');
function clock(t,now){
 if(!t)return {digits:'00:00:00',mode:'Idle'};
 const elapsed=t.elapsed+(t.start?Math.max(0,now-t.start):0);
 const delta=t.duration?t.duration-elapsed:elapsed;
 const sec=Math.max(0,delta>0&&t.duration?Math.ceil(delta/1000):Math.floor(Math.abs(delta)/1000));
 return {digits:(delta<0?'+':'')+pad(Math.floor(sec/3600))+':'+pad(Math.floor(sec/60)%60)+':'+pad(sec%60),
  mode:(t.start?'':'Paused · ')+(delta<0?'Over time':t.duration?'Countdown':'Elapsed')};
}
const options=(items,current)=>items.map(([key,name])=>'<option value="'+esc(key)+'" '+(key===current?'selected':'')+'>'+esc(name)+'</option>').join('');
const button=(op,text,disabled=false)=>'<button type="button" data-live="'+esc(op)+'" '+(disabled?'disabled':'')+'>'+esc(text)+'</button>';
const mounted=new WeakMap();
function close(host){
 const handle=mounted.get(host);if(!handle)return;
 handle();mounted.delete(host);
}
function render(ctx,host){
 const id=ctx.session?.id,user=root.TSAVServer?.sessionUser?.(id),show=ctx.show;
 if(!show||!user){
  host.innerHTML='<div class="lv"><section><h2>Show caller</h2><p>Connect a planner or administrator key to the production server and select a shared booking. Crew members join through their published field guide.</p>'+button('connect','Open production server')+'</section></div>';
  host.querySelector('button').onclick=()=>ctx.go('server');return;
 }
 const p=show.production;
 const gear=[...show.items.map(i=>ctx.db.stock.find(s=>s.key===i.key)?.name),...(p?.cables||[]).map(c=>c.id),...(p?.cases||[]).map(c=>c.name||c.id)].filter(Boolean);
 mount(host,user,req=>root.TSAVServer.live(id,{...req,show:show.id}),gear,ctx);
}
function field(host,user,data,api){
 if(!host)return;
 close(host);
 if(!data||!['technician','warehouse'].includes(user.role)){host.hidden=true;return}
 host.hidden=false;
 const gear=[...(data.units||[]).map(u=>[u.barcode,u.name].filter(Boolean).join(' · ')),...(data.cables||[]).map(c=>c.id)];
 mount(host,user,api,gear);
}
function mount(host,user,request,gear,ctx){
 close(host);
 let role=ctx?.ui.station||(ctx?'Director':user.role==='warehouse'?'Warehouse':'Stage');
 let version=-1,board=null,stations=[],lastContact=0,lastPing=0,offset=0,stopped=false,writing=false,polling=false,order=0,accepted=0;
 let active=!!ctx,issueId='',lastStations='',lastIssue='',lost=false;
 const rootEl=document.createElement('div');rootEl.className='lv';host.replaceChildren(rootEl);
 const find=k=>rootEl.querySelector('[data-lv="'+k+'"]'), set=(k,html)=>{find(k).innerHTML=html};
 const items=departments.filter(d=>ctx||d!=='Director').map(d=>[d,roles[d][1]]);
 rootEl.innerHTML='<section class="lv-head"><div class="lv-row"><b>LIVE SHOW</b><select aria-label="Operator workspace" data-lv="role">'+options(items,role)+'</select>'+
  '<span data-lv="signal" role="status"></span>'+(ctx?'':button('toggle','Join live show'))+'</div><div class="lv-row" data-lv="links"></div></section>'+
  '<div data-lv="body"><div class="lv-row lv-clock"><div><small>Server time</small><strong data-lv="time">--:--:--</strong></div>'+
  '<div><small data-lv="mode">Show clock</small><strong data-lv="clock">--:--:--</strong></div>'+
  '<form data-lv="timer" class="lv-row"><label>Minutes<input name="minutes" type="number" value="5" min="0" max="1440" step="0.1" required></label>'+
  '<button>Start</button>'+button('pause','Pause')+button('clear','Reset')+'<small>0 starts elapsed time</small></form></div>'+
  '<output data-lv="error" role="alert"></output><div class="lv-grid"><div>'+
  '<section data-lv="call" aria-live="polite"></section><section><div class="lv-row"><h3>Rundown</h3><span data-lv="count"></span></div>'+
  '<div data-lv="upcoming" class="lv-scroll"></div><form data-lv="add"><div class="lv-row"><input name="title" aria-label="Cue title" maxlength="140" placeholder="Cue name or instruction" required><button>Add cue</button></div>'+
  '<div class="lv-row">'+departments.slice(1).map(d=>'<label><input type="checkbox" name="dept" value="'+d+'" checked>'+d+'</label>').join('')+
  '</div>'+(ctx?button('import','Append schedule events'):'')+'</form></section>'+
  '<details><summary>Previous calls</summary><div class="lv-scroll" data-lv="history"></div></details></div>'+
  '<div><section><h3 data-lv="crewTitle">Crew</h3><div data-lv="crew" class="lv-scroll"></div></section>'+
  '<section><h3>Incident log</h3><form data-lv="report"><input name="item" list="lv-equipment" maxlength="140" placeholder="Equipment, cable or area" aria-label="Affected object">'+
  '<datalist id="lv-equipment">'+[...new Set(gear)].map(n=>'<option value="'+esc(n)+'"></option>').join('')+'</datalist>'+
  '<div class="lv-row"><input name="title" required maxlength="300" aria-label="Incident" placeholder="Describe the issue"><button>Report</button></div></form>'+
  '<div data-lv="issues" class="lv-scroll"></div><form data-lv="update" hidden></form></section></div></div></div>';
 const error=e=>{find('error').textContent=e?.message||e};
 const controls=()=>ctx&&role==='Director';
 function workspace(){
  find('body').hidden=!active;
  find('add').hidden=find('timer').hidden=!controls();
  set('links','<small>'+roles[role][0]+'</small>'+roles[role].slice(2).map(id=>{
   const link=ctx?document.getElementById(id):null;
   return link?button('open:'+id,link.textContent):'';
  }).join('')+(ctx?button('intercom','Crew channels'):''));
  if(!ctx)rootEl.querySelector('[data-live="toggle"]').textContent=active?'Leave live show':'Join live show';
  if(board)paint(true);
 }
 function tick(){
  const now=Date.now()+offset,t=clock(board?.clock,now);
  find('time').textContent=lastContact?time(now):'--:--:--';find('clock').textContent=t.digits;find('mode').textContent=t.mode;
  find('clock').classList.toggle('lv-over',t.digits[0]==='+');
  const stale=Date.now()-lastContact>4000;
  find('signal').textContent=!active?'Off duty':!lastContact?'Connecting':stale?'Disconnected · last known state':'Connected';
  if(stale!==lost){lost=stale;rootEl.classList.toggle('lv-off',lost)}
  find('body').querySelectorAll('button').forEach(b=>{if(!b.dataset.fixed)b.disabled=writing||lost});
 }
 function editor(){
  const el=find('update'),i=board.issues.find(i=>i.id===issueId);
  el.hidden=!i;
  if(!i){lastIssue='';el.innerHTML='';return}
  if(lastIssue===i.id+':'+i.rev)return;
  lastIssue=i.id+':'+i.rev;
  const people=stations.map(s=>[s.id,s.name+' · '+s.department]);
  if(i.assigned&&!stations.some(s=>s.id===i.assigned))people.push([i.assigned,i.owner+' · offline']);
  const can=ctx||i.assigned===user.id;
  el.innerHTML='<h4>'+esc(i.title)+'</h4><small>'+esc([i.item,i.by,time(i.at)].join(' · '))+'</small>'+
    i.notes.map(n=>'<p>'+esc([time(n.at),n.by,n.status,n.owner,n.note].filter(Boolean).join(' · '))+'</p>').join('')+
    (can?'<label>Assigned to<select name="assigned" '+(ctx?'':'disabled')+'>'+options([['','Unassigned'],...people],i.assigned)+'</select></label>'+
      '<label>Status<select name="status">'+options(['Open','In progress','Resolved'].map(s=>[s,s]),i.status)+'</select></label>'+
      '<input name="note" maxlength="300" placeholder="Resolution or update" aria-label="Incident notes"><button>Save update</button>':'')+button('dismiss','Close');
 }
 function paint(changed){
  const c=board.current,lead=controls(),targets=c?.targets||{},answers=c?.answers||{},mine=Object.hasOwn(targets,user.id);
  const signature=JSON.stringify(stations);
  if(signature!==lastStations||changed){
   lastStations=signature;
   find('crewTitle').textContent='Crew online · '+stations.length;
   set('crew',stations.map(s=>'<div class="lv-row lv-line"><div>'+esc(s.name)+'<small>'+esc(s.department)+'</small></div><b>'+
    esc(answers[s.id]?.answer||(Object.hasOwn(targets,s.id)?'Waiting':''))+'</b></div>').join('')||'<p>Waiting for crew stations.</p>');
  }
  if(!changed)return;
  const next=board.cues[0],canStart=!c||['Go','Cancel'].includes(c.phase);
  let actions='';
  if(lead){
   if(canStart&&next)actions+=button('Standby','Standby next');
   if(['Standby','Hold'].includes(c?.phase))actions+=button('Go','GO')+button('Cancel','Cancel');
   if(['Standby','Go'].includes(c?.phase))actions+=button('Hold','Hold');
  }
  if(mine&&!answers[user.id]&&c.phase!=='Cancel')actions+=button('ack',c.phase==='Standby'?'Ready':'Received');
  find('call').dataset.phase=c?.phase||'';
  set('call',(c?'<small>'+esc(time(c.at)+' · '+c.by+' · '+c.departments.join(', '))+'</small><div class="lv-phase">'+esc(c.phase)+'</div>'+
    '<h2>'+esc(c.title)+'</h2><p>'+esc(mine?(answers[user.id]?.answer||'Awaiting your reply'):lead?'':'For other departments')+'</p>'+
    '<small>'+Object.keys(answers).length+' of '+Object.keys(targets).length+' acknowledged</small>'+
    (lead?'<p>'+esc(Object.keys(targets).filter(k=>!answers[k]).map(k=>targets[k]).join(', ')||(!Object.keys(targets).length?'No targeted operators online':''))+'</p>':''):
    '<h2>Stand by for first call</h2>')+'<div class="lv-row">'+actions+'</div><div class="lv-next">Next · '+esc(next?.title||'End of rundown')+'</div>');
  const rows=board.cues.filter(x=>lead||x.departments.includes(role));
  find('count').textContent=rows.length+(lead?' upcoming':' for '+role);
  set('upcoming',rows.map((x,i)=>'<div class="lv-row lv-line"><div>'+esc(x.title)+'<small>'+esc(x.departments.join(' · '))+'</small></div>'+
   (lead?(i?button('up:'+x.id,'Move up'):'')+button('remove:'+x.id,'Remove'):'')+'</div>').join('')||'<p>No upcoming calls.</p>');
  set('history',board.history.map(x=>'<p>'+esc([time(x.at),x.phase,x.title,x.by].join(' · '))+'<small>'+
   esc(Object.values(x.answers).map(a=>a.by+' '+a.answer+' '+time(a.at)).join(', '))+'</small></p>').join('')||'<p>No earlier calls.</p>');
  set('issues',board.issues.map(i=>'<div class="lv-line">'+button('issue:'+i.id,i.title)+'<small>'+esc([i.status,i.item,i.owner||'Unassigned'].filter(Boolean).join(' · '))+'</small></div>').join(''));
  editor();
  const pause=rootEl.querySelector('[data-live="pause"]');
  pause.hidden=!board.clock;pause.textContent=board.clock?.start?'Pause':'Resume';
 }
 async function sync(body){
  if(stopped||!active||writing||(!body&&polling))return;
  const seq=++order,stamp=Date.now();
  if(body){writing=true;error('');tick()}else polling=true;
  const station=!body&&stamp-lastPing>=6000;
  try{
   const reply=await request({version,...(body?{...body,nonce:crypto.randomUUID()}:station?{op:'station',department:role}:{op:'poll'})});
   if(stopped||!active||seq<accepted)return false;
   accepted=seq;
   if(station)lastPing=stamp;
   const now=Date.now();
   if(now-stamp<2000||!lastContact)offset=reply.now-(stamp+now)/2;
   lastContact=now;
   version=reply.version;stations=reply.stations;
   if(reply.board)board=reply.board;
   if(board)paint(!!reply.board);
   return !!body;
  }catch(e){
   if(stopped||seq<accepted)return false;
   error(e);
   if([401,403,404].includes(e.status)&&!body){
    stopped=true;clearInterval(pulse);clearInterval(timer);
    rootEl.textContent='Live show unavailable. Refresh your booking and sign in again.';
   }
   if(body)version=-1;
   return false;
  }finally{
   if(body)writing=false;else polling=false;
   if(!stopped)tick();
  }
 }
 rootEl.onclick=async e=>{
  const key=e.target.closest('[data-live]')?.dataset.live;if(!key)return;
  const [op,id]=key.split(':');
  if(op==='toggle'){active=!active;lastPing=lastContact=0;workspace();tick();if(active)sync();return}
  if(op==='intercom'){root.document.querySelector('.rc-launch')?.click();return}
  if(op==='open')return ctx.go(id);
  if(!board||lost||writing)return;
  if(op==='issue'||op==='dismiss'){issueId=id||'';lastIssue='';editor();if(id)find('update').scrollIntoView({block:'nearest'});return}
  if(op==='import'){
   const cues=[...ctx.show.events].sort((a,b)=>a.start.localeCompare(b.start)).map(e=>({title:(e.start.slice(11)+' · '+e.title).slice(0,140),departments:departments.slice(1)}));
   if(!cues.length)return error('Add events to the booking calendar first.');
   if(confirm('Append '+cues.length+' events to the live rundown for all departments?'))await sync({op:'add',cues});
  }else if(op==='clear'||op==='pause')await sync({op:'clock',mode:op==='pause'&&!board.clock?.start?'resume':op});
  else if(op==='remove'||op==='up')await sync({op,id});
  else if(op==='ack')await sync({op,sequence:board.current.sequence});
  else if(['Standby','Go','Hold','Cancel'].includes(op))await sync({op:'call',phase:op});
 };
 rootEl.onsubmit=async e=>{
  e.preventDefault();if(!board||lost||writing)return;
  const form=e.target,f=new FormData(form),kind=form.dataset.lv;
  if(kind==='timer')return sync({op:'clock',mode:'start',seconds:Math.round(Number(f.get('minutes'))*60)});
  if(kind==='update'){
   const i=board.issues.find(x=>x.id===issueId);
   if(i)await sync({op:'updateIssue',id:i.id,rev:i.rev,status:f.get('status'),assigned:f.get('assigned')??i.assigned,note:f.get('note')});
   return;
  }
  const title=f.get('title');
  const ok=await sync(kind==='add'?{op:'add',cues:[{title,departments:f.getAll('dept')}]}:{op:'issue',item:f.get('item'),title});
  if(ok&&form.elements.title.value===title)form.elements.title.value='';
 };
 find('role').onchange=e=>{role=e.target.value;if(ctx)ctx.ui.station=role;lastPing=0;workspace();sync()};
 const pulse=setInterval(()=>sync(),850),timer=setInterval(tick,250);
 mounted.set(host,()=>{stopped=true;clearInterval(pulse);clearInterval(timer);rootEl.remove()});
 workspace();tick();sync();
}
const api={clock,render,field,close};
root.TSAVLive=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
