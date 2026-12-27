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
    <div class="rc-whisper" hidden>
      <div class="rc-call-state" role="status"></div>
      <div class="rc-row">
        <button class="rc-accept" type="button">Accept</button>
        <button class="rc-decline" type="button">Decline</button>
        <button class="rc-whisper-mic" type="button">Enable mic</button>
        <button class="rc-end" type="button">End</button>
      </div>
      <div class="rc-monitor" hidden>
        <label><input class="rc-monitor-on" type="checkbox"> Listen to crew at 25%</label>
        <details hidden><summary>Monitor channels</summary><div class="rc-monitor-list"></div></details>
      </div>
    </div>
    <div class="rc-lamp" role="alert" hidden></div>
    <div class="rc-dock">
      <button type="button" class="rc-launch" aria-controls="rc-panel" aria-expanded="false">
        <svg width="20" height="20" viewBox="0 0 20 20" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" aria-hidden="true">
          <path d="M2 8v4M6 5v10M10 2v16M14 6v8M18 8v4"/></svg>
        <span>Crew channels</span><b hidden></b>
      </button>
      <button type="button" class="rc-silence" hidden>Mute mic</button>
    </div>
    <section id="rc-panel" hidden>
      <div class="rc-pin">
        <div class="rc-top">
          <div><strong>Crew channels</strong><div class="rc-show"></div></div>
          <button type="button" class="rc-stop" hidden>Mute mic</button>
          <button type="button" class="rc-collapse" aria-label="Minimize crew channels" title="Minimize">&minus;</button>
        </div>
      </div>
      <div class="rc-error" role="alert"></div>
      <div class="rc-row rc-nav">
        <div class="rc-tabs" role="group" aria-label="Conversation" hidden>
          <button type="button" class="rc-crew">Crew <b hidden></b></button>
          <button type="button" class="rc-direct">Direct <b class="rc-unread" hidden></b></button>
        </div>
        <div class="rc-state" role="status"></div>
        ${manager?'<button type="button" class="rc-manage" aria-expanded="false" hidden>Manage</button>':''}
        <button class="rc-join" type="button">Join</button>
      </div>
      <div class="rc-private" hidden>
        <div class="rc-row"><strong>To</strong><select class="rc-contact" aria-label="Direct recipient"></select>
          <button class="rc-contacts-refresh" type="button" aria-label="Refresh contacts" title="Refresh contacts">
            <svg width="18" height="18" viewBox="0 0 20 20" stroke="currentColor" fill="none" stroke-width="1.7" aria-hidden="true"><path d="M17 2v6h-6M17 8a7.4 7.4 0 1 0 0 5"/></svg>
          </button>
        </div>
        <div class="rc-row rc-recipient"><small class="rc-presence"></small>
          <button type="button" class="rc-beacon">Call light</button>
          <button class="rc-invite" type="button">Whisper mode</button>
        </div>
        <small class="rc-signal-note" role="status"></small>
        <small class="rc-audio-note"></small>
        <div class="rc-dm-log" role="log" tabindex="0" aria-label="Direct messages" aria-relevant="additions"></div>
        <form class="rc-row rc-compose" autocomplete="off">
          <input class="rc-dm-text" aria-label="Direct message" placeholder="Direct message" maxlength="1000" required>
          <button type="submit" class="rc-dm-send">Send</button>
        </form>
      </div>
      <div class="rc-room" hidden>
        <details><summary>Waiting for crew list</summary><div class="rc-people"></div></details>
        <div class="rc-voice">
          <div class="rc-row">
            <button class="rc-listen" type="button">Join voice</button>
            <button class="rc-mute" type="button" hidden>Mute sound</button>
          </div>
          <details class="rc-setup">
            <summary>Audio setup</summary>
            <div class="rc-grid">
              <label>Mic<select class="rc-in" aria-label="Mic input"><option value="">Default input</option></select></label>
              <label>Headset<select class="rc-out" aria-label="Audio output"><option value="">Default output</option></select></label>
              <button type="button" class="rc-scan">Refresh devices</button>
              <small class="rc-device-note">Refresh after mic permission for device names. Leave voice to change devices.</small>
              <label>Mode<select class="rc-codec" aria-label="Voice encoding"><option value="auto">Opus if supported</option><option value="pcm">PCM only</option></select></label>
              <label>Buffer<select class="rc-buffer" aria-label="Playback buffer"><option value="1">20 ms</option><option value="2" selected>40 ms</option><option value="3">60 ms</option><option value="4">80 ms</option><option value="5">100 ms</option></select></label>
              <label><input class="rc-echo" type="checkbox" checked>Echo cancellation</label>
              <label><input class="rc-noise" type="checkbox" checked>Noise suppression</label>
              <label><input class="rc-agc" type="checkbox" checked>Auto gain</label>
            </div>
            <small class="rc-format"></small>
          </details>
          <div class="rc-tools">
            <details class="rc-health">
              <summary>Line check &amp; diagnostics</summary>
              <div class="rc-pad">
                <div class="rc-stats">
                  <div>Round trip<strong class="rc-rtt">—</strong></div>
                  <div>Jitter<strong class="rc-jitter">—</strong></div>
                  <div>Relay loss<strong class="rc-loss">—</strong></div>
                </div>
                <small class="rc-counts">Waiting for audio.</small>
                <div class="rc-row"><strong>Mic</strong><meter class="rc-meter" min="0" low="5" high="55" optimum="36" max="60" value="0" aria-label="Input level"></meter><output class="rc-db">Off</output></div>
                <button type="button" class="rc-loop">Test headset for 10 s</button>
                <small class="rc-loop-note">Join voice and enable a muted mic. Headphones only. Your test stays local.</small>
                <button type="button" class="rc-roll" hidden>Request crew check</button>
                <div class="rc-replies" role="status"></div>
              </div>
            </details>
            <details class="rc-mypreset">
              <summary>My mix presets</summary>
              <div class="rc-pad">
                <small>Save talk, listen, pan, volume, solo and mutes on this device. Recalls close the mic.</small>
              </div>
            </details>
            <details class="rc-hardware">
              <summary>Stream Deck &amp; shortcuts</summary>
              <div class="rc-pad">
                <div class="rc-row"><button type="button" class="rc-pair">Connect USB</button>
                  <label><input type="checkbox" class="rc-keys">Shortcuts</label></div>
                <small class="rc-hint">15-key Stream Deck 2019 or Mk.2. Close other controllers before connecting.</small>
                <div class="rc-padkeys" role="group" aria-label="Physical key positions"></div>
                <div class="rc-row"><strong class="rc-keylabel">Key 1</strong><select class="rc-command" aria-label="Key command"></select></div>
                <small class="rc-keytip"></small>
              </div>
            </details>
            <details class="rc-bridge">
              <summary>External intercom bridge</summary>
              <div class="rc-pad">
                <small>Use a dedicated account. Select an interface input from external comms and a separate return output in Audio setup. Exclude the return from the input at the external mixer.</small>
                <button type="button" class="rc-discover">Request device access</button>
                <label><input class="rc-linked" type="checkbox">External interface mode</label>
                <label>Send trim<select class="rc-inlevel" aria-label="Bridge send trim"><option value="0">0 dB</option><option value="-6" selected>−6 dB</option><option value="-12">−12 dB</option><option value="-18">−18 dB</option></select></label>
                <small class="rc-bridge-note">Disables Whisper and local loopback. Join voice, select buses, then open your mic to send audio.</small>
              </div>
            </details>
          </div>
          <div class="rc-controls" hidden>
            <div class="rc-buses">
              <div class="rc-guide"><strong>Voice routing</strong><small>Choose each side independently.</small></div>
              <div><strong>Listen</strong><div><button class="rc-listen-all" aria-label="Listen to all">All</button><button class="rc-listen-none" aria-label="Listen to none">None</button></div></div>
              <div><strong>Talk</strong><div><button class="rc-talk-all" aria-label="Talk to all">All</button><button class="rc-talk-none" aria-label="Talk to none">None</button></div></div>
            </div>
            <div class="rc-matrix"></div>
            <details class="rc-mix"><summary>Channel mixer</summary>
              <small>Headset only. Overlapping voices play once through their loudest unmuted channel. Solo isolates monitored channels.</small>
              <div class="rc-strips"></div>
            </details>
            <div class="rc-row rc-actions">
              <button class="rc-mic" type="button">Enable mic</button>
              <button class="rc-live" type="button" aria-pressed="false" disabled>Open mic</button>
              <button class="rc-ptt" type="button" aria-pressed="false" disabled>Hold to talk</button>
            </div>
            <div class="rc-row rc-utilities">
              <button class="rc-pack" type="button">Detach beltpack</button>
              <button class="rc-priority" type="button" aria-pressed="false" hidden disabled>Hold priority</button>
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
          <details class="rc-planpreset rc-tools"><summary>Crew assignment presets</summary>
            <div class="rc-pad"><small>Save all assignments and priority rights from the last refresh on this device. Review changes before applying to the booking.</small></div>
          </details>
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
          <label><input class="rc-authorize" type="checkbox"> Allow priority talk</label>
          <small>Priority lowers other crew voices for listeners on the selected channels. Planners and administrators always have this permission.</small>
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
  const contact=find('.rc-contact'),dmInput=find('.rc-dm-text'),dmLog=find('.rc-dm-log'),
        dmDrafts=new Map(),dmSeen=new Set(),dmPending=new Set(),invite=find('.rc-invite'),
        whisper=find('.rc-whisper'),privateMic=find('.rc-whisper-mic');
  let direct=false,privatePage=false,contacts=[],recipient=null,threadReady=false,call=null,onlineKey='';
  let directoryTimer,loadingThread=null;
  let priority=false,canPriority=false,opus=false,monitorAvailable=false,monitor=false;
  let pack=null,consoleMode=false,localTest=null,board=null,txDrops=0;
  const strips=new Map(),monitors=new Set(),nativeInputs=new Map();
  const priorityKey=find('.rc-priority'),monitorOn=find('.rc-monitor-on'),
    inputDevice=find('.rc-in'),outputDevice=find('.rc-out'),buffer=find('.rc-buffer');
  const privateVoice=()=>call&&call.state!=='incoming';
  const activeMic=()=>held||latched;
  const routeNames=set=>channels.filter(c=>set.has(c));
  function status(message){
    state.textContent=message;
    root.classList.toggle('rc-ready',ready);
    root.classList.toggle('rc-hot',activeMic());
    launch.querySelector('span').textContent=activeMic()?(tx?'Mic live':'Opening mic')+' · '+targets.size+
      (targets.size===1?' channel':' channels'):!joined?'Crew channels':!ready?'Crew offline':
      voice?'Monitoring '+(muted?0:rx.size)+' · Mic off':focused?focused+' · Chat':'Crew channels';
    const hasTabs=direct&&ready&&!managing&&channels.length;
    find('.rc-tabs').hidden=!hasTabs;
    state.hidden=!!hasTabs&&message==='Connected';
    find('.rc-crew').setAttribute('aria-pressed',String(!privatePage));
    find('.rc-direct').setAttribute('aria-pressed',String(privatePage));
    find('.rc-private').hidden=!hasTabs||!privatePage;
    find('.rc-voice').hidden=!!privateVoice();
    if(privateVoice())launch.querySelector('span').textContent='Crew & direct';
    directStatus();
    find('.rc-stop').hidden=find('.rc-silence').hidden=!activeMic();
    room.hidden=!joined||managing||!channels.length||privatePage;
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
    priorityKey.hidden=!canPriority;
    priorityKey.disabled=!voice?.mic||latched||!targets.size||!!(held&&!priority);
    priorityKey.setAttribute('aria-pressed',String(priority));
    priorityKey.textContent=priority?'Priority live':'Hold priority';
    ptt.disabled=ptt.disabled||priority;
    const command=speakers.filter(m=>m.priority).map(m=>m.name);
    if(command.length||priority)floor.textContent='Priority · '+(priority?'You':command.join(', '))+' · '+floor.textContent;
    const setup=find('.rc-setup');
    for(const el of setup.querySelectorAll('select,input,button'))if(el!==buffer)el.disabled=!!voice||starting;
    find('.rc-format').textContent=(usingOpus()?'Opus · 24 kb/s target':'PCM · 256 kb/s')+
      (voice?.mic?.native?' · Windows microphone':'')+' · '+(Number(buffer.value)*20)+' ms buffer';
    statusPack();
    consoleStatus();
  }
  const connected=()=>channels.length?'Connected':'Connected. No channels assigned.';
  const update=()=>status(state.textContent);
  function toggle(open){
    releaseHold();
    find('.rc-dock').hidden=open;panel.hidden=!open;
    launch.setAttribute('aria-expanded',String(open));
    if(open){
      find('.rc-top').after(whisper,lamp);
      if(!privatePage&&!managing)unread=0;
      log.scrollTop=log.scrollHeight;
      (managing?manage:!ready||!channels.length?join:privatePage?contact:channel).focus({preventScroll:true});
      panel.scrollTop=0;
      if(privatePage){dmLog.scrollTop=dmLog.scrollHeight;markRead()}
    }else{root.prepend(whisper,lamp);launch.focus()}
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
    if(!history&&!mine&&(panel.hidden||managing||privatePage)){unread++;update()}
    renderMessage(log,seen,message,history);
  }
  function renderMessage(log,seen,message,history){
    if(seen.has(message.seq))return;
    const mine=message.user===user.id;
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
    if(scroll)log.scrollTop=log.scrollHeight;
  }
  function draft(){
    const text=input.value;
    if(!text)drafts.delete(channel.value);
    else if(drafts.get(channel.value)?.text!==text)drafts.set(channel.value,{text,id:crypto.randomUUID()});
  }
  input.oninput=draft;
  find('.rc-chat form').onsubmit=e=>{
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
  // Saved direct messages use account IDs, never labels or the active call.
  const online=id=>members.find(m=>m.id===id);
  const selected=()=>contacts.find(c=>c.id===recipient);
  function directStatus(){
    const total=contacts.reduce((n,c)=>n+c.unread,0),person=selected();
    for(const [selector,count] of [['.rc-launch b',unread+total],['.rc-unread',total],['.rc-crew b',unread]]){
      const badge=find(selector);
      badge.hidden=!count;badge.textContent=count;
    }
    const other=online(recipient);
    invite.disabled=!ready||!person||!other?.direct||!!call||bridge.checked;
    find('.rc-beacon').disabled=!consoleMode||!ready||!person||!other;
    find('.rc-accept').disabled=bridge.checked;
    invite.hidden=!!call;
    find('.rc-contacts-refresh').hidden=!!call;
    find('.rc-presence').textContent=!person?'No crew contacts share a channel.':
      !other?'Offline · Leave a message':!other.direct?'Online · Voice update required':'Online · One-to-one';
    find('.rc-audio-note').textContent=privateVoice()?(monitor?'Crew monitor on. Mic goes only to the caller.':'Crew audio is off. Direct texts go to the selected recipient.'):
      bridge.checked?'Disable external interface mode before starting or accepting Whisper.':
      activeMic()?'Crew mic live. Starting a whisper leaves crew audio.':
      'Whisper mode starts a private voice call. Your mic starts off.';
    dmInput.disabled=!ready||!threadReady||!person||dmPending.has(recipient);
    find('.rc-dm-send').disabled=dmInput.disabled;
    whisper.hidden=!call;
    if(!call){find('.rc-call-state').textContent='';return}
    const incoming=call.state==='incoming',active=call.state==='active';
    find('.rc-accept').hidden=find('.rc-decline').hidden=!incoming;
    find('.rc-end').hidden=incoming;
    find('.rc-end').disabled=call.state==='closing';
    find('.rc-end').textContent=active?'End':'Cancel';
    find('.rc-monitor').hidden=!monitorAvailable||!active;
    privateMic.hidden=!active;
    privateMic.disabled=openingMic||starting;
    privateMic.textContent=openingMic?'Waiting…':tx?'Mute mic':voice?.mic?'Unmute mic':'Enable mic';
    privateMic.setAttribute('aria-pressed',String(active&&!!tx));
    whisper.classList.toggle('rc-transmitting',active&&!!tx);
    const verb=incoming?'Incoming':active?'Active':call.state==='closing'?'Ending':'Calling';
    const caller=contacts.find(c=>c.id===call.peer);
    const suffix=caller&&contacts.some(c=>c.name===caller.name&&c!==caller)?' · '+caller.role+' · '+caller.id.slice(-8):'';
    find('.rc-call-state').textContent='Whisper mode · '+verb+' · '+call.name+suffix+
      (incoming?' · Accept to leave crew audio':active?(tx?' · Mic live':' · Mic off'):'');
  }
  function options(){
    const counts=new Map();
    for(const c of contacts)counts.set(c.name,(counts.get(c.name)||0)+1);
    contact.replaceChildren(...contacts.map(c=>new Option(c.name+' · '+c.role+
      (counts.get(c.name)>1?' · '+c.id.slice(-8):'')+(online(c.id)?' · Online':' · Offline')+
      (c.unread?' · '+c.unread+' unread':''),c.id)));
    contact.value=recipient||'';
    contact.disabled=!contacts.length;
    directStatus();
  }
  function markRead(){
    const person=selected();
    if(!person?.unread||!threadReady||panel.hidden||document.hidden||managing||!privatePage||
       dmLog.scrollHeight-dmLog.scrollTop-dmLog.clientHeight>45)return;
    const seq=Number(dmLog.lastChild?.dataset.seq);
    if(seq>=person.last&&send({type:'read',peer:recipient,seq})){
      person.unread=0;options();
    }
  }
  dmLog.onscroll=markRead;
  function requestThread(id){
    recipient=id;threadReady=false;dmSeen.clear();dmLog.replaceChildren();
    dmInput.value=dmDrafts.get(id)?.text||'';
    contact.value=id||'';
    loadingThread=selected()&&privatePage&&send({type:'thread',peer:id})?id:null;
    directStatus();
  }
  function directory(list){
    contacts=list;
    for(const id of dmDrafts.keys())if(!contacts.some(c=>c.id===id)){
      dmDrafts.delete(id);dmPending.delete(id);
    }
    if(!selected()||(privatePage&&!threadReady&&!loadingThread)){
      const next=selected()||contacts.find(c=>c.unread)||contacts.find(c=>online(c.id))||contacts[0];
      requestThread(next?.id||null);
    }
    options();markRead();
  }
  function invalidateContacts(){
    contacts=[];dmLog.replaceChildren();dmSeen.clear();dmPending.clear();
    threadReady=false;loadingThread=null;dmInput.value='';options();
  }
  function refreshDirectory(delay=0){
    clearTimeout(directoryTimer);
    if(!direct||!ready)return;
    if(delay)directoryTimer=setTimeout(()=>refreshDirectory(),delay);
    else send({type:'directory'});
  }
  find('.rc-contacts-refresh').onclick=()=>refreshDirectory();
  function tab(isDirect){
    releaseHold();
    privatePage=isDirect;
    if(isDirect){
      refreshDirectory();
      // The recipient is retained across tabs. Refresh their transcript
      // before acknowledging anything that arrived while they were hidden.
      requestThread(recipient);
    }else unread=0;
    update();panel.scrollTop=0;
    if(!isDirect)log.scrollTop=log.scrollHeight;
  }
  find('.rc-crew').onclick=()=>tab(false);
  find('.rc-direct').onclick=()=>tab(true);
  contact.onchange=()=>requestThread(contact.value);
  dmInput.oninput=()=>{
    if(!dmInput.value)dmDrafts.delete(recipient);
    else if(dmDrafts.get(recipient)?.text!==dmInput.value)
      dmDrafts.set(recipient,{text:dmInput.value,id:crypto.randomUUID()});
  };
  find('.rc-compose').onsubmit=e=>{
    e.preventDefault();
    if(dmInput.disabled||!dmInput.value.trim()||!selected())return;
    dmInput.oninput();
    const draft=dmDrafts.get(recipient);
    if(send({type:'direct',peer:recipient,id:draft.id,text:draft.text.trim()})){
      dmPending.add(recipient);alert.textContent='';directStatus();
    }
  };
  function directMessage(peer,message,history=false){
    const person=contacts.find(c=>c.id===peer);
    if(!person){refreshDirectory();return}
    if(message.user===user.id&&dmDrafts.get(peer)?.id===message.id){
      dmDrafts.delete(peer);dmPending.delete(peer);
      if(peer===recipient)dmInput.value='';
    }
    if(!history&&message.user!==user.id&&message.seq>person.last)person.unread++;
    person.last=Math.max(person.last||0,message.seq);
    if(peer===recipient)renderMessage(dmLog,dmSeen,message,history);
    if(!history){options();markRead()}
  }
  function thread(msg){
    if(!selected()||msg.peer!==recipient)return;
    loadingThread=null;
    for(const item of msg.messages)directMessage(msg.peer,item,true);
    threadReady=true;
    dmLog.scrollTop=dmLog.scrollHeight;
    directStatus();markRead();
  }
  // Never reuse a group capture stream in a whisper, or a whisper stream
  // on crew talk buses. The new output opens from the invite/accept gesture.
  function prepareCall(next){
    if(bridge.checked)return false;
    closeVoice();
    monitor=monitorOn.checked=false;
    monitors.clear();
    for(const c of rx)monitors.add(c);
    drawMonitors();
    call=next;
    alert.textContent='';
    void startVoice();
    update();
    return !!voice;
  }
  function finishCall(message=''){
    if(privateVoice())closeVoice();
    call=null;
    monitor=monitorOn.checked=false;
    alert.textContent=message;
    update();
  }
  invite.onclick=()=>{
    const person=selected();
    if(!person||invite.disabled)return;
    if(!prepareCall({peer:person.id,name:person.name,state:'preparing'})){
      finishCall('Voice unavailable. Check audio output and browser support.');return;
    }
    if(!send({type:'whisper',op:'invite',peer:person.id}))finishCall('Call unavailable.');
  };
  find('.rc-accept').onclick=()=>{
    if(call?.state!=='incoming')return;
    if(!prepareCall({...call,state:'accepting'}))return;
    if(!send({type:'whisper',op:'accept',call:call.call}))finishCall('Call unavailable.');
  };
  function hangUp(){
    if(!call)return;
    const incoming=call.state==='incoming';
    if(!incoming){
      closeVoice();
      call.state='closing';
      // Cancel can beat the outgoing acknowledgement. Never send an
      // unscoped end or let a late acknowledgement reopen this call.
      if(!call.call){update();return}
    }
    if(!send({type:'whisper',op:incoming?'decline':'end',call:call.call})){finishCall();return}
    if(incoming)call=null;
    update();
  }
  find('.rc-decline').onclick=find('.rc-end').onclick=hangUp;
  function whisperEvent(next){
    if(next.state==='ended'){
      if(call?.call===next.call)finishCall(next.reason||'Call ended.');
      return;
    }
    if(next.state==='incoming'){
      if(bridge.checked){
        send({type:'whisper',op:'decline',call:next.call});
        return;
      }
      stopTest();
      if(privateVoice())closeVoice();
      call=next;
      alert.textContent='';
      if(!panel.hidden)panel.scrollTop=0;
    }else{
      if(call?.state==='closing'&&!call.call&&next.state==='outgoing'){
        call.call=next.call;hangUp();return;
      }
      if(!privateVoice()||next.peer!==call.peer||(call.call&&next.call!==call.call)){
        send({type:'whisper',op:'end',call:next.call});return;
      }
      if(call.state==='closing')return;
      call=next;
      clearAudio();
      refreshMix();
    }
    update();
  }
  privateMic.onclick=async()=>{
    if(call?.state!=='active'||!voice||document.hidden)return;
    if(tx){silence();update();return}
    const current=call;
    if(voice.ctx.state!=='running')voice.ctx.resume().catch(()=>{});
    if(!voice.mic)await enableMic();
    if(call!==current||call.state!=='active'||!voice?.mic||document.hidden)return;
    tx=++token;voice.mic.enabled=true;
    if(!voice.mic.native)voice.push({token:tx});
    update();
  };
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
    // Preserve the last syllable on an ordinary PTT release. The last
    // compressed packets may still be decoding when the roster changes.
    // Clear this grace period synchronously on catalog and route changes.
    const old=members;
    if(voice&&list!==old){
      const now=performance.now();
      for(const item of list){
        if(item.talk.length||!voice.listening?.has(item.stream))continue;
        const last=old.find(m=>m.stream===item.stream);
        if(last?.talk.length)item.tail={talk:last.talk,until:now+180,priority:last.priority};
        else if(last?.tail?.until>now)item.tail=last.tail;
      }
      if(list.some(m=>m.tail)){
        const current=voice;
        clearTimeout(current.tailTimer);
        current.tailTimer=setTimeout(()=>{if(voice===current)refreshMix()},190);
      }
    }
    members=list;
    board?.choices();
    const key=members.map(m=>m.id).sort().join(',');
    if(key!==onlineKey){
      onlineKey=key;
      options();
      // Presence comes from the roster immediately. Coalesce directory
      // reads when a roomful of desks reconnects at the same time.
      if(members.some(m=>m.id!==user.id&&!contacts.some(c=>c.id===m.id)))refreshDirectory(350);
    }
    const inVoice=members.filter(m=>m.listen.length||m.talk.length);
    find('.rc-room summary').textContent=members.length+' online · '+inVoice.length+' in voice';
    find('.rc-people').textContent=members.map(m=>m.name+(m.talk.length?' → '+m.talk.join(', '):m.listen.length?' (listening)':'')).join(' • ');
    for(const row of matrix.children){
      const talkers=members.filter(m=>m.talk.includes(row.dataset.name));
      row.classList.toggle('rc-air',talkers.length>0);
      row.title=row.querySelector('small').textContent=talkers.map(m=>m.id===user.id?'You':m.name).join(', ');
    }
    refreshMix();
    update();
  }
  function routes(){
    if(!voice||starting||!ready)return false;
    if(privateVoice())return true;
    refreshMix();
    return send({type:'route',listen:muted?[]:routeNames(rx),talk:activeMic()?routeNames(targets):[],priority,requestId:++routeId});
  }
  function applyRoute(kind,selected){
    const set=kind==='listen'?rx:targets;
    set.clear();
    for(const c of selected)set.add(c);
    if(kind==='listen'){
      muted=false;
      clearAudio();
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
    drawMixer();
    if(privateVoice())drawMonitors();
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
    if(opening){
      consoleMode=!!msg.console;
      direct=!!msg.direct;opus=!!msg.opus;monitorAvailable=!!msg.monitor;
    }
    canPriority=!!msg.canPriority;
    if(priority&&!canPriority)release();
    if(!direct)privatePage=false;
    channels=msg.channels;
    if(!opening)clearSignals();
    board?.choices();
    if(!opening){
      for(const m of members){delete m.tail}
      clearAudio();
      invalidateContacts();
    }
    refreshDirectory();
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
      if(!voice||starting||voice.ctx.state!=='running'||data.byteLength<5)return;
      const id=new DataView(data).getUint32(0,true);
      trackArrival(id);
      if(!voice.listening?.has(id))return;
      if(data.byteLength===644)voice.push(data);
      else if(opus&&data.byteLength<=504){
        try{voice.codec.decode(data,id)}catch{codecError(voice)}
      }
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
      case 'probe':case 'signal':case 'signalSent':case 'signalReply':consoleEvent(msg);break;
      case 'pulse':watch(30000);break;
      case 'roster':roster(msg.members);break;
      case 'contactsChanged':invalidateContacts();refreshDirectory(150);break;
      case 'directory':directory(msg.contacts);break;
      case 'direct':directMessage(msg.peer,msg.message);break;
      case 'thread':thread(msg);break;
      case 'whisper':whisperEvent(msg);break;
      case 'routed':
        if(msg.requestId!==routeId||!activeMic()||!voice?.mic)break;
        if(priority!==!!msg.priority||!msg.talk.length||msg.talk.length!==targets.size||msg.talk.some(c=>!targets.has(c))){release();break}
        if(!tx){
          tx=++token;
          voice.mic.enabled=true;
          if(!voice.mic.native)voice.push({token:tx});
          update();
        }
        break;
      case 'message':if(msg.channel===focused)add(msg.message);break;
      case 'error':
        if(msg.request==='beacon')find('.rc-signal-note').textContent=msg.message;
        if(msg.request==='roll')find('.rc-replies').textContent=msg.message;
        if(msg.request==='whisper'){
          // Crossed invites can result in a valid incoming ring followed
          // by rejection of our own invite. Preserve the incoming call.
          if(msg.op==='invite'&&call?.call)break;
          if(msg.call&&msg.call!==call?.call)break;
          if(call)finishCall(msg.message);
        }
        if(msg.request==='direct'){
          if(msg.peer)dmPending.delete(msg.peer);else dmPending.clear();
        }
        if(msg.request==='thread'&&(!msg.peer||msg.peer===recipient))loadingThread=null;
        if(msg.request==='direct'||msg.request==='thread')refreshDirectory(350);
        if(msg.request==='message')pending=false;
        if(msg.request==='route'){
          if(privateVoice()){
            monitor=monitorOn.checked=false;
            drawMonitors();refreshMix();
          }else release();
        }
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
      const grant=find('.rc-authorize');
      grant.disabled=!member||['admin','planner'].includes(member.role);
      grant.checked=!!member&&(grant.disabled||!!member.priority);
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
        planPreset.reset();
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
          change.op==='preset'?'Crew preset applied.':change.op==='remove'?'Channel removed.':config.channels.length+' of 32 channels';
      }catch{
        if(loading===controller)note.textContent='Connection interrupted. Refresh to check current settings.';
      }finally{
        clearTimeout(timeout);
        if(loading===controller){loading=null;admin.removeAttribute('inert')}
      }
    }
    const planPreset=presetEditor('planpreset',()=>{
      if(!consoleMode||!config||config.version!==version)throw Error('Refresh before saving.');
      return {names:config.channels,plan:config.accounts.map(a=>({
        id:a.id,priority:a.priority,channels:a.automatic?null:a.channels
      }))};
    },(snapshot,name,commit)=>{
      if(!consoleMode||!config||config.version!==version)throw Error('Refresh before recalling.');
      const accounts=new Map(config.accounts.map(a=>[a.id,a]));
      const {names,plan}=snapshot;
      if(JSON.stringify(names)!==JSON.stringify(config.channels)||plan.length!==accounts.size||
        plan.some(a=>!accounts.has(a.id)))throw Error('Channels or crew changed. Save a new preset.');
      if(commit){settings({op:'preset',name,names,plan});return}
      const changes=[];
      for(const item of plan){
        const before=accounts.get(item.id);
        if(before.priority!==item.priority||JSON.stringify(before.automatic?null:before.channels)!==JSON.stringify(item.channels)){
          const title=before.name+' · '+before.role+' · '+before.id.slice(-6);
          const targets=item.channels===null?'all current and future channels':item.channels.join(', ')||'no channels';
          changes.push(title+' → '+targets+(item.priority?' • priority':' • standard'));
        }
      }
      if(!changes.length)throw Error('Assignments and priority rights already match.');
      return 'Apply to this booking for every operator?\n'+changes.join('\n');
    });
    find('.rc-create').onsubmit=e=>{e.preventDefault();if(config&&fresh.value.trim())settings({op:'add',name:fresh.value.trim()})};
    find('.rc-confirm').onclick=()=>{if(config)settings({op:'remove',name:removeName.value})};
    find('.rc-save').onclick=()=>{
      if(config&&account.value)settings({op:'assign',id:account.value,
        ...(find('.rc-authorize').disabled?{}:{priority:find('.rc-authorize').checked}),channels:automatic.checked?null:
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
    ws.onopen=async()=>{
      const codec=await window.TSAVRadioCodec?.supported();
      if(current===ws&&current.readyState===WebSocket.OPEN)current.send(JSON.stringify({type:'join',show,key,direct:true,console:true,opus:!!codec}));
    };
    ws.onmessage=e=>{if(current===ws)receive(e.data)};
    ws.onclose=e=>{
      if(current!==ws)return;
      if(e.code===4003||e.code===4004){
        if(e.code===4003){drafts.clear();dmDrafts.clear();input.value=''}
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
    clearTimeout(retry);clearTimeout(deadline);clearTimeout(directoryTimer);
    ready=false;pending=false;switching=false;consoleMode=false;closeVoice();
    board?.reset();resetHealth();clearSignals();
    call=null;direct=false;contacts=[];monitor=monitorOn.checked=false;opus=false;canPriority=false;onlineKey='';loadingThread=null;dmPending.clear();
    threadReady=false;dmLog.replaceChildren();dmSeen.clear();dmInput.value='';options();
    managing=false;loading?.abort();loading=null;config=null;
    admin?.removeAttribute('inert');
    if(ws){ws.close();ws=null}
    if(focused)preferred=focused;
    members=[];
    find('.rc-room summary').textContent='Waiting for crew list';
    find('.rc-people').textContent='';
  }
  function leave(message='Join your crew for voice and text.'){
    disconnect();joined=false;unread=attempt=0;
    log.replaceChildren();alert.textContent='';
    status(message);
  }
  join.onclick=()=>joined?leave():open();
  // Channel settings are per desk and per booking. Reusing a deleted
  // channel name cannot revive a muted, soloed or panned bus.
  function drawMixer(){
    const list=find('.rc-strips');
    list.replaceChildren();
    for(const c of strips.keys())if(!channels.includes(c))strips.delete(c);
    for(const name of channels){
      const settings=strips.get(name)||{gain:100,pan:0,mute:false,solo:false};
      strips.set(name,settings);
      const strip=document.createElement('div'),title=document.createElement('strong');
      strip.className='rc-strip';
      title.textContent=name;strip.append(title);
      for(const action of ['mute','solo']){
        const button=document.createElement('button');
        button.type='button';button.textContent=action==='mute'?'Mute':'Solo';
        button.setAttribute('aria-label',button.textContent+' '+name);
        button.dataset[action]=name;
        const show=()=>button.setAttribute('aria-pressed',String(settings[action]));
        button.onclick=()=>{settings[action]=!settings[action];show();refreshMix();update()};
        show();strip.append(button);
      }
      const controls=document.createElement('div');
      for(const prop of ['gain','pan']){
        const label=document.createElement('label'),value=document.createElement('span'),slider=document.createElement('input');
        const pan=prop==='pan';
        slider.type='range';slider.min=pan?-100:0;slider.max=pan?100:150;slider.step=5;slider.value=settings[prop];
        slider.dataset[prop]=name;
        slider.setAttribute('aria-label',(pan?'Pan ':'Volume ')+name);
        const show=()=>{
          const x=settings[prop];
          value.textContent=pan?(x===0?'Center':(x<0?'L ':'R ')+Math.abs(x)):x+'%';
          slider.setAttribute('aria-valuetext',value.textContent);
        };
        slider.oninput=()=>{settings[prop]=Number(slider.value);show();refreshMix();statusPack()};
        show();label.append(slider,value);controls.append(label);
      }
      strip.append(controls);list.append(strip);
    }
  }
  function drawMonitors(){
    const list=find('.rc-monitor-list');
    find('.rc-monitor details').hidden=!monitor;
    list.replaceChildren();
    for(const name of monitors)if(!channels.includes(name))monitors.delete(name);
    for(const name of channels){
      const label=document.createElement('label'),box=document.createElement('input');
      box.type='checkbox';box.checked=monitors.has(name);
      box.setAttribute('aria-label','Monitor '+name);
      box.onchange=()=>{if(box.checked)monitors.add(name);else monitors.delete(name);monitorRoute()};
      label.append(box,name);list.append(label);
    }
  }
  function monitorRoute(){
    if(call?.state!=='active')return;
    if(!send({type:'route',listen:monitor?routeNames(monitors):[],talk:[],monitor:call.call,requestId:++routeId})){
      monitor=monitorOn.checked=false;
    }
    refreshMix();update();
  }
  monitorOn.onchange=()=>{
    monitor=monitorOn.checked&&call?.state==='active';
    find('.rc-monitor details').hidden=!monitor;
    if(monitor)find('.rc-monitor details').open=true;
    monitorRoute();
  };
  function refreshMix(){
    if(!voice||starting)return;
    const mix=[];
    const privateCall=privateVoice();
    if(privateCall&&call.state==='active'&&call.stream)
      mix.push({id:call.stream,left:1,right:1,whisper:true});
    if(privateCall?monitor&&call.state==='active':!muted){
      const buses=routeNames(privateCall?monitors:rx);
      const solo=buses.some(c=>strips.get(c)?.solo);
      for(const member of members){
        if(member.id===user.id||(privateCall&&member.stream===call.stream))continue;
        const speaker=member.tail?.until>performance.now()?member.tail:member;
        let best=null;
        for(const name of buses){
          const strip=strips.get(name);
          if(strip&&!strip.mute&&(!solo||strip.solo)&&speaker.talk.includes(name)&&(!best||strip.gain>best.gain))
            best=strip;
        }
        if(!best||!best.gain)continue;
        const gain=best.gain*(privateCall ? .0025 : .01),pan=best.pan/100;
        mix.push({id:member.stream,left:gain*(1-Math.max(0,pan)),right:gain*(1+Math.min(0,pan)),
          priority:!!speaker.priority});
      }
    }
    voice.listening=new Set(mix.map(r=>r.id));
    voice.codec?.clear(voice.listening);
    voice.push({mix,buffer:Number(buffer.value)});
  }
  function clearAudio(){
    if(voice){
      clearTimeout(voice.tailTimer);
      voice.listening=null;
      for(const m of members)delete m.tail;
    }
    voice?.codec?.clear();
    voice?.push({clear:true});
  }
  buffer.onchange=()=>{clearAudio();refreshMix();update()};
  find('.rc-codec').onchange=update;
  function usingOpus(){
    if(!opus||find('.rc-codec').value!=='auto'||voice?.pcmOnly)return false;
    return privateVoice()?!!online(call.peer)?.opus:members.every(m=>m.opus);
  }
  find('.rc-scan').onclick=async()=>{
    const note=find('.rc-device-note');
    note.textContent='Looking for headsets…';
    const [devices,win]=await Promise.all([navigator.mediaDevices?.enumerateDevices?.().catch(()=>[])||[],
      window.TSAVNativeMic?.devices().catch(()=>[])||[]]);
    if(voice||starting)return;
    const selected=[inputDevice.value,outputDevice.value];
    inputDevice.replaceChildren(new Option('Default input',''));
    outputDevice.replaceChildren(new Option('Default output',''));
    nativeInputs.clear();
    let ins=0,outs=0;
    for(const d of devices){
      if(!d.deviceId||d.deviceId==='default')continue;
      if(d.kind==='audioinput'){ins++;inputDevice.add(new Option(d.label||'Microphone '+ins,d.deviceId))}
      if(d.kind==='audiooutput'){outs++;outputDevice.add(new Option(d.label||'Output '+outs,d.deviceId))}
    }
    for(const d of win){
      const id='win:'+d.index;
      nativeInputs.set(id,d);
      inputDevice.add(new Option('Windows · '+d.label,id));ins++;
    }
    for(const [i,el] of [inputDevice,outputDevice].entries())
      if(Array.from(el.options).some(o=>o.value===selected[i]))el.value=selected[i];
    note.textContent=ins+' inputs · '+outs+' outputs plus system defaults. '+(!outs?'Use the system output if the browser limits device selection.':'Leave voice before changing devices.');
  };
  // Audio is opt-in and can never start transmitting on a network reconnect.
  function codecError(current){
    if(current!==voice||!current)return;
    current.pcmOnly=true;
    current.codec.stop();
    alert.textContent='Codec unavailable. Sending PCM. Rejoin if reception is interrupted.';
    update();
  }
  function write(pcm,id){
    if(!voice||pcm.byteLength!==640)return;
    if(localTest&&localTest.id===id){testPlayback(pcm);return}
    if(!tx||tx!==id)return;
    readMeter(pcm,bridge.checked?10**(Number(trim.value)/20):1);
    if(usingOpus()){
      try{
        voice.codec.encode(pcm,id,privateVoice()?call.call:0);
        return;
      }catch{codecError(voice)}
    }
    voice.codec.stop();
    writePCM(pcm,id);
  }
  function writePCM(pcm,id){
    if(!tx||tx!==id||!ready||ws?.readyState!==WebSocket.OPEN)return;
    if(ws.bufferedAmount>=3200){txDrops++;return}
    if(privateVoice()){
      if(call.state!=='active'||pcm.byteLength!==640)return;
      const packet=new Uint8Array(644);
      new DataView(packet.buffer).setUint32(0,call.call,true);
      packet.set(new Uint8Array(pcm),4);
      ws.send(packet);
    }else if(activeMic())ws.send(pcm);
  }
  function sendOpus(data,id){
    if(!tx||tx!==id||!ready||ws?.readyState!==WebSocket.OPEN)return;
    if(ws.bufferedAmount>=3200){txDrops++;return}
    const target=new DataView(data.buffer).getUint32(0,true);
    if(privateVoice()?call.state==='active'&&call.call===target:activeMic()&&target===0)ws.send(data);
  }
  async function startVoice(){
    if(bridge.checked&&!bridgeReady()){bridgeReport();return}
    alert.textContent='';starting=true;muted=false;update();
    let current;
    try{
      const ctx=new AudioContext({latencyHint:'interactive'});
      current=voice={ctx,push:()=>{}};
      current.codec=new TSAVRadioCodec(sendOpus,pcm=>{if(voice===current)current.push(pcm)},()=>codecError(current));
      await ctx.resume();
      if(current!==voice)return;
      if(ctx.audioWorklet){
        try{
          await ctx.audioWorklet.addModule('/channel-audio.js');
          if(current!==voice)return;
          const node=new AudioWorkletNode(ctx,'planner-voice',{outputChannelCount:[2],channelCount:1,channelCountMode:'explicit'});
          node.port.onmessage=e=>write(e.data.pcm,e.data.token);
          current.node=node;
          current.push=data=>node.port.postMessage(data);
        }catch{ /* Older embedded browsers may expose only part of AudioWorklet. */ }
      }
      if(current!==voice)return;
      if(!current.node){
        const io=new TSAVRadioAudio(ctx.sampleRate,write);
        current.node=ctx.createScriptProcessor(512,1,2);
        current.node.onaudioprocess=e=>io.process(e.inputBuffer.getChannelData(0),e.outputBuffer.getChannelData(0),e.outputBuffer.getChannelData(1));
        current.push=data=>io.receive(data);
      }
      const sink=outputDevice.value;
      if(sink&&ctx.setSinkId){
        await ctx.setSinkId(sink);
        if(current!==voice)return;
      }
      if(sink&&!ctx.setSinkId){
        const player=current.player=new Audio();
        const out=ctx.createMediaStreamDestination();
        await player.setSinkId(sink);
        if(current!==voice)return;
        current.node.connect(out);current.sink=out;
        player.srcObject=out.stream;
        await player.play();
        if(current!==voice)return;
      }else current.node.connect(ctx.destination);
      starting=false;
      refreshMix();
      if(!routes())throw Error();
      update();
    }catch{
      if(current&&current!==voice)return;
      if(privateVoice())hangUp();else closeVoice();
      alert.textContent='Voice unavailable. Check audio output and browser support. Chat is still available.';
    }
  }
  function closeMic(){
    stopTest();release();
    voice?.mic?.stop();
    if(voice)voice.mic=null;
    openingMic=false;update();
  }
  function closeVoice(){
    closePack();
    closeMic();
    if(voice){
      send({type:'route',listen:[],talk:[],requestId:++routeId});
      clearTimeout(voice.tailTimer);
      voice.codec?.stop();
      voice.codec?.clear();
      voice.node?.disconnect();
      if(voice.player){voice.player.pause();voice.player.srcObject=null}
      voice.ctx.close().catch(()=>{});
      voice=null;
    }
    starting=false;update();
  }
  listen.onclick=()=>voice?closeVoice():startVoice();
  mute.onclick=()=>{
    muted=!muted;clearAudio();routes();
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
      const device=inputDevice.value,native=nativeInputs.get(device);
      const echo=find('.rc-echo').checked,noise=find('.rc-noise').checked,agc=find('.rc-agc').checked;
      try{
        if(native)throw Error('Windows input selected');
        const stream=await navigator.mediaDevices.getUserMedia({audio:{channelCount:1,
          echoCancellation:echo,noiseSuppression:noise,autoGainControl:agc,...(device?{deviceId:{exact:device}}:{})}});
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
        if(current!==voice||!window.TSAVNativeMic||(device&&!native))throw error;
        current.push({nativeOptions:{echo,noise,agc}});
        source=await window.TSAVNativeMic.open(pcm=>{
          const id=tx||localTest?.id;
          if(voice===current&&id)current.push({nativePCM:pcm,token:id});
        },failed,native);
      }
      if(current!==voice||!openingMic){source.stop();return}
      voice.mic=source;openingMic=false;update();
    }catch{failed()}
  }
  mic.onclick=()=>voice.mic?closeMic():enableMic();
  function press(open=false,urgent=false){
    if(localTest||(urgent&&!canPriority)||privateVoice()||!voice?.mic||activeMic()||!targets.size||document.hidden)return;
    if(voice.ctx.state!=='running')voice.ctx.resume().catch(()=>{});
    alert.textContent='';
    latched=open;held=!open;priority=urgent;
    if(!routes()){priority=held=latched=false}
    update();
  }
  function silence(){
    tx=0;
    voice?.codec?.stop();
    if(voice?.mic)voice.mic.enabled=false;
    voice?.push({token:0});
  }
  function release(){
    if(!activeMic()&&!tx)return;
    priority=held=latched=false;silence();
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
  ptt.onpointerup=ptt.onpointercancel=ptt.onlostpointercapture=ptt.onblur=()=>{if(!priority)releaseHold()};
  ptt.onkeydown=e=>{if(e.code==='Space'||e.key==='Enter'){e.preventDefault();if(!e.repeat)press()}};
  ptt.onkeyup=e=>{if(e.code==='Space'||e.key==='Enter'){e.preventDefault();releaseHold()}};
  priorityKey.onpointerdown=e=>{
    if(e.button!==0||!e.isPrimary)return;
    priorityKey.setPointerCapture(e.pointerId);
    press(false,true);
  };
  priorityKey.oncontextmenu=e=>e.preventDefault();
  priorityKey.onpointerup=priorityKey.onpointercancel=priorityKey.onlostpointercapture=priorityKey.onblur=()=>{if(priority)releaseHold()};
  priorityKey.onkeydown=e=>{if(e.code==='Space'||e.key==='Enter'){e.preventDefault();if(!e.repeat)press(false,true)}};
  priorityKey.onkeyup=ptt.onkeyup;
  function statusPack(){
    const button=find('.rc-pack');
    button.hidden=!window.BroadcastChannel;
    button.textContent=pack?'Dock beltpack':'Detach beltpack';
    if(!pack)return;
    pack.bus.postMessage({type:'state',state:{
      show:find('.rc-show').textContent,version,ready:!!(ready&&voice&&!privateVoice()),
      channels:channels.map(c=>({name:c,listen:rx.has(c),talk:targets.has(c),
        speaking:members.filter(m=>m.talk.includes(c)).map(m=>m.id===user.id?'You':m.name),
        muted:strips.get(c)?.mute||strips.get(c)?.gain===0})),
      muted,enabled:!!voice?.mic,selected:targets.size,held,latched,priority,canPriority,tx:!!tx,
      signal:signalLabel(),status:floor.textContent
    }});
  }
  function closePack(silenceMic=false){
    const current=pack;
    if(!current)return;
    pack=null;
    clearInterval(current.timer);
    current.bus.postMessage({type:'closed'});
    current.bus.close();
    current.popup?.close();
    if(current.native)void window.TSAVNativeMic.beltpack('close',current.pair).catch(()=>{});
    if(silenceMic)release();
    update();
  }
  find('.rc-pack').onclick=async()=>{
    if(pack){closePack(true);toggle(true);return}
    if(!voice||privateVoice()||!ready||!window.BroadcastChannel)return;
    release();
    const pair=crypto.randomUUID().replace(/-/g,'');
    const bus=new BroadcastChannel('planner-radio-'+pair);
    const current=pack={pair,bus,native:!!window.TSAVNativeMic,last:performance.now(),opened:false};
    const fail=()=>{
      if(pack!==current)return;
      closePack(true);
      alert.textContent='Could not open the beltpack. Allow pop-ups for this host and try again.';
    };
    bus.onmessage=({data})=>{
      if(current!==pack||!data)return;
      if(data.type==='ready'){current.opened=true;current.last=performance.now();toggle(false);statusPack();return}
      if(data.type==='close'){closePack(true);toggle(true);return}
      if(data.type==='pulse'){
        current.last=performance.now();
        if(held&&current.pressed&&!data.pressed){current.pressed=false;releaseHold()}
        return;
      }
      if(data.type==='release'){current.pressed=false;releaseHold();return}
      if(!current.opened||!ready||!voice||privateVoice()||data.version!==version)return;
      if(data.type==='mute')mute.click();
      else if(data.type==='live')live.click();
      else if(data.type==='hold'&&(!data.priority||canPriority)){
        if(activeMic())return;
        current.pressed=true;
        press(false,!!data.priority);
      }else if(data.type==='listen'||data.type==='talk'){
        const box=Array.from(matrix.querySelectorAll('[data-'+data.type+']'))
          .find(b=>b.dataset[data.type]===data.name);
        if(box)box.click();
      }
      statusPack();
    };
    current.timer=setInterval(()=>{
      if(!current.opened){
        if(performance.now()-current.last>6000)fail();
        return;
      }
      if(current.popup?.closed||performance.now()-current.last>(current.pressed?1500:4500)){
        closePack(true);toggle(true);
      }else bus.postMessage({type:'pulse'});
    },400);
    try{
      if(current.native){
        const reply=await window.TSAVNativeMic.beltpack('open',pair);
        if(!reply.opened)fail();
      }else{
        current.popup=window.open('/beltpack.html#'+pair,'_blank','popup,width=385,height=515,resizable');
        if(!current.popup)fail();
      }
    }catch{fail()}
    update();
  };
  // A preset contains route names or account IDs only. Access keys, message text,
  // microphone state and call history are never written to the browser store.
  function storeName(kind){return 'tsav.intercom.'+JSON.stringify([origin,show,user.id,kind])}
  function presetEditor(kind,capture,recall){
    const pad=find('.rc-'+kind+' .rc-pad');
    pad.insertAdjacentHTML('beforeend',`
      <div class="rc-row"><input placeholder="Rehearsal, Doors, Show, Strike…" maxlength="40" aria-label="Preset name">
        <button type="button" class="rc-store">Save new</button></div>
      <div class="rc-row"><select aria-label="Saved preset"></select>
        <button type="button" class="rc-recall">Review</button><button type="button" class="rc-forget">Delete</button></div>
      <small role="status"></small>
      <div class="rc-row" hidden><button type="button" class="rc-apply">Apply preset</button><button type="button" class="rc-abort">Cancel</button></div>`);
    const field=pad.querySelector('input'),list=pad.querySelector('select'),report=pad.querySelector('[role=status]');
    const apply=pad.querySelector('.rc-apply'),cancel=pad.querySelector('.rc-abort');
    const read=()=>{
      try{
        const values=JSON.parse(localStorage.getItem(storeName(kind))||'[]');
        return new Map(values);
      }catch{return new Map()}
    };
    let pending=null;
    function reset(message=''){
      report.textContent=message;
      apply.parentElement.hidden=true;
      pending=null;
    }
    function refresh(selected){
      const values=read();
      list.replaceChildren(...Array.from(values.keys(),name=>new Option(name,name)));
      if(values.has(selected))list.value=selected;
      for(const el of [list,pad.querySelector('.rc-forget'),pad.querySelector('.rc-recall')])el.disabled=!list.length;
    }
    function save(values,selected,message){
      try{
        localStorage.setItem(storeName(kind),JSON.stringify([...values]));
        reset(message);refresh(selected);
      }catch{reset('Storage unavailable. Check browser settings.')}
    }
    pad.querySelector('.rc-store').onclick=()=>{
      const name=field.value.trim(),values=read();
      if(!name||values.has(name)||values.size>=24)return reset('Enter a new name. Keep up to 24 presets.');
      try{values.set(name,capture());save(values,name,'Saved on this device.');field.value=''}
      catch(e){reset(e.message)}
    };
    function review(remove){
      const name=list.value,value=read().get(name);
      if(!value){refresh();return reset('Preset unavailable.')}
      try{
        report.textContent=remove?'Remove '+name+' from this device?':recall(value,name,false);
        pending={value,name,remove};
        apply.textContent=remove?'Confirm delete':'Apply preset';
        apply.parentElement.hidden=false;
      }catch(e){reset(e.message)}
    }
    pad.querySelector('.rc-forget').onclick=()=>review(true);
    pad.querySelector('.rc-recall').onclick=()=>review(false);
    list.onchange=cancel.onclick=()=>reset();
    apply.onclick=()=>{
      if(!pending)return;
      const {name,remove,value}=pending,values=read();
      if(JSON.stringify(values.get(name))!==JSON.stringify(value))return reset('Preset changed. Review it again.');
      if(remove){values.delete(name);save(values,null,'Preset deleted.');return}
      try{
        reset(kind==='planpreset'?'Check the result under Save assignment.':'Applied. Mic off.');
        recall(value,name,true);
      }catch(e){reset(e.message)}
    };
    refresh();
    return {reset};
  }
  presetEditor('mypreset',()=>({talk:routeNames(targets),listen:routeNames(rx),strips:[...strips],muted}),
    (value,name,commit)=>{
      const {listen,talk}=value,settings=new Map(value.strips);
      const applicable=c=>channels.includes(c);
      if(!talk.every(applicable)||!listen.every(applicable))throw Error('This preset needs channels you no longer have.');
      if(!commit)return 'Listen · '+(listen.join(', ')||'None')+(value.muted?' (muted)':'')+
        '\nTalk · '+(talk.join(', ')||'None')+'\nApply saved mixer settings and close mic?';
      if(call||!ready||starting)throw Error('Wait for crew voice to be available.');
      stopTest();release();clearAudio();
      rx.clear();targets.clear();
      for(const c of listen)rx.add(c);
      for(const c of talk)targets.add(c);
      muted=!!value.muted;
      for(const c of channels){
        const s=settings.get(c);
        if(s)strips.set(c,{gain:Math.max(0,Math.min(150,Number(s.gain)||0)),
          pan:Math.max(-100,Math.min(100,Number(s.pan)||0)),mute:!!s.mute,solo:!!s.solo});
      }
      drawRoutes();routes();update();
    });

  // A call light is a visual notification with a one-time acknowledgment.
  // The server chooses the recipients of a line check from the current roster.
  const lamp=find('.rc-lamp'),roll=find('.rc-roll'),signalNote=find('.rc-signal-note');
  const signals=new Map(),rounds=new Map();
  function clearSignals(){
    signals.clear();rounds.clear();
    signalNote.textContent=find('.rc-replies').textContent='';
    lamp.hidden=true;lamp.replaceChildren();
    statusPack();
  }
  function signalLabel(){
    const msg=signals.values().next().value;
    return msg?(msg.mode==='roll'?'Line check · ':'Call light · ')+msg.name:'';
  }
  function respond(signal,heard=true){
    if(!signal||!signals.has(signal.code))return;
    send({type:'confirmSignal',code:signal.code,heard});
    signals.delete(signal.code);drawSignals();
  }
  function drawSignals(){
    const msg=signals.values().next().value;
    lamp.replaceChildren();lamp.hidden=!msg;
    if(msg){
      const heading=document.createElement('strong');
      heading.textContent=signalLabel()+(signals.size>1?' (+'+(signals.size-1)+')':'');
      lamp.append(heading);
      const replies=msg.mode==='roll'?['I hear you','No audio']:['Acknowledge'];
      const row=document.createElement('div');row.className='rc-row';
      replies.forEach((reply,i)=>{
        const button=document.createElement('button');
        button.type='button';button.textContent=reply;button.onclick=()=>respond(msg,!i);
        row.append(button);
      });
      lamp.append(row);
    }
    statusPack();board?.lights();
  }
  function ring(id){if(id&&consoleMode)send({type:'beacon',peer:id})}
  find('.rc-beacon').onclick=()=>ring(recipient);
  roll.onclick=()=>{if(manager&&consoleMode)send({type:'roll'})};
  function drawRound(round){
    const rows=[...round.people].map(([id,p])=>p.name+' · '+(p.answer||
      (round.until<=performance.now()?'No reply':!online(id)?'Offline':'Waiting')));
    if(round.mode==='beacon')signalNote.textContent='Call light · '+rows[0];
    else find('.rc-replies').textContent=rows.join('\n');
  }
  function consoleEvent(msg){
    if(msg.type==='probe'){
      if(msg.seq!==probe.seq)return;
      find('.rc-rtt').textContent=(performance.now()-probe.at).toFixed(1)+' ms';
      const total=msg.dropped+msg.sent;
      find('.rc-loss').textContent=total?(100*msg.dropped/total).toFixed(2)+'%':'—';
      find('.rc-counts').textContent=msg.sent.toLocaleString()+' sent by relay • '+msg.dropped+
        ' relay drops • '+txDrops+' uplink drops';
      return;
    }
    if(msg.type==='signal'){
      for(const [code,item] of signals)if(item.mode===msg.mode&&item.peer===msg.peer)signals.delete(code);
      signals.set(msg.code,{...msg,until:performance.now()+60000});drawSignals();
    }else if(msg.type==='signalSent'){
      const people=new Map(msg.people.map(id=>{
        const name=online(id)?.name||'Crew';
        return [id,{name:members.filter(a=>a.name===name).length>1?name+' '+id.slice(-6):name}];
      }));
      for(const [code,r] of rounds)if(r.mode===msg.mode&&(r.mode==='roll'||r.people.has(msg.people[0])))rounds.delete(code);
      const round={mode:msg.mode,people,until:performance.now()+60000};
      rounds.set(msg.code,round);drawRound(round);
    }else{
      const round=rounds.get(msg.code),p=round?.people.get(msg.peer);
      if(p){p.answer=round.mode==='beacon'?'Acknowledged':msg.heard?'Hearing':'No audio';drawRound(round)}
    }
  }

  // Use 20 ms interarrival variation for jitter. WS is reliable, so relay
  // drops and local backpressure are distinct from radio/IP packet loss.
  const probe={seq:0},arrivals=new Map(),health=find('.rc-health'),loop=find('.rc-loop');
  const meter=find('.rc-meter'),db=find('.rc-db'),loopNote=find('.rc-loop-note');
  let nextProbe=0,jitter=null,peak=0,lastReading=0;
  function trackArrival(id){
    if(!health.open)return;
    const now=performance.now(),interval=now-(arrivals.get(id)??-1000);
    if(interval<180)jitter=((jitter??0)*15+Math.abs(interval-20))/16;
    if(arrivals.size>128)arrivals.clear();
    arrivals.set(id,now);
  }
  function readMeter(pcm,factor=1){
    const samples=new Int16Array(pcm);
    for(let i=0;i<samples.length;i++){
      if(factor!==1)samples[i]=Math.round(samples[i]*factor);
      peak=Math.max(peak,Math.abs(samples[i]));
    }
    lastReading=performance.now();
  }
  function resetHealth(){
    nextProbe=txDrops=peak=lastReading=0;jitter=null;arrivals.clear();
    for(const cls of ['.rc-rtt','.rc-jitter','.rc-loss'])find(cls).textContent='—';
    find('.rc-counts').textContent='Waiting for audio.';
    meter.value=0;db.textContent='Off';
  }
  function healthTick(){
    if(!ready)return;
    const now=performance.now();
    for(const [code,msg] of signals)if(msg.until<=now){signals.delete(code);drawSignals()}
    for(const [code,r] of rounds)if(r.until<=now){drawRound(r);rounds.delete(code)}
    if(!health.open||panel.hidden||room.hidden)return;
    if(consoleMode&&now>=nextProbe){
      probe.at=now;send({type:'probe',seq:++probe.seq});nextProbe=now+2000;
    }
    const level=Math.max(-60,Math.round(20*Math.log10(peak/32768)));
    db.textContent=lastReading&&now-lastReading<400?level+' dBFS':'Off';
    meter.value=level+60;peak=0;
    find('.rc-jitter').textContent=jitter===null?'—':jitter.toFixed(1)+' ms';
  }
  const healthTimer=setInterval(healthTick,200);
  health.ontoggle=()=>{arrivals.clear();jitter=null;if(!health.open)stopTest();else healthTick()};
  function stopTest(){
    if(!localTest)return;
    const prev=localTest;localTest=null;
    clearTimeout(prev.deadline);
    prev.gain.disconnect();
    silence();
    loopNote.textContent='Test stopped. Use headphones for the next test.';
    update();
  }
  function testPlayback(pcm){
    const ctx=voice.ctx,run=localTest;
    readMeter(pcm);
    const data=ctx.createBuffer(1,320,16000),samples=data.getChannelData(0);
    const raw=new Int16Array(pcm);
    for(let i=0;i<raw.length;i++)samples[i]=raw[i]/32768;
    const player=ctx.createBufferSource();
    player.buffer=data;player.connect(run.gain);
    run.start=Math.max(ctx.currentTime+.012,run.start);
    if(run.start>ctx.currentTime+.25)return;
    player.start(run.start);run.start+=.02;
  }
  loop.onclick=()=>{
    if(localTest){stopTest();return}
    if(!voice?.mic||call||activeMic()||bridge.checked||document.hidden)return;
    const gain=voice.ctx.createGain();
    gain.gain.value=.25;
    gain.connect(voice.sink||voice.ctx.destination);
    localTest={id:-(++token),gain,start:0,deadline:setTimeout(stopTest,10000)};
    loopNote.textContent='Local test at 25% • no transmission. Speak into your headset.';
    voice.mic.enabled=true;
    if(!voice.mic.native)voice.push({token:localTest.id});
    update();
  };

  // Explicit input and output endpoints for a dedicated two-way bridge.
  // Nothing can auto-open a mic or reroute a private call onto the return.
  const bridge=find('.rc-linked'),trim=find('.rc-inlevel'),discover=find('.rc-discover');
  function bridgeReady(){
    return inputDevice.value&&outputDevice.value&&inputDevice.value!==outputDevice.value;
  }
  function bridgeReport(){
    const note=find('.rc-bridge-note');
    note.textContent=!bridge.checked?'Disables Whisper and local loopback. Join voice, select buses, then open your mic to send audio.':
      !bridgeReady()?'Select a specific input and separate return in Audio setup. System defaults are blocked.':
      'Send from '+inputDevice.selectedOptions[0].text+' • return to '+outputDevice.selectedOptions[0].text+
      ' • no Whisper or local test. Check the external mix-minus before opening your mic.';
  }
  discover.onclick=async()=>{
    try{
      const stream=await navigator.mediaDevices.getUserMedia({audio:true});
      try{await find('.rc-scan').onclick()}finally{stream.getTracks().forEach(t=>t.stop())}
    }catch{alert.textContent='Check browser permissions or use Refresh devices in Audio setup.'}
    bridgeReport();
  };
  bridge.onchange=()=>{
    if(bridge.checked){
      for(const c of ['.rc-noise','.rc-echo','.rc-agc'])find(c).checked=false;
      find('.rc-setup').open=true;
    }else{
      for(const c of ['.rc-noise','.rc-echo','.rc-agc'])find(c).checked=true;
    }
    bridgeReport();update();
  };
  inputDevice.onchange=outputDevice.onchange=()=>{bridgeReport();update()};
  function deviceChange(){
    if(!voice)return;
    if(bridge.checked){
      closeVoice();
      alert.textContent='Audio devices changed. Bridge disconnected. Review both endpoints before rejoining.';
    }else{
      loopNote.textContent='Audio devices changed. Check your mic and headset before continuing.';
    }
  }
  navigator.mediaDevices?.addEventListener?.('devicechange',deviceChange);
  function consoleStatus(){
    roll.hidden=!consoleMode||!manager;
    bridge.disabled=discover.disabled=!!voice||!!call||starting;
    trim.disabled=!bridge.checked;
    if(bridge.checked){
      listen.disabled=starting||(!voice&&!bridgeReady());
      bridgeReport();
    }
    if(localTest){
      live.disabled=ptt.disabled=priorityKey.disabled=true;
      floor.textContent='Local headset test • no transmission';
    }else{
      loopNote.textContent=bridge.checked?'Loopback is unavailable in external interface mode.':
        activeMic()?'Mic live. Mute before testing.':'Join voice and enable a muted mic. Headphones only. Your test stays local.';
    }
    loop.disabled=!voice?.mic||!!call||activeMic()||bridge.checked;
    loop.textContent=localTest?'Stop headset test':'Test headset for 10 s';
    board?.lights();
  }
  // Elgato 15-key Classic main protocol. WebHID separates the report ID
  // from the payload. The same key map is available to keyboard controllers.
  function createBoard(){
    const grid=find('.rc-padkeys'),command=find('.rc-command'),pair=find('.rc-pair');
    const hint=find('.rc-hint'),keys=find('.rc-keys'),tip=find('.rc-keytip');
    const codes=[...'1234567890QWERT'].map(k=>(/[0-9]/.test(k)?'Digit':'Key')+k);
    const base=new Map([['off','Unused'],['ptt','Hold to talk'],['priority','Hold priority'],
      ['mute','Mute mic'],['latch','Open / close mic'],['phones','Mute headset'],['end','End Whisper'],
      ['ack','Ack call light'],['call','Whisper invitation'],['light','Call light']]);
    const mapname=storeName('keys');
    const defaults=['ptt','priority','mute','phones','ack','call','end','light','latch'];
    let bindings=Array.from({length:15},(_,i)=>defaults[i]||'off');
    try{
      const saved=JSON.parse(localStorage.getItem(mapname));
      if(Array.isArray(saved)&&saved.length===15&&saved.every(v=>typeof v==='string'))bindings=saved;
    }catch{}
    let selection=0,connection=null,pairId=0,holding=null,previous='',items=new Map();
    const buttons=bindings.map((_,i)=>{
      const b=document.createElement('button');
      b.type='button';
      b.onclick=()=>{selection=i;choose()};
      grid.append(b);
      return b;
    });
    function choose(){
      find('.rc-keylabel').textContent='Key '+(selection+1);
      for(const [i,b] of buttons.entries())b.setAttribute('aria-pressed',String(selection===i));
      command.value=bindings[selection];
      tip.textContent='Ctrl + Alt + Shift + '+codes[selection].slice(-1)+
        ' while focused. Whisper and Call light target the selected Direct contact.';
    }
    function choices(){
      const value=JSON.stringify(channels);
      if(previous===value)return;
      previous=value;
      items=new Map(base);
      for(const c of channels){
        items.set('listen:'+c,'Listen · '+c);
        items.set('talk:'+c,'Talk · '+c);
      }
      for(const value of bindings)if(!items.has(value))items.set(value,'Unavailable · '+value);
      command.replaceChildren(...Array.from(items,([value,label])=>new Option(label,value)));
      choose();lights();
    }
    command.onchange=()=>{
      if(holding)releaseHold();
      holding=null;bindings[selection]=command.value;
      try{localStorage.setItem(mapname,JSON.stringify(bindings))}
      catch{hint.textContent='Mappings apply until this page closes.'}
      lights();
    };
    function describe(code){
      const labels={off:'—',ptt:'Talk',priority:'Priority',mute:'Mute',latch:'Live',phones:'Phones',
        end:'Hang up',ack:'Ack',call:'Whisper',light:'Light'};
      const name=code.slice(code.indexOf(':')+1);
      const listen=code.startsWith('listen:'),talk=code.startsWith('talk:');
      const signal=signals.values().next().value;
      let title=labels[code]||(!channels.includes(name)?'—':listen?'Listen':talk?'Talk to':'—');
      const sub=listen||talk?name:code==='call'||code==='light'?selected()?.name||'Select':
        code==='ack'?signal?.name||'Light':code==='latch'?tx?'On air':'Muted':code==='mute'?tx?'Live':'Off':'';
      const lit=(listen&&rx.has(name)&&!muted)||(talk&&targets.has(name))||(code==='phones'&&muted)||
        (code==='mute'&&!tx)||(code==='end'&&!!call)||(code==='ack'&&!!signal)||(code==='call'&&!!call);
      const hot=(code==='latch'&&tx)||(code==='ptt'&&held&&!priority)||(code==='priority'&&priority)||
        (talk&&tx&&!privateVoice()&&targets.has(name))||(code==='ack'&&!!signal)||(code==='mute'&&tx);
      return [title,sub,hot?'hot':lit?'on':'off'];
    }
    function lights(){
      for(const [i,code] of bindings.entries()){
        const [title,sub,style]=describe(code),b=buttons[i],state=JSON.stringify([title,sub,style]);
        if(b.dataset.state!==state){
          b.dataset.state=state;b.dataset.light=style;
          b.textContent=title;
          if(sub){const small=document.createElement('small');small.textContent=sub;b.append(small)}
          b.setAttribute('aria-label','Key '+(i+1)+' · '+(items.get(code)||'Unused'));
        }
        if(connection&&connection.values[i]!==state){
          connection.values[i]=state;
          connection.pending.set(i,[title,sub,style]);
        }
      }
      if(connection&&!connection.writing)void paint(connection);
    }
    function act(i,down,source){
      const id=source+i;
      if(!down){
        if(holding===id){holding=null;releaseHold()}
        return;
      }
      if(!ready||document.hidden||i<0||i>=bindings.length)return;
      const code=bindings[i];
      if(code==='mute'){stopTest();release();update();return}
      if(code==='ack'){
        const signal=signals.values().next().value;
        if(signal?.mode==='beacon')respond(signal);
        return;
      }
      if(code==='light'){ring(recipient);return}
      if(code==='end'){if(call)hangUp();return}
      if(code==='call'){
        if(!call&&selected()&&!bridge.checked&&!invite.disabled){
          if(panel.hidden)toggle(true);
          if(!privatePage)tab(true);
          invite.click();
        }
        return;
      }
      if(!voice||starting||privateVoice()||localTest)return;
      if(code==='ptt'||code==='priority'){
        if(activeMic())return;
        press(false,code==='priority');
        if(held)holding=id;
      }else if(code==='phones')mute.click();
      else if(code==='latch')live.click();
      else if(code.startsWith('listen:')||code.startsWith('talk:')){
        const kind=code.split(':')[0],name=code.slice(kind.length+1);
        const box=Array.from(matrix.querySelectorAll('[data-'+kind+']')).find(el=>el.dataset[kind]===name);
        if(box){if(activeMic()&&kind==='talk')release();box.click()}
      }
    }
    function keyboard(event){
      const i=codes.indexOf(event.code);
      if(i<0||!keys.checked)return;
      if(event.type==='keyup'){act(i,false,'key');return}
      if(!event.ctrlKey||!event.shiftKey||!event.altKey||event.metaKey||event.repeat||
         event.target?.closest?.('input,textarea,select,[contenteditable]'))return;
      event.preventDefault();event.stopImmediatePropagation();
      act(i,true,'key');
    }
    keys.onchange=()=>{if(!keys.checked&&holding?.startsWith('key')){holding=null;releaseHold()}};
    document.addEventListener('keydown',keyboard,true);
    document.addEventListener('keyup',keyboard,true);
    function jpeg([title,sub,style]){
      const canvas=document.createElement('canvas');
      canvas.width=canvas.height=72;
      const ctx=canvas.getContext('2d');
      ctx.translate(72,72);ctx.rotate(Math.PI);
      ctx.fillStyle=style==='hot'?'#ed7028':style==='on'?'#10806f':'#152941';
      ctx.fillRect(0,0,72,72);
      ctx.fillStyle='white';ctx.textAlign='center';ctx.font='bold 15px sans-serif';
      ctx.fillText(title,36,sub?32:41,66);
      ctx.font='13px sans-serif';ctx.fillText(sub.slice(0,12),36,53,66);
      const payload=canvas.toDataURL('image/jpeg',.86).split(',')[1];
      return Uint8Array.from(atob(payload),c=>c.charCodeAt(0));
    }
    async function paint(current){
      current.writing=true;
      try{
        while(connection===current&&current.pending.size){
          const [index,info]=current.pending.entries().next().value;
          current.pending.delete(index);
          const image=jpeg(info);
          for(let pos=0,page=0;pos<image.length&&connection===current;pos+=1016,page++){
            const part=image.subarray(pos,pos+1016);
            const packet=new Uint8Array(1023);
            packet.set([7,index,Number(pos+1016>=image.length),part.length&255,part.length>>8,page&255,page>>8]);
            packet.set(part,7);
            await current.device.sendReport(2,packet);
          }
        }
      }catch{if(current===connection)disconnectBoard('USB feedback failed. Check the controller and reconnect.')}
      finally{current.writing=false}
    }
    async function shutdown(device){
      try{const logo=new Uint8Array(31);logo[0]=2;await device.sendFeatureReport(3,logo)}catch{}
      try{await device.close()}catch{}
    }
    function disconnectBoard(message){
      pairId++;
      if(connection){
        const old=connection;connection=null;
        old.device.removeEventListener('inputreport',old.input);
        holding=null;release();
        void shutdown(old.device);
      }
      pair.textContent='Connect USB';
      pair.disabled=!navigator.hid?.requestDevice;
      hint.textContent=pair.disabled?'Use shortcuts here. USB access requires WebHID in a secure browser.':
        message||'15-key Stream Deck 2019 or Mk.2. Close other controllers before connecting.';
    }
    function removed(event){if(event.device===connection?.device)disconnectBoard('USB disconnected. Mic muted.')}
    navigator.hid?.addEventListener('disconnect',removed);
    pair.onclick=async()=>{
      if(connection){disconnectBoard();return}
      const request=++pairId;
      pair.disabled=true;
      let device;
      try{
        [device]=await navigator.hid.requestDevice({filters:[0x006d,0x0080,0x00a5,0x00b9].map(productId=>({vendorId:0x0fd9,productId}))});
        if(request!==pairId)return;
        if(!device||device.opened)throw Error();
        await device.open();
        if(request!==pairId||!ready){await device.close();return}
        const current=connection={device,pending:new Map(),values:[],pressed:Array(15).fill(false)};
        current.input=({reportId,data})=>{
          if(current!==connection||reportId!==1||data.byteLength<18||data.getUint8(0)!==0||data.getUint16(1,true)!==15)return;
          for(let i=0;i<15;i++){
            const active=data.getUint8(3+i)===1;
            if(active!==current.pressed[i]){current.pressed[i]=active;act(i,active,'usb')}
          }
        };
        device.addEventListener('inputreport',current.input);
        pair.disabled=false;pair.textContent='Disconnect USB';
        hint.textContent='USB connected. Select a position below to edit it. Physical keys operate the radio.';
        lights();
      }catch{if(request===pairId)disconnectBoard('Device unavailable. Close other controllers or use shortcuts.')}
    };
    function reset(){keys.checked=false;disconnectBoard()}
    function destroy(){
      navigator.hid?.removeEventListener('disconnect',removed);
      document.removeEventListener('keydown',keyboard,true);
      document.removeEventListener('keyup',keyboard,true);
    }
    choices();
    return {lights,choices,reset,destroy};
  }
  board=createBoard();

  const visibility=()=>{if(document.hidden){stopTest();release()}else markRead()};
  const stopAudio=()=>{if(privateVoice())hangUp();else closeVoice()};
  const hide=()=>leave('Rejoin to chat with the crew.');
  window.addEventListener('blur',releaseHold);
  window.addEventListener('pagehide',hide);
  window.addEventListener('offline',reconnect);
  window.addEventListener('tsavclosechannels',stopAudio);
  document.addEventListener('visibilitychange',visibility);
  leave();
  return {
    matches:(s,b)=>show===b.id&&s.key===key&&(s.origin||location.origin)===origin,
    rename,
    destroy(){
      leave();board.destroy();clearInterval(healthTimer);navigator.mediaDevices?.removeEventListener?.("devicechange",deviceChange);drafts.clear();dmDrafts.clear();root.remove();
      window.removeEventListener('blur',releaseHold);
      window.removeEventListener('pagehide',hide);
      window.removeEventListener('offline',reconnect);
      window.removeEventListener('tsavclosechannels',stopAudio);
      document.removeEventListener('visibilitychange',visibility);
    }
  };
}
window.TSAVChannels={set};
})();
