// Local Android Crew monitor. Feed URLs and camera selection live only in this session.
(() => {
'use strict';
const modes = ['program','preview','multiview','camera'];
let panel,requestNumber=0;
const label = v => typeof v === 'string' ? v.trim().slice(0,80) : '';

function source(value) {
  const text=value.trim();
  if (!text) return '';
  if (!/^https:\/\//i.test(text)) throw Error('Use an HTTPS video address.');
  let url;
  try { url=new URL(text); } catch { throw Error('Enter a valid video address.'); }
  if (url.username || url.password || url.hash || url.origin===location.origin)
    throw Error('Use a separate video host without embedded credentials or fragments.');
  return url.href;
}

// WHEP without trickle ICE. Every request is initiated by the operator entering
// a specific feed. A session may only be closed on the same origin that created it.
async function whep(url,video,signal,lost) {
  const peer=new RTCPeerConnection({iceServers:[]});
  const stream=new MediaStream();
  let session;
  signal.addEventListener('abort',()=>{
    peer.close();
    stream.getTracks().forEach(t=>t.stop());
    if(session)fetch(session,{method:'DELETE',credentials:'omit',redirect:'error',referrerPolicy:'no-referrer'}).catch(()=>{});
  },{once:true});
  peer.ontrack=e=>{
    if(signal.aborted)return;
    stream.addTrack(e.track);
    video.srcObject=stream;
    video.play().catch(()=>{});
  };
  peer.onconnectionstatechange=()=>{
    if (peer.connectionState==='failed' && !signal.aborted) lost();
  };
  for (const kind of ['video','audio']) peer.addTransceiver(kind,{direction:'recvonly'});
  await peer.setLocalDescription(await peer.createOffer());
  if(peer.iceGatheringState!=='complete')await new Promise(resolve=>{
    const done=()=>{clearTimeout(timer);resolve();};
    const timer=setTimeout(done,3000);
    peer.onicegatheringstatechange=()=>{if(peer.iceGatheringState==='complete')done();};
    signal.addEventListener('abort',done,{once:true});
  });
  if (signal.aborted) return;
  const response=await fetch(url,{method:'POST',body:peer.localDescription.sdp,
    redirect:'error',credentials:'omit',referrerPolicy:'no-referrer',signal,
    headers:{'Content-Type':'application/sdp','Accept':'application/sdp'}});
  if(response.status!==201 || !/^application\/sdp\b/i.test(response.headers.get('Content-Type')||''))
    throw Error('WHEP handshake failed');
  const loc=response.headers.get('Location');
  if (loc) {
    const endpoint=new URL(loc,url);
    const feed=new URL(url);
    if(endpoint.origin===feed.origin && endpoint.pathname.startsWith(feed.pathname.replace(/\/$/,'')+'/')
        && endpoint.pathname!==feed.pathname && !endpoint.username && !endpoint.password)
      session=endpoint.href;
  }
  const answer=await response.text();
  if(!signal.aborted)await peer.setRemoteDescription({type:'answer',sdp:answer});
}

// Local motion and timecode are synthetic. Tally in a signed-in session always
// comes from the server, never from the presence of a frame or a test pattern.
function bars(canvas,mode,tally,signal) {
  const ctx=canvas.getContext('2d',{alpha:false});
  const colors=['#eaeced','#e9e441','#15ddea','#47da4b','#df42db','#eb4046','#3f46de'];
  const W=canvas.width=960,H=canvas.height=540;
  function tile(x,y,w,h,tag,accent,index) {
    ctx.save();ctx.translate(x,y);ctx.scale(w/W,h/H);
    for(let i=0;i<7;i++){
      ctx.fillStyle=colors[(i+index)%7];ctx.fillRect(W*i/7,0,W/7+1,315);
      ctx.fillStyle=i%2?'#111726':colors[(6-i+index)%7];ctx.fillRect(W*i/7,315,W/7+1,60);
      const grey=35*i;ctx.fillStyle='rgb('+[grey,grey,grey]+')';ctx.fillRect(W*i/7,375,W/7+1,110);
    }
    ctx.fillStyle='#08111e';ctx.fillRect(0,485,W,55);
    ctx.fillStyle='rgba(6,16,29,.9)';ctx.fillRect(258,144,444,105);
    ctx.fillStyle='#fff';ctx.font='bold 54px sans-serif';ctx.textAlign='center';ctx.fillText(tag,480,216,414);
    ctx.fillStyle='#fafafa';ctx.font='bold 25px monospace';ctx.textAlign='left';ctx.fillText('TEST SIGNAL',28,519);
    const t=Date.now(),frame=String(Math.floor((t%1000)*.03)).padStart(2,'0');
    ctx.textAlign='right';ctx.fillText(new Date(t).toISOString().slice(11,19)+':'+frame,932,519);
    ctx.fillStyle=accent;ctx.fillRect(14+(t%4000)/4000*895,451,36,21);
    ctx.strokeStyle=accent;ctx.lineWidth=12;ctx.strokeRect(0,0,W,H);ctx.restore();
  }
  function draw() {
    if(mode==='multiview'){
      for(let i=0;i<4;i++) {
        const name='CAM '+(i+1);
        tile((i%2)*480,Math.floor(i/2)*270,480,270,name,
          tally.program===name?'#ff425b':tally.preview===name?'#46dda3':'#172437',i);
      }
    }else {
      const pre=mode==='preview';
      const name=pre?tally.preview:tally.program;
      tile(0,0,W,H,name||'TEST',pre?'#46dda3':'#ff425b',Number(name.slice(-1))-1||0);
    }
  }
  draw();
  const timer=setInterval(draw,100);
  signal.addEventListener('abort',()=>clearInterval(timer),{once:true});
}

function mount(host,options={}) {
  if(panel)panel.destroy();
  const root=document.createElement('section');
  root.className='cm-panel';
  root.innerHTML=`
    <div class="cm-tabs" role="group" aria-label="Monitor view">
      <button data-view="program">Program</button><button data-view="preview">Preview</button>
      <button data-view="multiview">Multiview</button><button data-view="camera">Camera</button>
    </div>
    <div class="cm-view">
      <div class="cm-surface"></div>
      <div class="cm-blank"><b></b><span></span><button class="cm-retry"></button></div>
      <button class="cm-fill" aria-label="Expand video" title="Expand video" hidden>
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" aria-hidden="true"><path d="M3 9V3H9M15 3H21V9M21 15V21H15M9 21H3V15"/></svg>
      </button>
      <button hidden class="cm-reset">Full grid</button>
      <div class="cm-strip" hidden><strong></strong><button class="cm-exit">Close</button></div>
    </div>
    <div class="cm-readout">
      <div class="cm-tally"><b>PGM</b><strong class="cm-pgm"></strong></div>
      <div class="cm-tally"><b>PVW</b><strong class="cm-pvw"></strong></div>
    </div>
    <div class="cm-operator">
      <div class="cm-lamp" role="status"></div>
      <div class="cm-row"><label>My camera<input maxlength="80" autocomplete="off" placeholder="e.g. CAM 1"></label>
        <button class="cm-use">Set</button></div>
      <div class="cm-row cm-pick"><button class="cm-usepgm">Use PGM</button><button class="cm-usepvw">Use PVW</button></div>
      <small>Match your switcher source label. Camera view shows the Program return and your tally.</small>
    </div>
    <div class="cm-row cm-level" hidden>
      <button class="cm-sound">Audio off</button><input type="range" min="0" max="100" value="50" aria-label="Video audio level">
      <output>50%</output>
    </div>
    <div class="cm-grid" hidden><label>Grid <select aria-label="Multiview grid"><option value="2">2 × 2</option><option value="3">3 × 3</option><option value="4">4 × 4</option></select></label><small>Double-tap a tile to fill the frame.</small></div>
    <div class="cm-info"><span class="cm-status" role="status"></span><button class="cm-reload">Reload</button></div>
    <div class="cm-demo"><button>Take preview</button><small>Simulated cut on this phone only</small></div>
    <details class="cm-config">
      <summary>Video sources</summary>
      <form autocomplete="off">
        <small>Rehearsal follows the linked 3D switcher automatically. Enter a trusted HTTPS URL to override a return. Clear it to follow the show again.</small>
        <div class="cm-fields"></div>
        <small>Addresses stay in memory until you sign out. For audio over intercom, leave video audio off.</small>
        <div class="cm-error" role="alert" hidden></div>
        <div class="cm-row"><button type="button" class="cm-clear">Clear</button><button type="submit" class="cm-apply">Apply sources</button></div>
      </form>
    </details>
    <button class="cm-comms">Back to comms</button>`;
  const $=sel=>root.querySelector('.cm-'+sel);
  const view=$('view'),surface=$('surface'),blank=$('blank'),expand=$('fill'),strip=$('strip');
  const operator=$('operator'),camera=operator.querySelector('input'),lamp=$('lamp');
  const demo=options.demo===true,config=$('config'),grid=$('grid'),layout=grid.querySelector('select');
  const level=$('level'),slider=level.querySelector('input'),sound=$('sound');
  const tally={program:demo?'CAM 1':'',preview:demo?'CAM 2':''};
  let feeds={},mode='',feed='',cameraName=demo?'CAM 1':'',previous='',ifb=false;
  let video=null,soundOn=false,ctrl=null,expanded=false,crop=false,running=false;
  const fields=modes.slice(0,3).map(kind=>{
    const row=document.createElement('div');
    row.className='cm-field';
    row.innerHTML=`<label>${kind[0].toUpperCase()+kind.slice(1)}
      <input type="url" placeholder="https://video.example/${kind}" autocapitalize="off" spellcheck="false" maxlength="2048" autocomplete="off"></label>
      <select aria-label="${kind} format"><option value="auto">Auto</option><option value="whep">WHEP</option><option value="mjpeg">MJPEG</option><option value="video">MP4</option></select>`;
    $('fields').append(row);
    return {kind,url:row.querySelector('input'),type:row.querySelector('select')};
  });
  host.replaceChildren(root);
  camera.value=cameraName;
  $('demo').hidden=!demo;
  $('demo').querySelector('button').onclick=()=>{
    [tally.program,tally.preview]=[tally.preview,tally.program];readout();
  };
  function readout() {
    $('pgm').textContent=tally.program||'No tally';
    $('pvw').textContent=tally.preview||'No tally';
    $('usepgm').disabled=!tally.program;
    $('usepvw').disabled=!tally.preview;
    const match=name=>cameraName && cameraName.toLowerCase()===name.toLowerCase();
    const kind=!cameraName?'set':!tally.program&&!tally.preview?'offline':
      match(tally.program)?'program':match(tally.preview)?'preview':'standby';
    lamp.dataset.state=kind;
    lamp.textContent=({set:'Set your camera',offline:'No tally',program:'On air',preview:'Preview',standby:'Standby'})[kind]
      +(cameraName?' · '+cameraName:'');
    if(kind==='program' && previous && previous!==kind) options.onTally?.();
    previous=kind;
    strip.querySelector('strong').textContent=mode==='camera'?lamp.textContent:
      mode==='multiview'?'Multiview':(mode==='preview'?'PVW  ':'PGM  ')+(tally[mode]||'No tally');
    view.dataset.tally=mode==='camera'?kind:mode;
  }
  function setCamera(name) {camera.value=cameraName=label(name);readout();}
  $('use').onclick=()=>setCamera(camera.value);
  camera.onkeydown=e=>{if(e.key==='Enter'){setCamera(camera.value);camera.blur();}};
  $('usepgm').onclick=()=>setCamera(tally.program);
  $('usepvw').onclick=()=>setCamera(tally.preview);
  $('comms').hidden=typeof options.onComms!=='function';
  $('comms').onclick=()=>options.onComms?.();
  function full(on) {
    expanded=on;
    view.classList.toggle('cm-expanded',on);
    strip.hidden=!on;
    expand.hidden=on || !running;
  }
  function reset() {
    crop=false;surface.style.transform='';$('reset').hidden=true;
  }
  function back() {
    if (crop) {reset();return true;}
    if (expanded) {full(false);return true;}
    if (config.open) {config.open=false;return true;}
    return false;
  }
  $('exit').onclick=()=>{reset();full(false);};
  expand.onclick=()=>full(true);
  $('reset').onclick=reset;
  layout.onchange=reset;
  let lastTap=null;
  surface.onpointerup=e=>{
    if(!running || !e.isPrimary)return;
    const now=performance.now();
    if(!lastTap || now-lastTap.at>380 || Math.hypot(e.clientX-lastTap.x,e.clientY-lastTap.y)>50) {
      lastTap={at:now,x:e.clientX,y:e.clientY};return;
    }
    lastTap=null;
    if(mode!=='multiview') {full(!expanded);return;}
    if(crop) {reset();return;}
    const box=view.getBoundingClientRect(),n=Number(layout.value);
    const width=Math.min(box.width,box.height*16/9),height=width*9/16;
    const x=Math.floor((e.clientX-box.left-(box.width-width)/2)*n/width);
    const y=Math.floor((e.clientY-box.top-(box.height-height)/2)*n/height);
    if(x<0||x>=n||y<0||y>=n)return;
    crop=true;$('reset').hidden=false;
    surface.style.transform='translate('+(-100*x)+'%,'+(-100*y)+'%) scale('+n+')';
  };
  function audio() {
    const gain=Number(slider.value)/100;
    if(video) {
      video.muted=!soundOn;
      video.volume=gain*(ifb ? .2 : 1);
    }
    sound.textContent=soundOn?'Audio on':'Audio off';
    sound.setAttribute('aria-pressed',String(soundOn));
    level.querySelector('output').textContent=ifb && soundOn?'IFB':slider.value+'%';
  }
  sound.onclick=()=>{soundOn=!soundOn;audio();};
  slider.oninput=audio;
  let picture=null, returnTally=null, channelTally={};
  function stop() {
    picture=null;
    if(returnTally){
      returnTally=null;
      tally.program=label(channelTally.program);tally.preview=label(channelTally.preview);
      readout();
    }
    running=false;lastTap=null;reset();full(false);
    if(ctrl)ctrl.abort();
    ctrl=null;
    if(video) {
      video.muted=true;video.pause();video.srcObject=null;
      video.removeAttribute('src');video.load();video=null;
    }
    const image=surface.querySelector('img');
    if(image)image.removeAttribute('src');
    surface.replaceChildren();
    soundOn=false;level.hidden=true;grid.hidden=true;
  }
  function play() {
    stop();
    const current=feeds[feed];
    const isDemo=!current && demo;
    const title=feed[0].toUpperCase()+feed.slice(1);
    $('reload').hidden=!current;
    $('demo').hidden=!isDemo;
    $('status').textContent=isDemo?'Local test pattern':current?'Connecting…':'Picture supplied separately';
    blank.hidden=false;
    function message(heading,body,button) {
      blank.hidden=false;
      blank.querySelector('b').textContent=heading;
      blank.querySelector('span').textContent=body;
      $('retry').textContent=button||'';
      $('retry').hidden=!button;
    }
    if (!current && !demo) {
      if(options.picture){
        ctrl=new AbortController();
        const signal=ctrl.signal, canvas=document.createElement('canvas');
        const ctx=canvas.getContext('2d',{alpha:false});
        const wide=feed==='multiview';
        canvas.width=wide?1280:640;canvas.height=wide?720:360;
        let stamp='',ticket=0,timer,stale,loading=false,expectedGrid=0;
        const wait=()=>{
          stamp='';running=false;expand.hidden=true;grid.hidden=true;returnTally=null;
          tally.program=label(channelTally.program);tally.preview=label(channelTally.preview);readout();
          ctx.clearRect(0,0,canvas.width,canvas.height);
          reset();full(false);
          message('Waiting for '+title,'In Show operations, choose Crew server and Link rehearsal.','Set source');
          $('status').textContent='Waiting for rehearsal';
        };
        const pull=()=>{
          if(signal.aborted||loading)return;
          ticket=++requestNumber;
          options.picture({type:'picture',ticket,after:stamp});
          timer=setTimeout(pull,2200);
        };
        const next=ms=>{clearTimeout(timer);if(!signal.aborted)timer=setTimeout(pull,ms)};
        const alive=()=>{clearTimeout(stale);stale=setTimeout(wait,3000)};
        picture=async data=>{
          if(signal.aborted||data.ticket!==ticket||loading)return;
          clearTimeout(timer);
          if(!data.live){if(running)wait();next(1100);return}
          if(!data.jpeg){if(running)alive();next(90);return}
          loading=true;
          try{
            const img=new Image();
            img.src='data:image/jpeg;base64,'+data.jpeg;
            await img.decode();
            if(signal.aborted)return;
            if(img.naturalWidth!==1280||img.naturalHeight!==1080)throw Error();
            ctx.drawImage(img,feed==='preview'?640:0,wide?360:0,canvas.width,canvas.height,0,0,canvas.width,canvas.height);
            if(!running){
              surface.replaceChildren(canvas);running=true;expand.hidden=expanded;blank.hidden=true;
              grid.hidden=!wide;layout.disabled=true;
            }
            if(wide&&expectedGrid!==data.grid){reset();expectedGrid=data.grid;layout.value=String(data.grid)}
            stamp=data.stamp;returnTally=data;
            tally.program=label(data.program);tally.preview=label(data.preview);
            readout();$('status').textContent='3D rehearsal • '+title;
            alive();next(130);
          }catch{if(!signal.aborted){wait();next(1100)}}finally{loading=false}
        };
        signal.addEventListener('abort',()=>{clearTimeout(timer);clearTimeout(stale)},{once:true});
        $('retry').onclick=()=>{config.open=true;fields.find(f=>f.kind===feed).url.focus()};
        wait();pull();return;
      }
      message(title+' return','Enter a video feed to see the picture.','Set source');
      $('retry').onclick=()=>{config.open=true;fields.find(f=>f.kind===feed).url.focus();};
      return;
    }
    ctrl=new AbortController();
    const signal=ctrl.signal;
    const kind=isDemo?'test':current.type;
    const hint=({whep:'WebRTC · WHEP',mjpeg:'MJPEG · check motion',video:'Video · HTTPS',test:'Local test pattern'})[kind];
    let timeout;
    const ready=()=>{
      if(signal.aborted) return;
      if(kind==='mjpeg' && running) return;
      clearTimeout(timeout);
      running=true;expand.hidden=expanded;blank.hidden=true;$('status').textContent=hint;
      grid.hidden=feed!=='multiview';
      layout.disabled=isDemo;
      if(isDemo)layout.value='2';
      level.hidden=!video;
      audio();
    };
    const lost=()=>{
      if(signal.aborted) return;
      stop();
      $('status').textContent='Video unavailable';
      message('No picture','Check the URL, format and trusted certificate.','Retry');
      $('retry').onclick=play;
    };
    if(isDemo) {
      const canvas=document.createElement('canvas');
      surface.append(canvas);bars(canvas,feed,tally,signal);ready();
      return;
    }
    message('Opening '+title,'Waiting for video');
    timeout=setTimeout(lost,12000);
    signal.addEventListener('abort',()=>clearTimeout(timeout),{once:true});
    if(kind==='mjpeg') {
      const img=document.createElement('img');
      img.alt=title;img.referrerPolicy='no-referrer';
      img.onload=ready;img.onerror=lost;
      surface.append(img);img.src=current.url;
    } else {
      video=document.createElement('video');
      video.playsInline=true;video.autoplay=true;video.muted=true;
      video.disableRemotePlayback=true;
      video.onplaying=()=>{if(video?.videoWidth)ready();};
      video.onresize=()=>{if(video?.videoWidth && !video.paused)ready();};
      video.onwaiting=()=>{
        if(signal.aborted)return;
        $('status').textContent='Buffering…';
        clearTimeout(timeout);timeout=setTimeout(lost,12000);
      };
      video.onended=lost;video.onerror=lost;
      surface.append(video);
      if(kind==='whep')whep(current.url,video,signal,lost).catch(lost);
      else {video.loop=true;video.src=current.url;}
    }
  }
  function show(next) {
    if(!modes.includes(next)) {
      stop();mode='';root.hidden=true;return;
    }
    if(mode===next && !root.hidden)return;
    mode=next;root.hidden=false;
    feed=mode==='camera'?'program':mode;
    operator.hidden=mode!=='camera';
    root.querySelectorAll('[data-view]').forEach(b=>b.setAttribute('aria-pressed',String(b.dataset.view===mode)));
    readout();if(!document.hidden)play();
  }
  function update(state={}) {
    channelTally=state;
    if(!demo&&!returnTally) {
      tally.program=label(state.program);
      tally.preview=label(state.preview);
    }
    ifb=!!state.ifb;
    readout();audio();
  }
  $('reload').onclick=play;
  root.querySelectorAll('[data-view]').forEach(b=>b.onclick=()=>show(b.dataset.view));
  const form=config.querySelector('form');
  $('clear').onclick=()=>{
    feeds={};
    form.reset();$('error').hidden=true;config.open=false;
    if(mode)play();
  };
  form.onsubmit=e=>{
    e.preventDefault();
    const next={};
    for(const f of fields){
      try {
        const url=source(f.url.value);
        if(!url)continue;
        const path=new URL(url).pathname;
        const type=f.type.value!=='auto'?f.type.value:
          /\/whep\/?$/i.test(path)?'whep':/\.mp4$/i.test(path)?'video':'mjpeg';
        next[f.kind]={url,type};
      }catch(error) {
        $('error').textContent=error.message;$('error').hidden=false;
        f.url.focus();return;
      }
    }
    $('error').hidden=true;
    feeds=next;config.open=false;
    if(mode) {
      if (!feeds[feed] && Object.keys(feeds).length) show(Object.keys(feeds)[0]);
      else play();
    }
  };
  function visibility(){if(document.hidden)stop();else if(mode)play();}
  document.addEventListener('visibilitychange',visibility);
  root.hidden=true;
  readout();
  panel={show,update,back,picture:data=>picture?.(data),destroy(){
    stop();document.removeEventListener('visibilitychange',visibility);
    form.reset();feeds={};root.remove();panel=null;
  }};
}

window.CrewMonitor={mount,picture:data=>panel?.picture(data),show:mode=>panel?.show(mode===undefined?'program':mode),
  update:state=>panel?.update(state),back:()=>panel?.back()||false,destroy:()=>panel?.destroy()};
})();
