// The companion sends operator gestures only. The parent owns the credential,
// the microphone permission, the audio graph and the booking connection.
(() => {
'use strict';
const pair=location.hash.slice(1);
const get=id=>document.getElementById('bp-'+id);
const status=get('state'),list=get('channels'),hold=get('hold'),command=get('priority'),live=get('live'),mute=get('mute');
const mic=get('mic'),chat=get('chat'),peers=get('peers'),keys=new Map();
if(!/^[a-f0-9]{32}$/.test(pair)||!window.BroadcastChannel){
  status.textContent='Open this window from Crew channels.';return;
}
window.opener=null;
const bus=new BroadcastChannel('planner-radio-'+pair);
let current=null,closed=false,pressed=false,last=performance.now(),lastTap=null;
const send=(type,data={})=>{if(!closed)bus.postMessage({type,version:current?.version,...data})};
const light=(button,on)=>button.setAttribute('aria-pressed',String(!!on));
function stop(notify){
  if(closed)return;
  if(notify)send('close');
  closed=true;
  clearInterval(beat);
  bus.close();
  list.replaceChildren();peers.replaceChildren();keys.clear();
  get('whisper').hidden=true;
  get("lamp").hidden=get("tally").hidden=true;
  status.classList.remove('bp-hot');
  status.textContent='Disconnected. Reopen from Crew channels.';
  get('note').textContent=get('name').textContent='';
  for(const button of document.querySelectorAll('button'))button.disabled=true;
}
function rows(channels){
  list.replaceChildren();
  for(const {name} of channels){
    const row=document.createElement('div'),text=document.createElement('div');
    row.className='bp-row';
    text.append(document.createElement('b'),document.createElement('small'));
    text.firstChild.textContent=name;
    row.append(text);
    for(const bus of ['listen','talk']){
      const b=document.createElement('button');
      b.className='bp-'+bus;
      b.textContent=bus==='talk'?'Talk':'Listen';
      b.setAttribute('aria-label',b.textContent+' '+name);
      b.onclick=()=>send(bus,{name});
      row.append(b);
    }
    list.append(row);
  }
}
function whisperKeys(s){
  get('whisper').hidden=!s.peers.length;
  get('hint').textContent=!s.enabled?'Enable your mic to Whisper.':s.muted?'Unmute sound to Whisper.':
    !s.quickReady?'Check Whisper settings in Crew channels.':'Hold to talk privately. Double-click to latch. Tap again to stop.';
  for(const [id,key] of keys)if(!s.peers.some(m=>m.id===id)){
    if(pressed===key)release();
    keys.delete(id);key.remove();
  }
  for(const {id,name} of s.peers){
    let key=keys.get(id);
    if(!key){
      key=document.createElement('button');
      key.title='Hold to Whisper. Double-click or press Enter to latch.';
      bindPress(key,id);peers.append(key);keys.set(id,key);
    }
    if(key.textContent!==name){
      key.textContent=name;
      key.setAttribute('aria-label','Whisper to '+name);
    }
    key.disabled=!s.quickReady;
    light(key,id===s.quick);
  }
}
function update(s){
  if(!current||s.version!==current.version)rows(s.channels);
  current=s;
  chat.disabled=!s.ready;
  whisperKeys(s);
  get('lamp').hidden=!s.signal&&!s.warning&&!s.pins;
  get('lamp').textContent=[s.signal,s.warning,s.pins].filter(Boolean).join(' · ');
  get('tally').hidden=!s.tally;
  get('tally').textContent=s.tally?s.tally.state+' · '+s.tally.camera:'';
  get('tally').dataset.kind=s.tally?.kind||'';
  get('name').textContent=[s.show,s.post].filter(Boolean).join(' · ');
  status.textContent=!s.ready?'Voice unavailable':s.quick?s.quickStatus:s.tx?(s.priority?'PRIORITY':'MIC LIVE')+' · '+s.selected+' selected':
    s.held||s.latched?'Opening microphone…':s.enabled?'Mic ready · Muted':'Mic off';
  status.classList.toggle('bp-hot',s.tx);
  for(const [i,c] of s.channels.entries()){
    const row=list.children[i];
    row.classList.toggle('bp-air',!!c.speaking.length);
    const silent=c.muted||s.muted;
    row.querySelector('small').textContent=[silent?'Muted':'',c.speaking.join(', ')].filter(Boolean).join(' · ');
    const [listen,talk]=row.querySelectorAll('button');
    for(const b of [listen,talk])b.disabled=!s.ready;
    light(listen,c.listen&&!silent);light(talk,c.talk);
    listen.textContent=c.listen&&silent?'Muted':'Listen';
  }
  mute.textContent=s.muted?'Unmute':'Mute sound';
  mute.disabled=!s.ready;
  mic.textContent=s.openingMic?'Starting mic…':s.enabled?'Disable mic':'Enable mic';
  mic.disabled=!s.ready||s.openingMic;
  live.textContent=s.latched?'Mute mic':'Latch mic';
  const blocked=!s.ready||!s.selected||!s.enabled||!!s.quick;
  live.disabled=blocked||s.held;
  hold.disabled=blocked||s.latched||s.priority;
  command.hidden=!s.canPriority;
  command.disabled=blocked||s.latched||s.held&&!s.priority;
  light(live,s.latched);light(hold,s.held&&!s.priority);light(command,s.priority);
  get('note').textContent=s.notice||(!s.quick&&s.quickStatus)||(!s.enabled?'Listening only until you enable the mic.':
    !s.selected?'Select Talk beside one or more channels.':s.status);
}
bus.onmessage=({data})=>{
  if(closed)return;
  last=performance.now();
  if(data.type==='closed')stop(false);
  if(data.type==='state')update(data.state);
};
mic.onclick=()=>send('mic');
chat.onclick=()=>{send('chat');stop(false)};
mute.onclick=()=>send('mute');
live.onclick=()=>send('live');
get('dock').onclick=()=>stop(true);
function release(){
  if(pressed){pressed=false;send('release')}
}
function loseFocus(){
  lastTap=null;release();send('blur');
}
function bindPress(b,peer){
  let down=0;
  function press(latch){
    if(pressed)return;
    pressed=b;lastTap=null;down=performance.now();
    if(peer)send('whisper',{peer,latch});
    else send('hold',{priority:b===command});
  }
  b.onpointerdown=e=>{
    if(e.button!==0||!e.isPrimary||pressed)return;
    b.setPointerCapture(e.pointerId);
    press(!!peer&&lastTap?.button===b&&performance.now()-lastTap.at<350);
  };
  b.oncontextmenu=e=>e.preventDefault();
  b.onpointerup=e=>{
    if(!e.isPrimary||pressed!==b)return;
    if(peer&&performance.now()-down<300)lastTap={button:b,at:performance.now()};
    release();
  };
  b.onpointercancel=loseFocus;
  b.onlostpointercapture=b.onblur=()=>{if(pressed===b)release()};
  b.onkeydown=e=>{if(e.code==='Space'||e.key==='Enter'){e.preventDefault();if(!e.repeat)press(e.key==='Enter')}};
  b.onkeyup=e=>{if((e.code==='Space'||e.key==='Enter')&&pressed===b){e.preventDefault();release()}};
}
bindPress(hold);bindPress(command);
window.addEventListener('blur',loseFocus);
document.addEventListener('visibilitychange',()=>{if(document.hidden)loseFocus()});
window.addEventListener('pagehide',()=>stop(true));
const beat=setInterval(()=>{
  if(performance.now()-last>6000){stop(true);return}
  send('pulse',{pressed:!!pressed});
},350);
send('ready');
})();
