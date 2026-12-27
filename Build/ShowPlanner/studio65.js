// Native scene studies and private client view. Room changes use the local command history.
(function(root){
'use strict';
function assert(ok,why){if(!ok)throw Error(why)}
const bounded=(v,a,b)=>Math.max(a,Math.min(b,v));
const presets={drawing65:'Drawing overlay',scenic65:'Scenery',audience65:'Audience',render65:'Render queue',client65:'Client view'};
function calibration(pts,width,height,distance,x=0,y=0,yaw=0){
 assert(pts.length>=2&&distance>0&&distance<=100000,'Choose two points and enter the known distance in cm.');
 const [a,b]=pts,pixels=Math.hypot(b.x-a.x,b.y-a.y);
 assert(pixels>2,'Pick two distinct calibration points.');
 const unit=distance/pixels;
 assert(width*unit<=100000&&height*unit<=100000,'Check the drawing scale.');
 return {width:width*unit,depth:height*unit,x,y,yaw,points:pts.slice(2).map(p=>({x:(p.y-height/2)*unit,y:(p.x-width/2)*unit}))};
}
function tween(a,b,t){
 const out={};t=t*t*(3-2*t);
 for(const k of ['x','y','z','pitch','yaw','fov']){
  let diff=b[k]-a[k];if(k==='yaw')diff=((diff+540)%360)-180;
  out[k]=a[k]+diff*t;
 }
 return out
}
const binary=b64=>Uint8Array.from(atob(b64),c=>c.charCodeAt(0));
function b64(bytes){let s='';for(let i=0;i<bytes.length;i+=32768)s+=String.fromCharCode(...bytes.subarray(i,i+32768));return btoa(s)}
// AVI 1.0 with independent JPEG frames and an explicit seek index.
function movie(frames,w,h,fps){
 assert(frames.length&&fps>0&&fps<=60,'Choose a frame rate and render at least one frame.');
 const count=frames.length,max=Math.max(...frames.map(f=>f.length));
 const size=232+count*24+frames.reduce((n,f)=>n+f.length+(f.length%2),0);
 assert(size<=60*1024*1024,'Clip exceeds 60 MiB. Use fewer frames, lower quality or a smaller size.');
 const bytes=new Uint8Array(size),v=new DataView(bytes.buffer);
 let j=0;
 const four=s=>{for(const c of s)bytes[j++]=c.charCodeAt(0)},u=(...args)=>{for(const n of args){v.setUint32(j,n,true);j+=4}};
 four('RIFF');u(size-8);four('AVI LIST');u(192);four('hdrlavih');u(56,Math.round(1e6/fps),max*fps,0,16,count,0,1,max,w,h,0,0,0,0);
 four('LIST');u(116);four('strlstrh');u(56);four('vidsMJPG');u(0,0,0,1,fps,0,count,max,0xffffffff,0,0,w+h*65536);
 four('strf');u(40,40,w,h,1+24*65536);four('MJPG');u(max,0,0,0,0);four('LIST');const length=j;u(0);const begin=j;four('movi');
 const index=[];
 for(const f of frames){index.push(j-begin);four('00dc');u(f.length);bytes.set(f,j);j+=f.length+f.length%2}
 v.setUint32(length,j-begin,true);four('idx1');u(count*16);
 frames.forEach((f,i)=>{four('00dc');u(16,index[i],f.length)});
 assert(j===size,'Video length mismatch.');return bytes;
}
function open(ctx,guide){
 const e=ctx.esc;
 const wrap=document.createElement('dialog');wrap.className='studio65';wrap.setAttribute('aria-label','Design studio');
 const state=ctx.state.studio65||{looks:[],queue:[],audienceCues:[],brand:'Production review',accent:'#4fa7df'};
 const save=()=>{assert(!ctx.locked,'Unlock the show before editing.');ctx.state.studio65=state;ctx.save()};
 const source=ctx.state;
 const request=async data=>{
  assert(source===ctx.state,'The room changed. Reopen Design studio.');
  const out=await ctx.studio65(data);assert(out?.ok,out?.message||'Open the matching Windows application.');return out
 };
 const B=(k,t,p=false)=>'<button type="button" data-st65="'+k+'" '+(p?'class="primary"':'')+'>'+e(t)+'</button>';
 const field=(k,l,v,type='number',more='')=>'<label>'+e(l)+'<input type="'+type+'" name="'+k+'" value="'+e(v)+'" '+(type==='number'?'step="any" ':'')+more+'></label>';
 const select=(k,l,opts)=>'<label>'+e(l)+'<select name="'+k+'">'+opts.map(([v,t])=>'<option value="'+e(v)+'">'+e(t)+'</option>').join('')+'</select></label>';
 const title=(a,b)=>'<div class="st-title"><h2>'+e(a)+'</h2><p>'+e(b)+'</p></div>';
 wrap.innerHTML='<header><b>Design studio</b>'+Object.entries(presets).map(([k,v])=>B(k,v)).join('')+B('help','Guide')+B('close','Close')+'</header><section></section><footer role="status"></footer>';
 document.body.append(wrap);wrap.showModal();
 const el=wrap.querySelector('section'),msg=wrap.querySelector('footer');
 const get=k=>el.querySelector('[name="'+k+'"]'),val=k=>get(k).value,num=k=>{const v=val(k);assert(v!==''&&Number.isFinite(+v),'Complete the numeric fields.');return +v};
 let tab='drawing65',picture=null,pts=[],views=[],cues=[],current=null,cancel=false,running=false,busy=false,handlers={},choice=0,shot=0,live=0;
 const notify=t=>msg.textContent=t;
 function stop(){cancel=true;clearInterval(live);live=0}
 function finish(){stop();wrap.close();wrap.remove()}
 wrap.oncancel=ev=>{ev.preventDefault();if(wrap.classList.contains('client')){stop();render('client65')}else finish()};
 wrap.onclick=async ev=>{
  const k=ev.target.closest('button')?.dataset.st65;if(!k)return;
  if(k==='stop'){stop();return}
  if(k==='close'){finish();return}
  if(running||busy)return;
  try{
   busy=true;notify('');
   if(k==='help'){finish();guide(tab);return}
   if(presets[k])return render(k);
   if(handlers[k])await handlers[k]();
  }catch(err){notify(err.message)}finally{busy=false}
 };
 async function image(page=1){
   let r=await request({op:'art',page});
   while(r.pending&&wrap.open){await new Promise(done=>setTimeout(done,330));r=await request({op:'drawing'})}
   assert(r.image,'Drawing picker closed.');
   const img=new Image();img.src='data:image/jpeg;base64,'+r.image;await img.decode();return img
 }
 function calibrationView(){
  el.innerHTML=title('Scale a floor drawing','Open a PDF page or image. Mark two known points, set their distance, then click along a wall. The drawing center is the placement origin.')+
    '<div class="st-cols"><aside>'+field('page','PDF page',1)+B('file','Open drawing',true)+field('dist','Known distance · cm',1000)+field('x','Center X · cm',0)+field('y','Center Y · cm',0)+field('yaw','Rotation · °',0)+
    field('h','Wall height · cm',360)+field('t','Wall depth · cm',10)+B('undo','Undo point')+B('clear','Clear points')+B('floor','Place overlay',true)+B('trace','Build traced wall')+'</aside><div><canvas width="960" height="550"></canvas><p class="st-read"></p></div></div>';
  const canvas=el.querySelector('canvas'),g=canvas.getContext('2d');
  function paint(){
   const read=el.querySelector('.st-read');
   g.fillStyle='#0b1420';g.fillRect(0,0,canvas.width,canvas.height);
   if(!picture){g.font='21px Segoe UI';g.fillStyle='#94acbf';g.fillText('Choose a plan to start tracing',340,280);read.textContent='PDF, PNG, JPEG, TIFF or BMP';return}
   g.drawImage(picture,0,0);const r=canvas.width/110;
   pts.forEach((p,i)=>{
    g.fillStyle=g.strokeStyle=i<2?'#eb6817':'#1879b3';g.lineWidth=r/2;
    if(i&&i!==2){g.beginPath();g.moveTo(pts[i-1].x,pts[i-1].y);g.lineTo(p.x,p.y);g.stroke()}
    g.beginPath();g.arc(p.x,p.y,r*.63,0,7);g.fill();
   });
   try{const c=measure();read.textContent=(c.width/100).toFixed(2)+' × '+(c.depth/100).toFixed(2)+' m  ·  '+c.points.length+' trace points. Orange sets the scale. Blue marks the wall.'}catch(err){read.textContent=err.message}
  }
  const measure=()=>calibration(pts,canvas.width,canvas.height,num('dist'),num('x'),num('y'),num('yaw'));
  handlers.file=async()=>{picture=await image(num('page'));pts=[];canvas.width=picture.width;canvas.height=picture.height;paint()};
  handlers.clear=()=>{pts=[];paint()};handlers.undo=()=>{pts.pop();paint()};
  handlers.floor=async()=>{const c=measure();notify((await request({...c,op:'place',kind:'underlay',label:'Calibrated drawing',z:1.5,height:1,image:picture.src.split(',')[1]})).message)};
  handlers.trace=async()=>{const c=measure();assert(c.points.length>=2,'Click at least two blue wall points.');notify((await request({...c,op:'place',kind:'trace',label:'Traced wall',height:num('h'),depth:num('t'),color:'#718fa8'})).message)};
  canvas.onclick=ev=>{if(!picture||pts.length>=502)return;const r=canvas.getBoundingClientRect();pts.push({x:ev.offsetX*canvas.width/r.width,y:ev.offsetY*canvas.height/r.height});paint()};
  get('dist').oninput=paint;paint();
 }
 function scenery(){
  el.innerHTML=title('Build a scenic piece','Enter dimensions and position in centimeters. The front faces +X. Use the room selection tools to move or duplicate each piece.')+
    '<div class="st-cols"><aside>'+select('kind','Assembly',[['flat','Modular flats'],['portal','Arch'],['mask','Masking'],['sign','Dimensional sign'],['brand','Branded backdrop']])+field('label','Object name','Main scenic','text','maxlength="85"')+field('width','Width',500)+field('height','Height',300)+field('depth','Depth',12)+field('beam','Arch beam',32)+field('parts','Flat sections',4)+field('color','Finish','#255986','color')+'</aside><div><canvas width="920" height="440"></canvas><div class="st-actions">'+['x','y','z','yaw'].map(k=>field(k,k==='yaw'?'Yaw · °':k.toUpperCase(),0)).join('')+'</div><div class="st-actions">'+B('art','Load artwork')+B('place','Place in room',true)+'</div></div></div>';
  let art;
  const canvas=el.querySelector('canvas'),g=canvas.getContext('2d');
  const draw=()=>{
   g.fillStyle='#0a1421';g.fillRect(0,0,920,440);
   const w=Math.max(1,num('width')),h=Math.max(1,num('height')),s=Math.min(800/w,350/h),W=w*s,H=h*s,X=460-W/2,Y=215-H/2;
   g.fillStyle=g.strokeStyle=val('kind')==='mask'?'#181818':val('color');
   if(val('kind')==='portal'){
    const r=Math.min(H*.98,W*.5),b=bounded(num('beam')*s,1,r*.8);
    g.lineWidth=b;g.beginPath();g.moveTo(X+b*.5,Y+H);g.lineTo(X+b*.5,Y+r);g.ellipse(460,Y+r,Math.max(1,(W-b)*.5),r-b*.5,0,Math.PI,2*Math.PI);g.lineTo(X+W-b*.5,Y+H);g.stroke()
   }else if(['brand','sign'].includes(val('kind'))){
    g.fillRect(X,Y,W,H);if(art)g.drawImage(art,X,Y,W,H);
    else {g.font='600 38px Segoe UI';g.textAlign='center';g.fillStyle='#ffffff';g.fillText(val('label'),460,225,W*.92)}
   }else{let n=bounded(num('parts'),1,100);for(let i=0;i<n;i++)g.fillRect(X+i*W/n,Y,W/n-1,H)}
  };
  el.querySelectorAll('input,select').forEach(x=>x.oninput=()=>{try{draw()}catch{}});draw();
  handlers.art=async()=>{art=await image();get('kind').value='brand';draw()};
  handlers.place=async()=>{
   let data={op:'place',label:val('label'),kind:val('kind'),color:val('color')};
   for(const k of ['width','height','depth','parts','beam','x','y','z','yaw'])data[k]=num(k);
   if(data.kind==='mask'){data.kind='flat';data.color='#181818'}
   if(['sign','brand'].includes(data.kind)){
    data.kind='sign';
    const a=document.createElement('canvas');a.width=1600;a.height=bounded(Math.round(1600*data.height/data.width),64,1800);
    const c=a.getContext('2d');c.fillStyle=data.color;c.fillRect(0,0,a.width,a.height);
    if(art)c.drawImage(art,0,0,a.width,a.height);else{c.textAlign='center';c.textBaseline='middle';c.fillStyle='white';c.font='bold '+a.height*.44+'px Segoe UI';c.fillText(data.label,a.width*.5,a.height*.5,a.width*.9)}
    data.image=a.toDataURL('image/jpeg',.95).split(',')[1]
   }
   notify((await request(data)).message)
  }
 }
 function audience(){
  el.innerHTML=title('Audience reactions','Enable audience figures in the room first. Preview a pose or add reactions to the project timeline. Movement is a visual rehearsal, not a crowd flow study.')+
  '<div class="st-actions">'+select('pose','Reaction',['Sit','Stand','Applaud','Enter','Exit','Reset'].map(k=>[k,k]))+B('pose','Preview',true)+B('rest','Reset audience')+'</div><div class="st-actions">'+
  select('cue','Use cue',[['','Custom time'],...cues.map((v,i)=>[i,v.name+' · '+v.at+'s'])])+field('at','Seconds',0)+B('add','Add reaction')+'</div><div class="st-list"></div>';
  const show=()=>{el.querySelector('.st-list').innerHTML=state.audienceCues.map((c,i)=>'<div><strong>'+e(c.pose)+'</strong><span>'+e(c.name)+'</span><b>'+e(c.at)+' s</b>'+B('del'+i,'Remove')+'</div>').join('')||'<p>No reactions yet. Try standing at 5 seconds and applauding at 8.</p>';
    state.audienceCues.forEach((_,i)=>handlers['del'+i]=()=>{state.audienceCues.splice(i,1);save();show()})};
  get('cue').onchange=()=>{get('at').value=cues[val('cue')]?.at||0};
  handlers.pose=async()=>notify((await request({op:'pose',pose:val('pose')})).message);
  handlers.rest=async()=>notify((await request({op:'pose',pose:'Reset'})).message);
  handlers.add=()=>{const at=num('at');assert(at>=0&&at<=86400&&state.audienceCues.length<300,'Enter 0–86400 seconds, up to 300 reactions.');state.audienceCues.push({at,name:cues[val('cue')]?.name||'Manual',pose:val('pose')});state.audienceCues.sort((a,b)=>a.at-b.at);save();show()};show()
 }
 const src=frame=>'data:image/jpeg;base64,'+frame;
 const grab=async (pose,look,pixels,ev,quality)=>(await request({...pose,op:'frame',lights:look?.lights,pixels,ev,quality})).image;
 const viewOptions=()=>views.map((x,i)=>[i,x.name]);
 function queue(){
  el.innerHTML=title('Render queue','Add a still or a smooth camera move. Save light levels for alternate looks. Rendering uses the open 3D room and exports silent clips to Exports.')+
   '<div class="st-cols"><aside>'+select('cam','Start view',viewOptions())+select('end','Move to',[['','Still image'],...viewOptions()])+
   field('name','Output label','Opening','text','maxlength="48"')+select('look','Light levels',[['','Current room'],...state.looks.map((l,i)=>[i,l.name])])+B('look','Save look from room')+
   select('pixels','Resolution',[640,960,1280,1920,3840].map(w=>[w,w+' × '+w*9/16]))+
   field('ev','Exposure adjustment',0)+field('quality','JPEG quality · 50–100',90)+field('sec','Clip seconds',3)+select('fps','Frames per second',[12,24,30].map(x=>[x,x]))+
   B('add','Add to queue',true)+'</aside><div><img class="st-shot" hidden alt="Rendered frame"><div class="st-list"></div><div class="st-actions">'+B('preview','Preview view')+B('run','Render all',true)+B('stop','Stop')+B('empty','Clear queue')+'</div><p>Up to 600 frames and 60 MiB per AVI. Stop takes effect after the current frame. Higher resolutions take longer.</p></div></div>';
  const img=el.querySelector('img'),show=()=>{
   el.querySelector('.st-list').innerHTML=state.queue.map((q,i)=>'<div><strong>'+e(q.name)+'</strong><span>'+e(q.from.name)+(q.to?' → '+e(q.to.name):'')+'<br>'+e(state.looks[q.look]?.name||'Current room')+'</span><b>'+q.pixels+' px · '+(q.to?q.frames+' frames':'JPEG')+'</b>'+B('del'+i,'Remove')+'</div>').join('')||'<p>Add a camera view for each deliverable.</p>';
   state.queue.forEach((_,i)=>handlers['del'+i]=()=>{state.queue.splice(i,1);save();show()})
  };
  const job=()=>{
   const from=views[val('cam')],to=views[val('end')],fps=num('fps'),quality=num('quality'),ev=num('ev'),frames=to?Math.round(num('sec')*fps):1;
   assert(from,'Refresh the room to load a camera.');assert((!to||frames>=2)&&frames<=600&&quality>=50&&quality<=100&&Math.abs(ev)<=12,'Check the clip length, quality and exposure.');
   return {from,to,look:val('look'),name:val('name')||from.name,pixels:num('pixels'),frames,quality,ev,fps}
  };
  handlers.look=async()=>{
   assert(state.looks.length<24,'Up to 24 looks per room.');
   const r=await request({op:'look'});assert(Object.keys(r.lights).length,'No scene lights found.');
   const label=val('name')||'Look '+(state.looks.length+1);state.looks.push({name:label,lights:r.lights});save();get('look').add(new Option(label,state.looks.length-1));get('look').value=state.looks.length-1;notify('Saved light levels and colors. Fixture movements are not recorded.')
  };
  handlers.add=()=>{assert(state.queue.length<100,'Up to 100 jobs.');state.queue.push(job());save();show()};
  handlers.empty=()=>{state.queue=[];save();show()};
  handlers.preview=async()=>{const j=job();img.src=src(await grab(j.from,state.looks[j.look],960,j.ev,j.quality));img.hidden=false};
  handlers.run=async()=>{
   assert(state.queue.length,'Add a view to the queue.');cancel=false;running=true;
   let completed=[];
   try{
    for(const j of state.queue){
     let frames=[],size=0,last;
     for(let n=0;n<j.frames;n++){
      notify(j.name+' · Frame '+(n+1)+' of '+j.frames);
      last=await grab(j.to?tween(j.from,j.to,n/(j.frames-1)):j.from,state.looks[j.look],j.pixels,j.ev,j.quality);
      if(cancel)return notify('Stopped. Previously completed files remain in Exports.');
      img.hidden=false;img.src=src(last);
      if(j.to){const f=binary(last);frames.push(f);size+=f.length;assert(size<60*1024*1024,'Clip too large. Lower the resolution or duration.')}
     }
     const bytes=j.to?b64(movie(frames,j.pixels,j.pixels*9/16,j.fps)):last;
     completed.push((await request({op:'export',name:j.name,format:j.to?'avi':'jpg',bytes})).file)
    }
    notify('Saved in Exports · '+completed.join(', '))
   }finally{running=false}
  };
  show()
 }
 function client(){
  const options=state.options||[];
  el.innerHTML=title('Client presentation','Capture design options from the same viewpoint. Present only a branded view, saved options and the virtual cameras. Return with Esc.')+
   '<div class="st-actions">'+field('brand','Presentation name',state.brand,'text','maxlength="64"')+field('color','Accent',state.accent,'color')+select('camera','Starting view',viewOptions())+field('option','Option label','Option '+(options.length+1),'text','maxlength="50"')+'</div>'+
   '<div class="st-actions">'+B('store','Capture option')+B('show','Start presentation',true)+'</div><div class="st-gallery">'+options.map((x,i)=>'<figure><img alt="" src="'+src(x.image)+'"><figcaption>'+e(x.name)+' '+B('del'+i,'Remove')+'</figcaption></figure>').join('')+'</div>';
  function brand(){state.brand=val('brand');state.accent=val('color');if(!ctx.locked)save()}
  options.forEach((x,i)=>handlers['del'+i]=()=>{options.splice(i,1);save();client()});
  handlers.store=async()=>{
   assert(options.length<12,'Keep up to twelve options.');const name=val('option');const image=await grab(views[num('camera')],null,1280,0,84);
   options.push({image,name});state.options=options;brand();client()
  };
  handlers.show=async()=>{
   brand();current={...views[num('camera')]};
   wrap.classList.add('client');wrap.style.setProperty('--client',/^#[a-f0-9]{6}$/i.test(state.accent)?state.accent:'#56aedc');
   el.innerHTML='<div class="st-brand">'+e(state.brand)+'</div><img class="st-big" alt="Presentation"><div class="st-actions">'+
     views.map((v,i)=>B('cam'+i,v.name)).join('')+options.map((x,i)=>B('opt'+i,x.name)).join('')+B('left','Pan left')+B('right','Pan right')+B('forward','Forward')+B('back','Back')+B('play','Play views')+B('end','End presentation')+'</div>';
   const update=async()=>{el.querySelector('img').src=src(await grab(current,null,1280,0,87))};
   for(const [i,v] of views.entries())handlers['cam'+i]=async()=>{stop();current={...v};await update()};
   options.forEach((x,i)=>handlers['opt'+i]=()=>{stop();el.querySelector('img').src=src(x.image)});
   for(const [k,n] of [['left',-12],['right',12],['forward',125],['back',-125]])handlers[k]=async()=>{
    stop();if(Math.abs(n)<20)current.yaw+=n;else{current.x+=Math.cos(current.yaw*Math.PI/180)*n;current.y+=Math.sin(current.yaw*Math.PI/180)*n}await update()
   };
   handlers.end=()=>{stop();render('client65')};
   handlers.play=()=>{
    if(live){stop();return}
    shot=0;live=setInterval(async()=>{
     if(busy||!wrap.open)return;
     busy=true;
     try{
      const j=state.queue[shot++%Math.max(1,state.queue.length)];
      if(j)el.querySelector('img').src=src(await grab(j.from,state.looks[j.look],1280,j.ev,85));
      else {current={...views[shot%views.length]};await update()}
     }catch{stop()}finally{busy=false}
    },3000)
   };
   await update()
  }
 }
 function render(k){
  wrap.classList.remove('client');tab=k;handlers={};notify('');
  wrap.querySelectorAll('header button').forEach(b=>b.setAttribute('aria-pressed',String(b.dataset.st65===k)));
  ({drawing65:calibrationView,scenic65:scenery,audience65:audience,render65:queue,client65:client})[k]()
 }
 render(tab);
 request({op:'views'}).then(r=>{views=r.views;cues=r.cues;if(tab!=='drawing65'&&tab!=='scenic65')render(tab)}).catch(err=>notify(err.message));
}
const api={open,movie,calibration,tween};root.TSAVStudio65=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
