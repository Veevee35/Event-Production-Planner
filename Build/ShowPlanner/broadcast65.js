// Broadcast planning and local room monitoring. Only explicit operator actions
// patch a screen or change a bus. Pictures never enter the shared workspace.
(function(root){
'use strict';
const require65=(ok,msg='Check the broadcast settings.')=>{if(!ok)throw Error(msg)};
const short=(v,n=140)=>typeof v==='string'&&v.length<=n&&!/[\u0000-\u001f]/.test(v);
const number=(x,min,max)=>Number.isFinite(x)&&x>=min&&x<=max;
const whole=(x,min,max)=>Number.isSafeInteger(x)&&number(x,min,max);
const badges=new Map();
const graphTypes=['Lower third','Name key','Sponsor','Countdown','Banner'];
const moves=['Slide','Fade','Rise','Static'];
const feeds=['Program','Preview','Aux 1','Aux 2'];
const defaults=()=>({
 graphics:[],outputs:[['Broadcast',1920,1080],['Vertical',1080,1920],['IMAG',1920,1080],['LED canvas',3840,1080]].map(([name,w,h],index)=>({
  name,w,h,zoom:1,x:50,y:50,fit:index===3?'Contain':'Cover',key:index===2?'clean':'follow'
 })),
 stream:{minutes:120,overrun:20,storage:500,reserve:15,upload:50,backup:25,overhead:15,encoders:2,channels:2},
 paths:[{id:'live',name:'Main broadcast',type:'Stream',video:6,audio:192,count:1,route:'Both'},
  {id:'record',name:'Program record',type:'Record',video:50,audio:320,count:1,route:'Primary'}]
});
function validList(rows,limit){
 require65(Array.isArray(rows)&&rows.length<=limit&&rows.every(x=>x&&short(x.id)&&x.id.trim()&&short(x.name)&&x.name.trim())&&new Set(rows.map(x=>x.id)).size===rows.length,'Missing or duplicate broadcast record.');
}
function validatePlan(b){
 require65(b&&b.stream&&Array.isArray(b.outputs)&&b.outputs.length===4);
 validList(b.graphics,120);validList(b.paths,40);
 const links=new Set();
 for(const g of b.graphics){
  require65(graphTypes.includes(g.kind)&&short(g.sub)&&moves.includes(g.move)&&['Left','Center','Right'].includes(g.anchor)&&
   /^#[0-9a-f]{6}$/i.test(g.color)&&whole(g.seconds,0,86400)&&short(g.link,300)&&short(g.cue,300)&&
   (g.kind!=='Countdown'||g.seconds>0),'Check graphic duration, label, color and placement.');
  if(g.logo)require65(typeof g.logo==='string'&&g.logo.length<96000&&/^data:image\/png;base64,iVBOR[A-Za-z0-9+/=]+$/.test(g.logo),'Choose a smaller PNG or JPEG sponsor image.');
  if(g.link){require65(!links.has(g.link),'This cue already has a graphic. Edit or unlink it first.');links.add(g.link)}
 }
 b.outputs.forEach((o,i)=>{
  require65(o&&short(o.name,50)&&o.name.trim()&&whole(o.w,128,8192)&&whole(o.h,128,8192)&&o.w*o.h<=16777216&&
   (!i?o.w*9===o.h*16:i===1?o.h*9===o.w*16:true)&&number(o.zoom,1,5)&&number(o.x,0,100)&&number(o.y,0,100)&&
   ['Cover','Contain'].includes(o.fit)&&(o.key==='follow'||o.key==='clean'||b.graphics.some(g=>o.key===g.id)),
   'Use a valid canvas up to 8192 pixels per side and 16 megapixels. Keep Broadcast 16:9 and Vertical 9:16.');
 });
 const t=b.stream;
 require65(whole(t.minutes,1,14400)&&whole(t.overrun,0,1440)&&number(t.storage,0,1e7)&&number(t.reserve,0,100)&&
  number(t.upload,0,1e6)&&number(t.backup,0,1e6)&&number(t.overhead,0,100)&&whole(t.encoders,0,1000)&&whole(t.channels,1,100),
  'Review schedule, recorder capacity, reserve and encoder limits.');
 for(const p of b.paths)require65(['Stream','Record'].includes(p.type)&&number(p.video,.01,100000)&&number(p.audio,0,10000)&&
  whole(p.count,1,200)&&['Primary','Backup','Both'].includes(p.route),'Check the destination and bitrates.');
}
function validate(db){for(const s of db.shows)if(s.broadcast65!==undefined)validatePlan(s.broadcast65)}
// Count independent encodes per redundant path. Mbps and GB use decimal units.
function estimate(b){
 validatePlan(b);
 const t=b.stream,minutes=t.minutes+t.overrun;
 let primary=0,backup=0,record=0,jobs=0,unprotected=0;
 const rows=b.paths.map(p=>{
  const rate=(p.video+p.audio/1000)*p.count, copies=p.route==='Both'?2:1;
  const disk=p.type==='Record'?rate*minutes*60/8000*copies:0;
  const a=p.type==='Stream'&&p.route!=='Backup'?rate:0,d=p.type==='Stream'&&p.route!=='Primary'?rate:0;
  primary+=a;backup+=d;record+=disk;jobs+=p.count*copies;
  if(p.type==='Stream'&&p.route!=='Both')unprotected+=p.count;
  return {...p,a,d,disk,jobs:p.count*copies};
 });
 const uplink=primary*(1+t.overhead/100),alternate=backup*(1+t.overhead/100),disk=record*(1+t.reserve/100);
 const units=Math.ceil(jobs/t.channels);
 return {minutes,primary,backup,record,uplink,alternate,disk,units,jobs,unprotected,rows,
  warnings:[uplink>t.upload&&'Primary uplink short',alternate>t.backup&&'Backup uplink short',disk>t.storage&&'Storage short',
   units>t.encoders&&'Encoder capacity short',unprotected&&'Single-path streams',!rows.length&&'Add a destination'].filter(Boolean)};
}
function followGraphic(graphics,board){
 const c=board?.current;
 if(!c||c.phase!=='Go')return null;
 return graphics.find(g=>g.link==='live:'+c.id)||null;
}
function selectedGraphic(plan,output,active){
 return output.key==='follow'?plan.graphics.find(g=>g.id===active):plan.graphics.find(g=>g.id===output.key);
}
// Position the source by a normalized focal point and clamp cover framing to its edges.
function layout(sw,sh,o){
 require65(sw>0&&sh>0&&o.w>0&&o.h>0);
 const scale=(o.fit==='Cover'?Math.max:Math.min)(o.w/sw,o.h/sh)*o.zoom;
 const w=sw*scale,h=sh*scale;
 const axis=(size,span,focal)=>span<size?(size-span)*focal/100:Math.min(0,Math.max(size-span,size/2-span*focal/100));
 return {left:axis(o.w,w,o.x),top:axis(o.h,h,o.y),w,h};
}
const dot=(v,w)=>v.reduce((n,x,i)=>n+x*w[i],0);
const clamp=(v,a=0,b=1)=>Math.min(b,Math.max(a,v));
// Unreal +X is forward, +Y is screen right. Aim for eyes near the upper third.
// A cut penalty discourages brief repeats while a presenter crosses the stage.
function recommend(room,person,framing,now,history,minimum=5,height=175){
 const target=({Wide:.29,Full:.79,Medium:1.45,Close:3.1})[framing]||.79;
 const last=history[history.length-1],duration=last?(now-last.at)/1000:Infinity;
 const shots=room.cameras.map(c=>{
  const eye=person.feet.map((f,i)=>f-c.eye[i]+(i===2?height*.93:0));
  const distance=dot(eye,c.forward);
  if(distance<=0||!number(c.fov,.01,179))return {...c,visible:false,reason:'Behind camera',score:0};
  const width=2*distance*Math.tan(c.fov*Math.PI/360),h=width*9/16;
  const x=.5+dot(eye,c.right)/width,y=.5-dot(eye,c.up)/h;
  const span=height/h,head=y-.07*span;
  const visible=x>.05&&x<.95&&head>.01&&y<.96;
  const prev=history.slice(0,-1).reverse().find(v=>v.id===c.id);
  const replay=prev&&now-prev.at<14000&&c.id!==room.program?10:0;
  const desiredEye=framing==='Wide'?.42:framing==='Full'?.15:.31;
  const framingPenalty=Math.min(55,Math.abs(Math.log(span/target))*27);
  const centering=Math.abs(x-.5)*48+Math.abs(y-desiredEye)*46;
  const long=c.id===room.program?clamp((duration-10)*1.6,0,22):0;
  const score=visible?Math.round(clamp(100-centering-framingPenalty-replay-long,1,100)):0;
  return {...c,x,y,span,visible,score,reason:!visible?'Outside frame':replay?'Recently used':long?'Long hold':
   span<target*.72?'Wider than requested':span>target*1.33?'Tighter than requested':'Good framing'};
 }).sort((a,b)=>b.score-a.score);
 const on=shots.find(c=>c.id===room.program),leader=shots.find(c=>c.visible);
 const hold=on?.visible&&duration<minimum&&leader?.id!==on.id;
 return {shots,best:hold?on:leader,hold,duration};
}
function noteCut(history,program,now){
 if(program&&program!==history[history.length-1]?.id){
  history.push({id:program,at:now});
  if(history.length>32)history.shift();
 }
}
function timecode(s){
 const n=Math.ceil(Math.max(0,s));
 return [Math.floor(n/3600),Math.floor(n/60)%60,n%60].slice(n>=3600?0:1).map(x=>String(x).padStart(2,'0')).join(':');
}
function animation(g,t){
 const a=clamp(t/.55),fade=1-(1-a)**3;
 const end=g.seconds&&g.kind!=='Countdown'?clamp((g.seconds-t)/.45):1;
 return {opacity:(g.move==='Static'?1:fade)*end,x:g.move==='Slide'?(fade-1)*.21:0,y:g.move==='Rise'?(1-fade)*.11:0};
}
function overlay(canvas,g,t){
 if(!g)return;
 const c=canvas.getContext('2d'),w=canvas.width,h=canvas.height,a=animation(g,t);
 if(!a.opacity)return;
 c.save();c.globalAlpha=a.opacity;c.translate(w*a.x,h*a.y);
 const u=Math.min(w/16,h/9),portrait=h>w;
 const text=(str,x,y,size,max,color,weight=700,align='left')=>{
  c.textBaseline='middle';c.textAlign=align;c.fillStyle=color;c.font=weight+' '+size+'px "Segoe UI", sans-serif';
  c.fillText(str,x,y,max);
 };
 const title=g.kind==='Countdown'?timecode(g.seconds-t):g.name;
 const sub=g.kind==='Countdown'?g.name:g.sub;
 const wide=g.kind==='Banner'||g.kind==='Countdown',tiny=g.kind==='Sponsor';
 const fw=wide?w*.9:(portrait?w*.9:Math.min(w*.86,(tiny?5.2:g.kind==='Name key'?6.4:8.7)*u));
 const fh=g.kind==='Countdown'?u*3.7:tiny?u*1.08:u*1.42;
 const x=g.anchor==='Center'?(w-fw)/2:g.anchor==='Right'?w*.95-fw:w*.05;
 const y=g.kind==='Countdown'?(h-fh)/2:tiny||g.kind==='Banner'?h*.066:h*.92-fh;
 c.fillStyle='rgba(5,19,35,.94)';c.fillRect(x,y,fw,fh);
 c.fillStyle=g.color;c.fillRect(x,y,u*.105,fh);
 c.fillRect(x+u*.105,y+fh-u*.03,fw-u*.105,u*.03);
 const centered=g.kind==='Countdown'||g.kind==='Banner';
 let badge=0;
 if(g.logo&&tiny){
  if(!badges.has(g.logo)){
   if(badges.size>=24)badges.delete(badges.keys().next().value);
   const logo=new Image();logo.src=g.logo;badges.set(g.logo,logo);
  }
  const image=badges.get(g.logo);
  if(image.complete&&image.naturalWidth||image.getContext){
   const fit=Math.min(fh*1.22/image.width,fh*.75/image.height);
   const bw=fit*image.width,bh=fit*image.height;
   c.drawImage(image,x+.26*u,y+(fh-bh)/2,bw,bh);badge=bw+.18*u;
  }
 }
 const tx=centered?x+fw/2:x+u*.36+badge,align=centered?'center':'left';
 text(title,tx,y+fh*(sub?.38:.5),fh*(tiny?.33:.39),fw-.7*u-badge,'#ffffff',700,align);
 if(sub)text(sub,tx,y+fh*.753,fh*.205,fw-.7*u-badge,'#c5e8ff',550,align);
 c.restore();
}

function canvas(w,h){const c=document.createElement('canvas');c.width=w;c.height=h;return c}
function chart(name){
 const image=canvas(1600,900),c=image.getContext('2d');
 const bg=c.createLinearGradient(0,0,1600,900);
 bg.addColorStop(0,'#0f476c');bg.addColorStop(.62,'#122d51');bg.addColorStop(1,'#2c1a43');
 c.fillStyle=bg;c.fillRect(0,0,1600,900);
 for(let i=0;i<=16;i++)for(let j=0;j<=9;j++){c.strokeStyle='#82b3c622';c.strokeRect(i*100,j*100,100,100)}
 for(let i=0;i<2;i++){
  c.beginPath();c.arc(800,450,335+i*16,0,Math.PI*2);c.lineWidth=i?1.6:3;c.strokeStyle=i?'#98c3df75':'#518ebd';c.stroke();
 }
 const fill=(v,size,y,color)=>{c.font='700 '+size+'px "Segoe UI",sans-serif';c.fillStyle=color;c.textAlign='center';c.fillText(v,800,y,540)};
 fill('PLANNER     /     TEST CARD',27,301,'#87dfeb');fill(name,63,425,'#ffffff');
 fill('16 : 9     •     FRAMING CHECK',24,492,'#adcce7');
 for(let i=0;i<7;i++){c.fillStyle=['#ffffff','#f9d263','#40cedf','#4ac688','#c461df','#e75961','#2285e3'][i];c.fillRect(604+56*i,553,56,42)}
 for(const col of [0,1]){
  const x=col?1439:122;c.fillStyle=col?'#ff954d':'#3edde5';c.fillRect(x,160,39,564);
  c.fillStyle='#e1efff';c.font='bold 33px "Segoe UI"';c.fillText(col?'R':'L',x+20,124);
 }
 return image;
}
function draw(canvas,source,o,g,t,safe){
 const c=canvas.getContext('2d'),w=canvas.width,h=canvas.height;
 c.fillStyle='#050a12';c.fillRect(0,0,w,h);
 if(source){
  const frame=layout(source.videoWidth||source.width,source.videoHeight||source.height,{...o,w,h});
  c.drawImage(source,frame.left,frame.top,frame.w,frame.h);
 }
 overlay(canvas,g,t);
 if(safe){
  c.save();c.setLineDash([6,5]);c.lineWidth=1;
  for(const m of [.05,.1]){c.strokeStyle=m===.05?'#fff9':'#63ebd793';c.strokeRect(m*w,m*h,(1-2*m)*w,(1-2*m)*h)}
  c.restore();
 }
}
// A browser source is CSS-only so exported pages run under the native export policy.
function browserSource(g,e){
 const enter={Static:'none',Slide:'translateX(-25%)',Fade:'none',Rise:'translateY(65%)'}[g.move];
 const pos=g.kind==='Countdown'?'top:32%;width:90%':g.kind==='Banner'?'top:7%;width:90%':g.kind==='Sponsor'?'top:7%;width:35%':'bottom:8%;width:54%';
 const align=g.anchor==='Right'?'right:5%':g.anchor==='Center'?'left:50%;translate:-50% 0':'left:5%';
 const timer=g.kind==='Countdown';
 // Generate only the individual digits' changes. Support a full day without a giant per-frame image sequence.
 const digits=timer?[36000,3600,600,60,10,1].map((scale,i)=>{
  if(i<2&&g.seconds<3600)return '';
  const period=[3,10,6,10,6,10][i];
  const span=scale*period,n=Math.floor(g.seconds/scale)%period;
  const delay=(g.seconds%scale)+1-(scale*(period-n));
  const steps=Array.from({length:period},(_,j)=>Math.floor((period-1-j)%period)).join('<br>');
  const travel='@keyframes d'+i+'{from{transform:translateY(0)}to{transform:translateY(-'+period+'em)}}';
  return (i%2===0&&i>0&&(i>2||g.seconds>=3600)?':':'')+'<span><b style="animation:d'+i+' '+span+'s steps('+period+',end) '+delay+'s infinite">'+steps+'</b></span><style>'+travel+'</style>';
 }).join(''):'';
 const exit=!timer&&g.seconds?',hide .45s '+Math.max(0,g.seconds-.45)+'s both':'';
 return '<style>*{box-sizing:border-box}body{background:transparent;margin:0;overflow:hidden;color:white;font:700 4vw/1.1 Segoe UI,sans-serif}'+
  'main{position:absolute;'+pos+';'+align+';text-align:'+(timer?'center':'left')+';background:#051323ed;border-left:.8vw solid '+g.color+
  ';padding:1.4vw 2vw;overflow-wrap:anywhere;animation:enter '+(g.move==='Static'?0:.55)+'s ease-out both'+exit+'}small{display:block;color:#c5e8ff;font-size:2.1vw;margin-top:.6vw}'+
  '@keyframes enter{from{transform:'+enter+';opacity:0}to{transform:none;opacity:1}}@keyframes hide{to{opacity:0}}'+
  '.digits,.zero{font-size:8vw;line-height:1;font-variant-numeric:tabular-nums}.digits span{display:inline-block;height:1em;overflow:hidden;vertical-align:top}.digits b{display:block}'+
  '.digits{animation:hide 0s '+g.seconds+'s forwards}.zero{position:absolute;top:1.4vw;left:0;right:0;opacity:0;animation:show 0s '+g.seconds+'s forwards}@keyframes show{to{opacity:1}}</style>'+
  '<main>'+(g.logo&&g.kind==='Sponsor'?'<img alt="" style="float:left;max-width:11vw;max-height:6vw;margin-right:1vw" src="'+e(g.logo)+'">':'')+(timer?'<div class="digits">'+digits+'</div><div class="zero">'+(g.seconds>=3600?'00:':'')+'00:00</div>':e(g.name))+'<small>'+e(timer?g.name:g.sub)+'</small></main>';
}
async function chooseMedia(ctx,session,alive,pictureOnly=false){
 const info=await ctx.call('pick',{name:'media',tab:'desk'});
 if(info.issue)throw Error(info.issue);
 if(!info.token)return;
 const match=/\.(png|jpe?g|webm|mov|mp4)$/i.exec(info.name);
 if(pictureOnly)require65(match&&/^(png|jpe?g)$/i.test(match[1]),'Pick a PNG or JPEG.');
 require65(match&&info.size<=64*1024**2,'Choose a PNG, JPEG or preview clip up to 64 MiB.');
 const parts=[];
 let bytes=0;
 while(bytes<info.size){
  require65(alive(),'The selected booking changed.');
  const part=await ctx.call('asset',{session,op:'source',token:info.token,index:parts.length});
  const data=Uint8Array.from(atob(part.data),c=>c.charCodeAt(0));
  require65(data.length&&bytes+data.length<=info.size,'File changed during import.');
  parts.push(data);bytes+=data.length;
 }
 const ext=match[1].toLowerCase(),mime=({jpg:'image/jpeg',jpeg:'image/jpeg',png:'image/png',mov:'video/quicktime',webm:'video/webm',mp4:'video/mp4'})[ext];
 const url=URL.createObjectURL(new Blob(parts,{type:mime}));
 try{
  if(mime.startsWith('image/')){
   const img=new Image();img.src=url;await img.decode();return {source:img,label:info.name};
  }
  const video=document.createElement('video');video.loop=video.muted=video.playsInline=true;
  video.src=url;await video.play();return {source:video,label:info.name};
 }catch{throw Error('Unsupported picture or codec. Try PNG, JPEG or a short WebM clip.')}
 finally{URL.revokeObjectURL(url)}
}
function render(ctx,work,key){
 const {show:s,db,esc:e,uid}=ctx;
 const page=document.createElement('div');page.className='bc65 wf63';work.append(page);
 const alive=()=>page.isConnected&&s===ctx.show&&db===ctx.db;
 const actions=new Map(),find=x=>page.querySelector('[data-bc="'+x+'"]');
 const button=(title,callback,style='',disabled=false)=>{
  const id=String(actions.size);actions.set(id,callback);
  return '<button type="button" data-bc-act="'+id+'" class="'+style+'"'+(disabled?' disabled':'')+'>'+e(title)+'</button>';
 };
 const primary=(title,cb,disabled)=>button(title,cb,'wf-primary',disabled);
 page.addEventListener('click',async ev=>{
  const b=ev.target.closest('button[data-bc-act]');if(!b||b.disabled||!alive())return;
  b.disabled=true;
  try{await actions.get(b.dataset.bcAct)()}catch(error){if(alive())ctx.toast(error.message)}
  finally{b.disabled=false}
 });
 const field=(key,title,value,extra='required maxlength="140"')=>'<label>'+e(title)+'<input name="'+key+'" value="'+e(value)+'" '+extra+'></label>';
 const num=(key,title,value,min,max,step=1)=>field(key,title,value,'type="number" required min="'+min+'" max="'+max+'" step="'+step+'"');
 const options=(rows,value)=>rows.map(row=>{
  const [id,title]=Array.isArray(row)?row:[row,row];return '<option value="'+e(id)+'"'+(id===value?' selected':'')+'>'+e(title)+'</option>';
 }).join('');
 const select=(name,title,rows,value)=>'<label>'+e(title)+'<select name="'+name+'" data-bc="'+name+'">'+options(rows,value)+'</select></label>';
 const heading=(title,copy,actions='')=>'<div class="wf-head"><div><h2>'+e(title)+'</h2><p>'+e(copy)+'</p></div><div>'+actions+'</div></div>';
 const tiles=rows=>'<div class="wf-tiles">'+rows.map(([title,v,flag])=>'<div><span>'+e(title)+'</span><strong'+(flag?' class="wf-warn"':'')+'>'+e(v)+'</strong></div>').join('')+'</div>';
 const table=(labels,rows,actions)=>'<div class="wf-table"><table><thead><tr>'+labels.map(l=>'<th>'+e(l)+'</th>').join('')+(actions?'<th>Actions</th>':'')+'</tr></thead><tbody>'+rows.map((r,i)=>'<tr>'+r.map(v=>'<td>'+e(v)+'</td>').join('')+(actions?'<td>'+actions(i)+'</td>':'')+'</tr>').join('')+'</tbody></table></div>';
 const bridge=async request=>{
  const result=await ctx.call('broadcast65',request);
  require65(alive(),'View changed.');return result;
 };
 const session=ctx.session?.id||'',online=session.startsWith('server:');
 const id=(s?.id||'')+'|'+session;
 if(ctx.ui.broadcast65?.id!==id)ctx.ui.broadcast65={id,router:'',history:[],safe:true};
 const ui=ctx.ui.broadcast65;
 const settings=s?.broadcast65||defaults();
 let retain=()=>{};
 function save(plan,message){
  require65(alive()&&s,'Reopen the booking to review changes.');
  validatePlan(plan);retain();s.broadcast65=plan;ctx.save(message);
 }
 function edit(title,content,apply,label='Save'){
  return ctx.openDialog(title,'<div class="wf-fields bc-edit65">'+content+'</div>',label,values=>{
   require65(alive(),'Booking changed. Reopen the settings.');
   const plan=JSON.parse(JSON.stringify(settings));apply(plan,values);
   validatePlan(plan);document.getElementById('modal').close();save(plan);
  });
 }
 const local=(label,action,title,accept='Confirm')=>ctx.confirmAction(title,label,()=>{
  if(alive())Promise.resolve().then(action).catch(error=>ctx.toast(error.message));
 },accept);
 const png=async(c,file)=>{
  const encoded=c.toDataURL('image/png').split(',')[1];
  require65(encoded&&encoded.length<24000000,'Image exceeds export size. Reduce the raster.');
  const response=await ctx.call('export',{name:file+'.png',text:encoded});
  ctx.toast('Saved '+response.file+' in Exports');
 };
 const fmt=value=>value.toLocaleString('en-US',{maximumFractionDigits:2});
 const limit=(n,max)=>n.toFixed(2)+' / '+fmt(max);
 const follow=version=>root.TSAVServer.live(session,{op:'poll',show:s.id,version});
 const runLoop=(fn,interval)=>{
  const step=async()=>{
   if(!alive())return;
   try{if(!document.hidden)await fn()}catch(error){if(alive())ctx.toast(error.message)}
   if(alive())setTimeout(step,interval);
  };
  void step();
 };
 if(key==='ndi65'||key==='director65'){
  const ndi=key==='ndi65',verb=ndi?'scan':'track';
  let room=null,loading=false,sequence=0,polling=!ndi,chosen='';
  const pause=()=>{polling=false;if(!ndi)find('controls').lastElementChild.textContent='Resume tracking'};
  const feedback=msg=>{find('notice').textContent=msg};
  const command=async body=>{
   if(loading){if(body)feedback('Reading room. Check the shot and try again.');return}
   const seq=++sequence;loading=true;
   const op=body?.op||verb;
   try{
    const result=await bridge({op,router:ui.router,session:room?.session,...body});
    if(!alive()||seq!==sequence)return;
    if(result.issue){
     feedback(result.issue);
     if(!body||op===verb){
      pause();find('results').replaceChildren();room=null;ui.router='';
      find('router').innerHTML=options([['','First switcher']],'');
     }
     return;
    }
    require65(result.router&&result.cameras,'No response from the active room. Update your Windows build.');
    if(room?.session!==result.session||ui.router!==result.router)ui.history=[];
    room=result;ui.router=result.router;
    if(document.activeElement!==find('router')||find('router').value!==room.router)find('router').innerHTML=options(room.routers.map(r=>[r.id,r.name]),room.router);
    if(ndi)drawNdi();else drawDirector();
    feedback(op==='patch'?'Independent route applied. Verify playback, then save the room.':op==='follow'?'Screen follows Program. Save the room.':
     op==='cut'?'Cut accepted.':op==='preview'?'Preview changed. Confirm the picture in Multiview.':
     room.locked?'Read-only. Unlock the switcher and room to make changes.':ndi?room.status||'Choose an advertised source and a screen.':'Recommendation only. No automatic cuts.');
   }finally{loading=false}
  };

  const picker=select('router','Room switcher',[['','First switcher']],'')+
   (ndi?select('sender','NDI source',[['','No sender selected']],''):
    select('subject','Blocking performer',[['','Choose a mark']],'')+select('frame','Framing',['Wide','Full','Medium','Close'],ui.frame||'Full')+
    num('hold','Min. hold (seconds)',ui.hold??5,0,120)+num('height','Height (cm)',ui.height??175,50,250));
  const buttonRow=primary(ndi?'Scan network':'Read room',()=>command())+
   (ndi?'':button('Pause tracking',()=>{polling=!polling;find('controls').lastElementChild.textContent=polling?'Pause tracking':'Resume tracking'}));
  page.innerHTML=heading(ndi?'NDI input patch':'Shot director',ndi?
   'Route a network sender directly to a screen in the open room. Shared buses remain unchanged.':
   'Compare blocking positions with the virtual camera lenses. Check foreground obstructions and focus in Preview.')+
   '<section><div class="wf-head"><div class="bc-choices">'+picker+'</div><div data-bc="controls">'+buttonRow+'</div></div>'+
   '<p role="status" data-bc="notice">Reading the open room…</p></section><div class="bc-stack" data-bc="results"></div>';
  const fixed=actions.size,reset=()=>{while(actions.size>fixed)actions.delete(String(actions.size-1))};
  find('router').onchange=()=>{
   sequence++;loading=false;room=null;ui.router=find('router').value;
   find('results').replaceChildren();void command().catch(err=>feedback(err.message));
  };
  function drawNdi(){
   reset();
   if(!room.senders.includes(chosen))chosen=room.senders[0]||'';
   find('sender').innerHTML=options(room.senders.length?room.senders:[['','No broadcasts']],chosen);
   find('sender').onchange=()=>{chosen=find('sender').value};
   const patch=(screen,op)=>{
    const sender=chosen;
    const value={op,session:room.session,router:room.router,target:screen.id,expected:screen.expected,sender};
    local('In '+room.room+', replace the route to '+screen.name+' with '+(op==='patch'?sender:'Program')+'? Other shared outputs keep their assignments.',
     ()=>command(value),'Change the virtual display?','Apply route');
   };
   find('results').innerHTML=tiles([['Open room',room.room],['NDI senders',room.senders.length],['Display surfaces',room.screens.length],
    ['Playing NDI',room.screens.filter(x=>x.signal==='Playing').length]])+
    '<section>'+heading('Display routes','Choose Scan network again to update discovery and decoder status. Available means advertised. Playing requires an active local player.')+
    (room.screens.length?table(['Display','Type','Current route','Decoder','Canvas'],room.screens.map(x=>[x.name,x.kind,x.route,x.signal||'—',x.mapped?'In bounds':'Check mapping']),i=>{
     const x=room.screens[i],lock=x.locked||room.locked;
     return lock?'Locked':primary('Patch NDI',()=>patch(x,'patch'),!chosen)+button('Follow Program',()=>patch(x,'follow'));
    }):'<p>Add an LED wall, projection screen or confidence monitor to this room first.</p>')+
    '<p>Save the room to retain the patch. Undo in the room to reverse the last change. Choose a different source if routing Program back to itself would create a feedback loop.</p></section>';
  }
  function drawDirector(){
   reset();
   const current=room.people.find(p=>p.id===ui.person)||room.people[0];
   const people=room.people.map(p=>[p.id,p.name]);people.push(['mark','Manual XYZ mark']);
   if(ui.person!=='mark')ui.person=current?.id||'mark';
   const subject=find('subject');
   if(document.activeElement!==subject)subject.innerHTML=options(people,ui.person);
   const now=performance.now();
   noteCut(ui.history,room.program,now);
   const manual=ui.person==='mark';
   const performer=manual?{feet:ui.mark||[0,0,0]}:current;
   const result=recommend(room,performer,ui.frame||'Full',now,ui.history,ui.hold??5,ui.height??175);
   const bus=name=>room.buses.find(x=>x.name===name)?.source||'No source';
   const change=(shot,op)=>{
    const value={op,session:room.session,router:room.router,camera:shot.id,program:room.program,preview:room.preview};
    const cut=op==='cut';
    local((cut?'Cut Program to ':'Cue Preview with ')+shot.name+' in '+room.room+'? '+(cut&&room.sending?'NDI Program is active. ':'')+
     'Screens following this bus will change.',()=>command(value),cut?'Take this shot?':'Cue the camera?',cut?'Cut Program':'Cue Preview');
   };
   const editMark=()=>{
    const form=ctx.openDialog('Set presenter mark','<div class="wf-fields">'+['X','Y','Z'].map((k,i)=>num(k,k+' (cm)',(ui.mark||[])[i]??0,-1e7,1e7,.01)).join('')+
     '<p>Use the performer’s feet in room coordinates.</p></div>','Apply',v=>{
      ui.mark=[+v.X,+v.Y,+v.Z];document.getElementById('modal').close();drawDirector();
     });form.querySelector('input').focus();
   };
   const best=result.best;
   const label=result.hold?'Hold Program':best?.id===room.program?'Keep Program':'Recommended';
   const control=best&&best.id!==room.program?primary(best.id===room.preview?'Review cut':'Review Preview',()=>change(best,best.id===room.preview?'cut':'preview'),room.locked):'';
   find('results').innerHTML=tiles([['Open room',room.room],['Program • '+Math.floor(result.duration)+' s',bus('Program')],['Preview',bus('Preview')],[label,best?.name||'No shot',!best]])+
    '<section>'+heading(manual?'Manual mark • '+performer.feet.join(', ')+' cm':current.name+' • '+fmt(room.position)+' s',
    best?'Ranked for eye position, subject size, hold time and previous shots. Confirm each Preview and each Program cut separately.':'Aim a camera at the presenter and check the room switcher inputs.',
    (manual?button('Set mark',editMark):'')+control)+
    '<div class="bc-shots">'+result.shots.map((c,i)=>{
     const on=c.id===room.program,cued=c.id===room.preview;
     return '<article class="'+(on?'bc-on':cued?'bc-cued':'')+'"><div><strong>'+e(c.name)+'</strong><span>'+(on?'PGM':cued?'PVW':c.score+' / 100')+'</span></div>'+
      '<canvas width="400" height="225" aria-label="Estimated framing"></canvas><div><span>'+e(c.reason)+'</span>'+
      (on?'':button(cued?'Review cut':'Preview',()=>change(c,cued?'cut':'preview'),'',
       room.locked||!c.visible))+'</div></article>';
    }).join('')+'</div><p>Diagrams approximate a 16:9 frame. Positions update with the room timeline while tracking is active. The hold timer starts when the desk observes a cut.</p></section>';
   find('results').querySelectorAll('canvas').forEach((cv,i)=>{
    const shot=result.shots[i],c=cv.getContext('2d');
    c.fillStyle='#061525';c.fillRect(0,0,400,225);
    c.strokeStyle='#274a69';c.lineWidth=1;
    for(const k of [1/3,2/3]){c.beginPath();c.moveTo(400*k,0);c.lineTo(400*k,225);c.moveTo(0,225*k);c.lineTo(400,225*k);c.stroke()}
    c.strokeStyle='#385874';c.strokeRect(19,12,362,201);
    c.fillStyle=shot.visible?'#64d8c0':'#f8b36c';
    if(!shot.x||!shot.visible){c.font='16px Segoe UI';c.fillText('Off frame',30,110);return}
    const h=shot.span*225,x=shot.x*400,y=shot.y*225;
    c.beginPath();c.arc(x,y,h*.066,0,Math.PI*2);c.fill();
    c.beginPath();c.moveTo(x-h*.12,y+h*.14);c.quadraticCurveTo(x,y-h*.015,x+h*.12,y+h*.14);c.lineTo(x+h*.085,y+h*.48);c.lineTo(x-h*.085,y+h*.48);c.closePath();c.fill();
    for(const a of [-1,1]){c.beginPath();c.strokeStyle=c.fillStyle;c.lineWidth=h*.065;c.moveTo(x+a*.047*h,y+h*.43);c.lineTo(x+a*.061*h,y+h*.93);c.stroke()}
   });
  }
  if(ndi){void command().catch(err=>feedback(err.message))}
  else{
   find('subject').onchange=()=>{ui.person=find('subject').value;if(room)drawDirector()};
   find('frame').onchange=()=>{ui.frame=find('frame').value;if(room)drawDirector()};
   for(const name of ['hold','height']){
    const input=page.querySelector('[name='+name+']');
    input.onchange=()=>{if(input.checkValidity()){ui[name]=+input.value;if(room)drawDirector()}};
   }
   runLoop(async()=>{
    if(polling&&!document.querySelector('dialog[open]')&&!page.querySelector('button:active')&&!find('results').matches(':focus-within')){
     try{await command()}catch(err){feedback(err.message);pause()}
    }
   },850);
  }
  return;
 }
 if(!s){page.innerHTML='<section><h2>Broadcast</h2><p>Create or select a booking to start planning.</p></section>';return}
 if(key==='stream65'){
  const cfg=settings.stream,totals=estimate(settings);
  const limits=()=>edit('Program and capacity',[
   ['minutes','Program (minutes)',1,14400],['overrun','Overrun (minutes)',0,1440],
   ['storage','Free storage (GB)',0,1e7,.01],['reserve','Storage reserve (%)',0,100,.01],
   ['upload','Primary upload (Mbps)',0,1e6,.01],['backup','Backup upload (Mbps)',0,1e6,.01],
   ['overhead','Network margin (%)',0,100,.01],['encoders','Encoder units available',0,1000],['channels','Sessions per unit',1,100]
  ].map(([key,title,...args])=>num(key,title,cfg[key],...args)).join('')+
   '<p>Use sustained upload capacity after other traffic and tested encoder concurrency at this resolution and codec.</p>',
   (plan,v)=>{for(const name of Object.keys(cfg))plan.stream[name]=+v[name]});
  const destination=(old)=>{
   const q=old||{id:uid(),name:'',type:'Record',video:50,audio:320,count:1,route:'Primary'};
   edit(old?'Edit encode':'Add encode',field('name','Destination or feed',q.name)+select('type','Use',['Stream','Record'],q.type)+
    num('video','Video (Mbps)',q.video,.01,100000,.01)+num('audio','Audio (kbps)',q.audio,0,10000,.01)+
    num('count','Simultaneous feeds',q.count,1,200)+select('route','Independent paths',['Primary','Backup','Both'],q.route)+
    '<p>Both allocates independent encodes. Record copies each need their own storage allocation.</p>',(plan,v)=>{
     const value={...v,id:q.id,count:+v.count,video:+v.video,audio:+v.audio,name:v.name.trim()};
     if(old)Object.assign(plan.paths.find(x=>x.id===q.id),value);else plan.paths.push(value);
    });
  };
  const labels=['Destination','Use','Paths','Feeds','Video Mbps','Audio kbps','Primary Mbps','Backup Mbps','Storage GB','Sessions'];
  const rows=totals.rows.map(p=>[p.name,p.type,p.route,p.count,p.video,p.audio,+p.a.toFixed(3),+p.d.toFixed(3),+p.disk.toFixed(3),p.jobs]);
  const exportPlan=()=>ctx.csv('Encoding-plan.csv',[labels,...rows,[],['Program + overrun (min)',totals.minutes],
   ['Uplink incl. margin (Mbps)',totals.uplink,totals.alternate],['Storage incl. reserve (GB)',totals.disk],['Encoder units required',totals.units],
   ...Object.entries(cfg),['Review',totals.warnings.join(' / ')]]);
  page.innerHTML=heading('Stream & record',totals.minutes+' minutes including overrun. '+cfg.overhead+'% network margin and '+cfg.reserve+'% storage reserve.',
   button('Capacity',limits)+button('Export CSV',exportPlan)+primary('Add encode',()=>destination()))+
   tiles([['Primary upload (Mbps)',limit(totals.uplink,cfg.upload),totals.uplink>cfg.upload],['Backup upload (Mbps)',limit(totals.alternate,cfg.backup),totals.alternate>cfg.backup],
    ['Storage (GB)',limit(totals.disk,cfg.storage),totals.disk>cfg.storage],['Encoder units',totals.units+' / '+cfg.encoders,totals.units>cfg.encoders]])+
   '<section>'+heading('Encode plan',totals.jobs+' simultaneous sessions • '+cfg.channels+' per unit. Each row shows traffic and storage before margins.')+
   table(labels,rows,i=>button('Edit',()=>destination(settings.paths[i]))+button('Remove',()=>local('Remove '+settings.paths[i].name+'?',()=>
    save({...settings,paths:settings.paths.filter((_,j)=>i!==j)}),'Remove this encode?','Remove')))+
   '<strong class="'+(totals.warnings.length?'wf-warn':'')+'">'+e(totals.warnings.join(' • ')||'Within the entered capacity')+
   '</strong><p>Decimal GB. Confirm codec support, sustained disk writes and independent power and network paths in rehearsal. This estimate starts no encoder.</p></section>';
  return;
 }

 const outputPage=key==='outputs65',library=settings.graphics;
 const model=outputPage?settings.outputs:[{...defaults().outputs[0],key:'follow'}];
 const card=chart(s.name),started=performance.now();
 const graphicsName=id=>library.find(g=>g.id===id);
 if(!graphicsName(ui.active))ui.active='';
 let source=ui.carry?.picture||card,sourceName=ui.carry?.name||'Test card',followMode=false,activeTime=0,lastTick=started,roomInfo=null;
 delete ui.carry;
 retain=()=>{if(source!==card)ui.carry={picture:source,name:sourceName}};
 if(source.play)source.play().catch(()=>{if(alive())useSource(card,'Test card')});
 let rendered=-1;

 let actionEpoch=0;
 const redraw=(time,force=false)=>{
  if(!alive())return;
  activeTime+=Math.max((time-lastTick)/1000,0);
  lastTick=time;
  const animated=model.some(o=>{
   const g=selectedGraphic(settings,o,ui.active);
   return g&&(activeTime<.65||g.seconds&&activeTime>=g.seconds-.5&&activeTime<=g.seconds+.1);
  });
  const visible=force||(!document.hidden&&(source.videoWidth||animated||rendered<0||Math.floor(activeTime)!==Math.floor(rendered)));
  if(visible)rendered=activeTime;
  if(visible)page.querySelectorAll('canvas[data-screen]').forEach((cv,i)=>{
   const o=model[i],g=selectedGraphic(settings,o,ui.active);
   draw(cv,source,o,g,activeTime,ui.safe);
  });
  if(!outputPage&&visible){
   const current=graphicsName(ui.active);
   find('now').textContent=current?current.name+' • '+timecode(Math.floor(activeTime)):'Clean preview';
  }
 };
 const tick=time=>{
  if(!alive()){if(source!==ui.activeSource)source.pause?.();return}
  if(time-lastTick>=40)redraw(time);
  requestAnimationFrame(tick);
 };
 const useSource=(next,label)=>{
  if(!alive()){next.pause?.();return}
  source.pause?.();source=next;sourceName=label;ui.activeSource=next;
  find('source').textContent=sourceName;redraw(performance.now(),true);
 };
 const previewRoom=async()=>{
  const room=await bridge({op:'track',router:ui.router});
  if(!room.session)throw Error('Reopen the active room.');
  return room;
 };
 const capture=async()=>{
  const room=await previewRoom();
  require65(!room.issue,room.issue);
  const bus=find('bus').value,input=room.buses.find(b=>b.name===bus);
  require65(input,'This bus is not available.');
  const pic=await bridge({op:'frame',router:room.router,session:room.session,bus,input:input.id});
  require65(!pic.issue,pic.issue);
  const img=new Image();img.src='data:image/png;base64,'+pic.png;await img.decode();
  useSource(img,room.room+' • '+bus+' still / '+input.source);
 };
 const choose=async()=>{
  const info=await previewRoom();
  const next=await chooseMedia(ctx,info.session,alive);if(next)useSource(next.source,next.label);
 };
 const setActive=(id,elapsed=0)=>{
  ui.active=id;activeTime=elapsed;lastTick=performance.now();
  if(find('active'))find('active').value=id;
  for(const key of page.querySelectorAll('[data-graphic]'))key.classList.toggle('bc-active',key.dataset.graphic===id);
  redraw(lastTick,true);
 };
 const stopFollow=()=>{
  actionEpoch++;followMode=false;
  if(find('live')){find('live').textContent='Follow GO';find('live').classList.remove('bc-primary')}
  if(find('live-status'))find('live-status').textContent='Manual rehearsal';
 };
 const followGo=async()=>{
  if(followMode){stopFollow();return}
  require65(online,'Connect to the production server to follow called cues.');
  const epoch=++actionEpoch;followMode=true;
  find('live').textContent='Stop following';find('live').classList.add('bc-primary');
  let last=null,version;
  const update=async()=>{
   if(!alive()||!followMode||epoch!==actionEpoch)return;
   try{
    const response=await follow(version);
    if(!alive()||epoch!==actionEpoch)return;
    const board=response.board;
    if(board){
     version=response.version;
     const graphic=followGraphic(library,board),c=board.current;
     if(!graphic||last!==c?.sequence){
      const elapsed=graphic&&Number.isFinite(c.at)?Math.max(0,(response.now-c.at)/1000):0;
      setActive(graphic?.id||'',elapsed);last=c?.sequence;
     }
     find('live-status').textContent=c?c.phase+' • '+c.title+(graphic?'':' • Clean'):'Waiting for GO';
    }
    setTimeout(update,950);
   }catch(error){
    if(alive()&&actionEpoch===epoch){stopFollow();setActive('');find('live-status').textContent='Follow stopped • '+error.message}
   }
  };
  await update();
 };
 const previewControls=()=>'<div class="bc-tools"><strong data-bc="source">Test card</strong><div>'+
   button('Test card',()=>useSource(card,'Test card'))+button('Load picture or clip',choose)+
   select('bus','Virtual bus',feeds,'Program')+button('Grab still',capture)+
   button('Safe guides',()=>{ui.safe=!ui.safe;redraw(performance.now(),true)})+'</div></div>';
 const preview=(o,i)=>{
  const scale=Math.min((outputPage?800:960)/o.w,(outputPage?430:540)/o.h);
  return '<canvas data-screen="'+i+'" width="'+Math.max(1,Math.round(o.w*scale))+'" height="'+Math.max(1,Math.round(o.h*scale))+'" aria-label="'+e(o.name)+' preview"></canvas>';
 };
 const chooseGraphic=()=>select('active','Preview key',[['','Clean'],...library.map(g=>[g.id,g.name])],ui.active);
 const renderStill=async(o,name,alpha=false)=>{
  const next=canvas(o.w,o.h),g=selectedGraphic(settings,o,ui.active);
  if(alpha&&g.logo&&g.kind==='Sponsor'&&!badges.get(g.logo)?.naturalWidth){
   const image=new Image();image.src=g.logo;await image.decode();
   if(badges.size>=24)badges.delete(badges.keys().next().value);badges.set(g.logo,image);
  }
  if(alpha)overlay(next,g,clamp(activeTime,.6,Math.max(.6,g.seconds-.5)));
  else draw(next,source,o,g,activeTime,false);
  await png(next,name);
 };
 const liveButton='<button type="button" data-bc="live" data-bc-act="'+actions.size+'"'+(online?'':' disabled title="Connect to the production server"')+'>Follow GO</button>';
 actions.set(String(actions.size),followGo);
 const linkedLine='<div class="bc-live">'+liveButton+'<span data-bc="live-status">Manual rehearsal</span></div>';
 const note='<p>Pictures and clips are local previews. Changing tabs reloads the test card. Grab still samples a virtual bus once. No broadcast output is armed.</p>';
 if(!outputPage){
  const cueOptions=()=>[
   ['','Manual'],
   ...s.events.map(row=>['event:'+row.id,row.title+' • Calendar']),
   ...[roomInfo?.current,...roomInfo?.cues||[]].filter(Boolean).map(row=>['live:'+row.id,row.title+' • Show caller'])
  ];
  const editor=async(g)=>{
   const draft=g||{id:uid(),name:'',kind:'Lower third',sub:'',move:'Slide',anchor:'Left',color:'#13bad5',link:'',cue:'',seconds:12};
   let warning='';
   if(online)try{roomInfo=(await follow()).board}catch{warning='<p>Show caller unavailable. Reconnect before changing the live link.</p>'}
   if(!alive())return;
   let badge=draft.logo||'';
   const choices=cueOptions();
   if(draft.link&&!choices.some(row=>row[0]===draft.link))choices.push([draft.link,draft.cue+' • Previous link']);
   const form=edit(g?'Edit graphic':'New graphic',
    select('kind','Template',graphTypes,draft.kind)+field('name','Title or speaker',draft.name)+field('sub','Second line',draft.sub,'maxlength="140"')+
    field('color','Accent',draft.color,'required type="color"')+select('anchor','Alignment',['Left','Center','Right'],draft.anchor)+
    select('move','Entrance',moves,draft.move)+num('seconds','Duration (seconds)',draft.seconds,0,86400)+select('link','Rundown link',choices,draft.link)+
    warning+'<div class="bc-logo" hidden><button type="button" data-load-logo>Choose sponsor logo</button><button type="button" data-clear-logo>Clear logo</button><span>PNG or JPEG. A reduced image is saved with the booking and shared with its editors.</span></div><p>Set zero to hold a key until cleared. Countdowns need a duration. Calendar links are manual. Connect to link a Show caller cue for Follow GO.</p>'+
    '<div class="bc-edit-view"><canvas width="640" height="360"></canvas></div>',
    (plan,v)=>{
     const q=read(v);
     if(g)plan.graphics[plan.graphics.findIndex(x=>x.id===g.id)]=q;
     else plan.graphics.push(q);
     validatePlan(plan);ui.active=q.id;
    },'Save graphic');
   function read(values){
    const link=values.link;
    return {...draft,...values,logo:values.kind==='Sponsor'?badge:'',link,name:values.name.trim(),seconds:+values.seconds,cue:link?choices.find(row=>row[0]===link)[1].replace(/ • (Show caller|Calendar|Previous link)$/,'').slice(0,300):''};
   }
   const update=()=>{
    const g=read(Object.fromEntries(new FormData(form)));
    form.querySelector('.bc-logo').hidden=g.kind!=='Sponsor';
    if(!g.name)g.name=g.kind;
    draw(form.querySelector('canvas'),card,model[0],g,.7,true);
   };
   form.querySelector('[data-load-logo]').onclick=async()=>{
    const alert=form.querySelector('output');alert.textContent='';
    try{
     const info=await previewRoom(),file=await chooseMedia(ctx,info.session,alive,true);
     if(!file||!form.isConnected)return;
     const img=file.source,fit=Math.min(240/img.width,130/img.height,1);
     const thumb=canvas(Math.max(1,Math.round(img.width*fit)),Math.max(1,Math.round(img.height*fit)));
     thumb.getContext('2d').drawImage(img,0,0,thumb.width,thumb.height);
     const logo=thumb.toDataURL();
     require65(logo.length<96000,'Choose a smaller sponsor image.');
     badge=logo;
     if(badges.size>=24)badges.delete(badges.keys().next().value);
     badges.set(badge,thumb);update();
    }catch(err){alert.textContent=err.message}
   };
   form.querySelector('[data-clear-logo]').onclick=()=>{badge='';update()};
   form.oninput=update;update();
  };
  const trigger=id=>{stopFollow();setActive(id)};
  const remove=g=>local('Remove '+g.name+' and clear its assigned outputs?',()=>{
   const plan=JSON.parse(JSON.stringify(settings));plan.graphics=plan.graphics.filter(x=>x.id!==g.id);
   for(const o of plan.outputs)if(o.key===g.id)o.key='clean';save(plan);
  },'Remove this graphic?','Remove');
  const exportKey=alpha=>{
   const g=graphicsName(ui.active);
   require65(g,'Choose a preview graphic first.');
   if(alpha)return renderStill(model[0],'Graphic-key',true);
   return ctx.download('Graphic-browser-source.html',new Blob([browserSource(g,e)],{type:'text/html'}));
  };
  const showEvent=()=>{
   const picked=find('calendar').value,match=library.find(g=>g.link===picked);
   require65(match&&picked,'Link a graphic to this schedule entry first.');trigger(match.id);
  };
  page.innerHTML=heading('Broadcast graphics','Build transparent keys and connect them to Show caller cues or calendar entries.',
   button('Alpha PNG',()=>exportKey(true))+button('Browser source',()=>exportKey(false))+primary('New graphic',()=>editor()))+
   '<section>'+previewControls()+'<div class="bc-graphics"><div><div class="bc-view">'+preview(model[0],0)+'</div>'+
   '<div class="bc-tools"><strong data-bc="now">Clean preview</strong><div>'+button('Replay',()=>trigger(ui.active))+button('Clear',()=>trigger(''))+'</div></div></div>'+
   '<div class="bc-library">'+linkedLine+
   (s.events.length?'<div class="bc-event">'+select('calendar','Schedule entry',s.events.map(r=>['event:'+r.id,r.title]),'')+button('Recall',showEvent)+'</div>':'')+
   (library.length?library.map(g=>'<article data-graphic="'+e(g.id)+'"><div><span>'+e(g.kind)+' • '+(g.seconds?timecode(g.seconds):'Hold')+'</span><b>'+e(g.name)+'</b><small>'+e(g.cue||'Manual')+'</small></div><div>'+
    primary('Play',()=>trigger(g.id))+button('Edit',()=>editor(g))+button('Remove',()=>remove(g))+'</div></article>').join(''):'<p>Choose New graphic to add your first key.</p>')+
   '</div></div>'+note+'</section>';
 }else{
  const tune=i=>{
   const o=settings.outputs[i];
   const form=edit('Frame '+o.name,field('name','Output name',o.name,'required maxlength="50"')+
    num('w','Width (px)',o.w,128,8192)+num('h','Height (px)',o.h,128,8192)+select('fit','Source fit',['Cover','Contain'],o.fit)+
    num('zoom','Zoom',o.zoom,1,5,.01)+num('x','Horizontal focus (%)',o.x,0,100,.1)+num('y','Vertical focus (%)',o.y,0,100,.1)+
    select('key','Graphics',[['follow','Follow preview'],['clean','Clean'],...library.map(g=>[g.id,g.name])],o.key)+
    '<p>Cover crops the source. Contain preserves the full picture at 1× zoom. Center framing uses 50% on both axes. The blue guides are excluded from exported stills.</p>'+
    '<div class="bc-edit-view"><canvas width="640" height="360"></canvas></div>',
    (plan,v)=>{plan.outputs[i]=read(v)},'Save output');
   function read(v){return {...v,w:+v.w,h:+v.h,x:+v.x,y:+v.y,zoom:+v.zoom,name:v.name.trim()}}
   const update=()=>{
    const next=read(Object.fromEntries(new FormData(form)));if(!form.checkValidity())return;
    const cv=form.querySelector('canvas'),scale=Math.min(640/next.w,310/next.h);
    cv.width=Math.max(1,Math.round(next.w*scale));cv.height=Math.max(1,Math.round(next.h*scale));
    draw(cv,source,next,selectedGraphic(settings,next,ui.active),.7,true);
   };
   form.oninput=update;update();
  };
  page.innerHTML=heading('Output canvases','Compare the same source across broadcast, mobile, IMAG and LED layouts.',
   chooseGraphic()+linkedLine+button('Export layouts',()=>ctx.download('Output-canvases.json',new Blob([JSON.stringify({format:'planner-canvases-1',outputs:model,graphics:library},null,2)]))))+
   '<section>'+previewControls()+'<div class="bc-outputs">'+model.map((o,i)=>
    '<article><div class="bc-info"><div><b>'+e(o.name)+'</b><span>'+o.w+' × '+o.h+' • '+e(o.fit)+' • '+o.zoom+'×</span></div><div>'+
     button('PNG',()=>renderStill(o,'Canvas-'+(i+1)))+primary('Frame',()=>tune(i))+'</div></div>'+
     '<div class="bc-view">'+preview(o,i)+'</div><small>'+e(o.key==='follow'?'Follow preview':graphicsName(o.key)?.name||'Clean')+' • Focus '+o.x+' / '+o.y+'%</small></article>'
   ).join('')+'</div>'+note+'</section>';
  find('active').onchange=()=>{stopFollow();setActive(find('active').value)};
 }
 find('source').textContent=sourceName;
 ui.activeSource=source;
 const dispose=new MutationObserver(()=>{
  if(alive())return;
  dispose.disconnect();
  if(!work.querySelector('canvas[data-screen]')||ui.activeSource!==source){
   source.pause?.();if(ui.activeSource===source)delete ui.activeSource;
  }
 });
 dispose.observe(work,{childList:true});
 setActive(ui.active);requestAnimationFrame(tick);
}
const api={render,validate,validatePlan,estimate,layout,recommend,followGraphic,selectedGraphic,defaults,animation,timecode,noteCut,browserSource};
if(typeof module!=='undefined')module.exports=api;
root.TSAVBroadcast65=api;
})(globalThis);
