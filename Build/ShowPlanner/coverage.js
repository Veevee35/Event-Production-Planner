/* Event Production Planner cabinet aiming. World space metres. Each ray starts at a grille.
 * The angular test deliberately makes no assumptions about acoustic output. */
(function(global){
'use strict';
const RAD=Math.PI/180;
const clamp=(v,a,b)=>Math.min(b,Math.max(v,a)), num=(v,d,a,b)=>Number.isFinite(v)?clamp(v,a,b):d;
const round=(v,n=2)=>Number(v.toFixed(n));
const wrap=a=>((a+180)%360+360)%360-180;
const units=typeof module==='object'?require('./units.js'):global.TSAVUnits;
function facing(yaw){return {x:-Math.cos(yaw*RAD),y:-Math.sin(yaw*RAD)}}
function bearing(a,b){return wrap(Math.atan2(a.y-b.y,a.x-b.x)/RAD)}
// Meyer published horizontal patterns and a subset of standard linked-box
// positions. No vertical line-array coverage is inferred from splay.
// Manufacturer references and the limits of these presets are in Start-Here.
const panther=[.5,1,1.5,2,3,4,5,7,9],leopard=[.5,1,2,3,4,5,6,7,8,9,10];
const patterns={
 'meyer-pantherl':[80,null,panther],'meyer-pantherm':[95,null,panther],'meyer-pantherw':[110,null,panther],
 'meyer-leopard':[110,null,leopard],'meyer-leopardm80':[80,null,leopard],
 'meyer-lina':[100,null,[0,...leopard,11]],
 'meyer-ultrax40':[110,50],'meyer-ultrax42':[70,50],
 'meyer-ultrax20':[110,50],'meyer-ultrax22':[80,50],'meyer-ultrax23':[110,110]
};
function pattern(d){
 const p=patterns[String(d.key||'').replace(/^pa:/,'')]||[];
 return d.sideways && p[1] ? [p[1],p[0]] : p;
}
function jointSet(d){return d.flown&&d.qty>1?pattern(d)[2]:undefined}
function snapSplays(d,a){
 const choices=jointSet(d);
 if(!choices)return a;
 let used=a.tilt;
 const jointAnglesDeg=a.jointAnglesDeg.map((angle,i)=>{
  const spare=(a.jointAnglesDeg.length-i-1)*choices[0];
  const options=choices.filter(n=>n+used+spare<=85.0001);
  if(!options.length)throw Error('Decrease the top tilt to fit these cabinet angles.');
  const next=options.reduce((v,n)=>Math.abs(n-angle)<Math.abs(v-angle)?n:v);
  used+=next;return next;
 });
 return {...a,jointAnglesDeg};
}
function settings(d,c){
 const beam=c.beams?.[d.id];
 return {h:num(beam?.h,pattern(d)[0]??90,1,179),v:num(beam?.v,pattern(d)[1]??(d.audioKind==='Array'?10:40),1,179),active:beam?.active??(d.audioKind!=='Sub'&&d.audioKind!=='Monitor')};
}
function change(d){
 return {id:d.id,coverageKey:d.coverageKey,x:d.x,y:d.y,z:d.z,yaw:d.yaw,tilt:d.tilt,jointAnglesDeg:[...d.jointAnglesDeg]};
}
function validate(d,a){
 if(d.coverageEditable===false||d.locked)return 'Unlock this stack in Event Production Planner. Applying angles requires an upright actor at its original scale.';
 if(a.coverageKey!==d.coverageKey)return 'The array changed in the room. Reset this preview to see the current layout.';
 if(![a.x,a.y,a.z,a.tilt,a.yaw].every(Number.isFinite)||a.z<0||a.z>1000||Math.abs(a.x)>10000||Math.abs(a.y)>10000||Math.abs(a.yaw)>3600)return 'Check the position and height.';
 if(a.tilt< -45||a.tilt>75)return 'Top tilt must be between -45 and 75 degrees.';
 if(d.sideways && a.tilt!==0)return 'Rotated front fills rest level on the deck. Use yaw to turn the cabinet.';
 if(a.jointAnglesDeg.length!==d.qty-1||a.jointAnglesDeg.some(t=>!Number.isFinite(t)||t<0||t>15))return 'Each joint takes 0 to 15 degrees.';
 if(a.jointAnglesDeg.reduce((s,v)=>s+v,a.tilt)>85.0001)return 'Reduce tilt or splay to stay within the 85 degree preview limit.';
 return '';
}
// Match TSAVAudio::FLayout for upright, unscaled objects. Preserve physical
// hinges and the top pick (or ground contact) when individual joints change.
function layout(d,a){
 const h=d.cabinetHeight/2,w=d.cabinetDepth/2,arr=d.audioKind==='Array';
 const max=Math.max(0,...a.jointAnglesDeg);
 const taper=arr?Math.min(h*.66,Math.max(.07*h,2*w*Math.tan(.5*max*RAD))):0;
 let top=-Infinity,bottom=Infinity,near=Infinity,far=-Infinity,t=a.tilt,x=0,z=0,prev;
 const poses=[];
 for(let i=0;i<d.qty;i++){
  const rel=i?a.jointAnglesDeg[i-1]:0;
  t+=rel;
  const co=Math.cos(t*RAD),si=Math.sin(t*RAD);
  if(i){
   const slope=Math.tan(.5*rel*RAD),hinge=arr?(slope>.0001?Math.max(-w,w-taper/slope):-w):w;
   const joint=prev(hinge,-h);
   x=joint.x-co*hinge+si*h;z=joint.z-si*hinge-co*h;
  }
  const local=(u,v)=>({x:x+co*u-si*v,z:z+si*u+co*v});
  for(const side of [-1,1])for(const end of [-1,1]){
   const pt=local(side*w,end*(h-(side>0?taper:0)));
   near=Math.min(near,pt.x);far=Math.max(far,pt.x);
   bottom=Math.min(bottom,pt.z);top=Math.max(top,pt.z);
  }
  poses.push({...local(-w,0),tilt:t});prev=local;
 }
 const f=facing(a.yaw),anchor=d.flown?0:(near+far)/2;
 return poses.map(p=>({x:a.x-f.x*(p.x-anchor),y:a.y-f.y*(p.x-anchor),z:a.z+p.z-(d.flown?top+.1:bottom),yaw:a.yaw,tilt:p.tilt}));
}
function source(d,c){
 const s=settings(d,c);
 return {...s,id:d.id,boxes:d.cabinets.map(b=>({...b,dir:facing(b.yaw)}))};
}
function hit(box,point,beam){
 const x=point.x-box.x,y=point.y-box.y,flat=Math.hypot(x,y),forward=x*box.dir.x+y*box.dir.y;
 if(forward<=0||Math.abs(x*box.dir.y-y*box.dir.x)>forward*beam.tan)return false;
 return Math.abs(Math.atan2(box.z-point.z,flat)/RAD-box.tilt)<=beam.v/2;
}
function prepare(d,c){
 const b=source(d,c);b.tan=Math.tan(b.h*RAD/2);return b;
}
function inspect(beams,p){
 let count=0,first='',nearest=Infinity,box=0;
 for(const b of beams){
  if(!b.active)continue;
  let heard=false;
  for(let i=0;i<b.boxes.length;i++){
   const k=b.boxes[i];
   if(!hit(k,p,b))continue;
   heard=true;
   const range=Math.hypot(p.x-k.x,p.y-k.y,p.z-k.z);
   if(range<nearest){nearest=range;first=b.id;box=i+1}
  }
  if(heard)count++;
 }
 return {count,first,nearest,box};
}
function landing(b,ear){
 const down=Math.tan(b.tilt*RAD);
 if(Math.abs(down)<1e-7)return null;
 const range=(b.z-ear)/down;
 if(range<=0)return null;
 const f=facing(b.yaw);return {x:b.x+f.x*range,y:b.y+f.y*range,z:ear,range};
}
function roomFor(scene){
 const r=scene.room||{},width=num(r.width,20,1,20000),depth=num(r.depth,30,1,20000);
 const x=num(r.cx,0,-1e6,1e6),y=num(r.cy,0,-1e6,1e6);
 return {width,depth,lo:x-depth/2,hi:x+depth/2,left:y-width/2,right:y+width/2,x,y};
}
function zone(scene,c){
 const r=roomFor(scene);
 const d=scene.devices.find(o=>o.key==='stage:assembly');
 let front=clamp(d?d.x-d.depth/2-1:r.hi-r.depth*.24,r.lo+r.depth*.2,r.hi);
 if(!Number.isFinite(front))front=r.hi-r.depth*.24;
 const v=c.zone;
 if(v && [v.lo,v.hi,v.left,v.right].every(Number.isFinite)&&v.lo>=r.lo&&v.hi<=r.hi&&v.left>=r.left&&v.right<=r.right&&v.hi-v.lo>.1&&v.right-v.left>.1)return v;
 return {lo:r.lo+r.depth*.04,hi:front,left:r.left+r.width*.08,right:r.right-r.width*.08};
}
function grid(beams,a,ear){
 const ratio=(a.right-a.left)/(a.hi-a.lo),nx=clamp(Math.round(85/Math.sqrt(ratio)),15,150),ny=clamp(Math.round(85*Math.sqrt(ratio)),15,150);
 const dx=(a.hi-a.lo)/nx,dy=(a.right-a.left)/ny,cells=[],totals=[0,0,0];
 for(let i=0;i<nx;i++)for(let j=0;j<ny;j++){
  const x=a.lo+(i+.5)*dx,y=a.left+(j+.5)*dy;
  const n=Math.min(2,inspect(beams,{x,y,z:ear}).count);
  totals[n]++;cells.push({x,y,n});
 }
 return {cells,totals,dx,dy};
}
// Spread individual axes from a far listener to the nearest position on
// the same bearing. Iterate to account for changing hinge positions.
function aim(d,a,probe,ear,near){
 const b={...a,yaw:bearing(a,probe),jointAnglesDeg:[...a.jointAnglesDeg]};
 const far=Math.hypot(a.x-probe.x,a.y-probe.y),f=facing(b.yaw);
 if(far<.2||d.qty>1&&far<=near)throw Error('Choose a far target beyond the first row.');
 if(d.sideways)return {...b,tilt:0};
 for(let k=0;k<5;k++){
  const poses=layout(d,b);
  let last=0;
  for(let i=0;i<poses.length;i++){
   const p=poses[i],range=far-(far-near)*i/Math.max(1,d.qty-1);
   const dist=(a.x-p.x)*f.x+(a.y-p.y)*f.y+range;
   if(dist<=0)throw Error('The target is behind a grille. Increase the near distance.');
   let t=Math.atan2(p.z-ear,dist)/RAD;
   if(i===0)last=b.tilt=round(clamp(t,-45,75));
   else {b.jointAnglesDeg[i-1]=round(clamp(t-last,0,Math.min(15,85-last)));last+=b.jointAnglesDeg[i-1]}
  }
 }
 return b;
}
const colors=['#553445','#158b81','#446ab4'];
function plan(canvas,r,a,g,beams,selected,probe,ear,corner,stages){
 const ctx=canvas.getContext('2d');
 const w=canvas.width=1200,h=canvas.height=730;
 const scale=Math.min((w-84)/r.width,(h-76)/r.depth);
 const px=y=>w/2+(y-r.y)*scale,py=x=>h/2-(x-r.x)*scale;
 const screen=p=>[px(p.y),py(p.x)];
 const line=(start,end,color,width=2)=>{
  ctx.strokeStyle=color;ctx.lineWidth=width;ctx.beginPath();ctx.moveTo(...screen(start));ctx.lineTo(...screen(end));ctx.stroke();
 };
 const dot=(p,r,fill,stroke='#122032')=>{
  ctx.fillStyle=fill;ctx.strokeStyle=stroke;ctx.lineWidth=3;
  ctx.beginPath();ctx.arc(...screen(p),r,0,Math.PI*2);ctx.fill();ctx.stroke();
 };
 ctx.fillStyle='#0c1725';ctx.fillRect(0,0,w,h);
 ctx.textAlign='center';ctx.font='bold 19px Segoe UI, sans-serif';
 ctx.fillStyle='#acbdd3';ctx.fillText('STAGE SIDE',w/2,py(r.hi)-12);
 ctx.fillText('AUDIENCE REAR',w/2,py(r.lo)+25);
 ctx.strokeStyle='#6487a7';ctx.lineWidth=3;
 ctx.strokeRect(px(r.left),py(r.hi),r.width*scale,r.depth*scale);
 ctx.save();ctx.beginPath();ctx.rect(px(r.left),py(r.hi),r.width*scale,r.depth*scale);ctx.clip();
 for(const c of g.cells){
  ctx.fillStyle=colors[c.n];
  ctx.fillRect(px(c.y-g.dy/2),py(c.x+g.dx/2),g.dy*scale+.7,g.dx*scale+.7);
 }
 ctx.strokeStyle='#c2d2df99';ctx.lineWidth=2;
 ctx.strokeRect(px(a.left),py(a.hi),(a.right-a.left)*scale,(a.hi-a.lo)*scale);
 for(let t=.1;t<1;t+=.1){
  line({x:r.lo,y:r.left+r.width*t},{x:r.hi,y:r.left+r.width*t},'#e7ffff20',1);
  line({x:r.lo+r.depth*t,y:r.left},{x:r.lo+r.depth*t,y:r.right},'#e7ffff20',1);
 }
 for(const stage of stages){
  if(!stage.width||!stage.depth)continue;
  ctx.save();ctx.translate(...screen(stage));ctx.rotate((stage.yaw||0)*RAD);
  const width=stage.width*scale,depth=stage.depth*scale;
  ctx.fillStyle='#304355a6';ctx.fillRect(-width/2,-depth/2,width,depth);
  ctx.lineWidth=2;ctx.strokeStyle='#9bb4c8';ctx.strokeRect(-width/2,-depth/2,width,depth);
  if(width>88&&depth>24){ctx.font='bold 17px Segoe UI, sans-serif';ctx.fillStyle='#cad9e9';ctx.fillText('STAGE',0,6)}
  ctx.restore();
 }
 for(const b of beams){
  if(!b.active&&b.id!==selected)continue;
  const from=b.boxes[0],focus=b.id===selected;
  for(const offset of focus?[-b.h/2,b.h/2,0]:[0]){
   const f=facing(from.yaw+offset),d=Math.hypot(r.width,r.depth)*1.8;
   const to={x:from.x+f.x*d,y:from.y+f.y*d};
   ctx.setLineDash(offset?[10,8]:[]);
   line(from,to,focus?(offset?'#fae8b8bb':'#fbd084'):'#e6ddff5e',focus?3:2);
   ctx.setLineDash([]);
  }
  if(focus)for(const k of b.boxes){
   const p=landing(k,ear);
   if(p)dot(p,6,'#ffcf79');
  }
  dot(from,focus?12:9,focus?'#ffe0a0':'#d7dfff');
 }
 if(corner)dot(corner,8,'#fff');
 dot(probe,12,'#111829','#fff');dot(probe,4,'#fff','#fff');
 ctx.restore();
 return (clientX,clientY)=>{
  const box=canvas.getBoundingClientRect();
  const x=r.x-((clientY-box.top)*h/box.height-h/2)/scale;
  const y=r.y+((clientX-box.left)*w/box.width-w/2)/scale;
  return x<r.lo||x>r.hi||y<r.left||y>r.right?null:{x,y};
 };
}
function section(canvas,boxes,ear,far,near,v,u){
 const ctx=canvas.getContext('2d'),w=canvas.width=1200,h=canvas.height=307;
 const max=Math.max(ear+.5,...boxes.map(k=>k.z))+.5;
 const from=boxes[0],f=from.dir;
 const scale=Math.min((w-110)/far,(h-67)/max);
 const x=d=>75+d*scale,y=z=>h-43-z*scale;
 const segment=(d,z,d2,z2,color,width=2)=>{
  ctx.strokeStyle=color;ctx.lineWidth=width;
  ctx.beginPath();ctx.moveTo(x(d),y(z));ctx.lineTo(x(d2),y(z2));ctx.stroke();
 };
 ctx.fillStyle='#0c1725';ctx.fillRect(0,0,w,h);
 ctx.font='20px Segoe UI, sans-serif';ctx.fillStyle='#c3d5e4';
 ctx.fillText('0',x(0)-6,h-11);
 const step=far*scale>660?4:far*scale>340?2:1;
 for(let i=1;i<=step;i++){
  const d=far*i/step;
  segment(d,0,d,max,'#233850',2);
  ctx.textAlign=i===step?'right':'center';ctx.fillText(u.fmt(d,'length',1),x(d),h-11);
 }
 segment(0,0,far,0,'#728ea5');
 ctx.fillStyle='#55e3ce21';ctx.fillRect(x(Math.min(near,far)),y(ear),Math.max(0,far-near)*scale,ear*scale);
 ctx.save();ctx.beginPath();ctx.rect(0,0,w,y(0));ctx.clip();
 for(const b of boxes){
  const pos=(b.x-from.x)*f.x+(b.y-from.y)*f.y;
  const end=t=>({d:pos+Math.cos(t*RAD)*(far+max)*1.5,z:b.z-Math.sin(t*RAD)*(far+max)*1.5});
  const upper=end(b.tilt-v/2),lower=end(b.tilt+v/2),axis=end(b.tilt);
  ctx.fillStyle='#6baaff16';ctx.beginPath();ctx.moveTo(x(pos),y(b.z));ctx.lineTo(x(upper.d),y(upper.z));ctx.lineTo(x(lower.d),y(lower.z));ctx.fill();
  segment(pos,b.z,axis.d,axis.z,'#ffce81',2.2);
  ctx.fillStyle='#ffce81';ctx.fillRect(x(pos)-7,y(b.z)-4,14,8);
 }
 ctx.restore();segment(0,ear,far,ear,'#63e8d7',3);
}
function render(el,ctx){
 const u=units.forScene(ctx),e=ctx.esc,fmt=m=>u.fmt(m,'length',2),lu=u.suffix('length');
 const r=roomFor(ctx.scene);
 const available=ctx.scene.devices.filter(d=>d.category==='Audio'&&d.speaker&&d.cabinets?.length===d.qty&&d.qty>0);
 const act=()=>available.find(d=>d.id===ctx.coverageFocus)||available.find(d=>d.flown&&d.audioKind==='Array')||available.find(d=>d.audioKind==='Array')||available[0];
 el.className='cv';
 if(!available.length){
  el.innerHTML='<h1>PA coverage</h1><div class="card space"><h2>Add loudspeakers to see the coverage map</h2><p>In Event Production Planner, open Quick tools &gt; Audio and place a main array or fill. Then click Refresh room.</p><button>View PA loads</button></div>';
  el.querySelector('button').onclick=()=>ctx.go('pa');return;
 }
 if(ctx.scene.coverageSelection&&ctx.lastCoverageSelection!==ctx.scene.coverageSelection){
  ctx.coverageFocus=ctx.scene.coverageSelection;
 }
 ctx.lastCoverageSelection=ctx.scene.coverageSelection;
 const d=act();
 ctx.coverageFocus=d.id;
 let c=ctx.state.coverage&&typeof ctx.state.coverage==='object'&&!Array.isArray(ctx.state.coverage)?ctx.state.coverage:{};
 let ear=num(c.ear,1.2,.1,100),near=num(c.near,Math.min(3,r.depth*.2),.1,20000);
 let area=zone(ctx.scene,c),probe={x:num(c.probe?.x,area.lo+.025*(area.hi-area.lo),r.lo,r.hi),y:num(c.probe?.y,clamp(d.y,area.left,area.right),r.left,r.right)};
 let beam=settings(d,c);
 const choices=jointSet(d),preset=pattern(d);
 if(ctx.coverageDraft?.id!==d.id)delete ctx.coverageDraft;
 let a=ctx.coverageDraft||change(d);
 const editable=!d.locked&&d.coverageEditable!==false;
 let solo=!!ctx.coverageSolo,mode='probe',corner=null,clickAt,boxes,beams,g,invalid='',busy=false;
 const $=s=>el.querySelector(s),btn=(cmd,title,css='')=>'<button type="button" class="'+css+'" data-act="'+cmd+'">'+title+'</button>';
 const field=(key,label,v,unit=false,extra='')=>'<label class="field">'+label+(unit?' ('+lu+')':'')+
  '<input type="number" step="any" required data-f="'+key+'" '+(unit?'data-length ':'')+extra+' value="'+e(unit?u.to(v,'length',4):round(v,4))+'"></label>';
 const sel=available.map(v=>'<option value="'+e(v.id)+'" '+(v.id===d.id?'selected':'')+'>'+e(v.name)+'</option>').join('');
 const disabled=editable?'':' disabled';
 el.innerHTML='<div class="spread"><div><h1>PA coverage</h1><p class="muted">Check grille aim against a flat listener plane. Colors show angular reach only. SPL, phase, reflections and obstacles are excluded.</p></div>'+
  '<div class="row">'+btn('sound','Sound study')+btn('csv','Aim CSV')+btn('load','PA loads')+'</div></div>'+
  '<div class="cv-body"><div class="cv-left"><div class="card"><div class="spread"><h2>Listener map</h2>'+
  '<div class="row">'+btn('probe','Probe','small')+btn('zone','Draw audience','small')+btn('move','Move stack','small')+btn('resetZone','Reset area','small')+'</div></div>'+
  '<p class="muted" data-help></p><canvas class="cv-map" width="1200" height="730" aria-label="Top view of listener plane, cabinet axes and audience coverage"></canvas>'+
  '<div class="cv-legend"></div><div class="cv-result" aria-live="polite"></div></div>'+
  '<div class="card space"><div class="spread"><h2>Side view along selected axis</h2><small>Gold axes &nbsp; / &nbsp; Teal ear height</small></div>'+
  '<canvas class="cv-section" width="1200" height="307" aria-label="Grille axes and ear height"></canvas><small data-section></small></div></div>'+
  '<aside><div class="card"><div class="spread"><h2>Check a stack</h2><small data-status></small></div>'+
  '<select data-stack aria-label="Speaker group">'+sel+'</select><p class="muted">'+e(d.brand)+' '+e(d.model)+' &middot; '+d.qty+' cabinets &middot; '+(d.flown?'Flown':'Ground')+'</p>'+
  '<div class="row"><label><input type="checkbox" data-active '+(beam.active?'checked':'')+'> Include in map</label><label><input type="checkbox" data-solo> Solo stack</label></div>'+
  '<div class="cv-grid">'+field('h','Horizontal (&deg;)',beam.h,false,'min="1" max="179"')+field('v','Vertical (&deg;)',beam.v,false,'min="1" max="179"')+'</div>'+
  '<small>'+(preset.length?'Nominal pattern '+preset[0]+'&deg; H'+(preset[1]?' &times; '+preset[1]+'&deg; V. Check horn orientation.':'. Vertical angle is a preview assumption, adjustable per hang.'):'Assumed angles. Enter the dispersion to check.')+' Subs and monitors start excluded.</small>'+
  (preset.length?btn('nominal','Reset pattern','small'):'')+
  '<hr><div class="spread"><h3>Listener height</h3><div class="row">'+btn('sit','Seated','small')+btn('stand','Standing','small')+'</div></div>'+
  '<div class="cv-grid">'+field('ear','Ear height',ear,true)+field('near','Near row range',near,true)+field('px','Target X',probe.x,true)+field('py','Target Y',probe.y,true)+'</div>'+
  '<p class="muted">Click the last row on the map. Aim spreads the axes from this target toward the near row. Check each hit below.</p>'+
  '<div class="row">'+btn('aim','Aim at target','primary')+btn('align','Turn only')+'</div></div>'+
  '<div class="card space"><div class="spread"><h2>Placement and angles</h2>'+btn('reset','Reset','small')+'</div>'+
  '<div class="cv-grid">'+field('x','X',a.x,true,disabled)+field('y','Y',a.y,true,disabled)+field('z',d.flown?'Pick height':'Base height',a.z,true,disabled)+field('yaw','Yaw (&deg;)',a.yaw,false,disabled)+
  field('tilt','Top down (&deg;)',a.tilt,false,(d.sideways?' disabled':disabled)+' min="-45" max="75"')+'</div>'+
  (d.sideways?'<small>This cabinet rests on its side. Aim rotates it about Z only.</small>':'')+
  (d.pickPoint?'<small>Bracket pick '+e(d.pickPoint)+'. Editing tilt or splay switches the hang to direct tilt.</small>':'')+
  '<div class="scroll"><table><thead><tr><th>Box</th><th>Splay (&deg;)</th><th>Down</th><th>Axis to ear</th></tr></thead><tbody>'+
  d.cabinets.map((v,i)=>'<tr><td>'+(i+1)+'</td><td>'+(i?'<input aria-label="Splay to box '+(i+1)+'" type="number" required data-f="j'+(i-1)+'" value="'+e(round(a.jointAnglesDeg[i-1],4))+'" min="0" max="15" step="any"'+disabled+'>':'Top')+'</td><td data-angle></td><td data-range></td></tr>').join('')+
  '</tbody></table></div>'+
  (choices?'<p class="muted">Standard splay preset (&deg;) &nbsp; '+choices.join(', ')+'</p>'+btn('snap','Snap to nearest preset','small')+'<p data-splay class="warn"></p>':'')+
  '<small>Axis range is horizontal distance from the grille. Verify angle limits and acoustic performance in the manufacturer&rsquo;s tools.</small></div>'+
  '<div class="cv-commit"><p data-error role="alert" class="warn"></p><div class="spread"><strong data-change></strong>'+btn('apply','Apply to room','primary')+'</div></div></aside></div>';
 const b=k=>$('[data-act="'+k+'"]'),inp=k=>$('[data-f="'+k+'"]');
 function store(){
  c={...c,ear,near,probe,beams:{...c.beams,[d.id]:beam}};
  ctx.state.coverage=c;ctx.save();
 }
 function setMode(next){
  mode=next;corner=null;
  for(const k of ['probe','zone','move'])b(k).classList.toggle('cv-selected',mode===k);
  $('[data-help]').textContent=({probe:'Click a listener to inspect reach or set the far target.',zone:'Click two opposite corners of the audience area.',move:'Click the new position. Review and apply the preview.'})[mode]+(r.estimated||ctx.scene.room?.estimated?' Room bounds are estimated.':'');
 }
 function updatePreview(){
  const dirty=!!ctx.coverageDraft;
  invalid=validate(d,a);
  const error=invalid||(!el.querySelector('input:invalid')?'':'Correct the highlighted field first.');
  $('[data-error]').textContent=error;
  b('apply').disabled=!dirty||!!error||busy;
  for(const k of ['move','aim','align'])b(k).disabled=!!error||busy;
  if(choices){
   const off=a.jointAnglesDeg.map((v,i)=>choices.includes(v)?null:(i+1)+' to '+(i+2)).filter(Boolean);
   $('[data-splay]').textContent=off.length?'Check joints outside this preset. Boxes '+off.join(', ')+'.':'';
   b('snap').disabled=!!error||busy||!off.length;
  }
  b('csv').disabled=!!error&&dirty;
  b('reset').disabled=busy;
  $('[data-status]').textContent=dirty?'PREVIEW':'IN ROOM';
  $('[data-change]').textContent=dirty?'Preview only':editable?'Room position':'View only';
  boxes=dirty&&!invalid?layout(d,a):d.cabinets;
  beams=available.map(v=>prepare(v===d?{...v,cabinets:boxes}:v,{...c,beams:{...c.beams,[d.id]:beam}}));
  if(solo)for(const b of beams)b.active=b.id===d.id;
  const focus=beams.find(k=>k.id===d.id);
  g=grid(beams,area,ear);
  clickAt=plan($('.cv-map'),r,area,g,beams,d.id,probe,ear,corner,ctx.scene.devices.filter(v=>v.key==='stage:assembly'));
  $('.cv-legend').innerHTML=['Gap','One stack','Overlap'].map((label,i)=>'<span><i style="background:'+colors[i]+'"></i>'+label+' <b>'+round(g.totals[i]*100/g.cells.length,1)+'%</b></span>').join('');
  const h=inspect(beams,{...probe,z:ear});
  const outside=probe.x<area.lo||probe.x>area.hi||probe.y<area.left||probe.y>area.right;
  const label=h.count?h.count+' stack'+(h.count>1?'s':'')+' reach this point. Nearest grille in range is '+available.find(v=>v.id===h.first).name+', box '+h.box+' at '+fmt(h.nearest)+'.':'No active stack reaches this point at the assumed angles.';
  $('.cv-result').textContent=(solo?'Solo stack. ':'')+(outside?'Beyond audience area. ':'')+label;
  const reach=Math.max(3,near*1.2,Math.hypot(r.width,r.depth)*.9,Math.hypot(a.x-probe.x,a.y-probe.y)*1.1);
  section($('.cv-section'),focus.boxes,ear,reach,near,beam.v,u);
  $('[data-section]').textContent='Section follows the top grille. Sampled audience '+fmt(area.right-area.left)+' wide by '+fmt(area.hi-area.lo)+' deep. '+(c.zone?'Custom area.':'Estimated area. Draw the actual audience area for this event.');
  let outsideCount=0;
  el.querySelectorAll('tbody tr').forEach((tr,i)=>{
   const t=boxes[i],p=landing(t,ear);
   const inside=p&&p.x>=area.lo&&p.x<=area.hi&&p.y>=area.left&&p.y<=area.right;
   if(!inside)outsideCount++;
   tr.querySelector('[data-angle]').textContent=round(t.tilt)+'\u00b0';
   const output=tr.querySelector('[data-range]');
   output.className=inside?'good':'warn';output.textContent=p?fmt(p.range):'No hit';
   output.title=p?'X '+fmt(p.x)+', Y '+fmt(p.y)+(inside?'':' outside audience area'):'Axis misses the listener plane';
  });
  if(!error&&outsideCount)$('[data-error]').textContent=outsideCount+' of '+boxes.length+' axes outside audience. Review the gold hits and individual ranges.';
 }
 function coordinates(){
  inp('px').value=u.to(probe.x,'length',4);inp('py').value=u.to(probe.y,'length',4);
 }
 function preview(aNew,rewrite=false){
  a=aNew;
  if(JSON.stringify(a)===JSON.stringify(change(d)))delete ctx.coverageDraft;
  else ctx.coverageDraft=a;
  if(rewrite){
   for(const k of ['x','y','z'])inp(k).value=u.to(a[k],'length',4);
   for(const k of ['yaw','tilt'])inp(k).value=round(a[k],4);
   a.jointAnglesDeg.forEach((v,i)=>inp('j'+i).value=round(v,4));
  }
  updatePreview();
 }
 function report(msg){$('[data-error]').textContent=msg;ctx.toast(msg)}
 $('[data-stack]').onchange=event=>{
  if(ctx.coverageDraft&&!confirm('Discard the current stack preview?')){event.target.value=d.id;return}
  ctx.coverageFocus=event.target.value;ctx.go('coverage');
 };
 $('[data-solo]').checked=solo;$('[data-active]').disabled=solo;
 $('[data-solo]').onchange=event=>{
  solo=ctx.coverageSolo=event.target.checked;$('[data-active]').disabled=solo;updatePreview();
 };
 $('[data-active]').onchange=event=>{beam={...beam,active:event.target.checked};store();updatePreview()};
 el.querySelectorAll('[data-f]').forEach(field=>field.oninput=()=>{
  const key=field.dataset.f;
  field.setCustomValidity('');
  if(!field.validity.valid){updatePreview();return}
  const v=field.hasAttribute('data-length')?u.from(+field.value,'length'):+field.value;
  if(!Number.isFinite(v)){field.setCustomValidity('Enter a number.');updatePreview();return}
  if(key.startsWith('j')){
   const joints=[...a.jointAnglesDeg];joints[+key.slice(1)]=v;
   preview({...a,jointAnglesDeg:joints});return;
  }
  if(['x','y','z','yaw','tilt'].includes(key)){preview({...a,[key]:v});return}
  if(key==='ear'&&(v<.1||v>100)||key==='near'&&(v<.1||v>20000)||key==='px'&&(v<r.lo-.001||v>r.hi+.001)||key==='py'&&(v<r.left-.001||v>r.right+.001)){
   field.setCustomValidity('Choose a positive height or range and a target inside the venue.');updatePreview();return;
  }
  if(key==='ear')ear=v;
  else if(key==='near')near=v;
  else if(key==='px'||key==='py')probe={...probe,[key.slice(1)]:v};
  else beam={...beam,[key]:v};
  store();updatePreview();
 });
 $('.cv-map').onclick=event=>{
  const p=clickAt(event.clientX,event.clientY);
  if(!p){ctx.toast('Click inside the venue outline.');return}
  if(mode==='zone'){
   if(!corner){corner=p;$('[data-help]').textContent='Now click the opposite corner.';updatePreview();return}
   const z={lo:Math.min(corner.x,p.x),hi:Math.max(corner.x,p.x),left:Math.min(corner.y,p.y),right:Math.max(corner.y,p.y)};
   if(z.hi-z.lo<.1||z.right-z.left<.1){ctx.toast('Choose a wider audience area.');return}
   area=z;c.zone=z;setMode('probe');
  }else if(mode==='move'&&editable){
   setMode('probe');preview({...a,x:p.x,y:p.y},true);return;
  }else {
   probe=p;coordinates();inp('px').setCustomValidity('');inp('py').setCustomValidity('');
  }
  store();updatePreview();
 };
 for(const key of ['probe','zone','move'])b(key).onclick=()=>{setMode(key);updatePreview()};
 b('resetZone').onclick=()=>{delete c.zone;area=zone(ctx.scene,c);setMode('probe');store();updatePreview()};
 b('reset').onclick=()=>{delete ctx.coverageDraft;ctx.go('coverage')};
 for(const k of ['sit','stand'])b(k).onclick=()=>{
  ear=k==='sit'?1.2:1.6;inp('ear').value=u.to(ear,'length',4);inp('ear').setCustomValidity('');store();updatePreview();
 };
 if(b('nominal'))b('nominal').onclick=()=>{
  beam.h=preset[0];beam.v=preset[1]??10;
  inp('h').value=beam.h;inp('v').value=beam.v;store();updatePreview();
 };
 if(choices)b('snap').onclick=()=>{
  try{preview(snapSplays(d,a),true);ctx.toast('Review the new hits before applying. Confirm actual hardware and revision.')}
  catch(err){report(err.message)}
 };
 b('aim').onclick=()=>{
  try{
   const trial=aim(d,a,probe,ear,near);
   preview(trial,true);
   const trialBoxes=layout(d,trial);
   const far=Math.hypot(probe.x-a.x,probe.y-a.y);
   const missed=trialBoxes.some((v,i)=>{
    const p=landing(v,ear);
    return !p||Math.abs(Math.hypot(p.x-a.x,p.y-a.y)-(far-(far-near)*i/Math.max(1,d.qty-1)))>.08;
   });
   ctx.toast(missed?'Some targets cannot be reached within preview angles. Review the axis ranges.':'Check the preview, then choose Apply to room.');
  }catch(err){report(err.message)}
 };
 b('align').onclick=()=>preview({...a,yaw:round(bearing(a,probe))},true);
 b('apply').onclick=async()=>{
  if(invalid||busy||!ctx.coverageDraft||el.querySelector('input:invalid'))return;
  busy=true;
  const fields=[...el.querySelectorAll('input,select,button')].filter(f=>!f.disabled);
  fields.forEach(f=>f.disabled=true);$('.cv-map').style.pointerEvents='none';b('apply').textContent='Applying...';
  try{await ctx.applyCoverage(a)}
  catch(err){report(err.message)}
  finally{
   fields.forEach(f=>f.disabled=false);$('.cv-map').style.pointerEvents='';busy=false;b('apply').textContent='Apply to room';
  }
 };
 b('sound').onclick=()=>{ctx.engineeringMode='sound';ctx.engineeringFocus=d.id;ctx.go('engineering')};
 b('load').onclick=()=>ctx.go('pa');
 b('csv').onclick=()=>{
  const titles=['Group','Model','Status','Box','Splay (deg)','Down (deg)','Yaw (deg)','Grille X','Grille Y','Grille Z','Listener Z','Axis range','Hit X','Hit Y','Inside audience','Assumed H (deg)','Assumed V (deg)'];
  const rows=boxes.map((p,i)=>{
   const hit=landing(p,ear),inside=hit&&hit.x>=area.lo&&hit.x<=area.hi&&hit.y>=area.left&&hit.y<=area.right;
   return [d.name,d.model,ctx.coverageDraft?'Preview':'In room',i+1,i?a.jointAnglesDeg[i-1]:'',round(p.tilt,4),round(p.yaw,4),...[p.x,p.y,p.z,ear,hit?.range,hit?.x,hit?.y].map(v=>u.to(v,'length',4)),inside?'Yes':'No',beam.h,beam.v];
  });
  ctx.csv('PA-aim.csv',[titles.map((v,i)=>i>=7&&i<=13?v+' ('+lu+')':v),...rows]);
 };
 setMode('probe');updatePreview();
}
const api={render,change,settings,snapSplays,validate,layout,zone,grid,prepare,inspect,landing,aim,bearing};
if(typeof module==='object')module.exports=api;
else global.TSAVCoverage=api;
})(globalThis);
