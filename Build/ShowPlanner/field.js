// Bundled by the native exporter. No network dependencies or show credentials.
(()=>{
'use strict';
const data=JSON.parse(document.getElementById('packet').textContent),main=document.getElementById('field');
const esc=v=>String(v??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const time=v=>String(v||'').replace('T',' ');
const join=(...list)=>esc(list.filter(Boolean).join(' · '));
document.title=data.show+' | Field guide';
const style=document.createElement('style');
style.textContent=`*{box-sizing:border-box}body{margin:0;color:#edf5ff;background:#091422;font:16px/1.5 system-ui,sans-serif}main{max-width:910px;margin:auto;padding:18px 14px 48px}small,p{color:#b6c9dd;margin:4px 0}b{color:#64e0cc}h1,h2,h3{margin:0;line-height:1.25;overflow-wrap:anywhere}h1{font-size:1.65rem}h2{font-size:1.15rem}h3{font-size:1.04rem}section,article,details{padding:14px 15px;border:1px solid #304968;background:#102338;border-radius:11px;margin:12px 0;overflow-wrap:anywhere}article article,details article{background:#0c1c2d}button,input,select,textarea{min-width:0;min-height:44px;color:inherit;background:#1e3854;border:1px solid #3b536e;border-radius:8px;padding:9px 10px;font:inherit}input,textarea{background:#091422;width:100%}button,summary{cursor:pointer;font-weight:620}nav{display:grid;gap:6px;grid-template-columns:repeat(4,1fr);margin-bottom:8px}nav button{padding:6px 1px;font-size:clamp(.78rem,3.7vw,1rem)}nav button[aria-pressed=true],#send{background:#4bdac5;color:#061620;border-color:#4bdac5}label{display:block;color:#c4d8ec;font-size:.95rem}#top{position:sticky;top:0;background:#091422;padding:12px 0 4px;z-index:2}#save{display:flex;align-items:end;gap:8px}#save label{flex:1}#send{flex:2}#msg,.alert{color:#ffd08c;font-size:.92rem}.progress{color:#62ddca;font-size:.92rem}.yes{border-color:#278876}form{display:grid;gap:7px;grid-template-columns:1fr 1fr;margin-top:10px}form textarea{grid-column:span 2}.bad{border-color:#e17662;color:#ffb8a6}button:disabled{opacity:.55}input[type=checkbox]{width:22px;min-height:22px;height:22px;vertical-align:middle;accent-color:#3acbb9}summary{padding:6px 0}button:focus-visible,input:focus-visible{outline:2px solid #7dd9ff}@media print{body,section,article,details{color:#000!important;background:white!important}#top,#save,button,form,#msg{display:none}p,b,small{color:#222}article{break-inside:avoid}}`;
style.textContent+='#camera{display:flex;align-items:center;gap:6px;margin:6px 0}#camera button{flex:auto}#preview{width:100%;max-height:35vh;background:black;object-fit:contain}nav{overflow:auto;grid-template-columns:repeat(5,minmax(60px,1fr))}#feedback{font-size:.88rem;overflow-wrap:anywhere}.unit-buttons{display:flex;gap:8px;flex-wrap:wrap}';
document.head.append(style);
const key='planner-field-1/'+data.id+'/'+data.issued;
let page='Schedule',query='',local=true,viewLimit=100;
const changes={format:'planner-field-1',id:data.id,issued:data.issued,initials:'',tasks:[],lines:[],units:[]};
try{
  const old=JSON.parse(localStorage.getItem(key));
  if(old&&old.id===data.id&&old.issued===data.issued&&Array.isArray(old.lines)&&Array.isArray(old.tasks))Object.assign(changes,old);
}catch{local=false}
main.innerHTML='<b>FIELD GUIDE · OFFLINE</b><h1>'+esc(data.show)+'</h1><p>'+join(data.venue,data.warehouse)+'</p><small>Issued '+esc(new Date(data.issued).toLocaleString())+'</small>'+
  '<section><div id="save"><label>Initials<input id="sign" maxlength="24" value="'+esc(changes.initials)+'"></label><button id="send">Save results</button></div><p id="msg" role="status"></p><small>Save results before closing. Return the JSON file to the planner for import.</small></section>'+
  '<div id="top"><nav>'+['Schedule','Trucks','Cables','Tasks','Gear'].map(t=>'<button>'+t+'</button>').join('')+'</nav><div id="camera"><button id="start">Scan QR</button><button id="photo">Use photo</button><input type="file" id="image" accept="image/*" capture="environment" hidden></div><video id="preview" autoplay playsinline muted hidden></video><div role="status" id="feedback"></div><input type="search" id="query" placeholder="Search or scan a label" aria-label="Search or scan a label"></div><div id="list"></div>';
const get=id=>document.getElementById(id),list=get('list');
function status(text){
  get('msg').textContent=text||((changes.tasks.length+changes.lines.length+changes.units.length)+' pending results · '+(local?'Saved on this device':'Session only'));
}
function persist(){
  try{localStorage.setItem(key,JSON.stringify(changes))}catch{local=false}
  status();
}
get('sign').oninput=e=>{changes.initials=e.target.value;persist()};
get('query').oninput=e=>{query=e.target.value.trim().toLowerCase();viewLimit=100;draw()};
const done=id=>data.tasks.some(t=>t.id===id&&t.done)||changes.tasks.some(t=>t.id===id);
const matches=item=>!query||JSON.stringify(item).toLowerCase().includes(query);
function draw(){
  for(const el of main.querySelectorAll('nav button'))el.setAttribute('aria-pressed',el.textContent===page?'true':'false');
  let cards=[];
  if(page==='Schedule')cards=data.events.filter(matches).map(e=>'<article><b>'+join(time(e.start),e.start!==e.end&&time(e.end))+'</b><h2>'+esc(e.title)+'</h2><p>'+join(e.location,e.destination,e.vehicle)+'</p><p>'+esc(e.people)+'</p><small>'+esc(e.clocks)+'</small></article>');
  if(page==='Trucks')cards=data.trips.filter(matches).map(t=>'<details open><summary>'+join(t.vehicle,t.title,time(t.start))+'</summary><p>'+join(t.origin,t.destination,t.driver)+'</p><p class="alert">'+join(...t.issues)+'</p>'+
    t.cases.filter(c=>matches(c)||matches({...t,cases:[]})).map(c=>'<article><b>'+join(c.order&&'Load '+c.order,c.unload&&'Unload '+c.unload,c.id,c.status)+'</b><h3>'+esc(c.name)+'</h3><p>'+join(c.weight,c.destination,c.wave&&'Wave '+c.wave,c.position,c.stack)+'</p><small>'+esc(c.contents)+'</small></article>').join('')+'</details>');
  if(page==='Tasks')cards=data.tasks.map((t,i)=>({t,i})).filter(({t})=>matches(t)).map(({t,i})=>{
    const blocked=t.requires.filter(id=>!done(id)).map(id=>data.tasks.find(x=>x.id===id)?.name||'Missing task');
    return '<article class="'+(done(t.id)?'yes':'')+'"><label><input type="checkbox" data-check="'+i+'" '+(done(t.id)?'checked ':'')+(t.done||blocked.length?'disabled':'')+'> '+esc(t.name)+'</label><p>'+join(t.who,time(t.due),t.department)+'</p>'+(blocked.length?'<span class="alert">Waiting for '+join(...blocked)+'</span>':'')+'</article>';
  });
  if(page==='Gear'){
    const found=(data.units||[]).map((u,i)=>({u,i})).filter(({u})=>matches(u));
    cards=found.slice(0,viewLimit).map(({u,i})=>{
      const changed=changes.units.find(a=>a.id===u.id);
      const button=(value,label)=>'<button data-unit="'+i+'" value="'+value+'">'+label+'</button>';
      return '<article><b>'+esc(u.barcode)+'</b><h3>'+esc(u.name)+'</h3><p>'+join(u.serial,u.location,u.out?'On this show':'Warehouse')+'</p><div class="unit-buttons">'+
        (changed?'<span class="progress">Pending '+esc(changed.action)+'</span>'+button('undo','Undo'):
          u.seal?button(u.out?'return':'checkout',u.out?'Return intact case':'Check out case'):
          u.out?button('return','Check in')+button('damaged','Return damaged'):button('checkout','Check out'))+'</div>'+
        (u.seal?'<small>Confirm the seal and counted stock. For a swap, damage or missing gear, use Sealed cases on the desktop instead.</small>':'')+'</article>';
    });
    if(found.length>viewLimit)cards.push('<button id="more">Show more gear</button>');
  }
  if(page==='Cables'){
    const tested=new Map(changes.lines.map(l=>[l.code,l]));
    const found=data.cables.map((r,i)=>({r,i})).filter(({r})=>matches(r));
    cards=found.slice(0,viewLimit).map(({r,i})=>{
      const c=tested.get(r.code)||r;
      return '<article><b>'+join(r.id,r.signal,r.caseId)+'</b><h3>A · '+esc(r.from)+'</h3><h3>B · '+esc(r.to)+'</h3><p>'+join(r.department,r.route,r.flag)+'</p>'+
        '<span class="'+(c.status==='Fault'?'alert':'progress')+'">'+join(c.status,tested.has(r.code)?changes.initials:r.initials)+'</span>'+
        '<form data-test="'+i+'"><textarea rows="1" placeholder="Line note" maxlength="400" aria-label="Line note">'+esc(c.notes)+'</textarea><button value="Pass">Pass</button><button class="bad" value="Fault">Fault</button></form></article>';
    });
    if(found.length>viewLimit)cards.push('<button id="more">Show more lines</button>');
  }
  list.innerHTML=cards.join('')||'<article>No matching entries in this guide.</article>';
}
main.querySelector('nav').onclick=e=>{if(e.target.tagName==='BUTTON'){stop();feedback('');page=e.target.textContent;get('query').value=query='';viewLimit=100;draw();window.scrollTo(0,0)}};
list.onclick=e=>{
  if(e.target.id==='more'){viewLimit+=100;draw();return}
  if(!e.target.hasAttribute('data-unit'))return;
  const u=data.units[+e.target.dataset.unit],action=e.target.value;
  changes.units=changes.units.filter(v=>v.id!==u.id);
  if(action!=='undo')changes.units.push({id:u.id,code:u.code,before:u.before,action});
  persist();draw();
};
list.onchange=e=>{
  const t=data.tasks[e.target.dataset.check];if(!t)return;
  changes.tasks=changes.tasks.filter(v=>v.id!==t.id);
  if(e.target.checked)changes.tasks.push({id:t.id,key:t.key});
  else{
    let n;
    do{n=changes.tasks.length;changes.tasks=changes.tasks.filter(x=>data.tasks.find(v=>v.id===x.id).requires.every(done))}while(n!==changes.tasks.length);
  }
  persist();draw();
};
list.onsubmit=e=>{
  e.preventDefault();
  const line=data.cables[e.target.dataset.test];if(!line||!e.submitter)return;
  const end=[line.qrA,line.qrB].find(code=>code.toLowerCase()===query)||'';
  changes.lines=changes.lines.filter(x=>x.code!==line.code);
  changes.lines.push({code:line.code,before:line.at,status:e.submitter.value,notes:e.target.querySelector('textarea').value,end});
  persist();draw();
};
get('send').onclick=()=>{
  if(!changes.initials.trim()){status('Enter your initials before saving.');get('sign').focus();return}
  if(!changes.tasks.length&&!changes.lines.length&&!changes.units.length){status('Record a scan, task or cable test first.');return}
  const a=document.createElement('a');
  a.href=URL.createObjectURL(new Blob([JSON.stringify(changes)],{type:'application/json'}));
  a.download='Field-results-'+Date.now()+'.json';document.body.append(a);a.click();a.remove();setTimeout(()=>URL.revokeObjectURL(a.href),15000);
  status('Check Downloads for your results file.');
};
const video=get('preview'),canvas=document.createElement('canvas'),feedback=t=>get('feedback').textContent=t;
let stream,cycle=0;
function stop(){
  ++cycle;
  stream?.getTracks().forEach(track=>track.stop());stream=null;
  video.srcObject=null;video.hidden=true;get('start').textContent='Scan QR';
}
function decode(image,w,h){
  if(!w||!h)return '';
  const scale=Math.min(1,1280/Math.max(w,h));
  canvas.width=Math.max(1,Math.round(w*scale));canvas.height=Math.max(1,Math.round(h*scale));
  const c=canvas.getContext('2d',{willReadFrequently:true});
  c.drawImage(image,0,0,canvas.width,canvas.height);
  const pixels=c.getImageData(0,0,canvas.width,canvas.height);
  return window.jsQR(pixels.data,pixels.width,pixels.height)?.data?.trim()||'';
}
function scanned(value){
  const eq=s=>s&&String(s).trim().toLowerCase()===value.toLowerCase();
  const unit=(data.units||[]).find(u=>[u.code,u.barcode,u.serial].some(eq));
  const cable=data.cables.find(r=>[r.qrA,r.qrB].some(eq));
  if(!unit&&!cable||unit&&cable){feedback('No unique match for this guide. Check the booking and label.');return}
  page=unit?'Gear':'Cables';
  query=(unit?unit.code:value).toLowerCase();get('query').value=query;viewLimit=100;draw();
  feedback(unit?'Equipment found. Confirm the movement below.':'Cable end '+(eq(cable.qrA)?'A':'B')+' found. Record your test below.');
  get('top').scrollIntoView?.();
}
get('start').onclick=async()=>{
  if(stream||!video.hidden){stop();feedback('Camera stopped.');return}
  const own=++cycle;
  try{
    video.hidden=false;get('start').textContent='Stop camera';feedback('Point the rear camera at one QR code.');
    const live=await navigator.mediaDevices.getUserMedia({video:{facingMode:{ideal:'environment'}},audio:false});
    if(cycle!==own){live.getTracks().forEach(t=>t.stop());return}
    stream=live;video.srcObject=live;await video.play();
    function scan(){
      if(cycle!==own)return;
      try{
        const value=decode(video,video.videoWidth,video.videoHeight);
        if(value){stop();scanned(value);return}
        setTimeout(scan,250);
      }catch{stop();feedback('Cannot read this camera. Try Use photo.')}
    }
    scan();
  }catch{if(own===cycle){stop();feedback('Camera unavailable. Allow camera access, use a photo or type the barcode.')}}
};
get('photo').onclick=()=>{stop();get('image').click()};
get('image').onchange=async e=>{
  const file=e.target.files[0];e.target.value='';if(!file)return;
  let bitmap;
  try{
    bitmap=await createImageBitmap(file);
    const value=decode(bitmap,bitmap.width,bitmap.height);
    if(value)scanned(value);else feedback('QR not found. Try a closer, well-lit photo.');
  }catch{feedback('Could not read the photo. Type the barcode instead.')}
  finally{bitmap?.close()}
};
window.addEventListener('pagehide',stop);
document.addEventListener('visibilitychange',()=>{if(document.hidden)stop()});
persist();draw();
})();
