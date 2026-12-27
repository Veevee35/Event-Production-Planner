// Booking-scoped crew communications. No access keys, messages or recordings
// are saved by this client. Keep its lifetime independent of Operations redraws.
(() => {
'use strict';
const channels=['Production','Audio','Lighting','Video','Stage','Warehouse'];
let active;
function set(session,show){
  const allowed=show?.id&&session?.key&&['admin','planner','technician','warehouse'].includes(session.user?.role);
  if(allowed&&active?.matches(session,show)){active.rename(show.name);return}
  active?.destroy();active=null;
  if(allowed)active=create(session,show.id,show.name);
}
function create({origin=location.origin,key,user},show,name){
  const root=document.createElement('aside');
  root.id='crew-radio';
  root.setAttribute('aria-label','Crew channels');
  root.innerHTML=`
    <button type="button" class="rc-launch" aria-controls="rc-panel" aria-expanded="false">
      <svg width="20" height="20" viewBox="0 0 20 20" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" aria-hidden="true">
        <path d="M2 8v4M6 5v10M10 2v16M14 6v8M18 8v4"/></svg>
      <span>Crew channels</span><b hidden></b>
    </button>
    <section id="rc-panel" hidden>
      <div class="rc-top">
        <div><strong>Crew channels</strong><div class="rc-show"></div></div>
        <button type="button" class="rc-collapse" aria-label="Minimize crew channels" title="Minimize">−</button>
      </div>
      <div class="rc-row">
        <select class="rc-channel" aria-label="Crew channel"></select>
        <button class="rc-join" type="button">Join</button>
      </div>
      <div class="rc-state" role="status"></div>
      <div class="rc-room" hidden>
        <details><summary></summary><div class="rc-people"></div></details>
        <div class="rc-voice">
          <div class="rc-row">
            <button class="rc-listen" type="button">Join voice</button>
            <button class="rc-mute" type="button" hidden>Mute sound</button>
          </div>
          <div class="rc-row" hidden>
            <button class="rc-mic" type="button">Enable mic</button>
            <button class="rc-ptt" type="button" aria-pressed="false" disabled>Hold to talk</button>
          </div>
          <div class="rc-floor" role="status"></div>
        </div>
        <div class="rc-log" role="log" tabindex="0" aria-label="Recent channel messages" aria-relevant="additions"></div>
        <form class="rc-row" autocomplete="off">
          <input class="rc-text" aria-label="Channel message" placeholder="Message crew" maxlength="1000" required>
          <button type="submit" class="rc-send">Send</button>
        </form>
      </div>
      <div class="rc-error" role="alert"></div>
    </section>`;
  document.body.append(root);
  const find=s=>root.querySelector(s);
  const launch=find('.rc-launch'),panel=find('section'),room=find('.rc-room'),channel=find('select'),join=find('.rc-join'),
        state=find('.rc-state'),alert=find('.rc-error'),log=find('.rc-log'),input=find('input'),submit=find('.rc-send'),
        listen=find('.rc-listen'),mute=find('.rc-mute'),mic=find('.rc-mic'),ptt=find('.rc-ptt'),floor=find('.rc-floor');
  const rename=value=>{find('.rc-show').textContent=value};
  rename(name);
  for(const value of channels)channel.add(new Option(value,value));
  const drafts=new Map(),seen=new Set();
  let ws,retry,attempt=0,deadline,joined=false,ready=false,pending=false,unread=0;
  let voice,openingMic=false,held=false,tx=0,token=0,speaker=null,muted=false,starting=false;
  function status(message){
    state.textContent=message;
    root.classList.toggle('rc-ready',ready);
    launch.querySelector('span').textContent=joined?channel.value+(ready?(voice?' · Voice':' · Chat'):' · Offline'):'Crew channels';
    launch.querySelector('b').hidden=!unread;
    launch.querySelector('b').textContent=unread;
    room.hidden=!joined;
    join.textContent=joined?'Leave':'Join';
    input.readOnly=pending;
    submit.disabled=!ready||pending;
    listen.disabled=!ready||starting;
    listen.textContent=voice?'Leave voice':starting?'Starting…':'Join voice';
    mute.hidden=mic.parentElement.hidden=!voice;
    mute.textContent=muted?'Unmute sound':'Mute sound';
    mic.textContent=openingMic?'Waiting…':voice?.mic?'Disable mic':'Enable mic';
    mic.disabled=openingMic;
    const self=speaker?.id===user.id;
    ptt.disabled=!voice?.mic||!!speaker&&!self;
    ptt.textContent=tx?'On air · Release':held?'Connecting…':'Hold to talk';
    ptt.setAttribute('aria-pressed',String(!!tx));
    floor.textContent=speaker?(self?'You are speaking':speaker.name+' is speaking')+(muted?' · Sound muted':''):
      !voice?'Join voice to listen. Your mic starts off.':!voice.mic?'Enable your mic for push-to-talk.':
      'Hold the button or focus it and hold Space.';
  }
  const update=()=>status(state.textContent);
  function toggle(open){
    release();
    launch.hidden=open;panel.hidden=!open;
    launch.setAttribute('aria-expanded',String(open));
    if(open){unread=0;log.scrollTop=log.scrollHeight;channel.focus()}
    else launch.focus();
    update();
  }
  launch.onclick=()=>toggle(true);
  find('.rc-collapse').onclick=()=>toggle(false);
  root.onkeydown=e=>{if(e.key==='Escape'&&!panel.hidden)toggle(false)};
  function send(payload){
    if(!ready||ws?.readyState!==WebSocket.OPEN)return false;
    ws.send(JSON.stringify(payload));
    return true;
  }
  function add(message,history=false){
    const mine=message.user===user.id;
    if(mine&&drafts.get(channel.value)?.id===message.id){
      pending=false;drafts.delete(channel.value);
      input.value='';alert.textContent='';update();
    }
    if(seen.has(message.seq))return;
    const scroll=history||mine||log.scrollHeight-log.scrollTop-log.clientHeight<45;
    const line=document.createElement('div'),author=document.createElement('strong'),stamp=document.createElement('time');
    const when=new Date(message.at);
    line.dataset.seq=message.seq;
    author.textContent=mine?'You':message.author;
    stamp.textContent=when.toLocaleTimeString([],{hour:'2-digit',minute:'2-digit'});
    stamp.title=when.toLocaleString();
    line.append(author,stamp,document.createElement('br'),document.createTextNode(message.text));
    line.classList.toggle('rc-own',mine);
    // History and live events may overlap when reconnecting.
    const before=log.lastChild&&Number(log.lastChild.dataset.seq)>message.seq?
      Array.from(log.children).find(n=>Number(n.dataset.seq)>message.seq):null;
    log.insertBefore(line,before||null);
    seen.add(message.seq);
    if(log.childElementCount>150){
      seen.delete(Number(log.firstChild.dataset.seq));log.firstChild.remove();
    }
    if(!history&&!mine&&panel.hidden){unread++;update()}
    if(scroll)log.scrollTop=log.scrollHeight;
  }
  function draft(){
    const text=input.value;
    if(!text)drafts.delete(channel.value);
    else if(drafts.get(channel.value)?.text!==text)drafts.set(channel.value,{text,id:crypto.randomUUID()});
  }
  input.oninput=draft;
  find('form').onsubmit=e=>{
    e.preventDefault();
    if(!ready||pending||!input.value.trim())return;
    draft();
    const msg=drafts.get(channel.value);
    if(send({type:'message',id:msg.id,text:msg.text.trim()})){
      pending=true;alert.textContent='';update();
    }
  };
  function watch(delay){
    clearTimeout(deadline);
    deadline=setTimeout(reconnect,delay);
  }
  function receive(data){
    if(data instanceof ArrayBuffer){
      if(voice&&!muted&&data.byteLength===640&&voice.ctx.state==='running')voice.push(data);
      return;
    }
    const msg=JSON.parse(data);
    switch(msg.type){
      case 'ready':
        watch(30000);attempt=0;ready=true;
        log.replaceChildren();seen.clear();
        status('Connected');
        for(const m of msg.messages)add(m,true);
        if(drafts.get(channel.value)?.id&&input.value)alert.textContent='Draft kept. Press Send when ready.';
        break;
      // Browser code cannot see WebSocket ping frames. The server sends a
      // pulse every ten seconds so an interrupted Wi-Fi link cannot hang chat.
      case 'pulse':watch(30000);break;
      case 'roster':{
        speaker=msg.members.find(m=>m.id===msg.speaker);
        find('summary').textContent=msg.members.length+' online · '+msg.members.filter(m=>m.listening).length+' in voice';
        find('.rc-people').textContent=msg.members.map(m=>m.name+(m.listening?' (voice)':'')).join(', ');
        if(held&&speaker?.id===user.id&&voice?.mic&&!tx){
          tx=++token;
          voice.mic.enabled=true;
          // The native bridge submits PCM directly. Do not send silence from
          // an unconnected ScriptProcessor alongside the Windows mic.
          if(!voice.mic.native)voice.push({token:tx});
        }else if(tx&&speaker?.id!==user.id)release();
        update();
        break;
      }
      case 'message':add(msg.message);break;
      case 'error':
        if(msg.request==='message')pending=false;
        if(msg.request==='talk')release();
        alert.textContent=msg.message;update();break;
    }
  }
  function open(){
    clearTimeout(retry);
    alert.textContent='';joined=true;
    status(attempt?'Reconnecting…':'Connecting…');
    const url=new URL('/channels',origin);
    url.protocol=url.protocol==='https:'?'wss:':'ws:';
    let current;
    try{current=new WebSocket(url)}
    catch{leave('Cannot open live channels. Check the server address and certificate.');return}
    ws=current;
    ws.binaryType='arraybuffer';
    watch(12000);
    ws.onopen=()=>{
      if(current===ws)current.send(JSON.stringify({type:'join',show,channel:channel.value,key}));
    };
    ws.onmessage=e=>{if(current===ws)receive(e.data)};
    ws.onclose=e=>{
      if(current!==ws)return;
      if(e.code===4003||e.code===4004){
        if(e.code===4003){drafts.clear();input.value=''}
        leave(e.code===4003?'Access ended. Check your sign-in and booking.':'Channel opened on another device.');
        return;
      }
      reconnect();
    };
  }
  function reconnect(){
    if(!joined)return;
    disconnect();
    const seconds=Math.min(20,2**Math.min(attempt++,5));
    status('Offline · Retrying in '+seconds+'s. Rejoin voice after reconnecting.');
    retry=setTimeout(open,seconds*1000+Math.random()*300);
  }
  function disconnect(){
    clearTimeout(retry);clearTimeout(deadline);
    ready=false;pending=false;closeVoice();
    if(ws){ws.close();ws=null}
    speaker=null;
    find('summary').textContent='Waiting for crew list';
    find('.rc-people').textContent='';
  }
  function leave(message='Choose a channel and join the crew chat.'){
    disconnect();joined=false;unread=attempt=0;
    log.replaceChildren();alert.textContent='';
    status(message);
  }
  join.onclick=()=>joined?leave():open();
  channel.onchange=()=>{
    const reconnect=joined;
    leave();
    input.value=drafts.get(channel.value)?.text||'';
    if(reconnect)open();
  };

  // Audio is opt-in and can never start transmitting on a network reconnect.
  function write(pcm,id){
    if(tx&&tx===id&&held&&ready&&ws?.readyState===WebSocket.OPEN&&ws.bufferedAmount<3200)ws.send(pcm);
  }
  async function startVoice(){
    alert.textContent='';starting=true;muted=false;update();
    let current;
    try{
      const ctx=new AudioContext({latencyHint:'interactive'});
      current=voice={ctx,push:()=>{}};
      await ctx.resume();
      if(current!==voice)return;
      if(ctx.audioWorklet){
        try{
          await ctx.audioWorklet.addModule('/channel-audio.js');
          if(current!==voice)return;
          const node=new AudioWorkletNode(ctx,'planner-voice',{outputChannelCount:[1],channelCount:1,channelCountMode:'explicit'});
          node.port.onmessage=e=>write(e.data.pcm,e.data.token);
          current.node=node;
          current.push=data=>node.port.postMessage(data);
        }catch{ /* Older embedded browsers may expose only part of AudioWorklet. */ }
      }
      if(current!==voice)return;
      if(!current.node){
        const io=new TSAVRadioAudio(ctx.sampleRate,write);
        current.node=ctx.createScriptProcessor(1024,1,1);
        current.node.onaudioprocess=e=>io.process(e.inputBuffer.getChannelData(0),e.outputBuffer.getChannelData(0));
        current.push=data=>io.receive(data);
      }
      current.node.connect(ctx.destination);
      if(!send({type:'listen',on:true}))throw Error();
      starting=false;update();
    }catch{
      if(current&&current!==voice)return;
      closeVoice();alert.textContent='Voice unavailable. Check audio output and browser support. Chat is still available.';
    }
  }
  function closeMic(){
    release();
    voice?.mic?.stop();
    if(voice)voice.mic=null;
    openingMic=false;update();
  }
  function closeVoice(){
    closeMic();
    if(voice){
      send({type:'listen',on:false});
      voice.node?.disconnect();
      voice.ctx.close().catch(()=>{});
      voice=null;
    }
    starting=false;update();
  }
  listen.onclick=()=>voice?closeVoice():startVoice();
  mute.onclick=()=>{
    muted=!muted;
    voice.push({clear:true});
    if(!muted)voice.ctx.resume().catch(()=>{});
    update();
  };
  async function enableMic(){
    const current=voice;
    openingMic=true;alert.textContent='';update();
    const failed=()=>{
      if(voice===current){
        closeMic();
        alert.textContent='Mic unavailable. Check input permissions and the selected device. You can still listen.';
      }
    };
    try{
      let source;
      try{
        const stream=await navigator.mediaDevices.getUserMedia({audio:{channelCount:1,echoCancellation:true,noiseSuppression:true}});
        const stop=()=>stream.getTracks().forEach(track=>track.stop());
        if(current!==voice){stop();return}
        try{
          const track=stream.getAudioTracks()[0];
          track.enabled=false;
          track.onended=failed;
          const node=voice.ctx.createMediaStreamSource(stream);
          node.connect(voice.node);
          source={set enabled(on){track.enabled=on},stop(){track.onended=null;node.disconnect();stop()}};
        }catch(error){stop();throw error}
      }catch(error){
        if(current!==voice||!window.TSAVNativeMic)throw error;
        source=await window.TSAVNativeMic.open(pcm=>{if(voice===current)write(pcm,tx)},failed);
      }
      if(current!==voice||!openingMic){source.stop();return}
      voice.mic=source;openingMic=false;update();
    }catch{failed()}
  }
  mic.onclick=()=>voice.mic?closeMic():enableMic();
  function press(){
    if(!voice?.mic||held||ptt.disabled)return;
    if(voice.ctx.state!=='running')voice.ctx.resume().catch(()=>{});
    alert.textContent='';
    held=send({type:'talk',on:true});update();
  }
  function release(){
    if(!held&&!tx)return;
    held=false;tx=0;
    if(voice?.mic)voice.mic.enabled=false;
    voice?.push({token:0});
    send({type:'talk',on:false});update();
  }
  ptt.onpointerdown=e=>{
    if(e.button!==0||!e.isPrimary)return;
    ptt.setPointerCapture(e.pointerId);
    press();
  };
  ptt.oncontextmenu=e=>e.preventDefault();
  ptt.onpointerup=ptt.onpointercancel=ptt.onlostpointercapture=ptt.onblur=release;
  ptt.onkeydown=e=>{if(e.code==='Space'||e.key==='Enter'){e.preventDefault();if(!e.repeat)press()}};
  ptt.onkeyup=e=>{if(e.code==='Space'||e.key==='Enter'){e.preventDefault();release()}};
  const visibility=()=>{if(document.hidden)release()};
  const hide=()=>leave('Rejoin to chat with the crew.');
  window.addEventListener('blur',release);
  window.addEventListener('pagehide',hide);
  window.addEventListener('offline',reconnect);
  window.addEventListener('tsavclosechannels',closeVoice);
  document.addEventListener('visibilitychange',visibility);
  leave();
  return {
    matches:(s,b)=>show===b.id&&s.key===key&&(s.origin||location.origin)===origin,
    rename,
    destroy(){
      leave();drafts.clear();root.remove();
      window.removeEventListener('blur',release);
      window.removeEventListener('pagehide',hide);
      window.removeEventListener('offline',reconnect);
      window.removeEventListener('tsavclosechannels',closeVoice);
      document.removeEventListener('visibilitychange',visibility);
    }
  };
}
window.TSAVChannels={set};
})();
