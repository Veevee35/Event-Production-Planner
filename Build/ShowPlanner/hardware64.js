// Show devices. Live control uses short-lived authenticated mailboxes on the Production Server.
(function(root){
'use strict';
const labels=['24','25','29.97 DF','30','23.976','29.97 NDF'];
const nominal=i=>[24,25,30,30,24,30][i];
const fps=i=>[24,25,30000/1001,30,24000/1001,30000/1001][i];
const pad=x=>String(x).padStart(2,'0');
function stamp(h,m,s,f,rate){
 if(![h,m,s,f,rate].every(Number.isInteger)||h<0||h>23||m<0||m>59||s<0||s>59||rate<0||rate>=labels.length||f<0||f>=nominal(rate))return null;
 const minutes=h*60+m;
 if(rate===2&&m%10&&s===0&&f<2)return null;
 const number=((minutes*60+s)*nominal(rate)+f)-(rate===2?2*(minutes-Math.floor(minutes/10)):0);
 return {time:[h,m,s].map(pad).join(':')+(rate===2?';':':')+pad(f),ms:number*1000/fps(rate),rate};
}
function training(elapsed,rate){
 let n=Math.floor(elapsed*fps(rate)/1000);
 if(rate===2){
  // 17,982 actual frames per 10-minute block. The first minute has all 1,800 labels.
  const rest=n%17982;
  n+=18*Math.floor(n/17982)+2*Math.max(0,Math.floor((rest-2)/1798));
 }
 const seconds=Math.floor(n/nominal(rate));
 return stamp((1+Math.floor(seconds/3600))%24,Math.floor(seconds/60)%60,seconds%60,n%nominal(rate),rate);
}
function mtc(receive){
 let next=0,part=[];
 return data=>{
  if(data.length!==2||data[0]!==0xf1)return;
  const n=data[1]>>4;
  if(n===0)next=0;
  if(n!==next||n>7){next=0;return}
  part[n]=data[1]&15;next++;
  if(next===8){
   next=0;
   const pair=i=>part[i]+part[i+1]*16;
   const frame=stamp(pair(6)&31,pair(4),pair(2),pair(0),part[7]>>1);
   // MIDI quarter frames describe the frame two frames before the completed packet.
   if(frame)receive({...frame,ms:frame.ms+2000/fps(frame.rate)});
  }
 };
}
function ltc(sampleRate,rate,receive){
 // Forward biphase mark. Two half-cell edges represent one, one full cell represents zero.
 const half=sampleRate/(160*fps(rate));
 let sign=0,count=0,pending=false,bits=[],sync=0;
 function bit(v){
  bits.push(v);if(bits.length>80)bits.shift();
  sync=(sync*2+v)&65535;
  if(bits.length!==80||sync!==0x3ffd)return;
  const group=(i,n)=>bits.slice(i,i+n).reduce((a,x,k)=>a+(x<<k),0);
  const bcd=(i,n)=>group(i,4)>9?99:group(i,4)+10*group(i+8,n);
  if((rate===2)!==Boolean(bits[10]))return;
  const frame=stamp(bcd(48,2),bcd(32,3),bcd(16,3),bcd(0,2),rate);
  if(frame)receive(frame);
 }
 return samples=>{
  for(const sample of samples){
   count++;
   const polarity=sample>.03?1:sample<-.03?-1:sign;
   if(sign===polarity)continue;
   sign=polarity;
   const width=count/half;count=0;
   if(width>.56&&width<1.48){
    if(pending)bit(1);
    pending=!pending;
   }else if(width>=1.48&&width<2.5&&!pending)bit(0);
   else{pending=false;bits=[];sync=0}
  }
 };
}
function players(slots,tolerance,age=0){
 const a=slots.A,b=slots.B;
 const pos=x=>Math.min(x.duration,x.position+(x.playing?(x.age+age)/1000:0));
 const both=!!(a&&b),match=both&&a.digest===b.digest&&Math.abs(a.duration-b.duration)<.05;
 const delta=both?Math.round((pos(b)-pos(a))*1000):null;
 const label=!both?'Waiting for both players':!match?'Media mismatch':a.error||b.error?'Check player error':
  a.playing!==b.playing?'Transport mismatch':Math.abs(delta)>tolerance?'Out of sync':a.playing?'Matched · running':'Matched · paused';
 return {match,delta,label,ready:match&&a.playing&&b.playing&&!a.error&&!b.error&&Math.abs(delta)<=tolerance};
}
const btn=(id,title)=>'<button type="button" data-fixed="1" data-hw="'+id+'">'+title+'</button>';
const tag=(id,text='')=>'<span data-hw="'+id+'">'+text+'</span>';
const row=content=>'<div class="lv-row">'+content+'</div>';
const card=(id,title,value='—')=>'<div><small>'+title+'</small><b data-hw="'+id+'">'+value+'</b></div>';
const number=(id,label,value,max=65535,min=0)=>'<label>'+label+'<input data-hw="'+id+'" type="number" min="'+min+'" max="'+max+'" value="'+value+'"></label>';
const tab=(key,title)=>'<button type="button" data-fixed="1" data-tab64="'+key+'">'+title+'</button>';
const panel=(key,content)=>'<section data-section64="'+key+'">'+content+'</section>';
const grid=(...rows)=>'<div class="hw-grid">'+rows.join('')+'</div>';
function content(){
 return '<summary>Hardware &amp; playback</summary>'+
 row('<b class="hw-mode" data-hw="mode">Simulation</b>'+btn('link','Connect devices')+btn('arm','Arm outputs')+tag('linkState','Local rehearsal only'))+
 '<small data-hw="booking"></small>'+
 '<nav>'+tab('switch','ATEM')+tab('companion','Companion')+tab('osc','OSC')+tab('tc','Timecode')+tab('backup','Playback pair')+'</nav>'+
 panel('switch',grid(card('program','Program'),card('preview','Preview'),card('transition','Transition'))+
 row(number('input','Source ID',3)+btn('previewKey','Set preview')+btn('cut','Cut')+btn('auto','Auto transition'))+
 row('<label><input type="checkbox" data-hw="tally"> Use device tally in command center and crew channels</label>')+
 '<p data-hw="switchInfo"></p><small>Live switching requires a writable bridge, a connected M/E and an armed caller. Confirm preview before taking it to program.</small>')+
 panel('companion',grid(card('cue','Current cue'),card('phase','Phase'),card('mic','Microphone'))+
 row(btn('surface','Enable remote keys')+tag('remote'))+
 row(['Standby','Go','Hold','Cancel','Activity','Mute'].map(k=>btn('key'+k,k==='Go'?'GO key':k+' key')).join(''))+
 '<small>The buttons above test a local example. Connected mode accepts Companion or OSC at this desk only after enabling remote keys. It cannot open a mic or override a readiness hold.</small>')+
 panel('osc',grid(card('oscMode','UDP adapter'),card('in','Last input'),card('out','Last feedback'))+
 row('<label>Send a test packet<select data-hw="oscChoice"><option>/epp/standby</option><option>/epp/go</option><option>/epp/hold</option><option>/epp/mute</option></select></label>'+btn('oscTest','Simulate press')+btn('oscRemote','Enable remote keys'))+
 '<small>Use showbridge64.cjs on a dedicated network. Feedback includes /epp/phase, /epp/cue, /epp/program and /epp/preview. Enable remote keys to receive allowed button presses.</small>')+
 panel('tc',grid(card('stamp','External code'),card('format','Rate'),card('drift','Clock drift'))+
 row('<label>Input<select data-hw="source"><option value="demo">Training clock</option><option value="ltc">LTC audio</option><option value="mtc">MIDI quarter frames</option></select></label>'+
 '<label>LTC rate<select data-hw="rate">'+labels.map((x,i)=>'<option value="'+i+'" '+(i===1?'selected':'')+'>'+x+'</option>').join('')+'</select></label>'+
 btn('devices','List inputs')+'<label>Device<select data-hw="devices"><option value="">Default</option></select></label>'+btn('connect','Start clock')+btn('stop','Stop clock'))+
 row(btn('zero','Set current frame as zero')+'<label><input data-hw="follow" type="checkbox"> Chase rehearsal timeline</label>'+tag('clockState','No input'))+
 '<small>Open Production timeline &amp; replay and load a rehearsal. Set zero on the slate. Drift compares incoming time with the local monotonic clock. Chase seeks the recorded timeline only. Use a dedicated LTC input, never a live crew feed.</small>')+
 panel('backup',grid(card('a','Primary A'),card('b','Backup B'),card('health','Pair status'))+
 row(number('inputA','ATEM input A',1)+number('inputB','ATEM input B',2)+number('limit','Tolerance (ms)',150,2000,1)+tag('skew'))+
 row(btn('pairPlay','Play both')+btn('pairStop','Pause both')+btn('align','Align B to A')+btn('take','Take backup B')+btn('lag','Simulate 1 s lag')+btn('fail','Simulate A loss'))+
 '<details class="hw-local"><summary>Run a player on this desk</summary>'+
 row('<label>Position<select data-hw="slot"><option>A</option><option>B</option></select></label><input type="file" aria-label="Choose local playback clip" data-hw="clip" accept="video/*,audio/*">'+btn('register','Register player')+btn('free','Release player'))+
 '<video data-hw="video" controls muted playsinline></video>'+row(tag('file')+btn('full','Full screen'))+
 '<small>Start on two separate devices. Load the same file, test local playback and patch each display into the stated ATEM input. This monitor starts muted. Verify any program audio route separately.</small></details>'+
 '<small>Positions are estimates from status reports. An aligned, running pair is required before a normal takeover. Loss of A needs a recent matching backup and explicit operator confirmation.</small>')+
 '<output data-hw="msg" role="status"></output>';
}

function mount(before,env){
 const node=document.createElement('details');
 node.className='hw64';node.innerHTML=content();before.before(node);
 const el=k=>node.querySelector('[data-hw="'+k+'"]');
 const text=(k,v)=>{const value=String(v??'');if(el(k).textContent!==value)el(k).textContent=value};
 text('booking','Booking ID · '+env.show);
 const fail=e=>text('msg',e?.message||e);
 const num=k=>{
  const input=el(k),v=input.valueAsNumber;
  if(!Number.isInteger(v)||!input.checkValidity())throw Error('Check '+input.parentElement.textContent+'.');
  return v;
 };
 const video=el('video');
 let linked=false,armed=0,surface=0,closing=false,epoch=0,inspecting=0,busy=false,beat=false,stampAt=0;
 let local=null,clip=null,src='',pulseError='',lastGood=null,lastAction='',received='',slots={},deskId='',tallyWas=false;
 let demoCall='Standby',demoMic=true,demoIn='Waiting',demoOut='/epp/phase Standby';
 const simBridge={pgm:1,pvw:2,connected:true,writable:true,transition:'Idle',simulated:true};
 const simPlayer=title=>({digest:'0'.repeat(64),duration:90,position:12.4,title,age:0,playing:true});
 const demo={A:simPlayer('Opener'),B:simPlayer('Opener'),Bridge:simBridge};
 let demoAt=performance.now(),lastDisplay='';
 let bookingEpoch=null;
 const request=args=>env.request({op:'hardware',bookingEpoch:bookingEpoch??'',...args});
 const fresh=()=>!linked||stampAt>0&&performance.now()-stampAt<2300;
 const live=()=>linked&&fresh()&&env.ready()&&env.controls();
 const output=()=>!linked||live()&&armed>Date.now();
 const publish=()=>linked&&el('tally').checked&&env.controls();
 function tally(){
  if(!publish())return null;
  const b=slots.Bridge;
  return fresh()&&b?.connected&&!b.simulated?{program:b.program,preview:b.preview}:{program:'',preview:''};
 }
 function demoStep(){
  const now=performance.now(),dt=(now-demoAt)/1000;demoAt=now;
  for(const x of [demo.A,demo.B])if(x?.playing)x.position=(x.position+dt)%x.duration;
  for(const [name,key] of [['program','pgm'],['preview','pvw']])simBridge[name]='Camera '+simBridge[key];
  slots=demo;
 }
 function remoteKey(button){
  if(button==='Mute'){demoMic=false;return}
  if(button==='Activity'){text('msg','Example · Audio and camera are online.');return}
  demoCall=button;demoOut='/epp/phase '+button;
 }
 function render(){
  if(!linked)demoStep();
  const b=slots.Bridge||{},s=slots.Surface,c=env.current(),mic=root.TSAVChannels?.snapshot?.(env.show);
  const connected=!!(b.connected&&fresh()),capable=connected&&b.writable&&output();
  const hasInputs=!!(linked&&surface>Date.now()),actors=env.controls()&&env.ready();
  text('mode',linked?'Server link':'Simulation');text('link',linked?'Disconnect devices':'Connect devices');
  node.classList.toggle('hw-linked',linked);
  text('arm',armed>Date.now()?'Disarm outputs':'Arm outputs');
  el('arm').hidden=!linked||!env.controls();el('arm').disabled=!actors||!fresh();
  text('linkState',linked?(!stampAt?'Checking endpoints':!fresh()?'Device status stale':(b.simulated?'Simulated bridge':b.connected?'ATEM online':'No ATEM')+' · '+(armed>Date.now()?'Outputs armed':'Monitor only')):'Local rehearsal only');
  text('program',connected?b.program:'No signal');text('preview',connected?b.preview:'No signal');
  text('transition',connected?b.transition:'Offline');
  text('switchInfo',linked?b.receipt||b.info||'Start showbridge64.cjs with this booking ID.':'Sample M/E 1 · switch locally without touching equipment.');
  for(const k of ['previewKey','cut','auto'])el(k).disabled=!capable;
  if(b.simulated)el('tally').checked=false;
  el('tally').disabled=!linked||!env.controls()||b.simulated===true;
  const t=tally();
  if(t||tallyWas)root.TSAVChannels?.publishTally?.(env.show,t?.program||'',t?.preview||'');
  tallyWas=!!t;
  text('cue',linked?(c?.title||'No cue'):'Opening remarks');
  text('phase',linked?(c?.phase||'Waiting'):demoCall);
  text('mic',linked?(mic?.live?'Live':mic?.ready?'Closed':'Not joined'):demoMic?'Live':'Closed');
  for(const k of ['surface','oscRemote']){
   el(k).hidden=!linked;el(k).disabled=!actors;text(k,hasInputs?'Disable remote keys':'Enable remote keys');
  }
  text('remote',linked?hasInputs?'Receiving on this desk · '+(lastAction||'Waiting for press'):s?'Enabled at '+s.name:'Disabled':'Test the controls without sending a cue.');
  for(const key of node.querySelectorAll('[data-hw^="key"]'))key.disabled=linked;
  text('oscMode',linked?b.osc?'Connected':'Offline':'Simulation');
  text('in',linked?b.oscIn||'—':demoIn);
  text('out',linked?b.oscOut||'—':demoOut);
  el('oscTest').disabled=linked;
  let limit=el('limit').valueAsNumber;
  if(!Number.isFinite(limit)||limit<1||limit>2000)limit=150;
  const pair=players(slots,limit,linked?performance.now()-stampAt:0);
  if(pair.ready&&fresh())lastGood={at:Date.now(),digest:slots.B.digest};
  const goodBackup=pair.ready||(!slots.A&&slots.B?.playing&&!slots.B.error&&lastGood?.digest===slots.B.digest&&Date.now()-lastGood.at<15000);
  for(const name of ['A','B']){
   const x=slots[name];
   text(name.toLowerCase(),x?x.title+' · '+x.position.toFixed(2)+' s · '+(x.error|| (x.playing?'Running':'Paused')):'Offline');
  }
  text('health',!fresh()?'Stale':pair.label);
  text('skew',pair.delta===null?'No reference':'B relative to A · '+(pair.delta>=0?'+':'')+pair.delta+' ms');
  el('pairPlay').disabled=!output()||!pair.match;
  el('pairStop').disabled=!output()||(!slots.A&&!slots.B);
  el('align').disabled=!output()||!pair.match;
  el('take').disabled=!goodBackup||!capable;
  el('lag').hidden=el('fail').hidden=linked;
  el('lag').disabled=!demo.A;text('fail',demo.A?'Simulate A loss':'Restore A');
  el('register').disabled=!linked||!clip||!!local||!fresh();
  el('free').disabled=!local;el('slot').disabled=el('clip').disabled=!!local;
  el('full').disabled=!clip;
  const alert=linked&&(armed||surface||local);
  if(alert&&!node.open)node.querySelector('summary').textContent='Hardware & playback · '+[armed?'outputs armed':'',surface?'remote keys enabled':'',local?'player '+local.slot:''].filter(Boolean).join(' · ');
  else if(lastDisplay!==''||node.open)node.querySelector('summary').textContent='Hardware & playback';
  lastDisplay=alert?'armed':'';
 }
 function tabTo(name){
  for(const e of node.querySelectorAll('[data-tab64]'))e.setAttribute('aria-pressed',String(e.dataset.tab64===name));
  for(const e of node.querySelectorAll('[data-section64]'))e.hidden=e.dataset.section64!==name;
 }
 function send(slot,button,data={}){
  if(!output())throw Error('Arm outputs on the active caller first.');
  const x=slots[slot];
  if(!x)throw Error('Destination unavailable.');
  return request({task:'send',slot,button,sid:x.sid,nonce:crypto.randomUUID(),...data});
 }
 async function switcher(button,input=0){
  const b=slots.Bridge;
  if(!b?.writable||!b.connected||!output())throw Error('Check the selected switcher and arm outputs.');
  if(!linked){
   if(button==='Preview')b.pvw=input;
   if(button==='Program')b.pgm=input;
   if(button==='Cut'||button==='Auto')[b.pgm,b.pvw]=[b.pvw,b.pgm];
   b.transition=button==='Auto'?'Mix complete':button+' complete';return;
  }
  await send('Bridge',button,{input,pgm:b.pgm,pvw:b.pvw});
  text('msg','Switch request sent. Check the device tally.');
 }
 async function playCommand(slot,button,position=0){
  const src=slots[slot];
  if(!src)return;
  if(!linked){
   if(button==='Seek')src.position=position;
   else src.playing=button==='Play';
  }else await send(slot,button,{position,digest:src.digest,align:slot==='B'&&button==='Seek'});
 }
 function releasePlayer(){
  const prior=local;local=null;
  if(prior)clearTimeout(prior.timer);
  if(prior)request({task:'leave',slot:prior.slot,sid:prior.sid}).catch(()=>{});
 }
 function disableRemote(){
  const id=deskId;surface=0;deskId='';
  if(id)request({task:'leave',slot:'Surface',sid:id}).catch(()=>{});
 }
 function disarm(){armed=0;disableRemote();el('tally').checked=false}
 function detach(){
  epoch++;disarm();releasePlayer();
  bookingEpoch=null;
  linked=false;slots={};lastGood=null;stampAt=0;lastAction='';text('msg','');
  if(tallyWas)root.TSAVChannels?.publishTally?.(env.show,'','');
  tallyWas=false;
 }

 async function pulse(){
  if(!linked||beat||closing)return;
  const generation=epoch,start=performance.now(),surfaceId=deskId;
  beat=true;
  try{
   const d=surfaceId?{task:'pulse',sid:surfaceId,slot:'Surface',status:{
    timecode:received,mode:'Director',result:lastAction,mic:!!root.TSAVChannels?.snapshot?.(env.show)?.live
   }}:{task:'view'};
   if(local){
    const participant=local;
    const r=await request({task:'pulse',sid:participant.sid,slot:participant.slot,status:{
     ...clip,position:video.currentTime,playing:!video.paused&&!video.ended,error:participant.error
    }});
    if(epoch!==generation||closing)return;
    if(local===participant&&r.action&&performance.now()-start<=1500&&r.action.digest===clip.digest){
     try{
      clearTimeout(participant.timer);
      if(r.action.button==='Seek')video.currentTime=r.action.position;
      if(r.action.button==='Pause')video.pause();
      if(r.action.button==='Play'){
       const delay=Math.max(0,(r.action.delay||0)-(performance.now()-start)/2);
       participant.timer=setTimeout(()=>{
        if(local!==participant||generation!==epoch||closing)return;
        if(performance.now()-start>1500){participant.error='Late start discarded';return}
        video.play().catch(e=>{participant.error=e.message;fail(e)});
       },delay);
      }
      participant.error='';
     }catch(e){participant.error=e.message;fail(e)}
    }
   }
   if(epoch!==generation||closing)return;
   const r=await request(d);
   if(epoch!==generation||closing)return;
   if(performance.now()-start>1500)throw Error('Slow response. Review the network and re-enable controls.');
   const nextEpoch=r.bookingEpoch??'';
   if(bookingEpoch!==null&&nextEpoch!==bookingEpoch){
    disarm();releasePlayer();lastGood=null;lastAction='';
    fail('Booking replaced. Verify the new room before re-enabling controls.');
   }
   bookingEpoch=nextEpoch;
   slots=r.slots;
   stampAt=performance.now();
   if(r.action&&surfaceId&&deskId===surfaceId&&surface>Date.now()&&live()){
    const action=r.action;
    lastAction=action.by+' · '+action.button;
    if(action.version!==env.version())lastAction+=' · stale';
    else if(action.button==='Mute'){
     if(!root.TSAVChannels?.muteMic?.(env.show))lastAction+=' · mic already off';
    }else if(action.button==='Activity'){
     if(!root.TSAVChannels?.open?.('activity',env.show))lastAction+=' · join crew first';
    }else if(!await env.press(action.button))lastAction+=' · refused';
    text('msg',lastAction);
   }
   pulseError='';
  }catch(e){
   if(epoch!==generation||closing)return;
   disarm();releasePlayer();lastGood=null;slots={};stampAt=0;
   if(pulseError!==e.message)fail(e);pulseError=e.message;
  }finally{beat=false}
 }
 let clockGeneration=0,ctx,stream,midi,processing,freeClock,frame,base=null,seen=0;
 function stopClock(){
  clockGeneration++;freeClock?.();freeClock=null;
  if(midi)midi.onmidimessage=null;midi=null;
  if(processing){processing.onaudioprocess=null;processing.disconnect();processing=null}
  stream?.getTracks().forEach(t=>t.stop());stream=null;
  ctx?.close().catch(()=>{});ctx=null;
  seen=0;frame=null;base=null;received='';
  el('follow').checked=false;
  for(const n of ['stamp','drift','format'])text(n,'—');
  text('clockState','No input');
  el('connect').disabled=false;
 }
 function accept(frameValue){
  const now=performance.now();
  if(!base||frameValue.rate!==base.rate)base={at:now,ms:frameValue.ms,rate:frameValue.rate};
  seen=now;frame=frameValue;
 }
 function timeDisplay(){
  if(!frame)return;
  const freshCode=performance.now()-seen<650;
  received=freshCode?frame.time:'';
  text('stamp',received||'Signal lost');
  text('format',labels[frame.rate]+' fps');
  const delta=frame.ms-base.ms;
  text('drift',freshCode?Math.round(delta-(seen-base.at))+' ms':'—');
  if(!freshCode){text('clockState','Chase suspended');return}
  if(el('follow').checked){
   text('clockState',env.chase(Math.max(0,delta))?'Rehearsal chase · '+(Math.max(0,delta)/1000).toFixed(2)+' s':'Refresh timeline first');
  }else text('clockState','Locked · '+(delta/1000).toFixed(2)+' s from zero');
 }
 async function devices(){
  const key=el('source').value;
  el('devices').replaceChildren(new Option('Default',''));
  if(key==='demo')return;
  const list=key==='ltc'?(await navigator.mediaDevices.enumerateDevices()).filter(d=>d.kind==='audioinput').map(d=>[d.label,d.deviceId]):
   [...(await navigator.requestMIDIAccess()).inputs.values()].map(d=>[d.name,d.id]);
  for(const [i,[name,id]] of list.entries())el('devices').add(new Option(name||'Input '+(i+1),id));
 }
 async function startClock(){
  stopClock();
  const source=el('source').value,key=el('devices').value,rate=+el('rate').value,g=clockGeneration;
  el('connect').disabled=true;
  text('clockState','Waiting for forward timecode');
  try{
   if(source==='demo'){
    const start=performance.now();
    const timer=setInterval(()=>accept(training(performance.now()-start,rate)),15);
    freeClock=()=>clearInterval(timer);return;
   }
   if(source==='mtc'){
    const ports=await navigator.requestMIDIAccess();
    if(g!==clockGeneration)return;
    midi=key?ports.inputs.get(key):ports.inputs.values().next().value;
    if(!midi)throw Error('No MIDI input. Connect an MTC source first.');
    const handle=mtc(accept);
    midi.onmidimessage=e=>handle(e.data);return;
   }
   ctx=new AudioContext();
   await ctx.resume();
   if(g!==clockGeneration)return;
   const mic=await navigator.mediaDevices.getUserMedia({audio:{
    ...(key?{deviceId:{exact:key}}:{}),echoCancellation:false,autoGainControl:false,noiseSuppression:false,channelCount:1}});
   if(g!==clockGeneration){mic.getTracks().forEach(t=>t.stop());return}
   stream=mic;processing=ctx.createScriptProcessor(1024,1,1);
   const process=ltc(ctx.sampleRate,rate,accept);
   processing.onaudioprocess=e=>{e.outputBuffer.getChannelData(0).fill(0);process(e.inputBuffer.getChannelData(0))};
   ctx.createMediaStreamSource(stream).connect(processing);processing.connect(ctx.destination);
  }catch(e){if(g===clockGeneration){stopClock();throw e}}
 }
 function resetClip(){
  inspecting++;releasePlayer();clip=null;
  video.pause();video.removeAttribute('src');video.load();
  if(src)URL.revokeObjectURL(src);src='';
 }
 el('clip').onchange=async e=>{
  const file=e.target.files[0];if(!file)return;
  resetClip();const n=inspecting;
  try{
   text('file','Checking local playback file…');
   const digest=await env.digest(file);
   if(n!==inspecting)return;
   src=URL.createObjectURL(file);
   video.src=src;
   await new Promise((resolve,reject)=>{
    video.onloadedmetadata=resolve;
    video.onerror=()=>reject(Error('File cannot play on this device.'));
   });
   if(n!==inspecting)return;
   if(!Number.isFinite(video.duration)||video.duration<=0)throw Error('No finite clip duration.');
   clip={title:file.name,duration:video.duration,digest};
   text('file',file.name+' · '+video.duration.toFixed(2)+' s · '+digest.slice(0,12));
  }catch(e){if(n===inspecting){resetClip();text('file',e.message)}}
 };
 async function act(key){
  if(key==='link'){
   if(linked){detach();return}
   epoch++;linked=true;slots={};lastGood=null;
   await pulse();return;
  }
  if(key==='arm'){
   if(armed)armed=0;
   else if(live()&&confirm('Arm switching and playback outputs for this booking for 15 minutes?'))armed=Date.now()+900000;
   return;
  }
  if(key==='surface'||key==='oscRemote'){
   if(surface){disableRemote();return}
   if(!live()||!confirm('Allow Companion and configured OSC buttons to operate cues on this desk for 15 minutes?'))return;
   deskId=crypto.randomUUID();surface=Date.now()+900000;
   await pulse();return;
  }
  if(key.startsWith('key')&&!linked)return remoteKey(key.slice(3));
  if(key==='oscTest'&&!linked){
   demoIn=el('oscChoice').value;
   remoteKey({standby:'Standby',go:'Go',hold:'Hold',mute:'Mute'}[demoIn.split('/').pop()]);
   return;
  }
  if(key==='previewKey')return switcher('Preview',num('input'));
  if(key==='cut'||key==='auto'){
   if(linked&&!confirm('Take '+slots.Bridge.preview+' to program via '+key+'?'))return;
   return switcher(key==='cut'?'Cut':'Auto');
  }
  if(key==='register'){
   if(linked&&clip&&!local){
    local={sid:crypto.randomUUID(),slot:el('slot').value,error:''};
    await pulse();
   }
   return;
  }
  if(key==='free'){releasePlayer();return}
  if(key==='full')return video.requestFullscreen();
  if(key==='pairPlay'||key==='pairStop'){
   if(linked&&!confirm((key==='pairPlay'?'Play':'Pause')+' both connected players now?'))return;
   const op=key==='pairPlay'?'Play':'Pause';
   if(linked&&op==='Play'){
    if(!slots.A||!slots.B)throw Error('Recheck both players.');
    await send('A',op,{digest:slots.A.digest,partner:slots.B.sid});
    text('msg','Pair start queued. Check both returns.');
    return;
   }
   const attempts=await Promise.allSettled(['A','B'].map(s=>playCommand(s,op)));
   if(attempts.some(x=>x.status==='rejected'))throw Error('One or both players failed to respond. Check both positions.');
   return;
  }
  if(key==='align'){
   if(!players(slots,num('limit')).match)throw Error('Check both playback copies.');
   if(linked&&!confirm('Seek player B to the reported A position? Confirm B is off program.'))return;
   return playCommand('B','Seek',slots.A.position);
  }
  if(key==='lag'&&!linked){demo.B.position+=1;return}
  if(key==='fail'&&!linked){demo.A=demo.A?null:{...demo.B};return}
  if(key==='take'){
   const a=num('inputA'),b=num('inputB'),check=players(slots,num('limit'));
   if(a===b)throw Error('Select separate inputs for A and B.');
   if(!check.ready&&(slots.A||!slots.B?.playing||slots.B.error||lastGood?.digest!==slots.B.digest||Date.now()-lastGood.at>=15000))throw Error('Verify playback and alignment again.');
   if(slots.Bridge.pgm!==a)throw Error('Confirm the primary is on the expected program input.');
   if(linked&&!confirm((slots.A?'A and B appear aligned.':'A lost. Confirm B is playing the correct frame and sound.')+' Route input '+b+' directly to program now?'))return;
   await switcher('Program',b);
   text('msg',linked?'Take requested. Verify program return and audio.':'Backup on simulated program.');return;
  }
  if(key==='devices')return devices();
  if(key==='connect')return startClock();
  if(key==='stop')return stopClock();
  if(key==='zero'){
   if(!frame||performance.now()-seen>650)throw Error('Wait for valid code first.');
   base={ms:frame.ms,at:seen,rate:frame.rate};
  }
 }

 node.onclick=async e=>{
  const b=e.target.closest('button');
  if(!b||b.disabled)return;
  if(b.dataset.tab64){tabTo(b.dataset.tab64);return}
  if(!b.dataset.hw||busy)return;
  busy=true;text('msg','');
  try{await act(b.dataset.hw)}catch(err){fail(err)}
  finally{busy=false;if(!closing)render()}
 };
 el('source').onchange=()=>{stopClock();el('devices').replaceChildren(new Option('Default',''))};
 el('rate').onchange=el('devices').onchange=stopClock;
 const refresh=setInterval(()=>{
  if(closing)return;
  if((armed||surface)&&(!live()||Date.now()>=Math.max(armed,surface)))disarm();
  if(surface&&Date.now()>=surface)disableRemote();
  if(armed&&Date.now()>=armed)armed=0;
  if(node.open||linked)render();
  if(linked)void pulse();
 },350);
 const sync=setInterval(timeDisplay,50);
 tabTo('switch');render();
 return {
  tally,
  mode(){if(!env.controls()){disarm();render()}},
  close(){
   closing=true;
   clearInterval(refresh);clearInterval(sync);
   stopClock();detach();resetClip();node.remove();
  }
 };
}
const api={mtc,ltc,stamp,training,players,mount};
root.TSAVHardware64=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
