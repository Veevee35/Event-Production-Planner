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
// Read-only cross-booking checks. All timestamps except warehouse dates are epoch ms.
const visitStages=['Arrived','Mic fitted','Slides approved','Green room','Standby','On stage','Off stage','Mic returned'];
function liveGate(board,stations){
 const c=board.current,r=board.rules;
 if(!r?.armed||!r.gate||!c?.departments.includes(r.gate)||!['Standby','Hold'].includes(c.phase))return '';
 const team=stations.filter(s=>s.department===r.gate);
 if(!team.length)return r.gate+' is offline';
 const missing=team.filter(s=>!Object.hasOwn(c.answers,s.id));
 return missing.length?'Waiting for '+r.gate+' · '+missing.map(s=>s.name).join(', '):'';
}
function rulePreview(r,{missing,failed,seconds}){
 const rows=[];
 if(r.gate)rows.push(missing?'Block GO for cues targeting '+r.gate:'Allow GO after '+r.gate+' replies');
 if(r.source&&r.fallback)rows.push(failed?'Select '+r.fallback+' if available in next branch':'Keep current path');
 if(r.over>0)rows.push(seconds>=r.over?'Alert live crew to overrun':'No overrun alert yet');
 return rows;
}
function roomLabels(rows){
 const counts=new Map(),key=s=>s.name.trim().toLowerCase();
 for(const row of rows)counts.set(key(row),(counts.get(key(row))||0)+1);
 return new Map(rows.map(row=>[row.id,counts.get(key(row))>1?row.name+' ('+row.id+')':row.name]));
}
function roomReview(pack,travel){
 const names=roomLabels(pack.plan||[]),talks=[],hops=[],conflicts=[],unknown=[];
 const trim=s=>s?.trim().toLowerCase().replace(/\s+/g,' ');
 const rooms=pack.rooms.map(b=>{
  const plan=timing(b,pack.now),room=names.get(b.id)||b.id;
  const push=(cue,start,end)=>{
   if(cue.speaker)talks.push({room,id:b.id,name:cue.speaker,start,end});
  };
  if(b.air){
   const a=b.air,t=b.clock;
   push(a,a.start,t?.cue===a.id?pack.now+Math.max(0,t.duration-t.elapsed-(t.start?pack.now-t.start:0)):Math.max(pack.now,a.start+a.seconds*1000));
  }
  const c=b.current;
  if(c&&['Standby','Hold'].includes(c.phase)&&c.id!==b.air?.id){
   const start=c.fixed||talks.filter(t=>t.id===b.id).at(-1)?.end||pack.now;
   push(c,start,start+c.seconds*1000);
  }
  for(const row of plan.rows)push(row.cue,row.start,row.end);
  return {...b,room,finish:plan.end,next:plan.rows[0]?.cue.title||'—'};
 });
 talks.sort((a,b)=>a.start-b.start);
 // Cache each room's furthest ending appearance so concurrent sessions
 // cannot hide an earlier overlap. Limit the rendered findings per desk.
 const people=new Map();
 for(const b of talks){
  const key=trim(b.name);
  if(!people.has(key))people.set(key,new Map());
  const visits=people.get(key);
  for(const a of visits.values()){
   if(a.id!==b.id&&a.end+travel*60000>b.start&&hops.length<200)
    hops.push({name:b.name,from:a.room,to:b.room,at:b.start,short:Math.ceil((a.end+travel*60000-b.start)/60000)});
  }
  if((visits.get(b.id)?.end||0)<=b.end)visits.set(b.id,b);
 }
 const stock=new Map((pack.stock||[]).map(s=>[s.key,s]));
 const timed=[];
 for(const row of pack.plan||[]){
  if(!row.start||!row.end||row.start>=row.end){unknown.push(names.get(row.id));continue}
  timed.push(row);
 }
 const peaks=new Map();
 for(const at of new Set(timed.map(t=>t.start))){
  const used=new Map();
  for(const row of timed.filter(t=>t.start<=at&&at<t.end)){
   for(const i of row.items){
    if(!Number.isFinite(i.qty)||i.qty<=0)continue;
    const u=used.get(i.key)||{ids:new Set(),qty:0};
    u.ids.add(row.id);u.qty+=i.qty;used.set(i.key,u);
   }
  }
  for(const [key,u] of used){
   const item=stock.get(key);
   if(u.ids.size>1&&Number.isFinite(item?.owned)&&u.qty>item.owned&&(peaks.get(key)?.qty||0)<u.qty){
    peaks.set(key,{name:item.name,need:u.qty-item.owned,qty:u.qty,at,rooms:[...u.ids].map(id=>names.get(id))});
   }
  }
 }
 conflicts.push(...peaks.values());
 return {rooms,hops,conflicts,unknown};
}
function mediaConcerns(info,target){
 const warn=[];
 if(info.warning)warn.push(info.warning);
 if(target.width&&target.height){
  if(info.ratio){if(Math.abs(info.ratio*target.height/target.width-1)>.01)warn.push('Slide aspect ratio differs')}
  else if(!info.width||!info.height)warn.push('Image size unknown');
  else if(info.width!==target.width||info.height!==target.height){
   warn.push('Raster differs');
   if(Math.abs(info.width*target.height/(info.height*target.width)-1)>.01)warn.push('Aspect ratio differs');
  }
 }
 if(target.seconds&&(!Number.isFinite(info.seconds)||Math.abs(info.seconds-target.seconds)>1))warn.push('Check duration');
 if(target.channels&&info.channels!==target.channels)warn.push(info.channels==null?'Audio channels unknown':'Check audio channels');
 return warn;
}
async function fileDigest(file){
 // Bounded memory. The digest of the ordered 4 MiB block hashes lets
 // different desks compare even long media without sending any content.
 if(!root.crypto?.subtle)throw Error('Use HTTPS or the local planner for file checks.');
 if(!file.size||file.size>2**31)throw Error('Choose a non-empty file up to 2 GiB.');
 const blocks=[],step=4194304;
 for(let i=0;i<file.size;i+=step){
  const part=await file.slice(i,i+step).arrayBuffer();
  blocks.push(await root.crypto.subtle.digest('SHA-256',part));
 }
 const result=await root.crypto.subtle.digest('SHA-256',await new Blob(blocks).arrayBuffer());
 return [...new Uint8Array(result)].map(x=>x.toString(16).padStart(2,'0')).join('');
}
async function deckInfo(file){
 // Read the ZIP central directory and the one small XML entry only. Never
 // extract a deck to disk, open embedded links or execute macros.
 const view=async(pos,size)=>new DataView(await file.slice(pos,pos+size).arrayBuffer());
 const start=Math.max(0,file.size-65557),tail=await view(start,file.size-start);
 const bad=()=>{throw Error('Unable to read slide metadata. Use an unencrypted standard PPTX file.')};
 let i=tail.byteLength-22;
 for(;i>=0;i--)if(tail.getUint32(i,true)===0x06054b50)break;
 if(i<0)bad();
 const count=tail.getUint16(i+10,true),size=tail.getUint32(i+12,true),pos=tail.getUint32(i+16,true);
 if(size>8*1024*1024||pos+size>file.size||!count)bad();
 const directory=await view(pos,size),decoder=new TextDecoder();
 let slides=0,embedded=0,xml=null;
 for(let offset=0,n=0;n<count;n++){
  if(offset+46>size||directory.getUint32(offset,true)!==0x02014b50)bad();
  const field=k=>directory.getUint16(offset+k,true),length=field(28);
  if(offset+46+length>size)bad();
  const name=decoder.decode(new Uint8Array(directory.buffer,offset+46,length));
  if(/^ppt\/slides\/slide\d+\.xml$/.test(name))slides++;
  if(/^ppt\/media\/.+\.(mov|avi|mp4|wav|mp3|wmv|m4a)$/i.test(name))embedded++;
  if(name==='ppt/presentation.xml'){
   if(xml||field(8)&1)bad();
   xml={method:field(10),size:directory.getUint32(offset+20,true),pos:directory.getUint32(offset+42,true)};
  }
  offset+=46+length+field(30)+field(32);
 }
 if(!slides||!xml||xml.size>2097152||xml.pos+30>file.size)bad();
 const header=await view(xml.pos,30);
 if(header.getUint32(0,true)!==0x04034b50)bad();
 const from=xml.pos+30+header.getUint16(26,true)+header.getUint16(28,true);
 let stream=file.slice(from,from+xml.size).stream();
 if(xml.method===8&&typeof DecompressionStream==='function')stream=stream.pipeThrough(new DecompressionStream('deflate-raw'));
 else if(xml.method!==0)bad();
 const reader=stream.getReader();
 let text='';
 for(;;){
  const {done,value}=await reader.read();if(done)break;
  text+=decoder.decode(value,{stream:true});
  if(text.length>2097152){await reader.cancel();bad()}
 }
 const tag=text.match(/<(?:\w+:)?sldSz\b[^>]*>/i)?.[0]||'';
 const cx=Number(tag.match(/\bcx=["'](\d+)["']/)?.[1]),cy=Number(tag.match(/\bcy=["'](\d+)["']/)?.[1]);
 if(!cx||!cy)bad();
 return {kind:'Slides',slides,embedded,ratio:cx/cy,warning:'Check fonts, links and animation on the playback computer'};
}

async function movieTracks(file){
 // Read only the sample-description headers. Skip compressed media even
 // when 'moov' is at the end. Bound header reads independently of file size.
 if(!/\.(mp4|mov|m4a)$/i.test(file.name))return null;
 let budget=256;
 const view=async(pos,size)=>{
  if(--budget<0||pos<0||pos+size>file.size)throw Error('Incomplete movie header');
  return new DataView(await file.slice(pos,pos+size).arrayBuffer());
 };
 const boxes=async(parent,offset=0)=>{
  const list=[];
  for(let pos=parent.start+offset;pos+8<=parent.end;){
   const h=await view(pos,Math.min(16,parent.end-pos));
   const name=String.fromCharCode(...new Uint8Array(h.buffer,4,4));
   let size=h.getUint32(0),skip=8;
   if(size===1){size=Number(h.getBigUint64(8));skip=16}
   if(!size)size=parent.end-pos;
   if(!Number.isSafeInteger(size)||size<skip||size>parent.end-pos)throw Error('Invalid movie header');
   list.push({start:pos+skip,end:pos+size,name});pos+=size;
  }
  return list;
 };
 const child=async(p,name)=>(await boxes(p)).find(b=>b.name===name);
 const channels=[];
 try{
  const moov=await child({start:0,end:file.size},'moov');
  for(const track of (await boxes(moov)).filter(b=>b.name==='trak')){
   const media=await child(track,'mdia'),handler=await child(media,'hdlr');
   if(handler.end-handler.start<12)return null;
   if((await view(handler.start,12)).getUint32(8)!==0x736f756e)continue;
   const table=await child(await child(media,'minf'),'stbl'),desc=await child(table,'stsd');
   if(desc.end-desc.start<8||(await view(desc.start,8)).getUint32(4)!==1)return null;
   const [entry]=await boxes(desc,8);
   if(entry.end-entry.start<20)return null;
   const sample=await view(entry.start,20);
   if(sample.getUint16(8)>1)return null;
   const n=sample.getUint16(16);
   if(!n||n>256)return null;
   channels.push(n);
  }
  return channels;
 }catch{return null}
}


async function decodeInfo(file){
 if(/\.pptx$/i.test(file.name))return deckInfo(file);
 const url=URL.createObjectURL(file);
 let node;
 try{
  if(/\.(png|jpg|jpeg|webp)$/i.test(file.name)){
   const image=new Image();
   image.src=url;await image.decode();
   return {kind:'Image',width:image.naturalWidth,height:image.naturalHeight};
  }
  const audio=/\.(mp3|wav|flac|m4a|ogg)$/i.test(file.name);
  node=document.createElement(audio?'audio':'video');
  node.preload='auto';node.muted=true;
  await new Promise((resolve,reject)=>{
   const timeout=setTimeout(()=>reject(Error('Decode timed out')),12000);
   node.onloadeddata=()=>{clearTimeout(timeout);resolve()};
   node.onerror=()=>{clearTimeout(timeout);reject(Error('Decoder unavailable'))};
   node.src=url;
  });
  const info={kind:audio?'Audio':'Video',width:node.videoWidth,height:node.videoHeight,seconds:node.duration};
  if(!audio&&!info.width)info.warning='No video frame';
  const header=new DataView(await file.slice(0,44).arrayBuffer());
  if(header.byteLength>=44&&header.getUint32(0)===0x52494646&&header.getUint32(8)===0x57415645&&header.getUint32(12)===0x666d7420)
   info.channels=header.getUint16(22,true);
  else if(file.size<=32*1024*1024&&node.duration<=180&&root.OfflineAudioContext){
   try{
    const ac=new OfflineAudioContext(1,1,16000);
    const data=await ac.decodeAudioData(await file.arrayBuffer());
    info.channels=data.numberOfChannels;
   }catch{/* A silent or unsupported stream is reported as unknown. */}
  }
  if(!info.channels){
   const tracks=await movieTracks(file);
   if(tracks?.length===1){
    info.channels=tracks[0];info.warning='Nominal track header only. Verify on player';
   }else if(tracks?.length===0){info.channels=0;info.warning='No audio track listed'}
   else info.warning=tracks?.length?'Check separate audio tracks on player':'Verify audio on player';
  }
  return info;
 }catch{
  const tracks=await movieTracks(file);
  return {kind:'Not decoded',channels:tracks?.length===1?tracks[0]:undefined,
   warning:'No playback confirmation in this browser'+(tracks?.length===1?' (nominal track header)':'')};
 }finally{
  if(node){node.removeAttribute('src');node.load()}
  URL.revokeObjectURL(url);
 }
}
function fileSummary(info){
 return [info.kind,info.slides?info.slides+' slide parts · '+info.embedded+' embedded clips':'',
  info.width&&info.height?info.width+' × '+info.height:'',info.ratio?info.ratio.toFixed(3)+':1':'',
  Number.isFinite(info.seconds)?info.seconds.toFixed(1)+' s':'',info.channels?info.channels+' ch':''].filter(Boolean).join(' · ');
}
function switchLabels(snapshot){
 const output={};
 for(const line of snapshot?.video||[]){
  const m=/^Switcher 1 (Program|Preview) = (.*)$/.exec(line);
  if(m)output[m[1].toLowerCase()]=m[2]==='No source'?'':m[2];
 }
 return output;
}


const mounted=new WeakMap();
function close(host){
 const handle=mounted.get(host);if(!handle)return;
 handle();mounted.delete(host);
}
function render(ctx,host){
 const id=ctx.session?.id,show=ctx.show,station=root.TSAVRehearsal69?.linked(show);
 const user=station?.user||root.TSAVServer?.sessionUser?.(id);
 if(!show||!user){
  host.innerHTML='<div class="lv"><section><h2>Show caller</h2><p>Connect a planner or administrator key to the production server and select a shared booking. Crew members join through their published field guide.</p>'+button('connect','Open production server')+'</section></div>';
  host.querySelector('button').onclick=()=>ctx.go('server');return;
 }
 const p=show.production;
 const gear=[...show.items.map(i=>ctx.db.stock.find(s=>s.key===i.key)?.name),...(p?.cables||[]).map(c=>c.id),...(p?.cases||[]).map(c=>c.name||c.id)].filter(Boolean);
 mount(host,user,req=>station?station.live(req):root.TSAVServer.live(id,{...req,show:show.id}),gear,ctx);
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
 let lastSample=0;
 let recording=false,sampling=false,priorState={},loading=false,enteredFullscreen=false;
 const rootEl=document.createElement('div');rootEl.className='lv';host.replaceChildren(rootEl);
 const find=k=>rootEl.querySelector('[data-lv="'+k+'"]'), set=(k,html)=>{find(k).innerHTML=html};
 const items=departments.filter(d=>ctx||d!=='Director').map(d=>[d,roles[d][1]]);
 rootEl.innerHTML='<section class="lv-head"><div class="lv-row"><b>LIVE SHOW</b><select aria-label="Operator workspace" data-lv="role">'+options(items,role)+'</select>'+
  '<span data-lv="signal" role="status"></span>'+(ctx?'':button('toggle','Join live show'))+'</div><div class="lv-row" data-lv="links"></div></section>'+
  '<div class="lv-row" data-lv="backup64" hidden></div><div data-lv="body"><div class="lv-row lv-clock"><div><small>Server time</small><strong data-lv="time">--:--:--</strong></div>'+
  '<div><small data-lv="mode">Show clock</small><strong data-lv="clock">--:--:--</strong></div>'+
  '<form data-lv="timer" class="lv-row"><label>Minutes<input name="minutes" type="number" value="5" min="0" max="1440" step="0.1" required></label>'+
  '<button>Start</button>'+button('pause','Pause')+button('clear','Reset')+'<small>0 starts elapsed time</small></form></div>'+
  '<output data-lv="error" role="alert"></output><div class="lv-warning" data-lv="alerts" role="status" hidden></div>'+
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
 const controls=()=>ctx&&role==='Director'&&(!board?.caller64||board.caller64.primary===user.id);
 function standby64(){
  const target=find('backup64'),pair=board.caller64;
  target.hidden=!ctx||role!=='Director';
  if(target.hidden)return;
  const directors=stations.filter(s=>s.department==='Director'),others=directors.filter(s=>s.id!==user.id);
  const label=(name,id)=>esc(name)+(directors.some(s=>s.id===id)?'':' (offline)');
  const selected=find('reserve64')?.value||pair?.backup;
  let html=pair?'<b>Active · '+label(pair.lead,pair.primary)+'</b><span>Backup · '+label(pair.second,pair.backup)+'</span>':'<b>Backup caller</b>';
  if(!pair||controls()){
   if(others.length)html+='<select aria-label="Backup caller" data-lv="reserve64">'+options(others.map(s=>[s.id,s.name+' · '+s.id.slice(0,6)]),selected)+'</select>'+button('caller64:pair',pair?'Change backup':'Protect controls');
   else html+='<small>Open Show caller with a second planner key to pair.</small>';
  }else html+='<small>Monitoring only</small>';
  if(pair?.backup===user.id)html+=button('caller64:take','Take control');
  if(pair&&(controls()||user.role==='admin'))html+=button('caller64:release','End protection');
  set('backup64',html);
 }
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
 function installDirectorTools(){
  const show=ctx.show.id,cmd=(action,label)=>'<button type="button" data-lvop="'+action+'">'+esc(label)+'</button>';
  const named=(name,value,min,max,label)=>'<label>'+label+'<input type="number" name="'+name+'" min="'+min+'" max="'+max+'" step="1" value="'+value+'" required></label>';
  const panel=(id,label,body)=>'<details data-lv="'+id+'"><summary>'+label+'</summary>'+body+'</details>';
  const head=find('links').parentElement;
  const controlsEl=document.createElement('div');controlsEl.className='lv-row lv-dashswitch';
  controlsEl.innerHTML=cmd('center','Command center')+'<span data-lv="widgets" hidden></span>';
  head.append(controlsEl);
  const safety=document.createElement('div');safety.className='lv-center';safety.hidden=true;
  find('studio').before(safety);
  const widgets=[['signal','Program & preview'],['dept','Department readiness'],['talk','Intercom'],['problems','Open incidents']];
  const preference='tsav-caller-v63:'+JSON.stringify([user.id,show]);
  let prefs={};
  try{prefs=JSON.parse(localStorage.getItem(preference)||'{}')||{}}catch{}
  const savePrefs=()=>{try{localStorage.setItem(preference,JSON.stringify(prefs))}catch{}};
  set('widgets',widgets.map(([name,label])=>'<label><input type="checkbox" data-tile="'+name+'" '+(prefs[name]===false?'':'checked')+'>'+label+'</label>').join(''));
  safety.innerHTML='<div data-card="signal"><div class="lv-views">'+['program','preview'].map((name,i)=>
   '<div class="lv-bus"><small>'+(i?'PREVIEW':'PROGRAM')+'</small><strong data-lv="'+name+'">No source</strong>'+
   '<video muted playsinline autoplay hidden data-lv="video'+i+'"></video></div>').join('')+'</div>'+
   '<div class="lv-row">'+cmd('scan','Local cameras')+cmd('stop','Stop feeds')+'<small data-lv="inputstate">Local previews only</small></div>'+
   '<div class="lv-row" data-lv="inputs"></div><small data-lv="lighting"></small></div>'+
   '<div data-card="dept"><h3>Department readiness</h3><div class="lv-departments" data-lv="dept"></div></div>'+
   '<div data-card="talk"><h3>Intercom</h3><div data-lv="radio"></div><div class="lv-row">'+button('intercom','Crew channels')+
   cmd('matrix','Matrix')+cmd('activity','Activity')+cmd('program','Program audio')+'</div></div>'+
   '<div data-card="problems"><h3>Open incidents</h3><div data-lv="problems" class="lv-scroll"></div></div>';
  const director='<div class="lv-row"><label>Presenter<input name="name" list="lv-people" placeholder="Name or stage ID" maxlength="100" required></label>'+
   '<datalist id="lv-people" data-lv="people"></datalist><label>RF / mic<input name="mic" maxlength="60" placeholder="Optional"></label>'+
   '<label>Checkpoint<select name="stage">'+options(visitStages.map(x=>[x,x]),visitStages[0])+'</select></label><button>Record checkpoint</button></div>'+
   '<small>Enter an upcoming speaker or use Next step. Select the actual milestone to correct a handoff. Match names across rooms.</small>';
  const settings='<div class="lv-row"><label>Require replies<select name="gate">'+options([['','No gate'],...departments.slice(1).map(v=>[v,v])],'')+'</select></label>'+
   named('over',30,0,3600,'Overrun alert after (s)')+'<label>Source incident<input name="source" placeholder="Playback A" maxlength="140"></label>'+
   '<label>Fallback path<input name="fallback" list="lv-paths" maxlength="48" placeholder="Interview"></label><datalist id="lv-paths" data-lv="paths"></datalist></div>'+
   '<small>Applies to this booking. Only cues targeting the selected department wait for replies. A matching incident selects a path for the next branch. Enter zero to disable overrun alerts.</small>'+
   '<div class="lv-row"><label><input type="checkbox" name="armed">Arm on save</label><button>Save rules</button>'+cmd('disarm','Disarm now')+
   cmd('restore','Reload saved rules')+'<span data-lv="armed"></span></div>';
  const trial='<div class="lv-row"><b>Dry run</b><label><input type="checkbox" name="missing" checked>Reply missing</label>'+
   '<label><input type="checkbox" name="failed" checked>Source failed</label>'+named('seconds',45,0,86400,'Seconds over')+
   '<button>Simulate draft</button></div><p data-lv="simulation" aria-live="polite">Simulation leaves the live rundown unchanged.</p>';
  const checker='<div class="lv-row"><label>Cue<select name="cue" required></select></label>'+
   '<label>Station<input name="station" placeholder="Playback 1" maxlength="64" value="'+esc(user.name)+'" required></label></div>'+
   '<div class="lv-row">'+named('width',1920,0,65535,'Width')+named('height',1080,0,65535,'Height')+named('seconds',0,0,86400,'Duration (s)')+named('channels',2,0,256,'Channels')+'</div>'+
   '<small>Enter zero to skip a check. Choose a local movie, sound file, image or PPTX up to 2 GiB. Only a reference name, signatures, targets and reports are shared with planners.</small>'+
   '<div class="lv-row"><input type="file" aria-label="Local playback file" name="file" required accept=".pptx,.mp4,.mov,.webm,.mp3,.wav,.ogg,.m4a,.flac,.png,.jpg,.jpeg,.webp"><button>Inspect file</button></div>';
  const transfer='<div class="lv-row">'+named('travel',Number.isInteger(prefs.travel)?prefs.travel:10,0,240,'Transfer allowance (min)')+
   '<button>Monitor selected rooms</button>'+cmd('rooms','Refresh now')+'<small data-lv="refresh"></small></div>'+
   '<div class="lv-row lv-roomlist" data-lv="choices"></div>';
  find('studio').insertAdjacentHTML('afterbegin',
   panel('guests','Presenter check-in &amp; microphone return','<form data-lv="visit">'+director+'</form><div class="lv-scroll" data-lv="checkpoints"></div>')+
   panel('media','Playback &amp; slide preflight','<form data-lv="check">'+checker+'</form><div data-lv="results" aria-live="polite"></div><div data-lv="baseline"></div>')+
   panel('rooms','Multi-room overview','<p>Use a separate booking and caller per room. Monitoring never sends calls to another room.</p><form data-lv="compare">'+transfer+'</form><div data-lv="roomSummary"></div>')+
   panel('conditions','Conditional cue rules','<form data-lv="rules">'+settings+'</form><form data-lv="trial" class="lv-trial">'+trial+'</form>'));
  const form=name=>find(name).elements;
  const data=name=>new FormData(find(name));
  const crewButton=controlsEl.querySelector('button');
  const check=form('check');
  let selected=null,reference='',work=0,linkState={},lighting='',lastSync=0;
  let dirtyRules=false,loadedRules='',refreshing=false,requestedAt=0,pack=null,deviceRequest=0;
  let subscriptions=[];
  function stopFeed(i){
   const tile=find('video'+i);
   if(tile.srcObject)tile.srcObject.getTracks().forEach(t=>t.stop());
   tile.srcObject=null;tile.hidden=true;
  }
  function stopFeeds(){
   deviceRequest++;
   stopFeed(0);stopFeed(1);set('inputs','');find('inputstate').textContent='Feeds stopped';
  }
  async function chooseDevices(){
   const id=++deviceRequest;
   if(!navigator.mediaDevices?.getUserMedia)throw Error('Use a browser with camera permission over HTTPS.');
   const all=(await navigator.mediaDevices.enumerateDevices()).filter(v=>v.kind==='videoinput'&&v.deviceId!=='default');
   if(id!==deviceRequest||stopped)return;
   const names=[['','Off'],...all.map((v,i)=>[v.deviceId||'default',v.label||'Camera '+(i+1)])];
   if(!all.length)throw Error('No local camera or capture adapter found.');
   set('inputs',[0,1].map(i=>'<label>'+(i?'PVW':'PGM')+' input<select data-camera="'+i+'">'+options(names,'')+'</select></label>').join(''));
   find('inputstate').textContent='Select physical or virtual returns. Video stays local. Rescan after permission.';
  }
  async function feed(el){
   const i=+el.dataset.camera,id=deviceRequest,source=el.value;
   stopFeed(i);
   if(!source)return;
   try{
    const stream=await navigator.mediaDevices.getUserMedia({video:source==='default'?true:{deviceId:{exact:source}},audio:false});
    if(stopped||!controls()||id!==deviceRequest||!el.isConnected||el.value!==source){
     stream.getTracks().forEach(t=>t.stop());return;
    }
    const tile=find('video'+i);
    stream.getVideoTracks()[0].onended=()=>{if(tile.srcObject===stream){stopFeed(i);el.value='';find('inputstate').textContent='Device disconnected'}};
    tile.srcObject=stream;tile.muted=true;tile.hidden=false;
    await tile.play();
   }catch(e){if(id===deviceRequest&&el.value===source){stopFeed(i);el.value='';error(e)}}
  }
  function expand(open){
   safety.hidden=!open;find('widgets').hidden=!open;crewButton.textContent=open?'Close command center':'Command center';
   for(const el of safety.children)el.hidden=prefs[el.dataset.card]===false;
   if(!open||prefs.signal===false)stopFeeds();
   if(open&&board)dashboard();
  }
  function dashboard(){
   const state=root.TSAVChannels?.snapshot?.(show);
   if(safety.hidden)return;
   const valid=Date.now()-lastSync<4000;
   const device=hardware?.tally();
   for(const name of ['program','preview'])find(name).textContent=(device?device[name]:(valid?linkState[name]:null)||state?.[name])||'No tally';
   find('lighting').textContent=valid?lighting:'';
   set('radio',state?.ready?'<b>'+esc(state.live?'Mic live':'Mic closed')+'</b> · '+esc(state.online)+' online<small>'+esc(state.speakers?.join(', ')||'Quiet')+'</small>':'<p>Join crew channels to monitor.</p>');
   const c=board.current;
   set('dept',departments.slice(1).map(d=>{
    const crew=stations.filter(s=>s.department===d),target=c?.departments.includes(d)&&c.phase!=='Cancel';
    const count=crew.filter(s=>Object.hasOwn(c?.answers||{},s.id)).length;
    return '<div class="'+(target&&(!crew.length||count!==crew.length)?'lv-caution':'')+'">'+esc(d)+'<small>'+
      (target?count+' / '+crew.length+' replies':crew.length+' online')+'</small></div>';
   }).join(''));
   const open=board.issues.filter(i=>i.status!=='Resolved');
   const details=open.slice(0,4).map(i=>'<div class="lv-alertrow"><b>'+esc(i.item||i.status)+'</b> '+esc(i.title)+'<small>'+esc(i.owner||'Unassigned')+'</small></div>').join('');
   set('problems',details?'<small>'+open.length+' pending</small>'+details:'<p>No unresolved incidents</p>');
  }
  function telemetry(snapshot){linkState=switchLabels(snapshot);lighting=(snapshot.lighting||[]).join(' · ').slice(0,200);lastSync=Date.now()}

  function resetMedia(){
   work++;selected=null;set('results','');
  }
  function updateReference(force=false){
   const id=check.cue.value,base=board.mediaChecks?.[id],identity=JSON.stringify([id,base?.at,base?.digest]);
   if(force||identity!==reference){
    reference=identity;resetMedia();check.file.value='';
    const cue=[board.current,...board.cues].find(x=>x?.id===id);
    for(const [k,v] of Object.entries({width:1920,height:1080,channels:2,seconds:cue?.seconds||0}))check[k].value=base?.[k]??v;
   }
   if(!id)return set('baseline','<p>Add an upcoming cue first.</p>');
   if(!base)return set('baseline','<p>No shared reference yet. Inspect and approve a local copy.</p>');
   set('baseline','<div class="lv-line"><div class="lv-row"><b>'+esc(base.name)+'</b>'+
    '<small>'+esc(base.by)+' · '+dateTime(base.at)+' · '+esc(base.digest.slice(0,12))+'</small>'+cmd('clear','Remove reference')+'</div>'+
    '<small>Targets · '+[base.width&&base.height?base.width+' × '+base.height:'',base.seconds?base.seconds+' s':'',base.channels?base.channels+' ch':''].filter(Boolean).join(' · ')+'</small></div>'+
    base.reports.map(v=>'<div class="lv-line"><b>'+esc(v.station)+'</b> · '+dateTime(v.at)+' · <strong class="'+(v.match?'lv-good':'lv-caution')+'">'+
     (v.match?'Same file':'Different file')+'</strong><small>'+esc(v.result)+' · '+esc(v.by)+'</small></div>').join(''));
  }
  function target(){
   return {width:+check.width.value,height:+check.height.value,channels:+check.channels.value,seconds:+check.seconds.value};
  }
  async function inspect(){
   resetMedia();
   const ticket=work,file=check.file.files[0],cue=check.cue.value;
   if(!cue||!file)throw Error('Select a cue and a local file.');
   if(Boolean(+check.width.value)!==Boolean(+check.height.value))throw Error('Enter both raster dimensions or set both to zero.');
   set('results','<p>Reading local metadata and comparing file blocks…</p>');
   try{
    const digest=await fileDigest(file),info=await decodeInfo(file);
    if(ticket!==work||stopped||!controls())return;
    const anchor=board.mediaChecks?.[cue];
    const warn=mediaConcerns(info,anchor||target()),match=anchor?.digest===digest;
    const result=fileSummary(info)+' · '+(warn.length?warn.join(' · '):'No mismatch found in selected checks');
    selected={cue,name:file.name,digest,info,result,against:anchor?.digest};
    set('results','<div class="lv-audit"><h3>'+esc(file.name)+'</h3><strong class="'+(warn.length||anchor&&!match?'lv-caution':'lv-good')+'">'+
     (!anchor?'New reference candidate':match?'Same file as reference':'Different file — review before using')+'</strong><p>'+esc(result)+'</p>'+
     '<small>Comparison uses saved targets when available. A new reference uses the fields above and clears existing reports.</small><div class="lv-row">'+
     (anchor?cmd('report','Share station check'):'')+cmd('approve',anchor?'Replace reference':'Set reference')+'</div></div>');
   }catch(e){if(ticket===work){set('results','');error(e)}}
  }
  function showPeople(){
   const rows=board.presenters||[],names=[board.current,...board.cues].map(x=>x?.speaker).filter(Boolean);
   set('people',[...new Set([...names,...rows.map(v=>v.name)])].map(k=>'<option value="'+esc(k)+'"></option>').join(''));
   set('checkpoints',rows.map((v,i)=>{
    const next=visitStages[visitStages.indexOf(v.stage)+1]||visitStages[0];
    return '<div class="lv-row lv-line"><div><b>'+esc(v.name)+'</b><small>'+esc([v.mic,v.by,time(v.at)].filter(Boolean).join(' · '))+'</small></div>'+
     '<strong class="lv-good">'+esc(v.stage)+'</strong>'+cmd('next:'+i,'Next step · '+next)+'</div>'+
     '<div class="lv-stages">'+visitStages.map(stage=>'<span class="'+(v.stage===stage?'lv-changing':v.history.some(h=>h.stage===stage)?'lv-done':'')+'">'+esc(stage)+'</span>').join('')+'</div>'+
     '<small>'+v.history.slice(-5).map(h=>time(h.at)+' '+esc(h.stage)).join(' · ')+'</small>';
   }).join('')||'<p>No arrivals recorded for this booking.</p>');
  }
  async function listRooms(){
   if(subscriptions.length)return;
   const shows=ctx.db?.shows||(await request({op:'list'})).shows;
   const labels=roomLabels(shows);
   subscriptions=shows.filter(x=>x.id===show||prefs.rooms?.includes(x.id)).map(x=>x.id);
   if(!subscriptions.includes(show))subscriptions.unshift(show);
   set('choices',shows.map(v=>'<label><input type="checkbox" name="other" value="'+esc(v.id)+'"'+
      (subscriptions.includes(v.id)?' checked':'')+(show===v.id?' disabled':'')+'>'+esc(labels.get(v.id))+'</label>').join(''));
  }
  async function pollRooms(force=false){
   const ms=root.TSAVChannels?.syncInterval?.(5000)||5000;
   if(!controls()||lost||stopped||!find('rooms').open||refreshing||!force&&Date.now()-requestedAt<ms)return;
   refreshing=true;requestedAt=Date.now();
   try{
    await listRooms();
    const keys=subscriptions;
    const room=await request({op:'rooms',rooms:keys,tag:pack?.tag});
    if(stopped||!controls())return;
    if(keys!==subscriptions){requestedAt=0;return}
    pack={...pack,...room};
    const {rooms,hops,conflicts,unknown}=roomReview(pack,prefs.travel??10);
    find('refresh').textContent='Checked '+time(pack.now)+' · '+rooms.length+' monitored';
    const rows=rooms.map(r=>'<div><small>'+esc(r.callers.join(', ')||'No caller online')+'</small><h3>'+esc(r.room)+'</h3><b>'+
      esc(r.current?r.current.phase+' · '+r.current.title:'Waiting for the first call')+'</b><small>'+esc('Next · '+r.next)+'</small>'+
      '<small>'+r.issues+' unresolved · '+esc(r.route)+' · finish '+dateTime(r.finish)+'</small></div>').join('');
    set('roomSummary','<div class="lv-rooms">'+rows+'</div><h3>Presenter transfers · '+(prefs.travel??10)+' min allowance</h3>'+
      (hops.map(h=>'<div class="lv-line lv-caution">'+esc(h.name)+' · '+esc(h.from)+' → '+esc(h.to)+' · '+dateTime(h.at)+' · '+h.short+' min short</div>').join('')||
       '<p>No conflicts found for named speakers on the selected paths.</p>')+
      '<h3>Equipment demand</h3>'+(conflicts.map(c=>'<div class="lv-line lv-caution">'+esc(c.name)+' · '+c.need+' over owned · '+esc(c.at.replace('T',' '))+' · '+esc(c.rooms.join(', '))+'</div>').join('')||
       '<p>No overlap above known owned counts in the selected dated bookings.</p>')+
      (unknown.length?'<small>Missing room dates · '+esc(unknown.join(', '))+'</small>':'')+
      '<small>Transfer checks match speaker names and estimated running times. Equipment checks use requested item quantities in warehouse time before external rentals. Review the full calendar before assigning stock.</small>');
   }catch(e){find('refresh').textContent='Update unavailable. Check again.';set('roomSummary','');error(e)}
   finally{refreshing=false}
  }
  function ruleValues(){
   const f=data('rules');
   return {op:'rules',gate:f.get('gate'),source:f.get('source').trim(),fallback:f.get('fallback').trim(),over:+f.get('over'),armed:f.has('armed')};
  }
  function savedRules(){
   const r=board.rules||{};
   for(const key of ['gate','source','fallback','over'])form('rules')[key].value=r[key]??(key==='over'?30:'');
   form('rules').armed.checked=!!r.armed;dirtyRules=false;loadedRules=JSON.stringify(r);
  }
  function refresh(){
   const before=check.cue.value;
   check.cue.innerHTML=options([board.current,...board.cues].filter(Boolean).map(x=>[x.id,x.title]),before);
   updateReference();showPeople();
   set('paths',[...new Set(['Main',...board.cues.map(c=>c.path).filter(Boolean)])].map(s=>'<option value="'+esc(s)+'"></option>').join(''));
   if(!dirtyRules)savedRules();
   find('armed').textContent=(board.rules?.armed?'Rules armed':'Rules off')+(dirtyRules?' · unsaved changes':'');
   dashboard();
  }
  function mode(){
   controlsEl.hidden=!controls();
   if(!controls()){expand(false);resetMedia();return}
   if(ctx.web||typeof ctx.call!=='function')rootEl.querySelector('[data-live=record]').hidden=true;
   expand(!!prefs.center);
  }
  function cleanup(){work++;stopFeeds()}
  find('widgets').onchange=e=>{
   prefs[e.target.dataset.tile]=e.target.checked;savePrefs();expand(true);
  };
  find('inputs').onchange=e=>feed(e.target);
  find('rooms').ontoggle=()=>pollRooms(true);
  find('rules').oninput=()=>{dirtyRules=true;find('armed').textContent=(board.rules?.armed?'Rules armed':'Rules off')+' · unsaved changes'};
  find('check').oninput=e=>{
   if(e.target!==check.station)resetMedia();
   if(e.target===check.cue)updateReference();
  };
  form('visit').namedItem('name').onchange=e=>{
   const person=board.presenters?.find(p=>p.name.toLowerCase()===e.target.value.trim().toLowerCase());
   form('visit').mic.value=person?.stage==='Mic returned'?'':person?.mic||'';
   form('visit').stage.value=visitStages[(visitStages.indexOf(person?.stage)+1)%visitStages.length];
  };

  async function act(key){
   const [op,id]=key.split(':');
   if(op==='center'){prefs.center=safety.hidden;expand(prefs.center);savePrefs();return}
   if(op==='scan'){stopFeeds();return chooseDevices()}
   if(op==='stop')return stopFeeds();
   if(['matrix','activity','program'].includes(op)){
    if(!root.TSAVChannels?.open)throw Error('Join crew channels first.');
    if(root.TSAVChannels.open(op,show)===false)error('Join crew channels first.');
    return;
   }
   if(op==='rooms')return pollRooms(true);
   if(op==='next'){
    const row=board.presenters[+id],f=form('visit');
    f.namedItem('name').value=row.name;
    f.mic.value=row.stage==='Mic returned'?'':row.mic;
    f.stage.value=visitStages[(visitStages.indexOf(row.stage)+1)%visitStages.length];
    f.mic.focus();return;
   }
   if(op==='restore'){savedRules();refresh();return}
   if(op==='disarm'){
    if(await sync({op:'rules',gate:'',source:'',fallback:'',over:0,armed:false})){savedRules();refresh()}
    return;
   }
   if(op==='clear'){
    if(confirm('Remove the reference and all reports for this cue?'))await sync({op:'cueCheck',cue:check.cue.value,mode:'clear'});
    return;
   }
   if(!selected||selected.cue!==check.cue.value)throw Error('Inspect a local file first.');
   const {cue,name,digest,against,result,info}=selected;
   if(op==='approve'){
    if(info.kind==='Not decoded')throw Error('Choose a file this browser can inspect before setting a reference.');
    if(confirm('Set '+name+' as the reference using the entered targets? Existing reports for this cue will be cleared.'))
     await sync({op:'cueCheck',mode:'baseline',cue,name,digest,...target()});
   }else if(op==='report'){
    const station=check.station.value.trim();if(!station)throw Error('Enter the playback station name.');
    await sync({op:'cueCheck',mode:'compare',station,cue,digest,against,result});
   }
  }
  async function submit(kind,f){
   if(kind==='visit'){
    if(await sync({op:'visit',name:f.get('name'),mic:f.get('mic'),stage:f.get('stage')}))find('visit').reset();
   }else if(kind==='check')await inspect();
   else if(kind==='compare'){
    const keys=[show,...f.getAll('other')];
    if(keys.length>16)throw Error('Monitor up to sixteen bookings at once.');
    subscriptions=keys;prefs.travel=+f.get('travel');prefs.rooms=keys;savePrefs();
    pack=null;requestedAt=0;set('roomSummary','');find('refresh').textContent='Refreshing…';await pollRooms(true);
   }else if(kind==='trial'){
    const rows=rulePreview(ruleValues(),{missing:f.has('missing'),failed:f.has('failed'),seconds:+f.get('seconds')});
    find('simulation').textContent='Simulation only · '+(rows.join(' · ')||'No matching rule');
   }else if(kind==='rules'){
    if(loadedRules!==JSON.stringify(board.rules||{}))throw Error('Rules changed on another desk. Reload saved rules before editing.');
    const r=ruleValues();
    if(r.armed&&!confirm('Arm rules for this booking? An existing source incident can select the backup path. GO stays manual.'))return;
    if(await sync(r)){savedRules();refresh()}
   }
  }
  return {act,submit,refresh,mode,cleanup,telemetry,tick(){if(controls()){dashboard();pollRooms()}}};
 }
 function notices(){
  if(!board)return;
  const now=Date.now()+offset,r=board.rules,t=board.clock;
  const delayed=t?.duration?(t.elapsed+(t.start?now-t.start:0)-t.duration)/1000:0;
  const rows=[];
  if(!lost&&r?.armed){
   if(r.over>0&&delayed>=r.over)rows.push('Overrun · '+(board.air?.title||'Timer')+' · '+Math.floor(delayed)+' s past zero');
   if(board.automationNotice)rows.push(time(board.automationNotice.at)+' · '+board.automationNotice.detail);
   const blocked=liveGate(board,stations);
   if(blocked)rows.push('GO blocked · '+blocked);
  }
  if(find('alerts').textContent!==rows.join('  /  '))find('alerts').textContent=rows.join('  /  ');
  find('alerts').hidden=!rows.length;
 }


 const hardware=ctx?root.TSAVHardware64?.mount(find('studio'),{
  show:ctx.show.id,request,controls,digest:fileDigest,current:()=>board?.current,version:()=>version,
  ready:()=>!!board&&!stopped&&!lost&&active&&Date.now()-lastContact<3500,
  press:async phase=>{
   if(!controls()||writing||lost||!board||!['Standby','Go','Hold','Cancel'].includes(phase))return false;
   if(!find('call').querySelector('[data-live="'+phase+'"]'))return false;
   // Never override a protected start, a readiness gate or an alternate path remotely.
   if(phase==='Standby'&&board.cues[0]?.path)return false;
   return sync({op:'call',phase});
  },
  chase:ms=>{
   if(!events.length||loading)return false;
   if(replaying)stopReplay();
   seekEvent(Math.min(ms,+find('scrub').max));return true;
  }
 }):null;
 const director=ctx?installDirectorTools():null;
 function workspace(){
  hardware?.mode();
  director?.mode();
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
  find('body').querySelectorAll('button').forEach(b=>{if(!b.dataset.fixed&&b.dataset.lvop!=='stop')b.disabled=writing||lost});
  if(!board||!active)return;
  if(lastClock!==Math.floor(now/1000)){
   lastClock=Math.floor(now/1000);
   notices();director?.tick();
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
  if(sampling||lost||stopped||!controls()||ctx.web||typeof ctx.call!=='function')return;
  if(!recording&&Date.now()-lastSample<950)return;
  lastSample=Date.now();
  sampling=true;
  const info=find('captureState');
  try{
   const snapshot=await ctx.call('live-snapshot');
   if(stopped||!controls()||lost)return;
   if(!snapshot.project||!ctx.show.identity||String(snapshot.project).toLowerCase()!==String(ctx.show.identity).toLowerCase()){
    if(!recording)return;
    throw Error('Open the room linked to this booking before capture.');
   }
   director.telemetry(snapshot);
   const tally=switchLabels(snapshot);
   if(!hardware?.tally())root.TSAVChannels?.publishTally?.(ctx.show.id,tally.program||'',tally.preview||'');
   if(!recording)return;
   const entries=[],fresh={};
   for(const [key,kind] of [['video','Switcher'],['lighting','Lighting']]){
    const rows=snapshot[key]||[];
    const detail=(rows.join(' · ')||'No active '+key).replace(/[\x00-\x1f]/g,' ').slice(0,1000);
    fresh[key]=detail;if(priorState[key]!==detail)entries.push({kind,detail});
   }
   if(entries.length)await request({op:'telemetry',entries});
   priorState=fresh;
   if(recording)info.textContent='● Capturing linked room';
  }catch(e){if(recording)info.textContent='Capture stopped · '+e.message;recording=false}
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
   standby64();lastStations=signature;
   find('crewTitle').textContent='Crew online · '+stations.length;
   set('crew',stations.map(s=>'<div class="lv-row lv-line"><div>'+esc(s.name)+'<small>'+esc(s.department)+'</small></div><b>'+
    esc(answers[s.id]?.answer||(Object.hasOwn(targets,s.id)?'Waiting':''))+'</b></div>').join('')||'<p>Waiting for crew stations.</p>');
  }
  notices();
  if(!changed)return;
  director?.refresh();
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
  const station=!body&&stamp-lastPing>=6000,roleSent=role;
  try{
   const reply=await request({version,displayVersion,...(body?{...body,nonce:crypto.randomUUID()}:station?{op:'station',department:role}:{op:'poll'})});
   if(stopped||!active||seq<accepted)return false;
   accepted=seq;
   if(station&&role===roleSent)lastPing=stamp;
   const now=Date.now();
   if(now-stamp<2000||!lastContact)offset=reply.now-(stamp+now)/2;
   lastContact=now;
   version=reply.version;stations=reply.stations;
   const priorControl=controls();
   if(reply.board)board=reply.board;
   if(board&&priorControl!==controls())workspace();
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
    stopped=true;hardware?.close();director?.cleanup();clearInterval(pulse);clearInterval(timer);clearInterval(capture);releaseScreen();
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
  const tool=e.target.closest('[data-lvop]')?.dataset.lvop;
  if(tool&&controls()&&board){
   if((writing||lost)&&!['center','stop'].includes(tool))return;
   error('');
   try{await director.act(tool)}catch(err){error(err)}
   return;
  }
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
  if(op==='caller64'){
   const backup=find('reserve64')?.value;
   const msg=id==='take'?'Take control immediately? The former caller will be restricted. No cue will fire.':id==='release'?'Allow shared caller control again?':'Limit show controls to this caller and designate the selected backup?';
   if(root.confirm(msg))await sync({op:'caller64',mode:id,backup});
   return;
  }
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
   const blocked=op==='Go'&&liveGate(board,stations);
   let reason='';
   if(blocked){
    reason=prompt(blocked+'. Enter a reason to override the readiness gate and call GO, or cancel.')?.trim();
    if(!reason)return;
   }
   await sync({op:'call',phase:op,confirmEarly,override:!!reason,reason});
  }
 };
 rootEl.onsubmit=async e=>{
  e.preventDefault();if(!board||lost||writing)return;
  const form=e.target,f=new FormData(form),kind=form.dataset.lv;
  if(['check','visit','rules','trial','compare'].includes(kind)){
   if(!controls())return;
   error('');
   try{await director.submit(kind,f)}catch(err){error(err)}
   return;
  }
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
 mounted.set(host,()=>{stopped=true;hardware?.close();director?.cleanup();clearInterval(pulse);clearInterval(timer);clearInterval(capture);releaseScreen();rootEl.remove()});
 workspace();tick();sync();
}
const api={clock,timing,wordAt,render,field,close,mount,liveGate,rulePreview,roomReview,mediaConcerns,fileDigest,deckInfo,switchLabels,movieTracks};
root.TSAVLive=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
