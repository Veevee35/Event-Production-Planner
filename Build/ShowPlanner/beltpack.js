// The companion sends operator gestures only. The parent owns the credential,
// the microphone permission, the audio graph and the booking connection.
(() => {
'use strict';
const pair=location.hash.slice(1);
const get=id=>document.getElementById('bp-'+id);
const status=get('state'),list=get('channels'),hold=get('hold'),command=get('priority'),live=get('live'),mute=get('mute');
if(!/^[a-f0-9]{32}$/.test(pair)||!window.BroadcastChannel){
  status.textContent='Open this window from Crew channels.';return;
}
window.opener=null;
const bus=new BroadcastChannel('planner-radio-'+pair);
let current=null,closed=false,pressed=false,last=performance.now();
const send=(type,data={})=>{if(!closed)bus.postMessage({type,version:current?.version,...data})};
const light=(button,on)=>button.setAttribute('aria-pressed',String(!!on));
function stop(notify){
  if(closed)return;
  if(notify)send('close');
  closed=true;
  clearInterval(beat);
  bus.close();
  list.replaceChildren();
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
function update(s){
  if(!current||s.version!==current.version)rows(s.channels);
  current=s;
  get('lamp').hidden=!s.signal&&!s.warning&&!s.pins;
  get('lamp').textContent=[s.signal,s.warning,s.pins].filter(Boolean).join(' · ');
  get('tally').hidden=!s.tally;
  get('tally').textContent=s.tally?s.tally.state+' · '+s.tally.camera:'';
  get('tally').dataset.kind=s.tally?.kind||'';
  get('name').textContent=[s.show,s.post].filter(Boolean).join(' · ');
  status.textContent=!s.ready?'Voice unavailable':s.tx?(s.priority?'PRIORITY':'MIC LIVE')+' · '+s.selected+' selected':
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
  live.textContent=s.latched?'Mute mic':'Open mic';
  live.disabled=!s.ready||!s.selected||!s.enabled||s.held;
  hold.disabled=!s.ready||!s.selected||!s.enabled||s.latched||s.priority;
  command.hidden=!s.canPriority;
  command.disabled=!s.ready||!s.selected||!s.enabled||s.latched||s.held&&!s.priority;
  light(live,s.latched);light(hold,s.held&&!s.priority);light(command,s.priority);
  get('note').textContent=s.enabled?s.status:'Enable your mic in Crew channels before talking.';
}
bus.onmessage=({data})=>{
  if(closed)return;
  last=performance.now();
  if(data.type==='closed')stop(false);
  if(data.type==='state')update(data.state);
};
mute.onclick=()=>send('mute');
live.onclick=()=>send('live');
get('dock').onclick=()=>stop(true);
function press(b){
  if(!pressed){pressed=true;send('hold',{priority:b===command})}
}
function release(){
  if(pressed){pressed=false;send('release')}
}
for(const b of [hold,command]){
  b.onpointerdown=e=>{
    if(e.button!==0||!e.isPrimary)return;
    b.setPointerCapture(e.pointerId);
    press(b);
  };
  b.oncontextmenu=e=>e.preventDefault();
  b.onpointerup=b.onpointercancel=b.onlostpointercapture=b.onblur=release;
  b.onkeydown=e=>{if(e.code==='Space'||e.key==='Enter'){e.preventDefault();if(!e.repeat)press(b)}};
  b.onkeyup=e=>{if(e.code==='Space'||e.key==='Enter'){e.preventDefault();release()}};
}
window.addEventListener('blur',release);
window.addEventListener('pagehide',()=>stop(true));
const beat=setInterval(()=>{
  if(performance.now()-last>6000){stop(true);return}
  send('pulse',{pressed});
},350);
send('ready');
})();
