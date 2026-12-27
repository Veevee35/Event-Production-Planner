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
const clockFormatter=new Intl.DateTimeFormat('en-US',{hour:'2-digit',minute:'2-digit',second:'2-digit',hourCycle:'h23'});
const dateFormatter=new Intl.DateTimeFormat(undefined,{month:'short',day:'numeric'});
const time=ms=>clockFormatter.format(ms);
const pad=n=>String(n).padStart(2,'0');
function clock(t,now){
 if(!t)return {digits:'00:00:00',mode:'Idle'};
 const elapsed=t.elapsed+(t.start?Math.max(0,now-t.start):0);
 const delta=t.duration?t.duration-elapsed:elapsed;
 const sec=Math.max(0,delta>0&&t.duration?Math.ceil(delta/1000):Math.floor(Math.abs(delta)/1000));
 return {digits:(delta<0?'+':'')+pad(Math.floor(sec/3600))+':'+pad(Math.floor(sec/60)%60)+':'+pad(sec%60),
  mode:(t.start?'':'Paused · ')+(delta<0?'Over time':t.duration?'Countdown':'Elapsed')};
}
function timing(board,now){
 // Estimate the next available start from the current segment and its pause
 // state. A protected start stays fixed even when a cut would be needed.
 const t=board.clock,a=board.air,route=board.route||'Main',rows=[];
 let cursor=now,largest=0;
 if(a?.seconds){
  cursor=t?.cue===a.id?now+Math.max(0,t.duration-t.elapsed-(t.start?now-t.start:0)):Math.max(now,a.start+a.seconds*1000);
 }
 const pending=['Standby','Hold'].includes(board.current?.phase)&&board.current.id!==a?.id?board.current:null;
 for(const cue of (pending?[pending,...board.cues]:board.cues)){
  if(cue.path&&cue.path!==route)continue;
  const cut=cue.fixed?Math.max(0,cursor-cue.fixed):0;
  const gap=cue.fixed?Math.max(0,cue.fixed-cursor):0;
  const start=cue.fixed||cursor;
  // An already missed deadline cannot move the following estimate into the past.
  cursor=Math.max(now,start)+(cue.seconds||0)*1000;
  if(cue!==pending)rows.push({cue,start,cut,gap,end:cursor});
  largest=Math.max(largest,cut);
 }
 return {rows,end:cursor,largest};
}
function wordAt(d,now){
 return d?d.word+(d.start?Math.max(0,now-d.start)*d.rate/60000:0):0;
}
const localDate=ms=>ms?new Date(ms-new Date(ms).getTimezoneOffset()*60000).toISOString().slice(0,16):'';
const dateTime=ms=>dateFormatter.format(ms)+' '+time(ms);
const interval=ms=>Math.floor(ms/60000)+':'+pad(Math.floor(ms/1000)%60);
const planInputs=cue=>'<div class="lv-row lv-small">'+
 '<label>Min<input type="number" name="minutes" value="'+(cue?.seconds?+(cue.seconds/60).toFixed(3):0)+'" min="0" max="1440" step="any" required></label>'+
 '<input name="speaker" maxlength="100" aria-label="Speaker" value="'+esc(cue?.speaker)+'" placeholder="Presenter">'+
 '<input name="path" maxlength="48" aria-label="Cue path" value="'+esc(cue?.path)+'" placeholder="Path (blank = all)"></div>'+
 '<label>Protected start · this device’s time<input type="datetime-local" name="fixed" max="2099-12-31T23:59" value="'+localDate(cue?.fixed)+'"></label>';
const planData=f=>({seconds:Math.round(Number(f.get('minutes'))*60),fixed:f.get('fixed')?Date.parse(f.get('fixed')):0,
 speaker:f.get('speaker'),path:f.get('path')});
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
 let display=null,displayVersion=-1,editing='',lastClock=-1,projected=new Map(),screenScript='',tokens=[],cursor=-1;
 let scriptDirty=false,scriptBase=-1,lastScreens='',events=[],eventCursor=-1,replaying=false,played=0,replayBase=0;
 let recording=false,sampling=false,priorState={},loading=false,enteredFullscreen=false;
 const rootEl=document.createElement('div');rootEl.className='lv';host.replaceChildren(rootEl);
 const find=k=>rootEl.querySelector('[data-lv="'+k+'"]'), set=(k,html)=>{find(k).innerHTML=html};
 const items=departments.filter(d=>ctx||d!=='Director').map(d=>[d,roles[d][1]]);
 rootEl.innerHTML='<section class="lv-head"><div class="lv-row"><b>LIVE SHOW</b><select aria-label="Operator workspace" data-lv="role">'+options(items,role)+'</select>'+
  '<span data-lv="signal" role="status"></span>'+(ctx?'':button('toggle','Join live show'))+'</div><div class="lv-row" data-lv="links"></div></section>'+
  '<div data-lv="body"><div class="lv-row lv-clock"><div><small>Server time</small><strong data-lv="time">--:--:--</strong></div>'+
  '<div><small data-lv="mode">Show clock</small><strong data-lv="clock">--:--:--</strong></div>'+
  '<form data-lv="timer" class="lv-row"><label>Minutes<input name="minutes" type="number" value="5" min="0" max="1440" step="0.1" required></label>'+
  '<button>Start</button>'+button('pause','Pause')+button('clear','Reset')+'<small>0 starts elapsed time</small></form></div>'+
  '<output data-lv="error" role="alert"></output>'+
  '<div class="lv-row lv-tools">'+button('screen','Presenter display')+
  '<span data-lv="estimate"></span><span data-lv="captureState"></span></div>'+
  '<div data-lv="studio" hidden></div><div class="lv-grid"><div>'+
  '<section data-lv="call" aria-live="polite"></section><section><div class="lv-row"><h3>Rundown</h3><span data-lv="count"></span></div>'+
  '<form data-lv="branch" class="lv-row"><label>Active path<select name="route"></select></label><button>Use path</button></form>'+
  '<div data-lv="upcoming" class="lv-scroll"></div><form data-lv="plan" hidden></form>'+
  '<form data-lv="add"><div class="lv-row"><input name="title" aria-label="Cue title" maxlength="140" placeholder="Cue name or instruction" required><button>Add cue</button></div>'+
  '<details class="lv-inline"><summary>Duration, speaker, alternate path &amp; protected start</summary>'+planInputs()+
  '<small>Blank paths always run. Group alternatives together and choose a path before Standby. A timed GO starts the segment clock.</small></details>'+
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
 rootEl.insertAdjacentHTML('beforeend','<dialog data-lv="screen" class="lv-screen"><div data-lv="surface">'+
  '<div class="lv-row lv-screenbar">'+button('mirror','Mirror glass')+button('fullscreen','Full screen')+
  button('hidebar','Hide controls')+button('exit','Close display')+'</div>'+
  '<div data-lv="glass"><div class="lv-screenrow"><div><small data-lv="screenPhase"></small><strong data-lv="screenNow"></strong></div>'+
  '<strong data-lv="screenTime"></strong></div><div data-lv="screenMessage"></div>'+
  '<div data-lv="copy"></div><div data-lv="screenNext"></div></div><div data-lv="screenLost" hidden>Connection lost · check with the caller</div></div></dialog>');
 if(ctx)set('studio','<details data-lv="presenter"><summary>Presenter messages &amp; teleprompter</summary>'+
  '<form data-lv="send"><div class="lv-row"><b>Send to</b><div class="lv-row" data-lv="screens"></div></div>'+
  '<input name="message" placeholder="Private message to selected screens" aria-label="Screen message" maxlength="300">'+
  '<textarea name="script" placeholder="Paste speaker copy or import plain text" maxlength="48000" rows="5" aria-label="Teleprompter script"></textarea>'+
  '<div class="lv-row"><button>Send to screens</button>'+button('importScript','Import TXT')+button('reloadScript','Reload sent copy')+
  button('clearDisplay','Clear all screens')+'<small data-lv="unsent"></small></div></form>'+
  '<form data-lv="speed" class="lv-row"><label>Words/min<input type="number" min="10" max="350" value="120" name="rate" required></label>'+
  '<button>Set speed</button>'+button('playScript','Roll')+button('pauseScript','Pause script')+button('rewindScript','Rewind')+
  '<input type="range" min="0" max="0" step="1" data-lv="seek" aria-label="Script word"><span data-lv="word"></span></form>'+
  '<p class="lv-scriptline" data-lv="line"></p><small>Only selected field accounts and planner desks can read this script. Tap a display to restore hidden controls.</small></details>'+
  '<details data-lv="recorder"><summary>Production timeline &amp; replay</summary>'+
  '<p>Calls, replies, incidents and schedule edits are recorded automatically. Capture adds simulator changes from this desk while Show caller remains open.</p>'+
  '<div class="lv-row">'+button('record','Capture linked room')+button('refreshLog','Refresh timeline')+button('exportLog','Timeline CSV')+
  '<span data-lv="eventCount"></span></div><div class="lv-row">'+button('replay','Replay')+
  '<select data-lv="tempo" aria-label="Replay speed">'+options(['1','2','5','20','60'].map(x=>[x,x+'×']),'1')+'</select>'+
  '<input type="range" min="0" max="0" value="0" data-lv="scrub" aria-label="Timeline position"><span data-lv="playTime"></span></div>'+
  '<div data-lv="eventCard"></div><div class="lv-scroll" data-lv="events"></div></details>');
 function workspace(){
  find('body').hidden=!active;
  find('add').hidden=find('timer').hidden=find('studio').hidden=find('branch').hidden=!controls();
  if(!controls()){
   recording=false;find('captureState').textContent='';find('plan').hidden=true;editing='';
   if(ctx){rootEl.querySelector('[data-live=record]').textContent='Capture linked room';stopReplay()}
  }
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
  if(!board||!active)return;
  if(lastClock!==Math.floor(now/1000)){
   lastClock=Math.floor(now/1000);
   const prediction=timing(board,now);
   find('estimate').textContent='Projected finish · '+dateTime(prediction.end)+(prediction.largest?' · recover up to '+interval(Math.ceil(prediction.largest/1000)*1000)+' before protected starts':'');
   find('estimate').classList.toggle('lv-over',!!prediction.largest);
   for(const {cue,start,cut,gap} of prediction.rows){
    const label=projected.get(cue.id);if(!label)continue;
    label.textContent=(cue.fixed?'Fixed · ':'Est. ')+dateTime(start)+
     (cut?' · cut '+interval(Math.ceil(cut/1000)*1000):gap?' · wait '+interval(gap):'');
    label.classList.toggle('lv-over',!!cut);
   }
  }
  if(ctx&&replaying){
   const ms=Math.min(+find('scrub').max,played+(performance.now()-replayBase)*Number(find('tempo').value));
   seekEvent(ms);if(ms>=+find('scrub').max)stopReplay();
  }
  if(find('screen').open){
   const tnode=find('screenTime');
   tnode.textContent=t.digits;tnode.classList.toggle('lv-over',t.digits.startsWith('+'));
   find('screenLost').hidden=!stale;
   find('glass').hidden=stale;
  }
  moveCopy(now);
 }
 function scheduleScreen(){
  const c=board.current,a=board.air;
  const waiting=c?.phase==='Standby'||(c?.phase==='Hold'&&c.id!==a?.id);
  const next=waiting?c:timing(board,Date.now()+offset).rows[0]?.cue;
  const name=x=>[x?.title,x?.speaker].filter(Boolean).join(' · ');
  find('screenPhase').textContent=c?.phase==='Hold'?'Hold':a?'On stage':'Stand by';
  find('screenNow').textContent=name(a)||'Waiting for first GO';
  find('screenNext').textContent='Next  /  '+(name(next)||'End of rundown');
 }
 function screens(force=false){
  if(!ctx)return;
  const signature=JSON.stringify(stations);
  if(signature===lastScreens&&!force)return;
  lastScreens=signature;
  const chosen=scriptDirty?new FormData(find('send')).getAll('recipient'):display?.recipients||[];
  set('screens',stations.map(s=>'<label><input type="checkbox" name="recipient" value="'+esc(s.id)+'" '+
   (chosen.includes(s.id)?'checked':'')+'>'+esc(s.name)+'</label>').join('')||'<small>Waiting for stations</small>');
 }
 function displayEditor(){
  if(!ctx)return;
  scriptDirty=false;scriptBase=displayVersion;
  const form=find('send');
  form.elements.message.value=display?.message||'';form.elements.script.value=display?.script||'';
  find('unsent').textContent='';screens(true);
 }
 function dirty(){
  scriptDirty=true;
  find('unsent').textContent=scriptBase===displayVersion?'Unsent draft':'Another update arrived. Save your draft separately, then reload the sent copy.';
 }
 function receiveDisplay(value){
  // Changing pace or scrubbing the same copy must not invalidate an unsent message.
  if(scriptDirty&&scriptBase===displayVersion-1&&value?.message===display?.message&&value?.script===display?.script&&
    JSON.stringify(value?.recipients)===JSON.stringify(display?.recipients))scriptBase=displayVersion;
  display=value;cursor=-1;
  find('screenMessage').textContent=display?.message||'';
  if((display?.script||'')!==screenScript){
   screenScript=display?.script||'';
   tokens=screenScript.match(/\S+/g)||[];
   // Preserve the author's paragraph spacing without interpolating HTML.
   const chunk=document.createDocumentFragment();
   for(const word of screenScript.match(/\S+|\s+/g)||[]){
    if(/^\s/.test(word))chunk.append(document.createTextNode(word));
    else{const mark=document.createElement('span');mark.textContent=word;chunk.append(mark)}
   }
   find('copy').replaceChildren(chunk);
  }
  if(ctx){
   if(!scriptDirty)displayEditor();else dirty();
   if(document.activeElement!==find('speed').elements.rate)find('speed').elements.rate.value=display?.rate||120;
   find('seek').max=tokens.length;
  }
 }
 function moveCopy(now){
  const index=Math.min(tokens.length,Math.floor(wordAt(display,now)));
  if(index===cursor)return;
  if(ctx){
   if(document.activeElement!==find('seek'))find('seek').value=index;
   find('word').textContent=index+' of '+tokens.length+' words';
   find('line').textContent=tokens.slice(index,index+12).join(' ');
  }
  const copy=find('copy');
  copy.querySelector('.lv-reading')?.classList.remove('lv-reading');
  cursor=index;
  if(!find('screen').open||!tokens.length)return;
  const current=copy.children[Math.min(index,tokens.length-1)];
  if(!current)return;
  current.classList.add('lv-reading');
  copy.scrollTo({top:Math.max(0,current.offsetTop-copy.clientHeight*.32),behavior:'smooth'});
 }
 async function sample(){
  if(!recording||sampling||lost||stopped||!controls())return;
  sampling=true;
  const info=find('captureState');
  try{
   const snapshot=await ctx.call('live-snapshot');
   if(stopped||!recording)return;
   if(!snapshot.project||!ctx.show.identity||String(snapshot.project).toLowerCase()!==String(ctx.show.identity).toLowerCase()){
    recording=false;throw Error('Open the room linked to this booking before capture.');
   }
   const entries=[],fresh={};
   for(const [key,kind] of [['video','Switcher'],['lighting','Lighting']]){
    const rows=snapshot[key]||[];
    const detail=(rows.join(' · ')||'No active '+key).replace(/[\x00-\x1f]/g,' ').slice(0,1000);
    fresh[key]=detail;if(priorState[key]!==detail)entries.push({kind,detail});
   }
   if(entries.length)await request({op:'telemetry',entries});
   priorState=fresh;
   if(recording)info.textContent='● Capturing linked room';
  }catch(e){info.textContent='Capture stopped · '+e.message;recording=false}
  finally{sampling=false;rootEl.querySelector('[data-live=record]').textContent=recording?'Stop capture':'Capture linked room'}
 }
 function seekEvent(ms){
  if(!events.length)return;
  const scrub=find('scrub');
  scrub.value=ms;find('playTime').textContent=interval(ms)+' / '+interval(+scrub.max);
  const when=events[0].at+ms;
  let lo=0,hi=events.length-1;
  while(lo<hi){const mid=Math.ceil((lo+hi)/2);if(events[mid].at<=when)lo=mid;else hi=mid-1}
  if(eventCursor===lo)return;
  eventCursor=lo;
  const window=events.slice(Math.max(0,lo-24),lo+1).reverse();
  const state=[];
  for(let i=lo;i>=0&&state.length<3;i--){
   const item=events[i];
   if(['Cue','Switcher','Lighting'].includes(item.kind)&&!state.some(s=>s.kind===item.kind))state.push(item);
  }
  set('eventCard','<h3>Replay · '+dateTime(when)+'</h3>'+state.map(x=>'<div><b>'+esc(x.kind)+'</b> '+esc(x.detail)+'</div>').join(''));
  set('events',window.map(x=>'<div class="lv-event"><small>'+esc(time(x.at)+' · '+x.actor)+'</small><b>'+esc(x.kind)+'</b><span>'+esc(x.detail)+'</span></div>').join(''));
 }
 function stopReplay(){
  replaying=false;rootEl.querySelector('[data-live=replay]').textContent='Replay';
 }
 async function loadEvents(){
  if(!ctx||loading||stopped)return;
  loading=true;stopReplay();
  const label=find('eventCount');label.textContent='Loading…';
  try{
   const rows=[];let after=0;
   do{
    const reply=await request({op:'timeline',after});
    if(stopped)return;
    rows.push(...reply.events);if(!reply.more)break;
    after=reply.events.at(-1).id;
   }while(rows.length<50500);
   events=rows.sort((a,b)=>a.at-b.at||a.id-b.id);eventCursor=-1;
   label.textContent=events.length+' recorded · replay has no live output';
   const length=events.length?events.at(-1).at-events[0].at:0;
   find('scrub').max=length;seekEvent(length);
  }catch(e){label.textContent=e.message}
  finally{loading=false}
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
   screens();
   lastStations=signature;
   find('crewTitle').textContent='Crew online · '+stations.length;
   set('crew',stations.map(s=>'<div class="lv-row lv-line"><div>'+esc(s.name)+'<small>'+esc(s.department)+'</small></div><b>'+
    esc(answers[s.id]?.answer||(Object.hasOwn(targets,s.id)?'Waiting':''))+'</b></div>').join('')||'<p>Waiting for crew stations.</p>');
  }
  if(!changed)return;
  const route=board.route||'Main',path=timing(board,Date.now()+offset).rows;
  const next=path[0]?.cue,canStart=!c||['Go','Cancel'].includes(c.phase);
  scheduleScreen();
  const routes=[...new Set(['Main',route,...board.cues.map(x=>x.path).filter(Boolean)])];
  find('branch').hidden=!lead||routes.length===1;
  find('branch').elements.route.innerHTML=options(routes.map(v=>[v,v]),route);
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
  const rows=board.cues.filter(x=>lead||((!x.path||x.path===route)&&x.departments.includes(role)));
  find('count').textContent=rows.length+(lead?' upcoming':' for '+role);
  set('upcoming',rows.map((x,i)=>'<div class="lv-row lv-line '+(x.path&&x.path!==route?'lv-skip':'')+'"><div>'+esc(x.title)+
   '<small>'+esc([x.speaker,x.path||x.selectedPath,x.seconds?interval(x.seconds*1000):'',x.departments.join(' · ')].filter(Boolean).join(' · '))+'</small>'+
   '<small data-projection="'+esc(x.id)+'">'+(x.path&&x.path!==route?'Alternate path':'')+'</small></div>'+
   (lead?button('plan:'+x.id,'Timing')+(i?button('up:'+x.id,'Move up'):'')+button('remove:'+x.id,'Remove'):'')+'</div>').join('')||'<p>No upcoming calls.</p>');
  projected=new Map([...rootEl.querySelectorAll('[data-projection]')].map(el=>[el.dataset.projection,el]));
  lastClock=-1;
  if(editing&&!rows.some(x=>x.id===editing)){editing='';find('plan').hidden=true}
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
   const reply=await request({version,displayVersion,...(body?{...body,nonce:crypto.randomUUID()}:station?{op:'station',department:role}:{op:'poll'})});
   if(stopped||!active||seq<accepted)return false;
   accepted=seq;
   if(station)lastPing=stamp;
   const now=Date.now();
   if(now-stamp<2000||!lastContact)offset=reply.now-(stamp+now)/2;
   lastContact=now;
   version=reply.version;stations=reply.stations;
   if(reply.board)board=reply.board;
   if(reply.displayVersion!==undefined){
    displayVersion=reply.displayVersion;
    if(Object.hasOwn(reply,'display')){
     if(body?.mode==='send'||body?.mode==='clear')scriptDirty=false;
     receiveDisplay(reply.display);
    }
   }
   if(board)paint(!!reply.board);
   return !!body;
  }catch(e){
   if(stopped||seq<accepted)return false;
   error(e);
   if([401,403,404].includes(e.status)&&!body){
    stopped=true;clearInterval(pulse);clearInterval(timer);clearInterval(capture);releaseScreen();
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
  const key=e.target.closest('[data-live]')?.dataset.live;
  const screen=find('screen');
  if(!key){if(screen.open)screen.classList.remove('lv-clean');return}
  const [op,id]=key.split(':');
  if(op==='exit'){screen.close();return}
  if(op==='hidebar'){screen.classList.add('lv-clean');return}
  if(op==='mirror'){find('glass').classList.toggle('lv-mirror');return}
  if(op==='fullscreen'){
   try{if(enteredFullscreen&&document.fullscreenElement){await document.exitFullscreen();enteredFullscreen=false}
    else if(!document.fullscreenElement&&find('surface').requestFullscreen){
     await find('surface').requestFullscreen();enteredFullscreen=true;
    }}catch{}
   screen.classList.add('lv-clean');return;
  }
  if(op==='toggle'){active=!active;lastPing=lastContact=0;workspace();tick();if(active)sync();return}
  if(op==='intercom'){root.document.querySelector('.rc-launch')?.click();return}
  if(op==='open')return ctx.go(id);
  if(!board||lost||writing)return;
  if(op==='screen'){
   screen.classList.remove('lv-clean');
   screen.showModal();cursor=-1;tick();return;
  }
  if(op==='plan'){
   const cue=board.cues.find(x=>x.id===id);if(!cue)return;
   editing=id;
   set('plan','<h4>'+esc(cue.title)+'</h4>'+planInputs(cue)+'<div class="lv-row"><button>Save timing</button>'+button('closePlan','Discard')+'</div>');
   find('plan').hidden=false;find('plan').scrollIntoView({block:'nearest'});return;
  }
  if(op==='closePlan'){editing='';find('plan').hidden=true;return}
  if(op==='reloadScript'){displayEditor();return}
  if(op==='importScript'){
   try{
    const file=await ctx.pick('txt');if(!file)return;
    const text=(await file.text()).replace(/\r\n?/g,'\n');
    if(text.length>48000)throw Error('Use 48,000 characters or fewer.');
    find('send').elements.script.value=text;dirty();
   }catch(e){error(e)}
   return;
  }
  if(op==='clearDisplay'){
   if(confirm('Withdraw the message and script from all screens?'))await sync({op:'display',mode:'clear'});
   return;
  }
  if(['playScript','pauseScript','rewindScript'].includes(op)){
   return sync({op:'display',mode:op==='playScript'?'start':op==='pauseScript'?'pause':'seek',word:0,
    rate:Number(find('speed').elements.rate.value)});
  }
  if(op==='record'){
   recording=!recording;priorState={};find('captureState').textContent=recording?'Starting capture…':'Capture stopped';
   rootEl.querySelector('[data-live=record]').textContent=recording?'Stop capture':'Capture linked room';
   return sample();
  }
  if(op==='refreshLog')return loadEvents();
  if(op==='exportLog'){
   if(!events.length)return error('Refresh the timeline first.');
   return ctx.csv('Production-timeline.csv',[['Server UTC','Account','Type','Detail'],
    ...events.map(x=>[new Date(x.at).toISOString(),x.actor,x.kind,x.detail])]);
  }
  if(op==='replay'){
   if(!events.length)return error('Refresh the timeline first.');
   if(replaying)return stopReplay();
   replaying=true;const scrub=find('scrub');played=Number(scrub.value)===Number(scrub.max)?0:Number(scrub.value);
   replayBase=performance.now();seekEvent(played);
   rootEl.querySelector('[data-live=replay]').textContent='Pause replay';return;
  }
  if(op==='issue'||op==='dismiss'){issueId=id||'';lastIssue='';editor();if(id)find('update').scrollIntoView({block:'nearest'});return}
  if(op==='import'){
   const cues=[...ctx.show.events].sort((a,b)=>a.start.localeCompare(b.start)).map(e=>({
    title:(e.start.slice(11)+' · '+e.title).slice(0,140),departments:departments.slice(1),
    seconds:Math.min(86400,Math.max(0,(Date.parse(e.end+'Z')-Date.parse(e.start+'Z'))/1000||0))}));
   if(!cues.length)return error('Add events to the booking calendar first.');
   if(confirm('Append '+cues.length+' events in warehouse time, with duration capped at one day? Protect fixed starts separately in Timing.'))await sync({op:'add',cues});
  }else if(op==='clear'||op==='pause')await sync({op:'clock',mode:op==='pause'&&!board.clock?.start?'resume':op});
  else if(op==='remove'||op==='up')await sync({op,id});
  else if(op==='ack')await sync({op,sequence:board.current.sequence});
  else if(['Standby','Go','Hold','Cancel'].includes(op)){
   const confirmEarly=op==='Go'&&board.current?.fixed>Date.now()+offset&&board.air?.id!==board.current?.id;
   if(confirmEarly&&
     !confirm('The protected start is '+dateTime(board.current.fixed)+'. Call GO early?'))return;
   if(op==='Standby'&&board.cues[0]?.path){
    const selected=timing(board,Date.now()+offset).rows[0]?.cue;
    if(!selected||!confirm('Commit the '+(board.route||'Main')+' path, discard alternatives in this block and call standby for '+selected.title+'?'))return;
   }
   await sync({op:'call',phase:op,confirmEarly});
  }
 };
 rootEl.onsubmit=async e=>{
  e.preventDefault();if(!board||lost||writing)return;
  const form=e.target,f=new FormData(form),kind=form.dataset.lv;
  if(kind==='timer')return sync({op:'clock',mode:'start',seconds:Math.round(Number(f.get('minutes'))*60)});
  if(kind==='branch')return sync({op:'route',route:f.get('route')});
  if(kind==='plan'){
   if(await sync({op:'plan',id:editing,...planData(f)})){editing='';form.hidden=true}
   return;
  }
  if(kind==='send'){
   if(scriptDirty&&scriptBase!==displayVersion)return error('Reload the latest sent copy before updating screens.');
   return sync({op:'display',mode:'send',script:f.get('script'),message:f.get('message'),recipients:f.getAll('recipient')});
  }
  if(kind==='speed')return sync({op:'display',mode:'rate',rate:Number(f.get('rate'))});
  if(kind==='update'){
   const i=board.issues.find(x=>x.id===issueId);
   if(i)await sync({op:'updateIssue',id:i.id,rev:i.rev,status:f.get('status'),assigned:f.get('assigned')??i.assigned,note:f.get('note')});
   return;
  }
  const title=f.get('title');
  const ok=await sync(kind==='add'?{op:'add',cues:[{title,departments:f.getAll('dept'),...planData(f)}]}:{op:'issue',item:f.get('item'),title});
  if(ok&&form.elements.title.value===title){
   form.elements.title.value='';
   if(kind==='add'){form.elements.speaker.value='';form.elements.fixed.value='';form.elements.minutes.value='0';form.elements.path.value=''}
  }
 };
 function releaseScreen(){
  if(enteredFullscreen&&document.fullscreenElement===find('surface'))document.exitFullscreen().catch(()=>{});
  enteredFullscreen=false;
 }
 find('screen').onclose=releaseScreen;
 if(ctx){
  find('send').oninput=dirty;
  find('seek').onchange=e=>{if(!lost)sync({op:'display',mode:'seek',word:+e.target.value})};
  find('seek').onblur=()=>{cursor=-1};
  find('scrub').oninput=e=>{stopReplay();seekEvent(+e.target.value)};
  find('tempo').onchange=()=>{played=+find('scrub').value;replayBase=performance.now()};
  find('recorder').ontoggle=()=>{if(find('recorder').open)loadEvents()};
 }
 find('role').onchange=e=>{role=e.target.value;if(ctx)ctx.ui.station=role;lastPing=0;workspace();sync()};
 const pulse=setInterval(()=>sync(),850),timer=setInterval(tick,250),capture=ctx?setInterval(sample,500):null;
 mounted.set(host,()=>{stopped=true;clearInterval(pulse);clearInterval(timer);clearInterval(capture);releaseScreen();rootEl.remove()});
 workspace();tick();sync();
}
const api={clock,timing,wordAt,render,field,close};
root.TSAVLive=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
