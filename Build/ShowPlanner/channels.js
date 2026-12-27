// One authenticated socket per booking. Chat focus is independent of the
// monitor and talk buses. No key, recording or local transcript is persisted.
(() => {
'use strict';
let active;
function set(session,show){
  const allowed=show?.id&&session?.key&&['admin','planner','technician','warehouse'].includes(session.user?.role);
  if(allowed&&active?.matches(session,show)){active.rename(show.name);return}
  active?.destroy();active=null;
  if(allowed)active=create(session,show.id,show.name);
}
function create({origin=location.origin,key,user},show,name){
  const manager=['admin','planner'].includes(user.role);
  const root=document.createElement('aside');
  root.id='crew-radio';
  root.setAttribute('aria-label','Crew channels');
  root.innerHTML=`
    <div class="rc-dock">
      <button type="button" class="rc-launch" aria-controls="rc-panel" aria-expanded="false">
        <svg width="20" height="20" viewBox="0 0 20 20" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" aria-hidden="true">
          <path d="M2 8v4M6 5v10M10 2v16M14 6v8M18 8v4"/></svg>
        <span>Crew channels</span><b hidden></b>
      </button>
      <button type="button" class="rc-silence" hidden>Mute mic</button>
    </div>
    <section id="rc-panel" hidden>
      <div class="rc-top">
        <div><strong>Crew channels</strong><div class="rc-show"></div></div>
        <button type="button" class="rc-stop" hidden>Mute mic</button>
        <button type="button" class="rc-collapse" aria-label="Minimize crew channels" title="Minimize">&minus;</button>
      </div>
      <div class="rc-error" role="alert"></div>
      <div class="rc-row">
        <div class="rc-state" role="status"></div>
        ${manager?'<button type="button" class="rc-manage" aria-expanded="false" hidden>Manage</button>':''}
        <button class="rc-join" type="button">Join</button>
      </div>
      <div class="rc-room" hidden>
        <details><summary>Waiting for crew list</summary><div class="rc-people"></div></details>
        <div class="rc-voice">
          <div class="rc-row">
            <button class="rc-listen" type="button">Join voice</button>
            <button class="rc-mute" type="button" hidden>Mute sound</button>
          </div>
          <div class="rc-controls" hidden>
            <div class="rc-buses">
              <div class="rc-guide"><strong>Voice routing</strong><small>Choose each side independently.</small></div>
              <div><strong>Listen</strong><div><button class="rc-listen-all" aria-label="Listen to all">All</button><button class="rc-listen-none" aria-label="Listen to none">None</button></div></div>
              <div><strong>Talk</strong><div><button class="rc-talk-all" aria-label="Talk to all">All</button><button class="rc-talk-none" aria-label="Talk to none">None</button></div></div>
            </div>
            <div class="rc-matrix"></div>
            <div class="rc-row rc-actions">
              <button class="rc-mic" type="button">Enable mic</button>
              <button class="rc-live" type="button" aria-pressed="false" disabled>Open mic</button>
              <button class="rc-ptt" type="button" aria-pressed="false" disabled>Hold to talk</button>
            </div>
          </div>
          <div class="rc-floor" role="status"></div>
        </div>
        <div class="rc-chat">
          <div class="rc-row"><strong>Text</strong><select class="rc-channel" aria-label="Crew channel"></select></div>
          <div class="rc-log" role="log" tabindex="0" aria-label="Recent channel messages" aria-relevant="additions"></div>
          <form class="rc-row" autocomplete="off">
            <input class="rc-text" aria-label="Channel message" placeholder="Message crew" maxlength="1000" required>
            <button type="submit" class="rc-send">Send</button>
          </form>
        </div>
      </div>
      ${manager?`
        <div class="rc-admin" hidden>
          <div class="rc-row"><strong>Booking channels</strong><button class="rc-refresh">Refresh</button></div>
          <form class="rc-row rc-create" autocomplete="off">
            <input class="rc-new" placeholder="New channel name" aria-label="New channel name" maxlength="40" required>
            <button class="rc-add">Add</button>
          </form>
          <div class="rc-row">
            <select class="rc-remove-name" aria-label="Channel to remove"></select>
            <button class="rc-remove">Remove</button>
          </div>
          <div class="rc-warning" hidden>
            <div></div>
            <div class="rc-row"><button class="rc-cancel">Cancel</button><button class="rc-confirm">Remove channel</button></div>
          </div>
          <div class="rc-row"><strong>Assign crew</strong><select class="rc-account" aria-label="Crew account"></select></div>
          <label><input type="checkbox" class="rc-auto"> All current and future channels</label>
          <div class="rc-row rc-limit">
            <small>Selected channels only</small>
            <button class="rc-assign-all">All</button>
            <button class="rc-assign-none">None</button>
          </div>
          <div class="rc-assign"></div>
          <small>Access applies to voice and text. Clear all boxes to remove access. Each person controls their own mic.</small>
          <button class="rc-save">Save assignment</button>
          <div class="rc-note" role="status"></div>
        </div>`:''}
    </section>`;
  document.body.append(root);
  const find=s=>root.querySelector(s);
  const launch=find('.rc-launch'),panel=find('section'),room=find('.rc-room'),channel=find('.rc-channel'),join=find('.rc-join'),
        state=find('.rc-state'),alert=find('.rc-error'),log=find('.rc-log'),input=find('.rc-text'),submit=find('.rc-send'),
        listen=find('.rc-listen'),mute=find('.rc-mute'),mic=find('.rc-mic'),ptt=find('.rc-ptt'),floor=find('.rc-floor'),
        live=find('.rc-live'),matrix=find('.rc-matrix'),manage=find('.rc-manage'),admin=find('.rc-admin');
  const rename=value=>{find('.rc-show').textContent=value};
  rename(name);
  const drafts=new Map(),seen=new Set(),rx=new Set(),targets=new Set();
  let ws,retry,attempt=0,deadline,joined=false,ready=false,pending=false,unread=0;
  let voice,openingMic=false,held=false,latched=false,tx=0,token=0,muted=false,starting=false,routeId=0;
  let channels=[],members=[],focused=null,switching=false,preferred=null,first=true,version=-1;
  let managing=false,config,loading;
  const activeMic=()=>held||latched;
  const routeNames=set=>channels.filter(c=>set.has(c));
  function status(message){
    state.textContent=message;
    root.classList.toggle('rc-ready',ready);
    root.classList.toggle('rc-hot',activeMic());
    launch.querySelector('span').textContent=activeMic()?(tx?'Mic live':'Opening mic')+' · '+targets.size+
      (targets.size===1?' channel':' channels'):!joined?'Crew channels':!ready?'Crew offline':
      voice?'Monitoring '+(muted?0:rx.size)+' · Mic off':focused?focused+' · Chat':'Crew channels';
    launch.querySelector('b').hidden=!unread;
    launch.querySelector('b').textContent=unread;
    find('.rc-stop').hidden=find('.rc-silence').hidden=!activeMic();
    room.hidden=!joined||managing||!channels.length;
    join.textContent=joined?'Leave':'Join';
    if(manage){
      manage.hidden=!ready;
      manage.textContent=managing?'Back':'Manage';
      manage.setAttribute('aria-expanded',String(managing));
      admin.hidden=!managing;
    }
    channel.disabled=!ready||switching||pending;
    input.readOnly=pending||switching;
    submit.disabled=!ready||switching||pending||!focused;
    listen.disabled=!ready||starting;
    listen.textContent=voice?'Leave voice':starting?'Starting…':'Join voice';
    mute.hidden=find('.rc-controls').hidden=!voice||starting;
    mute.textContent=muted?'Unmute sound':'Mute sound';
    mic.textContent=openingMic?'Waiting…':voice?.mic?'Disable mic':'Enable mic';
    mic.disabled=openingMic;
    ptt.disabled=!voice?.mic||latched||!targets.size;
    ptt.textContent=held?(tx?'On air · Release':'Opening…'):'Hold to talk';
    ptt.setAttribute('aria-pressed',String(held));
    live.disabled=!voice?.mic||held||!targets.size;
    live.textContent=latched?'Mute mic':'Open mic';
    live.setAttribute('aria-pressed',String(latched));
    const speakers=members.filter(m=>m.id!==user.id&&m.talk.some(c=>rx.has(c)));
    const info=[];
    const destinations=targets.size>3?targets.size+' channels':routeNames(targets).join(', ');
    if(activeMic())info.push((tx?'Mic live to ':'Opening mic to ')+destinations+'.');
    if(voice&&speakers.length>3)info.push(speakers.length+' people are speaking.');
    else if(voice&&speakers.length)info.push(speakers.map(m=>m.name).join(', ')+(speakers.length===1?' is speaking.':' are speaking.'));
    if(!voice)info.push('Join voice to listen. Your mic starts off.');
    else if(!info.length){
      info.push(!targets.size?'Select at least one Talk channel to speak.':!voice.mic?'Enable your mic to speak.':
        'Open mic stays live when minimized. Hold to talk for a momentary call.');
    }
    if(voice&&(muted||!rx.size))info.push(muted?'Sound muted.':'No channels monitored.');
    floor.textContent=info.join(' ');
  }
  const connected=()=>channels.length?'Connected':'Connected. No channels assigned.';
  const update=()=>status(state.textContent);
  function toggle(open){
    releaseHold();
    find('.rc-dock').hidden=open;panel.hidden=!open;
    launch.setAttribute('aria-expanded',String(open));
    if(open){
      unread=0;log.scrollTop=log.scrollHeight;
      (managing?manage:!ready||!channels.length?join:channel).focus();
    }else launch.focus();
    update();
  }
  launch.onclick=()=>toggle(true);
  find('.rc-collapse').onclick=()=>toggle(false);
  find('.rc-stop').onclick=find('.rc-silence').onclick=()=>release();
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
    if(!history&&!mine&&(panel.hidden||managing)){unread++;update()}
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
    if(!ready||pending||switching||!focused||!input.value.trim())return;
    draft();
    const msg=drafts.get(channel.value);
    if(send({type:'message',channel:focused,id:msg.id,text:msg.text.trim()})){
      pending=true;alert.textContent='';update();
    }
  };
  function watch(delay){
    clearTimeout(deadline);
    deadline=setTimeout(reconnect,delay);
  }
  function chat(next,messages=[]){
    focused=next;switching=false;pending=false;unread=0;
    log.hidden=false;
    channel.value=focused||'';
    input.value=drafts.get(focused)?.text||'';
    log.replaceChildren();seen.clear();
    for(const m of messages)add(m,true);
    status(connected());
  }
  channel.onchange=()=>{
    const next=channel.value;
    if(!next||!send({type:'chat',channel:next})){channel.value=focused;return}
    // Keep the previous history until the server confirms the switch. An
    // assignment change can reject just the chat switch during a live call.
    switching=true;input.value='';log.hidden=true;
    status('Opening chat…');
  };
  function restoreChat(){
    switching=false;channel.value=focused;log.hidden=false;
    input.value=drafts.get(focused)?.text||'';
    status(connected());
  }
  function roster(list){
    members=list;
    const inVoice=members.filter(m=>m.listen.length||m.talk.length);
    find('summary').textContent=members.length+' online · '+inVoice.length+' in voice';
    find('.rc-people').textContent=members.map(m=>m.name+(m.talk.length?' → '+m.talk.join(', '):m.listen.length?' (listening)':'')).join(' • ');
    for(const row of matrix.children){
      const talkers=members.filter(m=>m.talk.includes(row.dataset.name));
      row.classList.toggle('rc-air',talkers.length>0);
      row.title=row.querySelector('small').textContent=talkers.map(m=>m.id===user.id?'You':m.name).join(', ');
    }
    update();
  }
  function routes(){
    if(!voice||starting||!ready)return false;
    return send({type:'route',listen:muted?[]:routeNames(rx),talk:activeMic()?routeNames(targets):[],requestId:++routeId});
  }
  function applyRoute(kind,selected){
    const set=kind==='listen'?rx:targets;
    set.clear();
    for(const c of selected)set.add(c);
    if(kind==='listen'){
      muted=false;
      voice?.push({clear:true});
    }else if(activeMic()){
      if(!targets.size){release();return}
      // Pause locally until the new destination set is acknowledged.
      silence();
    }
    routes();update();
  }
  for(const kind of ['talk','listen']){
    for(const all of [true,false]){
      find('.rc-'+kind+(all?'-all':'-none')).onclick=()=>{
        for(const box of matrix.querySelectorAll('[data-'+kind+']'))box.checked=all;
        applyRoute(kind,all?channels:[]);
      };
    }
  }
  function drawRoutes(){
    matrix.replaceChildren();
    for(const name of channels){
      const row=document.createElement('div'),title=document.createElement('div');
      row.dataset.name=name;
      title.append(name,document.createElement('small'));
      row.append(title);
      for(const kind of ['listen','talk']){
        const label=document.createElement('label'),box=document.createElement('input');
        box.type='checkbox';box.dataset[kind]=name;
        box.setAttribute('aria-label',(kind==='listen'?'Listen to ':'Talk to ')+name);
        box.checked=(kind==='listen'?rx:targets).has(name);
        box.onchange=()=>applyRoute(kind,Array.from(matrix.querySelectorAll('[data-'+kind+']:checked'),el=>el.dataset[kind]));
        label.append(box);row.append(label);
      }
      matrix.append(row);
    }
    roster(members);
  }
  function catalog(msg){
    if(!Array.isArray(msg.channels)){leave('Update the production server for full-duplex voice.');return}
    version=msg.version;
    const opening=msg.type==='ready';
    channels=msg.channels;
    for(const c of drafts.keys())if(!channels.includes(c))drafts.delete(c);
    for(const set of [rx,targets]){
      for(const c of set)if(!channels.includes(c))set.delete(c);
      if(first&&msg.channel)set.add(msg.channel);
    }
    first=false;
    if(!channels.length)closeVoice();
    else if(activeMic()&&!targets.size)release();
    if(opening||msg.channel!==focused||msg.messages){
      channel.replaceChildren(...channels.map(c=>new Option(c,c)));
      chat(msg.channel,msg.messages);
    }else{
      const chosen=channel.value;
      channel.replaceChildren(...channels.map(c=>new Option(c,c)));
      if(switching&&!channels.includes(chosen))restoreChat();
      else channel.value=switching?chosen:focused;
    }
    if(!opening){
      if(voice&&members.length){
        const invalid=members.filter(m=>!m.talk.some(c=>rx.has(c)));
        if(invalid.length)voice.push({drop:invalid.map(m=>m.stream)});
      }
      if(managing&&config?.version!==version&&!loading)find('.rc-note').textContent='The channel list changed. Refresh before editing.';
    }
    drawRoutes();
    if(opening){
      if(preferred&&preferred!==focused&&channels.includes(preferred)){
        channel.value=preferred;channel.onchange();
      }else if(input.value)alert.textContent='Draft kept. Press Send when ready.';
      preferred=null;
    }
  }
  function receive(data){
    if(data instanceof ArrayBuffer){
      if(voice&&!muted&&rx.size&&data.byteLength===644&&voice.ctx.state==='running')voice.push(data);
      return;
    }
    const msg=JSON.parse(data);
    switch(msg.type){
      case 'ready':
        watch(30000);attempt=0;ready=true;
        catalog(msg);break;
      case 'catalog':catalog(msg);break;
      case 'history':
        if(msg.channel===channel.value&&channels.includes(msg.channel))chat(msg.channel,msg.messages);
        break;
      case 'pulse':watch(30000);break;
      case 'roster':roster(msg.members);break;
      case 'routed':
        if(msg.requestId!==routeId||!activeMic()||!voice?.mic)break;
        if(!msg.talk.length||msg.talk.length!==targets.size||msg.talk.some(c=>!targets.has(c))){release();break}
        if(!tx){
          tx=++token;
          voice.mic.enabled=true;
          if(!voice.mic.native)voice.push({token:tx});
          update();
        }
        break;
      case 'message':if(msg.channel===focused)add(msg.message);break;
      case 'error':
        if(msg.request==='message')pending=false;
        if(msg.request==='route')release();
        if(msg.request==='chat'&&switching)restoreChat();
        alert.textContent=msg.message;update();break;
    }
  }
  if(manager){
    const account=find('.rc-account'),automatic=find('.rc-auto'),assign=find('.rc-assign'),
          fresh=find('.rc-new'),removeName=find('.rc-remove-name'),note=find('.rc-note'),warning=find('.rc-warning');
    function choices(){
      if(!config)return;
      const member=config.accounts.find(a=>a.id===account.value);
      automatic.checked=!!member?.automatic;
      assign.replaceChildren();
      for(const c of config.channels){
        const label=document.createElement('label'),box=document.createElement('input');
        box.type='checkbox';box.value=c;
        box.checked=!!member?.channels.includes(c);
        label.append(box,c);assign.append(label);
      }
      automatic.onchange();
      find('.rc-save').disabled=!member;
    }
    automatic.onchange=()=>{
      for(const box of assign.querySelectorAll('input'))box.disabled=automatic.checked;
      find('.rc-limit').hidden=assign.hidden=automatic.checked;
    };
    for(const all of [true,false]){
      find('.rc-assign-'+(all?'all':'none')).onclick=()=>{
        for(const box of assign.querySelectorAll('input'))box.checked=all;
      };
    }
    account.onchange=()=>{choices();note.textContent=''};
    removeName.onchange=()=>{warning.hidden=true};
    find('.rc-remove').onclick=()=>{
      warning.hidden=false;
      warning.querySelector('div').textContent='Remove “'+removeName.value+'” and erase its message history for everyone on this booking?';
    };
    find('.rc-cancel').onclick=()=>{warning.hidden=true};
    async function settings(change={}){
      if(loading||!ready)return;
      const previous=account.value,controller=loading=new AbortController();
      const timeout=setTimeout(()=>controller.abort(),18000);
      admin.setAttribute('inert','');
      note.textContent=change.op?'Saving…':'Loading…';
      warning.hidden=true;
      try{
        const response=await fetch(origin+'/api',{method:'POST',credentials:'omit',redirect:'error',cache:'no-store',
          headers:{'Content-Type':'application/json',Authorization:'Bearer '+key},signal:controller.signal,
          body:JSON.stringify({action:'intercom',show,...(change.op?{version:config.version,...change}:{})})});
        const body=await response.json();
        if(loading!==controller)return;
        if(!response.ok){
          note.textContent=response.status===409?'Settings changed. Refresh and review your selection.':body.error||'Check the selected channels.';
          return;
        }
        config=body;
        const labels=config.accounts.map(a=>a.name+' · '+a.role),unique=new Set(),duplicates=new Set();
        for(const label of labels){
          if(unique.has(label))duplicates.add(label);
          unique.add(label);
        }
        account.replaceChildren(...config.accounts.map((a,i)=>new Option(labels[i]+
          (a.id===user.id?' (you)':duplicates.has(labels[i])?' · '+a.id.slice(-8):''),a.id)));
        if(config.accounts.some(a=>a.id===previous))account.value=previous;
        choices();
        removeName.replaceChildren(...config.channels.map(c=>new Option(c,c)));
        find('.rc-remove').disabled=!config.channels.length;
        find('.rc-add').disabled=config.channels.length>=32;
        if(change.op==='add')fresh.value='';
        note.textContent=change.op==='assign'?'Assignment saved.':change.op==='add'?'Channel added.':
          change.op==='remove'?'Channel removed.':config.channels.length+' of 32 channels';
      }catch{
        if(loading===controller)note.textContent='Connection interrupted. Refresh to check current settings.';
      }finally{
        clearTimeout(timeout);
        if(loading===controller){loading=null;admin.removeAttribute('inert')}
      }
    }
    find('.rc-create').onsubmit=e=>{e.preventDefault();if(config&&fresh.value.trim())settings({op:'add',name:fresh.value.trim()})};
    find('.rc-confirm').onclick=()=>{if(config)settings({op:'remove',name:removeName.value})};
    find('.rc-save').onclick=()=>{
      if(config&&account.value)settings({op:'assign',id:account.value,channels:automatic.checked?null:
        Array.from(assign.querySelectorAll('input:checked'),box=>box.value)});
    };
    find('.rc-refresh').onclick=()=>settings();
    manage.onclick=()=>{
      managing=!managing;
      if(managing)settings();
      update();
    };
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
      if(current===ws)current.send(JSON.stringify({type:'join',show,key}));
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
    ready=false;pending=false;switching=false;closeVoice();
    managing=false;loading?.abort();loading=null;config=null;
    admin?.removeAttribute('inert');
    if(ws){ws.close();ws=null}
    if(focused)preferred=focused;
    members=[];
    find('summary').textContent='Waiting for crew list';
    find('.rc-people').textContent='';
  }
  function leave(message='Join your crew for voice and text.'){
    disconnect();joined=false;unread=attempt=0;
    log.replaceChildren();alert.textContent='';
    status(message);
  }
  join.onclick=()=>joined?leave():open();
  // Audio is opt-in and can never start transmitting on a network reconnect.
  function write(pcm,id){
    if(tx&&tx===id&&activeMic()&&ready&&ws?.readyState===WebSocket.OPEN&&ws.bufferedAmount<3200)ws.send(pcm);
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
      starting=false;
      if(!routes())throw Error();
      update();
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
      send({type:'route',listen:[],talk:[],requestId:++routeId});
      voice.node?.disconnect();
      voice.ctx.close().catch(()=>{});
      voice=null;
    }
    starting=false;update();
  }
  listen.onclick=()=>voice?closeVoice():startVoice();
  mute.onclick=()=>{
    muted=!muted;routes();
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
  function press(open=false){
    if(!voice?.mic||activeMic()||!targets.size||document.hidden)return;
    if(voice.ctx.state!=='running')voice.ctx.resume().catch(()=>{});
    alert.textContent='';
    latched=open;held=!open;
    if(!routes()){held=latched=false}
    update();
  }
  function silence(){
    tx=0;
    if(voice?.mic)voice.mic.enabled=false;
    voice?.push({token:0});
  }
  function release(){
    if(!activeMic()&&!tx)return;
    held=latched=false;silence();
    routes();update();
  }
  function releaseHold(){if(held)release()}
  live.onclick=()=>latched?release():press(true);
  ptt.onpointerdown=e=>{
    if(e.button!==0||!e.isPrimary)return;
    ptt.setPointerCapture(e.pointerId);
    press();
  };
  ptt.oncontextmenu=e=>e.preventDefault();
  ptt.onpointerup=ptt.onpointercancel=ptt.onlostpointercapture=ptt.onblur=releaseHold;
  ptt.onkeydown=e=>{if(e.code==='Space'||e.key==='Enter'){e.preventDefault();if(!e.repeat)press()}};
  ptt.onkeyup=e=>{if(e.code==='Space'||e.key==='Enter'){e.preventDefault();releaseHold()}};
  const visibility=()=>{if(document.hidden)release()};
  const hide=()=>leave('Rejoin to chat with the crew.');
  window.addEventListener('blur',releaseHold);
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
      window.removeEventListener('blur',releaseHold);
      window.removeEventListener('pagehide',hide);
      window.removeEventListener('offline',reconnect);
      window.removeEventListener('tsavclosechannels',closeVoice);
      document.removeEventListener('visibilitychange',visibility);
    }
  };
}
window.TSAVChannels={set};
})();
