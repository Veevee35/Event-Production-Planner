(() => {
'use strict';
const $=id=>document.getElementById(id);
const icons={
  qr:'M3 3h7v7H3zM14 3h7v7h-7zM3 14h7v7H3zM14 14h3v3h4v4M14 20h2m5-6v.1',
  paste:'M9 5H6a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V7a2 2 0 0 0-2-2h-3M9 3h6v4H9zM8 12h8M8 16h6',
  play:'M7 4l12 8L7 20z',mic:'M9 5a3 3 0 1 1 6 0v7a3 3 0 0 1-6 0zM5 11v1a7 7 0 0 0 14 0v-1M12 19v3',
  headset:'M3 15v-3a9 9 0 0 1 18 0v5a4 4 0 0 1-4 4h-5M3 11h4v6H3zM17 11h4v6h-4z',
  chat:'M4 4h16v12H9l-5 4zM8 8h8M8 12h5',monitor:'M2 4h20v13H2zM12 17v3M8 20h8',
  list:'M4 6h1M4 12h1M4 18h1M9 6h11M9 12h11M9 18h11',settings:'M3 7h4m4 0h10M3 17h10m4 0h4M7 5h4v4H7zM13 15h4v4h-4z',
  sliders:'M5 3v8m0 4v6M12 3v2m0 4v12M19 3v11m0 4v3M3 13h4M10 7h4M17 16h4',
  send:'M3 4l18 8-18 8 3-8zM6 12h15',lock:'M5 10h14v11H5zM8 10V7a4 4 0 0 1 8 0v3M12 14v3',bolt:'M14 2 4 14h7l-1 8 10-12h-7z'
};
const icon=name=>'<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-linecap="round" stroke-linejoin="round" stroke-width="1.9" aria-hidden="true"><path d="'+icons[name]+'"/></svg>';
for(const i of document.querySelectorAll('[data-icon]')) i.innerHTML=icon(i.dataset.icon);
$('wave').innerHTML=Array.from({length:72},(_,i)=>{
  const h=1.6+(4+27*Math.pow(Math.sin(.091*i),4))*Math.abs(Math.sin(i*1.22)+.15*Math.cos(i*3.7));
  return '<path d="M'+(i*5+2)+' '+(37-h)+' v'+(2*h)+'" stroke-linecap="round" stroke-width="2.6" stroke="'+(i>45&&i<58?'#ff9548':'#61c9ff')+'"/>';
}).join('');
const esc=v=>String(v??'').replace(/[<>&"']/g,c=>({'<':'&lt;','>':'&gt;','&':'&amp;','"':'&quot;',"'":'&#39;'}[c]));
const cache=new Map();
function html(id,markup) {
  if(cache.get(id)===markup)return false;
  cache.set(id,markup);$(id).innerHTML=markup;return true;
}
const put=(id,v)=>{$(id).textContent=String(v??'')};
const native=c=>window.Epp?.send(JSON.stringify(c));
const active=(el,v)=>el.setAttribute('aria-pressed',String(!!v));
const press=(a,label,id='',on=null,extra='')=>'<button type="button" class="chip '+extra+'" data-act="'+a+'" data-id="'+esc(id)+'"'+(on==null?'':' aria-pressed="'+!!on+'"')+'>'+esc(label)+'</button>';
const opt=(value,name)=>'<option value="'+esc(value)+'">'+esc(name)+'</option>';
let state={},device={},demo=null,tab='belt',mix=false,dm=false,mounted=false,hidden=false;
let screenOn=false,background=false,latched=false,pressed=null,pair=null,lastReason='',lastRead='',target='',toast;
let people=false,whisperPress=null,lastTap=null;
const command=c=>demo?demo.send(c):native(c);
function notice(text){
  clearTimeout(toast);
  put('notice',text);
  const parent=document.querySelector('dialog[open]')||document.body;
  parent.append($('notice'));$('notice').hidden=false;
  toast=setTimeout(()=>$('notice').hidden=true,4200);
}
function problem(msg){put('problem',msg);$('problem').hidden=!msg}
function refresh(){
  $('connect').disabled=!device.bound;
  if(state.ready) {talkbar();settings()}
}
function leave(){
  if (demo) {demo=null;receive({status:'closed'});}
  else {native({type:'leave'});receive({status:'closed'});}
}
function reset(){
  stopScan();
  if(mounted)CrewMonitor.destroy();
  mounted=background=latched=mix=dm=screenOn=people=false;pressed=whisperPress=lastTap=null;
  native({type:'keep',on:false});lastReason=lastRead=target='';tab='belt';
  for(const d of document.querySelectorAll('dialog[open]'))d.close();
  for(const id of ['indicators','thread','recipient','buses','team','returns','targets','private','rundown','device','shows','department']) $(id).replaceChildren();
  cache.clear();$('text').value='';clearPair();
  $('live').hidden=true;$('entry').hidden=false;
}
function show(name) {
  if(!state.ready)return;
  if(name!==tab){
    lastTap=null;
    if(pressed!==null || whisperPress || state.live || state.pending) silence();
  }
  tab=name;
  for(const s of $('views').children)s.hidden=s.id!==tab;
  for(const b of document.querySelectorAll('nav button'))b.setAttribute('aria-current',b.dataset.tab===tab?'page':'false');
  if(tab==='monitor'&&!hidden)CrewMonitor.show('program');else CrewMonitor.show(null);
  $('views').scrollTop=0;
  render();
  if(tab==='messages')scrollEnd();
}
function receive(next) {
  if(demo && next.status!=='connected')return;
  state=next;
  const ready=!!state.ready;
  if(!ready){
    reset();
    const busy=['connecting','choose','retrying'].includes(state.status);
    $('login').hidden=busy;$('connecting').hidden=!busy;
    put('progress',state.status==='choose'?'Choose a show':state.status==='retrying'?'Reconnecting…':'Joining crew…');
    put('why',state.reason||'Checking your booking and channel access.');
    html('shows',(state.shows||[]).map(s=>press('show',s.name,s.id,null,'wide')).join(''));
    problem(state.status==='error'?state.reason:'');
    return;
  }
  $('entry').hidden=true;$('live').hidden=false;$('offline').hidden=!demo;
  if(state.outgoing)latched=!!state.outgoing.latch;
  else if(!state.live&&!state.pending)latched=false;
  if(!mounted) {
    CrewMonitor.mount($('monitor'),{demo:!!demo,picture:!demo&&window.Epp?native:null,onComms:()=>show('belt'),onTally:()=>{if(!demo)native({type:'buzz'})}});
    mounted=true;show('belt');
  }
  if(state.reason && state.reason!==lastReason)notice(state.reason);
  lastReason=state.reason;
  render();
}
function render(){
  if(!state.ready)return;
  put('title',state.showName||'Crew station');
  put('identity',[state.user.name,state.department||state.user.role].filter(Boolean).join(' · '));
  put('link',demo?'Demo':state.latency>=0?state.latency+' ms':'Online');
  const k=state.contacts.reduce((n,p)=>n+Number(p.unread||0),0);$('unread').hidden=!k;
  let top='';
  if(state.signal)top+='<div class="row"><span>'+esc(state.signal.name)+' called</span>'+press('heard','Heard')+press('missed','Missed')+'</div>';
  if(state.ifb)top+='<div class="row"><span>IFB · '+esc(state.ifb.name)+'</span>'+press('ifb','Stop')+'</div>';
  const call=state.whisper;
  if(state.incoming?.length)top+='<div class="row"><span>Whisper from '+esc(state.incoming.map(p=>p.name).join(', '))+'</span>'+press('receiveWhispers','Turn off')+'</div>';
  if(call)top+='<div class="row call"><span>Private call · '+esc(call.name)+'<small>'+esc(call.state)+' · pauses channels</small></span>'+
    (call.state==='incoming'?press('accept','Accept',call.call)+press('decline','Decline',call.call):press('end','End',call.call,null,'danger'))+'</div>';
  if(!state.audio)top+='<div class="row alert"><span>Audio off</span>'+press('audio','Rejoin audio')+'</div>';
  if(state.current?.canAck && tab!=='cues')top+='<div class="row"><span>'+esc(state.current.phase)+' · '+esc(state.current.title)+'</span>'+press('ack','Ready',state.current.sequence)+'</div>';
  html('indicators',top);
  CrewMonitor.update({...state.tally,ifb:!!state.ifb});
  talkbar();
  if(tab==='belt')belt();
  if(tab==='cues')cues();
  if(tab==='messages')messages();
  for(const key of document.querySelectorAll('[data-whisper]')){
    const selected=state.outgoing?.peer===key.dataset.whisper;
    active(key,selected);
    key.textContent=selected?(state.pending?'Opening':state.outgoing.latch?'Latched':'Live'):'Whisper';
  }
  if($('options').open)settings();
}
function gain(name,value) {
  const percent=Math.round(100*(value??1));
  return '<label class="gain">Level<input type="range" min="0" max="100" value="'+percent+'" aria-label="'+esc(name||'Program')+' level" data-gain="'+esc(name)+'"><output>'+percent+'%</output></label>';
}
function whisperKey(person){
  if(!state.quickSupported||!state.canWhisper||!state.receiveWhispers||!state.audio||state.whisper||!person?.quickWhisper)return '';
  return '<button type="button" class="chip" data-whisper="'+esc(person.id)+'" aria-label="Whisper to '+esc(person.name)+'">Whisper</button>';
}
function belt(){
  active($('mix'),!people&&mix);
  active($('people'),people);
  $('team').hidden=!people;
  $('publicBuses').hidden=people;
  put('people',people?'Channels':state.quickSupported?'Whisper':'Crew');
  html('targets',press('multiListen',state.listen.length===state.channels.length?'Mute channels':'Listen all')+
    press('multiTalk',state.talk.length===state.channels.length?'Clear talk':'Arm all'));
  html('buses',state.channels.map(name=>{
    const on=state.talk.includes(name),hearing=state.listen.includes(name);
    const voices=state.roster.filter(x=>x.id!==state.user.id&&!x.feed&&x.talk?.includes(name)).map(x=>x.name);
    return '<div class="bcard"><div class="bus"><div><strong>'+esc(name)+'</strong><small class="'+(voices.length?'speaking':'')+'">'+
      (voices.length?esc(voices.join(', ')):state.roster.filter(p=>p.listen?.includes(name)).length+' listening')+'</small></div>'+
      press('listen',hearing?'On':'Off',name,hearing)+press('talk',on?(state.live&&!state.whisper&&!state.outgoing?'Live':'Armed'):'Off',name,on,on&&state.live&&!state.whisper&&!state.outgoing?'hot':'')+
      '</div>'+(mix?gain(name,state.volumes[name]):'')+'</div>';
  }).join('')||'<p class="empty">Ask your lead for channel access.</p>');
  put('beltHelp',state.whisper?'Finish the private call to change channel routes.':'Arm one or more Talk destinations, then hold to speak. Latch keeps the mic open until you mute it.');
  const feeds=state.roster.filter(x=>x.feed && x.id!==state.user.id);
  html('returns','<h3>Returns</h3><div class="row"><div><b>Director IFB</b><small>Allow private interruptions</small></div>'+press('ifb',state.acceptIfb?'On':'Off','',state.acceptIfb)+'</div>'+
    feeds.map(f=>'<div class="row"><div><b>'+esc(f.feed.label||'Program')+'</b><small>'+esc(f.name)+(f.feed.live?' · Live':' · Idle')+'</small></div>'+
    press('program',state.programs.includes(f.id)?'Listening':'Listen',f.id,state.programs.includes(f.id))+'</div>').join('')+
    (feeds.length?gain('',state.programGain):'<p class="sub">Program audio appears when the desk shares a feed.</p>'));
  const online=state.roster.filter(p=>p.id!==state.user.id&&!p.feed);
  const hint=!state.quickSupported?'This server supports private calls only. Calls pause channel audio.':
    state.whisper?'Finish your private call to use Whisper.':
    !state.canWhisper?'Your lead has disabled outgoing Whisper for you.':
    !state.audio?'Rejoin audio to use Whisper.':
    !state.receiveWhispers?'Turn on Whisper to talk privately.':
    'Hold Whisper to talk to one person while hearing your channels. Double-tap to latch. Tap once to mute.';
  html('team','<p class="help">'+hint+'</p>'+
    (state.quickSupported&&!state.whisper?'<div class="row"><div><b>Receive whispers</b></div>'+press('receiveWhispers',state.receiveWhispers?'On':'Off','',state.receiveWhispers)+'</div>':'')+
    '<h3>Online crew · '+online.length+'</h3>'+online.map(p=>'<div class="row"><div><b>'+esc(p.name)+'</b>'+
      (state.quickSupported&&!p.quickWhisper?'<small>Whisper unavailable</small>':'')+'</div>'+press('dm','Text',p.id)+
      (state.quickSupported?whisperKey(p):!state.whisper?press('invite','Private call',p.id):'')+'</div>').join('')+
    (!online.length?'<p class="help">Join from another station with a different key to talk.</p>':''));
}
function talkbar(){
  const call=state.whisper,privateTalk=call?.state==='active',hot=state.live||state.pending;
  const inPeople=tab==='belt'&&people&&!privateTalk;
  const locked=inPeople||!state.audio||!!(call&&!privateTalk)||(!privateTalk&&!state.talk.length);
  const to=state.outgoing?'Whisper only · '+state.outgoing.name:privateTalk?'Private call · '+call.name:inPeople&&!hot?'Mic off':state.talk.join(' + ')||'No Talk channels';
  put('destination',(state.live?'LIVE · ':state.pending?'Opening · ':'')+to);
  put('audioRoute',state.route||'');
  $('hold').disabled=locked&&!hot;$('latch').disabled=locked&&!hot;
  $('priority').hidden=!state.canPriority||!!call||!!state.outgoing||inPeople;$('priority').disabled=locked;
  put('talklabel',hot?(latched?'Mute mic':state.pending?'Opening…':'Release to mute'):!demo&&!device.mic?'Enable mic':privateTalk?'Hold for call':inPeople?'Choose a person':'Hold to talk');
  put('latchlabel',hot?'Mute':'Latch');
  $('hold').classList.toggle('hot',!!hot);$('latch').classList.toggle('hot',!!hot&&!!latched);
  $('priority').classList.toggle('hot',!!hot&&!!state.priority);
}
function silence(){pressed=whisperPress=lastTap=null;latched=false;command({type:'mic',on:false})}
function talk(latch,priority=false){
  if(!state.ready||hidden)return;
  if(state.live||state.pending){silence();return}
  if(!demo&&!device.mic){native({type:'permission'});return}
  latched=latch;
  command({type:'mic',on:true,latch,background:latch&&background,priority,call:state.whisper?.call||0});
}
for(const b of [$('hold'),$('priority')]){
  b.oncontextmenu=e=>e.preventDefault();
  b.onpointerdown=e=>{
    if(e.button!==0 || pressed!==null || !e.isPrimary)return;
    e.preventDefault();b.setPointerCapture(e.pointerId);pressed=e.pointerId;talk(false,b.id==='priority');
  };
  b.onpointerup=b.onlostpointercapture=b.onpointercancel=e=>{if(pressed===e.pointerId)silence()};
  b.onkeydown=e=>{if(e.key===' '&&!e.repeat){e.preventDefault();pressed='key';talk(false,b.id==='priority')}};
  b.onkeyup=()=>{if(pressed==='key')silence()};
}
$('latch').onclick=()=>talk(true);
window.addEventListener('blur',()=>{lastTap=null;if(pressed!==null||whisperPress)silence()});
function leaveWhisper(){
  lastTap=null;
  if(whisperPress||state.outgoing)silence();
}
function startWhisper(key,pointer){
  if(!state.ready||hidden||pressed!==null||whisperPress)return;
  const id=key.dataset.whisper;
  if(state.outgoing?.peer===id&&state.outgoing.latch){silence();return}
  if(!demo&&!device.mic){native({type:'permission'});return}
  const now=performance.now(),latch=lastTap?.id===id&&now-lastTap.end<=350;
  lastTap=null;
  whisperPress={id,pointer,start:now,latch};
  latched=latch;
  command({type:'mic',on:true,whisperTo:id,latch,background:latch&&background});
}
function releaseWhisper(pointer,cancel){
  const p=whisperPress;
  if(!p||p.pointer!==pointer)return;
  whisperPress=null;
  if(p.latch&&!cancel)return;
  silence();
  const now=performance.now();
  if(!cancel&&now-p.start<=260)lastTap={id:p.id,end:now};
}
// Capture on the stable view. Roster updates can replace a held button.
const views=$('views');
views.addEventListener('pointerdown',e=>{
  const key=e.target.closest('[data-whisper]');
  if(!key||!e.isPrimary||e.button!==0)return;
  e.preventDefault();views.setPointerCapture(e.pointerId);
  startWhisper(key,e.pointerId);
});
for(const type of ['pointerup','lostpointercapture','pointercancel'])
  views.addEventListener(type,e=>releaseWhisper(e.pointerId,type!=='pointerup'));
views.addEventListener('contextmenu',e=>{if(e.target.closest('[data-whisper]'))e.preventDefault()});
views.addEventListener('keydown',e=>{
  const key=e.target.closest('[data-whisper]');
  if(!key||![' ','Enter'].includes(e.key))return;
  e.preventDefault();if(!e.repeat)startWhisper(key,e.key);
});
window.addEventListener('keyup',e=>releaseWhisper(e.key,false));
function scrollEnd(){requestAnimationFrame(()=>{if(tab==='messages')$('views').scrollTop=$('views').scrollHeight})}
function messages(){
  const people=state.contacts,peer=people.find(p=>p.id===state.peer);
  let id=dm?state.peer:state.channel;
  const name=dm?peer?.name:id;
  if(target!==String(dm)+id){$('text').value='';target=String(dm)+id}
  active($('direct'),dm);active($('groups'),!dm);
  put('count',dm?people.length+' contacts':state.channels.length+' channels');
  html('recipient',dm?opt('','Choose an individual')+people.map(p=>opt(p.id,p.name+(p.unread?' ('+p.unread+')':''))).join(''):
    state.channels.map(n=>opt(n,n)).join(''));
  $('recipient').value=id||'';
  const online=dm&&state.roster.find(p=>p.id===id);
  html('private',dm&&peer?'<div class="row"><div><b>'+esc(name)+'</b><small>Direct · '+(online?'Online':'Offline')+'</small></div>'+
    whisperKey(online)+'</div>'+
    (online&&!state.whisper&&state.canWhisper&&!state.outgoing&&!state.incoming?.length?'<div class="flex"><span class="sub">A private call pauses your channels.</span>'+press('invite','Private call',id)+'</div>':''):'');
  const rows=dm?state.thread:state.messages;
  const moved=html('thread',rows.map(m=>'<div class="message '+(m.user===state.user.id?'mine':'')+'"><small>'+esc(m.author)+' · '+
    esc(new Date(m.at).toLocaleTimeString([],{hour:'2-digit',minute:'2-digit'}))+'</small>'+esc(m.text)+'</div>').join('')||
    '<div class="empty">'+(id?'No messages yet.':'Choose a conversation above.')+'</div>');
  $('text').placeholder=name?'Message '+name:'Message';
  $('text').disabled=$('send').disabled=!name;
  if(moved)scrollEnd();
  const seq=rows[rows.length-1]?.seq;
  if(dm&&peer?.unread&&seq>=peer.last&&!hidden&&lastRead!==id+':'+seq){
    lastRead=id+':'+seq;command({type:'read',peer:id});
  }
}
$('recipient').onchange=e=>{leaveWhisper();command(dm?{type:'thread',peer:e.target.value}:{type:'chat',channel:e.target.value})};
$('groups').onclick=()=>{leaveWhisper();dm=false;messages()};
$('direct').onclick=()=>{dm=true;messages()};
$('composer').onsubmit=e=>{
  e.preventDefault();
  const text=$('text').value.trim();if(!text||!state.ready)return;
  command(dm?{type:'direct',peer:state.peer,text}:{type:'message',channel:state.channel,text});
  $('text').value='';scrollEnd();
};
function cues(){
  const c=state.current;
  const roles=['Stage','Camera','Audio','Lighting','Video','Warehouse'];
  if(['admin','planner'].includes(state.user.role))roles.push('Director');
  html('department',opt('','Choose your station')+roles.map(r=>opt(r,r)).join(''));
  $('department').value=state.department||'';
  const detail=v=>'<h2>'+esc(v.title)+'</h2><small>'+esc((v.departments||[]).join(' · '))+'</small>';
  html('rundown','<h3>Current call</h3>'+(c?'<div class="cue now '+(c.phase==='Go'?'go':'')+'"><div class="phase">'+esc(c.phase)+'</div>'+
    detail(c)+(c.canAck?press('ack','Acknowledge ready',c.sequence,null,'primary wide'):c.answer?'<p class="speaking">'+esc(c.answer)+'</p>':'')+'</div>':
    '<p class="help">Waiting for the caller.</p>')+(demo?press('advance',c.phase==='Standby'?'Simulate GO':'Next cue','',null,'wide'):'')+
    '<h3>Up next</h3>'+state.cues.map((v,i)=>'<div class="row"><span class="sub">'+String(i+1).padStart(2,'0')+'</span><div><b>'+esc(v.title)+'</b><small>'+esc((v.departments||[]).join(' · '))+'</small></div></div>').join('')+
    (state.cues.length?'':'<p class="help">End of rundown</p>'));
}
$('department').onchange=e=>{if(e.target.value) command({type:'department',value:e.target.value})};
$('people').onclick=()=>{leaveWhisper();people=!people;views.scrollTop=0;render()};
$('mix').onclick=()=>{leaveWhisper();mix=people||!mix;people=false;render()};
function settings(){
  const row=(title,sub,action,label,on)=>'<div class="row"><div><b>'+esc(title)+'</b><small>'+esc(sub)+'</small></div>'+press(action,label,'',on)+'</div>';
  html('device','<p class="help">'+esc([state.user?.name,state.route,device.battery>=0?device.battery+'% battery':''].filter(Boolean).join(' · '))+'</p>'+
    (demo?'<p class="hint">Rehearsal uses simulated calls. Join a real room to use the mic.</p>':
      (!device.mic?row('Microphone','Starts muted','permission','Enable'):'' )+
      row('Speakerphone','Use a headset for intercom','speaker',state.speaker?'On':'Off',!!state.speaker)+
      (!device.bluetooth?row('Bluetooth','Allow headset selection','bluetooth','Allow'):'')+
      (!device.alerts?row('Notifications','Show mute and disconnect','alerts','Allow'):'')+
      row('Locked-screen talk','When on, Latch stays live after locking. Hold always releases.','background',background?'On':'Off',background))+
      row('Keep display on','While this app is visible','keep',screenOn?'On':'Off',screenOn));
  put('disconnect',demo?'Exit rehearsal':'Disconnect');
}
$('settings').onclick=()=>{if(state.live||state.pending)silence();settings();$('options').showModal()};
$('done').onclick=()=>$('options').close();
$('licenses').onclick=async()=>{
  const text=await (await fetch('licenses.txt')).text();
  $('legal').querySelector('pre').textContent=text;$('legal').showModal();
};
$('closeLegal').onclick=()=>$('legal').close();
for(const b of document.querySelectorAll('.leave'))b.onclick=leave;
document.addEventListener('click',e=>{
  const b=e.target.closest('button');if(!b)return;
  if(b.dataset.tab){show(b.dataset.tab);return}
  const type=b.dataset.act,id=b.dataset.id;
  if(!type)return;
  if(type==='show'){command({type,id});return}
  if(!state.ready)return;
  switch(type){
    case 'listen':case 'talk':
      if(state.whisper)return notice('Finish the private call to change routing.');
      command({type,channel:id,on:!state[type].includes(id)});break;
    case 'multiListen':case 'multiTalk':{
      if(state.whisper)return notice('Finish the private call to change routing.');
      const mode=type==='multiTalk'?'talk':'listen',on=state[mode].length!==state.channels.length;
      const names=state.channels.filter(v=>state[mode].includes(v)!==on);
      if(demo){for(const channel of names)command({type:mode,channel,on})}
      else command({type:mode+'All',on});
      break;
    }
    case 'receiveWhispers':leaveWhisper();command({type,on:!state.receiveWhispers});break;
    case 'program':command({type,peer:id,on:!state.programs.includes(id)});break;
    case 'ifb':command({type,on:!state.acceptIfb});break;
    case 'speaker':command({type,on:!state.speaker});break;
    case 'permission':case 'bluetooth':case 'alerts':native({type});break;
    case 'background':
      if(!background&&!device.alerts){native({type:'alerts'});notice('Allow notifications, then enable locked-screen talk.');return}
      background=!background;if(!background)silence();settings();break;
    case 'keep':screenOn=!screenOn;native({type,on:screenOn});settings();break;
    case 'dm':dm=true;command({type:'thread',peer:id});show('messages');break;
    case 'invite':command({type:'whisper',op:'invite',peer:id});break;
    case 'accept':case 'decline':case 'end':command({type:'whisper',op:type,call:Number(id)});break;
    case 'heard':case 'missed':command({type:'confirmSignal',heard:type==='heard',code:state.signal?.code});break;
    case 'ack':command({type,sequence:id});break;
    case 'advance':if(!command({type}))notice('End of rehearsal.');break;
    case 'audio':command({type});break;
  }
});
document.addEventListener('input',e=>{
  const r=e.target;if(r.dataset.gain!==undefined)r.nextElementSibling.textContent=r.value+'%';
});
document.addEventListener('change',e=>{
  const r=e.target;if(r.dataset.gain!==undefined)command({type:'gain',channel:r.dataset.gain,value:r.value/100});
});
let awaitingPaste=false;
function clearPair(){
  pair=null;awaitingPaste=false;
  put('pairHost','');put('pairTrust','');
  $('paired').hidden=$('clearPair').hidden=true;
  $('entryMethods').hidden=$('address').disabled=$('key').disabled=false;
  $('key').value='';
}
$('clearPair').onclick=()=>{clearPair();problem('')};
function reviewPair(text,fromEmail){
  clearPair();problem('');
  try{
    if(typeof text!=='string'||text.length>32768)throw Error();
    if(fromEmail){
      // Keep just the code. Undo plain-text wrapping and quoted reply prefixes
      // inside long keys and certificate lines without changing valid JSON.
      const first=text.indexOf('{'),last=text.lastIndexOf('}');
      if(first<0||last<=first)throw Error();
      text=text.slice(first,last+1).replace(/[ \t]*(?:\r\n?|\n|\u2028|\u2029)(?:[ \t]*>)*[ \t]*/g,'');
    }
    if(text.length>8192)throw Error();
    let {crew,origin,key,show='',cert=''}=JSON.parse(text);
    if(fromEmail){
      // Some mail apps turn a soft wrap into a space when copying text.
      const compact=value=>typeof value==='string'?value.replace(/[\t \u00a0\u200b]/g,''):value;
      key=compact(key);cert=compact(cert);
    }
    if(crew!==1||typeof origin!=='string'||origin.length>255||
      !(origin.startsWith('https://')||origin==='http://127.0.0.1:8793')||
      new URL(origin).origin!==origin||typeof key!=='string'||!/^[a-zA-Z0-9_-]{43}$/.test(key)||
      typeof show!=='string'||show.length>2000||typeof cert!=='string'||cert.length>4096)throw Error();
    if(cert&&(!/^https:\/\/[0-9.]+:[0-9]{1,5}$/.test(origin)||!/^[a-zA-Z0-9+/]+={0,2}$/.test(cert)||!atob(cert)))throw Error();
    pair={origin,key,show,cert};
    // Only the host enters the visible form. Explicit Connect is required.
    put('pairHost',origin);
    put('pairTrust',cert?'This invitation includes a certificate for this server.':
      origin.startsWith('https:')?'HTTPS connection':'USB connection to this computer');
    $('entryMethods').hidden=$('address').disabled=$('key').disabled=true;
    $('paired').hidden=$('clearPair').hidden=false;
    $('connect').scrollIntoView({block:'nearest'});
  }catch{
    problem(fromEmail?'Copy one complete invitation from your crew lead and try again. You can also paste it into Crew access key.':
      'Scan an EPP Crew pairing code from your crew lead.');
  }
}
$('pastePair').onclick=()=>{
  clearPair();problem('');awaitingPaste=true;
  native({type:'pastePair'});
};
$('key').addEventListener('paste',e=>{
  const text=e.clipboardData?.getData('text/plain')||'';
  if(text.includes('{')){
    e.preventDefault();reviewPair(text,true);
  }
});
$('login').onsubmit=e=>{
  e.preventDefault();problem('');
  if(pair){
    native({type:'join',...pair});clearPair();return;
  }
  const origin=$('address').value.trim().replace(/\/$/,''),key=$('key').value.trim();
  let u;try{u=new URL(origin)}catch{}
  if(!u||u.username||u.password||u.search||u.hash||u.pathname!=='/'||
    (u.protocol!=='https:'&&!/^http:\/\/127\.0\.0\.1:[0-9]{1,5}$/.test(origin)))
    return problem('Use the HTTPS server address and port without a path.');
  if(!/^[a-zA-Z0-9_-]{43}$/.test(key))return problem('Check your private 43-character access key.');
  native({type:'join',origin,key,show:'',cert:''});clearPair();
};
$('demo').onclick=()=>{reset();problem('');demo=CrewDemo(receive);demo.publish()};
let stream,scanId=0;
function stopScan(){
  ++scanId;
  stream?.getTracks().forEach(t=>t.stop());stream=null;
  $('camera').srcObject=null;
  if($('scanner').open)$('scanner').close();
}
$('scanner').addEventListener('cancel',stopScan);
$('cancelCamera').onclick=stopScan;
$('scan').onclick=async()=>{
  stopScan();clearPair();problem('');
  const id=scanId,video=$('camera');
  $('scanner').showModal();
  try{
    const acquired=await navigator.mediaDevices.getUserMedia({video:{facingMode:{ideal:'environment'},width:{ideal:1280},height:{ideal:720}},audio:false});
    if(id!==scanId){acquired.getTracks().forEach(t=>t.stop());return}
    stream=acquired;video.srcObject=stream;await video.play();
    const canvas=document.createElement('canvas'),ctx=canvas.getContext('2d',{willReadFrequently:true});
    const scan=()=>{
      if(id!==scanId)return;
      const size=Math.min(video.videoWidth,video.videoHeight);
      if(!size){setTimeout(scan,150);return}
      canvas.height=canvas.width=size;
      ctx.drawImage(video,(video.videoWidth-size)/2,(video.videoHeight-size)/2,size,size,0,0,size,size);
      const code=jsQR(ctx.getImageData(0,0,size,size).data,size,size,{inversionAttempts:'dontInvert'});
      if(!code){setTimeout(scan,175);return}
      stopScan();
      reviewPair(code.data,false);
    };
    scan();
  }catch{if(scanId===id){stopScan();problem('Camera unavailable. Check camera permission or enter the details manually.')}}
};
window.crew={
  pasted(text){
    if(awaitingPaste&&!hidden&&!state.ready&&!$('login').hidden)reviewPair(text,true);
  },
  receive,notice,device(d){device=d;refresh()},
  disconnected(){if(!demo)receive({status:'error',reason:'Connection closed. Join again.'})},
  visibility(visible){
    hidden=!visible;
    if(!visible){
      awaitingPaste=false;lastTap=null;
      if(pressed!==null||whisperPress||(!background&&(state.live||state.pending)))silence();
      if(stream)stopScan();
      if(mounted)CrewMonitor.show(null);
    }else if(tab==='monitor'&&mounted)CrewMonitor.show('program');
  },
  back(){
    if(pair){clearPair();return}
    if($('scanner').open){stopScan();return}
    if($('legal').open){$('legal').close();return}
    if($('options').open){$('options').close();return}
    if(tab==='monitor'&&CrewMonitor.back())return;
    if(state.ready&&tab!=='belt'){show('belt');return}
    if(demo||$('login').hidden&&!state.ready){leave();return}
    native({type:'hide'});
  }
};
setInterval(()=>{if(!hidden)native({type:'refresh'})},60000);
native({type:'refresh'});
})();
