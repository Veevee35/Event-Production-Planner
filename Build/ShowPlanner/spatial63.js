// Read-only room geometry studies. Explicit save stores planning data or a
// reviewed cable edit. No commands are sent to cameras, LEDs or lighting.
(function(root){
'use strict';
const get=(n,f)=>root['TSAV'+n]||require('./'+f+'.js');
const analysis=()=>get('Analysis','analysis'), tools=()=>get('EngineeringTools','engineering-tools');
const engineering=()=>get('Engineering','engineering'), cable=()=>get('Cable','cable');
const DEG=Math.PI/180,PI=Math.PI;
const sin=a=>Math.sin(a*DEG),cos=a=>Math.cos(a*DEG);
const add=(a,b,k=1)=>a.map((x,i)=>x+b[i]*k), sub=(a,b)=>add(a,b,-1);
const dot=(a,b)=>a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
const cross=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]];
const norm=a=>Math.hypot(...a),dist=(a,b)=>norm(sub(a,b));
const unit=a=>{const n=norm(a);check(n>1e-7,'Choose a different viewpoint or target.');return a.map(x=>x/n)};
const vec=p=>[p.x,p.y,p.z], point=([x,y,z])=>({x,y,z});
const local=(x,y,z,yaw)=>[x*cos(yaw)-y*sin(yaw),y*cos(yaw)+x*sin(yaw),z];
const clamp=(v,lo,hi)=>Math.max(lo,Math.min(v,hi));
const list=v=>Array.isArray(v)?v:[], nm=d=>d.name||d.model||d.key||d.id;
const check=(ok,msg)=>{if(!ok)throw Error(msg)};
const number=(n,a,b,k='value')=>{check(Number.isFinite(n)&&n>=a&&n<=b,'Check '+k+' ('+a+' to '+b+').');return n};
const integer=(n,a,b,k)=>{check(Number.isInteger(n),'Enter a whole number for '+k+'.');return number(n,a,b,k)};
const valid=p=>Array.isArray(p)&&p.length===3&&p.every(x=>Number.isFinite(x)&&Math.abs(x)<100000);
const name=s=>{check(typeof s==='string'&&s.trim().length>0&&s.length<=160,'Enter a name.');return s.trim()};
const camera=d=>/^(ptz-)?camera$/.test(d.key);
const led=d=>Array.isArray(d.panelGrid)&&d.panelGrid.length;
const screen=d=>led(d)||d.key?.startsWith('screen:');
const light=d=>d.key?.startsWith('light:');
const scene=ctx=>ctx.scene.devices;
const study=ctx=>ctx.state.engineering||{};
const isCamera=d=>!d.part&&camera(d);
const row=(...items)=>'<div class="row">'+items.join('')+'</div>';
const canvas=title=>'<canvas class="sp-view" width="1152" height="648" aria-label="'+title+'"></canvas>';
const nav=(ui,key,text)=>{ui.act.open=()=>ui.change(key);return ui.button('open',text)};
const spSelect=(ui,title,items,value)=>ui.select('selection',title,items.map(d=>[d.id,nm(d)]),value);
function result(ui,t,html=''){
  return ui.panel(t,html+'<div class="eng-result"></div>');
}
function watch(ui,k,fn){
  const field=ui.q('[name="'+k+'"]');
  field.onchange=()=>{try{fn()}catch(err){ui.notice(err.message)}};
}
function coords(evt,canvas){
  const b=canvas.getBoundingClientRect();
  return [(evt.clientX-b.left)*canvas.width/b.width,(evt.clientY-b.top)*canvas.height/b.height];
}
function signature(value){
  const s=JSON.stringify(value);let h=0;
  for(let i=0;i<s.length;i++)h=(Math.imul(h,31)+s.charCodeAt(i))|0;
  return s.length+'-'+h;
}
function fitCloud(s){
  check(Array.isArray(s.points)&&s.points.length<=18000&&s.points.every(validPoint),'Invalid scan samples.');
  function validPoint(p){return Array.isArray(p)&&p.length===3&&p.every(Number.isFinite)}
  const fit=tools().calibration(s.anchors.map(i=>s.points[i]),s.targets,s.mirror);
  check(fit.error<=s.tolerance,'Registration changed. Review landmarks in Survey.');
  const cloud=s.points.map(fit.apply);
  check(cloud.every(valid),'Review survey scale and orientation.');
  return cloud;
}
function tracePoints(p){
  check(Array.isArray(p.vertices)&&p.vertices.length>=2&&p.vertices.length<=160&&p.vertices.every(valid),'Trace 2 to 160 reference points.');
  if(p.closed)check(p.vertices.length>=3,'A closed loop needs three or more points.');
  number(p.base,-50000,50000,'base');number(p.height,.01,1000,'height');number(p.thickness,.01,20,'thickness');
  const segments=[],points=p.closed?[...p.vertices,p.vertices[0]]:p.vertices;
  let total=0,area=0;
  for(let i=1;i<points.length;i++){
    const a=points[i-1],b=points[i],dx=b[0]-a[0],dy=b[1]-a[1],length=Math.hypot(dx,dy);
    check(length>=.02,'Adjacent trace points need 20 mm or more of plan separation.');
    total+=length;area+=a[0]*b[1]-a[1]*b[0];
    const center={x:(a[0]+b[0])/2,y:(a[1]+b[1])/2,z:p.base+p.height/2};
    const box=analysis().box({id:p.id,name:p.name},center,length,p.thickness,p.height,Math.atan2(dy,dx)/DEG);
    segments.push({...box,kind:'Trace',length,a,b});
  }
  return {segments,total,area:p.closed?Math.abs(area/2):0};
}
function traceBoxes(ctx){
  return list(study(ctx).traces).flatMap(p=>p.active?tracePoints(p).segments:[]);
}
function traceUI(ui){
  const {ctx,saved,selected,body,act,q,write,focus,button,text,note,panel,group,number:num,stats,select,length,toggle,read,u,fmt,message}=ui;
  const surveys=saved('surveys'),records=saved('traces'),old=records.find(x=>x.id===selected);
  const picker=select('selection','Outline',[['','New trace'],...records.map(x=>[x.id,x.name])],old?.id||'');
  if(!surveys.length&&!old){body.innerHTML=panel('Start with a registered scan',picker+note('Import XYZ, PTS, PLY, CSV or OBJ vertices and check three landmarks first.')+nav(ui,'surveys','Open Survey'));return}
  const choices=surveys.map(x=>[x.id,x.name]);
  if(old&&!surveys.some(s=>s.id===old.scan))choices.unshift([old.scan,'Source missing']);
  let verts=old?.vertices?.slice()||[];
  ui.split(panel('Trace measured geometry',picker+select('scan','Registered survey',choices,old?.scan)+text('name','Outline name',old?.name||'Hall perimeter')+
    group(length('base','Bottom',old?.base??0),length('height','Height',old?.height??3),length('thickness','Thickness',old?.thickness??.15))+
    toggle('closed','Join last point to first',old?.closed??false)+toggle('active','Use as walls in spatial studies',old?.active??true)+
    note('Select samples in order. The walls follow the horizontal trace from a common base. Compare the original sample heights in the schedule.')+
    row(button('undo','Undo point'),button('reset','Clear points'),button('fit','Fit view'))+
    row(button('save','Save trace','primary'),button('csv','Vertices CSV'),old?button('remove','Remove trace'):'')+
    nav(ui,'surveys','Register a scan')),
    panel('Survey and room overlay',group(select('plane','Perspective',['Plan','Orbit','End','Front'],'Plan'),num('yaw','Orbit angle (°)',35),
      length('low','Lowest sample',-1000),length('high','Highest sample',1000))+
    canvas('Registered samples and traced walls')+
    note('Click a visible point to snap. Scroll to zoom, drag to pan. Dashed lines mark the room. Use Plan to avoid perspective overlap.')+
    '<div class="sp-trace"></div>'));
  const c=q('.sp-view'),g=c.getContext('2d'),w=c.width,h=c.height;
  let cloud=[],bounds,visible=[],zoom=1,dx=0,dy=0,drag;
  function reset(){dx=dy=0;zoom=1}
  function load(){
    const s=surveys.find(v=>v.id===read().scan);
    cloud=s?fitCloud(s):[];
    bounds=tools().limits(cloud.length?cloud:verts);
    if(old&&s&&old.source!==signature(s))ui.notice('Registration changed. Existing vertices remain fixed in room coordinates. Check the overlay or retrace.');
    reset();plot();
  }
  const plan=()=>{const v=read();return {id:old?.id||'draft',scan:v.scan,name:name(v.name),vertices:verts.slice(),base:u.from(v.base,'length'),height:u.from(v.height,'length'),thickness:u.from(v.thickness,'length'),closed:v.closed,active:v.active}};
  function plot(){
    const v=read(),center=bounds.center;
    if(!center)return;
    const yaw=v.yaw||0;
    const screen=p=>{
      let [x,y,z]=sub(p,center);
      if(v.plane==='Orbit'){[x,y,z]=local(x,y,z,yaw);return [y,x*.54+z*.841]}
      return v.plane==='Plan'?[y,x]:[v.plane==='End'?x:y,z];
    };
    const sample=tools().limits((cloud.length?cloud:verts.length?verts:[center]).map(p=>[...screen(p),0]));
    const scale=Math.min((w-110)/Math.max(sample.size[0],.01),(h-100)/Math.max(sample.size[1],.01))*zoom;
    const project=p=>{const [x,y]=screen(p);return [w/2+dx+(x-sample.center[0])*scale,h/2+dy-(y-sample.center[1])*scale]};
    g.fillStyle='#0b1826';g.fillRect(0,0,w,h);
    const r=ctx.scene.room||{};
    if(r.width&&r.depth){
      g.setLineDash([9,9]);g.strokeStyle='#7192a0';g.lineWidth=2;g.beginPath();
      for(const [a,b] of [[-1,-1],[-1,1],[1,1],[1,-1]])g.lineTo(...project([(r.cx||0)+a*r.depth/2,(r.cy||0)+b*r.width/2,0]));
      g.closePath();g.stroke();g.setLineDash([]);
    }
    visible=[];
    const lo=u.from(v.low,'length'),hi=u.from(v.high,'length');
    for(const p of cloud){
      if(p[2]<lo||p[2]>hi)continue;
      const [x,y]=project(p);if(x<0||x>w||y<0||y>h)continue;
      visible.push({x,y,p});
      g.fillStyle='hsl('+(200-115*clamp((p[2]-bounds.lo[2])/Math.max(.01,bounds.size[2]),0,1))+',77%,61%)';
      const radius=cloud.length<500?3:1.65;g.fillRect(x-radius,y-radius,radius*2,radius*2);
    }
    let info;
    try{
      const p=plan();info=tracePoints(p);
      g.strokeStyle='#feac54';g.fillStyle='#f2984240';g.lineWidth=3;
      for(const {a,b} of info.segments){
        g.beginPath();
        for(const [v,z] of [[a,p.base],[b,p.base],[b,p.base+p.height],[a,p.base+p.height]])g.lineTo(...project([v[0],v[1],z]));
        g.closePath();g.fill();g.stroke();
      }
    }catch(err){if(verts.length>1)ui.notice(err.message)}
    g.font='bold 17px sans-serif';g.textAlign='center';
    verts.forEach((p,i)=>{
      const [x,y]=project(p);
      g.fillStyle='#f6af63';g.beginPath();g.arc(x,y,14,0,PI*2);g.fill();g.fillStyle='#182433';g.fillText(i+1,x,y+6);
    });
    q('.sp-trace').innerHTML=stats(['Samples visible',visible.length.toLocaleString()],['Vertices',verts.length],['Plan length',info?u.fmt(info.total,'length'):'—'],['Plan area (m²)',info?.area?fmt(info.area):'—'])+
      (verts.length?ui.details(['#','X '+ui.lu,'Y '+ui.lu,'Z '+ui.lu],verts.map((p,i)=>[i+1,...p.map(n=>u.to(n,'length',4))])):note('Select a corner to begin.'));
  }
  function edit(fn){fn();ui.notice('');plot()}
  act.undo=()=>edit(()=>verts.pop());
  act.reset=()=>edit(()=>{verts=[]});
  act.fit=()=>{reset();plot()};
  act.csv=()=>{
    tracePoints(plan());
    ctx.csv('Survey-outline.csv',[['Name','Vertex','X m','Y m','Measured Z m','Base m','Height m','Thickness m','Closed'],...verts.map((p,i)=>[read().name,i+1,...p,plan().base,plan().height,plan().thickness,read().closed])]);
  };
  act.save=()=>{
    const p=plan(),s=surveys.find(x=>x.id===p.scan);
    check(s,'Select a registered survey.');tracePoints(p);
    const rest=records.filter(r=>r.id!==old?.id);
    check(rest.length<64,'Keep up to 64 traces per plan.');
    p.id=old?.id||ctx.uid();p.source=signature(s);
    write({traces:[...rest,p]});focus(p.id);message('Outline saved. Review on the seat and clash pages.');
  };
  act.remove=()=>{
    ui.notice('Remove this trace and its wall outlines? The survey will be kept.');
    q('.sp-trace').innerHTML=row(button('confirm','Confirm removal'),button('cancel','Cancel'));
    act.confirm=()=>{write({traces:records.filter(r=>r.id!==old.id)});focus('')};
    act.cancel=()=>{ui.notice('');plot()};
  };
  let currentScan=read().scan;
  q('[name=scan]').onchange=evt=>{
    if(verts.length){evt.target.value=currentScan;ui.notice('Clear unsaved points or start a new outline before changing the source.');return}
    currentScan=evt.target.value;load();
  };
  for(const k of ['base','height','thickness','plane','yaw','low','high','closed'])watch(ui,k,()=>{ui.notice('');plot()});
  c.onpointerdown=ev=>{drag=[...coords(ev,c),dx,dy];c.setPointerCapture(ev.pointerId)};
  c.onpointermove=ev=>{if(!drag)return;const [x,y]=coords(ev,c);dx=drag[2]+x-drag[0];dy=drag[3]+y-drag[1];plot()};
  c.onpointercancel=()=>drag=null;
  c.onpointerup=ev=>{
    if(!drag)return;
    const [x,y]=coords(ev,c),d=drag;drag=null;
    if(Math.hypot(x-d[0],y-d[1])>5)return;
    let near=35,best;
    for(const a of visible){
      const distance=Math.hypot(a.x-x,a.y-y);if(distance<near){best=a;near=distance}
    }
    if(!best)return ui.notice('Click closer to a visible sample.');
    if(verts.length>=160)return ui.notice('Start a new outline after 160 vertices.');
    if(verts.length&&Math.hypot(best.p[0]-verts.at(-1)[0],best.p[1]-verts.at(-1)[1])<.02)return ui.notice('Pick a different point.');
    edit(()=>verts.push(best.p));
  };
  c.onwheel=ev=>{
    ev.preventDefault();const [x,y]=coords(ev,c),next=clamp(zoom*(ev.deltaY<0?1.2:1/1.2),.25,48);
    dx=(x-w/2)*(1-next/zoom)+dx*next/zoom;dy=(y-h/2)*(1-next/zoom)+dy*next/zoom;
    zoom=next;plot();
  };
  load();
}

// Use the same yaw-oriented boxes as Design checks. Additional station and
// hoist envelopes have explicit planning defaults where dimensions are absent.
function roomShapes(ctx){
  const all=scene(ctx),items=analysis().shapes(all),lookup=new Map(all.map(d=>[d.id,d]));
  const has=new Set(items.map(b=>b.id));
  for(const b of items){
    const d=lookup.get(b.id);
    b.kind=led(d)?'LED':screen(d)?'Screen':light(d)?'Light':camera(d)?'Camera':d.rig?'Truss':d.speaker?'PA':d.category;
  }
  const proxy=(d,k,D,W,H)=>{
    const b=analysis().box(d,d,d.depth||D,d.width||W,d.height||H,d.yaw||0);
    items.push({...b,kind:k,proxy:!(d.depth&&d.width&&d.height)});
  };
  for(const d of all){
    if(!valid(vec(d))||has.has(d.id))continue;
    if(camera(d))proxy(d,'Camera',.55,.32,.36);
    else if(d.category==='Hoist')proxy(d,'Hoist',.45,.3,.55);
    else if(light(d))proxy(d,'Light',.35,.35,.5);
    else if(d.key?.startsWith('projector:'))proxy(d,'Projector',.6,.55,.35);
    else if(led(d)&&d.cabinetWidth&&d.cabinetHeight)proxy(d,'LED',d.cabinetDepth||.1,d.columns*d.cabinetWidth,d.rows*d.cabinetHeight);
  }
  for(const z of list(study(ctx).zones)){
    if(!['Wall','Obstacle','Keep clear','Balcony'].includes(z.type))continue;
    engineering().validZone(z);
    items.push({...analysis().box(z,z,z.dx,z.dy,z.dz),kind:z.type});
  }
  return items.concat(traceBoxes(ctx));
}
function boxVerts(b){
  const [d,w,h]=b.half;
  return [[-d,-w,-h],[-d,w,-h],[d,w,-h],[d,-w,-h],[-d,-w,h],[-d,w,h],[d,w,h],[d,-w,h]]
    .map(([x,y,z])=>add(b.centre,[x*b.c-y*b.s,x*b.s+y*b.c,z]));
}
function makeProjection(origin,target,fov,width,height){
  check(valid(origin)&&valid(target),'Choose a valid room position.');
  const dir=unit(sub(target,origin)),up=[0,0,1],right=Math.abs(dir[2])>.9999?[0,1,0]:unit(cross(up,dir));
  const v=cross(dir,right),focal=width*.5/Math.tan(number(fov,2,155,'field of view')*DEG*.5);
  function project(p){
    const d=sub(p,origin),z=dot(d,dir);
    return [width/2+dot(d,right)*focal/Math.max(.04,z),height/2-dot(d,v)*focal/Math.max(.04,z),z];
  }
  // Clip each surface against the lens plane before perspective division.
  function polygon(verts){
    const result=[];
    for(let i=0;i<verts.length;i++){
      const p=verts[i],q=verts[(i+1)%verts.length],z=dot(sub(p,origin),dir),t=dot(sub(q,origin),dir);
      if(z>=.04)result.push(project(p));
      if((z>=.04)!==(t>=.04))result.push(project(add(p,sub(q,p),(.04-z)/(t-z))));
    }
    return result;
  }
  return {dir,origin,target,project,polygon,focal};
}
const palette={Camera:'#6aa8eb',PA:'#1c344a',Truss:'#74a5b8',Hoist:'#a6b7c8',Stage:'#344965',Light:'#f3bd6a',Projector:'#96bce6',Trace:'#6c8898',Screen:'#a3d9eb',LED:'#1f8fc5',Wall:'#456381',Obstacle:'#ba7260','Keep clear':'#755542',Audience:'#303d58',Head:'#8a756c'};
function drawRoom(c,proj,items,{highlight='',faces=[],seat=false,framing=false,title='',points=[],links=[]}={}){
  const w=c.width,h=c.height,g=c.getContext('2d'),bg=g.createLinearGradient(0,0,0,h),shapes=[];
  bg.addColorStop(0,'#081321');bg.addColorStop(.56,'#1c324b');bg.addColorStop(1,'#0e1c30');g.fillStyle=bg;g.fillRect(0,0,w,h);
  function face(verts,color,alpha=1,stroke='#101f32',label=''){
    const screen=proj.polygon(verts);
    if(screen.length<3||screen.every(p=>p[0]<0)||screen.every(p=>p[0]>w)||screen.every(p=>p[1]<0)||screen.every(p=>p[1]>h))return;
    shapes.push({screen,color,stroke,label,alpha,depth:screen.reduce((s,p)=>s+p[2],0)/screen.length});
  }
  function line(a,b,color,thickness=2){
    const p=proj.polygon([a,b]);if(p.length<2)return;
    g.strokeStyle=color;g.lineWidth=thickness;g.beginPath();g.moveTo(...p[0].slice(0,2));g.lineTo(...p[1].slice(0,2));g.stroke();
  }
  const [x,y]=proj.target;
  for(let k=-22;k<=22;k++){
    line([x+k,y-22,0],[x+k,y+22,0],'#304458',.8);
    line([x-22,y+k,0],[x+22,y+k,0],'#304458',.8);
  }
  const sides=[[0,3,2,1],[4,5,6,7],[0,1,5,4],[1,2,6,5],[2,3,7,6],[3,0,4,7]];
  for(const b of items){
    if(b.kind==='Head'){
      const [x,y,z]=proj.project(b.centre),s=proj.focal/z;
      if(z>.18&&x>-.4*s&&x<w+.4*s&&y>-.6*s&&y<h+.25*s)shapes.push({head:true,x,y,s,depth:z});
      continue;
    }
    const v=boxVerts(b),color=b.id===highlight?'#ff9962':palette[b.kind]||'#597b9a';
    for(const [i,indices] of sides.entries()){
      const p=indices.map(k=>v[k]),mid=add(p[0],sub(p[2],p[0]),.5);
      if(dot(sub(mid,b.centre),sub(proj.origin,mid))<=0)continue;
      face(p,color,i===1?1:i===2||i===4?.92:.74);
    }
  }
  for(const f of faces)face(f.verts,f.color,f.alpha,f.stroke,f.label);
  function path(p){
    g.beginPath();for(const [x,y] of p)g.lineTo(x,y);g.closePath();
  }
  for(const b of shapes.sort((a,b)=>b.depth-a.depth)){
    if(b.head){
      const {x,y,s}=b;
      g.save();g.translate(x,y);g.scale(s,s);
      const shade=g.createLinearGradient(0,-.14,0,.34);
      shade.addColorStop(0,'#647d95');shade.addColorStop(.4,'#273f59');shade.addColorStop(1,'#0d2038');
      g.fillStyle=shade;g.strokeStyle='#101e33';g.lineWidth=.006;g.beginPath();
      g.moveTo(-.225,.54);g.lineTo(-.21,.235);g.quadraticCurveTo(-.21,.15,-.05,.13);
      g.lineTo(-.05,.07);g.lineTo(.05,.07);g.lineTo(.05,.13);
      g.quadraticCurveTo(.21,.15,.21,.235);g.lineTo(.225,.54);g.closePath();g.fill();g.stroke();
      g.beginPath();g.ellipse(0,0,.098,.13,0,0,PI*2);g.fill();g.stroke();g.restore();
      continue;
    }
    const p=b.screen;
    path(p);g.fillStyle=b.color;g.globalAlpha=b.alpha;g.fill();
    g.globalAlpha=1;g.strokeStyle=b.stroke;g.lineWidth=1;g.stroke();
    if(!b.label)continue;
    const box=tools().limits(p);
    if(box.size[0]<b.label.length*8.5+6||box.size[1]<23)continue;
    g.fillStyle='#f5f8ff';g.textAlign='center';g.font='bold 15px sans-serif';g.fillText(b.label,box.center[0],box.center[1]+5);
  }
  for(const l of links)line(l.a,l.b,l.color,l.thickness);
  for(const p of points){
    const [x,y,z]=proj.project(p.xyz);if(z<.04)continue;
    g.fillStyle=p.color;g.beginPath();g.arc(x,y,p.size||4,0,PI*2);g.fill();
  }
  if(framing){
    g.strokeStyle='#e4faff70';g.setLineDash([8,6]);g.lineWidth=1.5;
    g.strokeRect(w*.05,h*.05,w*.9,h*.9);
    g.beginPath();for(const i of [1,2]){g.moveTo(i*w/3,0);g.lineTo(i*w/3,h);g.moveTo(0,i*h/3);g.lineTo(w,i*h/3)}g.stroke();g.setLineDash([]);
  }
  if(seat||framing){
    g.strokeStyle='#ffb464';g.lineWidth=3;g.beginPath();g.arc(w/2,h/2,9,0,PI*2);g.stroke();
    g.beginPath();g.moveTo(w/2,h/2-15);g.lineTo(w/2,h/2+15);g.moveTo(w/2-15,h/2);g.lineTo(w/2+15,h/2);g.stroke();
  }
  if(title){
    g.fillStyle='#081422dc';g.font='bold 20px sans-serif';g.textAlign='left';
    g.fillRect(16,h-51,Math.min(w-32,30+g.measureText(title).width),37);
    g.fillStyle='#cdeeff';g.fillText(title,30,h-25,w-58);
  }
}

// Sample the centre and the four quarter offsets instead of pretending
// that one trace represents an entire display.
function aims(ctx,items){
  const result=[];
  for(const d of scene(ctx)){
    if(d.part)continue;
    if(screen(d)){
      const boxes=items.filter(b=>b.id===d.id);
      const centre=boxes.length?tools().limits(boxes.map(b=>b.centre)).center:vec(d);
      const H=d.height||d.rows*d.cabinetHeight||1,W=d.width||d.columns*d.cabinetWidth||1;
      result.push({...point(centre),id:d.id,name:nm(d),height:H,width:W,
        right:d.rightEdge?vec(d.rightEdge):local(0,W,0,d.yaw||0),
        up:d.upEdge?vec(d.upEdge):[0,0,H],pixels:d.rows*d.tileHeight||null});
    }else if(d.category==='Stage'||/lectern|podium/i.test(d.key)){
      result.push({id:d.id,name:nm(d)+' • presenter',x:d.x,y:d.y,z:d.z+(d.category==='Stage'?d.height||0:0)+1.55});
    }
  }
  return result.filter(x=>valid(vec(x)));
}
const human=p=>({...analysis().box({id:p.id,name:'Audience • '+p.section+' / '+[p.row,p.seat].filter(Boolean).join('-')},p,.22,.2,.26),kind:'Head'});
function sightTargets(goal){
  const p=vec(goal);
  if(!goal.width)return [goal];
  return [[0,0],[-.44,.44],[.44,.44],[-.44,-.44],[.44,-.44]].map(([x,y])=>({
    ...point(add(add(p,goal.right,x),goal.up,y)),id:goal.id
  }));
}
function lightEstimate(devices,p){
  const beams=devices.filter(d=>light(d)&&[d.beamPitch,d.beamAngle,d.beamYaw,d.beamLevel].every(Number.isFinite));
  const hits=[];
  let index=0;
  for(const d of beams){
    if(d.beamLevel<=0||d.beamAngle<=0)continue;
    const v=sub(p,vec(d)),r=norm(v);if(r<.01)continue;
    const dir=local(cos(d.beamPitch),0,sin(d.beamPitch),d.beamYaw);
    if(dot(v,dir)/r<cos(d.beamAngle/2))continue;
    hits.push(nm(d));index+=d.beamLevel/(r*r);
  }
  return {hits,index,count:beams.length};
}
function seatName(p){return [p.section,p.row?'row '+p.row:'','seat '+p.seat].filter(Boolean).join(' / ')}
function seatMap(c,seats,selected,goal,choose){
  const w=c.width,h=c.height,g=c.getContext('2d'),limits=tools().limits([...seats.map(vec),vec(goal)]);
  const scale=Math.min((w-46)/Math.max(.1,limits.size[1]),(h-42)/Math.max(.1,limits.size[0]));
  const project=p=>[w/2+(p.y-limits.center[1])*scale,h/2-(p.x-limits.center[0])*scale];
  g.fillStyle='#0e1929';g.fillRect(0,0,w,h);
  g.strokeStyle='#ffb866';g.lineWidth=3;g.beginPath();g.moveTo(...project(goal));g.lineTo(...project(selected));g.stroke();
  function mark(p,r,color){
    const [x,y]=project(p);
    g.fillStyle=color;g.beginPath();g.arc(x,y,r,0,PI*2);g.fill();
  }
  for(const p of seats)mark(p,clamp(115/Math.sqrt(seats.length),1.25,6),'#89b9d9');
  mark(goal,10,'#5ce8ca');mark(selected,10,'#fea855');
  c.onclick=evt=>{
    const pos=coords(evt,c);let best=Infinity,pick;
    for(const p of seats){const d=dist(pos,project(p));if(d<best){pick=p;best=d}}
    choose(pick);
  };
}
function seatUI(ui){
  const {ctx,body,act,q,button,select,group,note,panel,toggle,read,length,number:num,split,out,stats,alert,u,fmt}=ui;
  const seats=analysis().seatList(scene(ctx)),items=roomShapes(ctx),goals=aims(ctx,items),old=ui.db().seatView||{};
  if(!seats.length||!goals.length){
    body.innerHTML=panel('Audience position',note('Place seats and a stage, screen or LED wall in the room, then choose Refresh room.'));return;
  }
  const current=seats.find(s=>s.id===old.seat)||seats[0];
  const sections=[...new Map(seats.map(s=>[s.id.split('/').slice(0,-1).join('/'),s.section])).entries()];
  const section=s=>s.id.split('/').slice(0,-1).join('/');
  split(panel('Audience position',select('target','Look at',goals.map(g=>[g.id,g.name]),old.target)+
    select('section','Seating section',sections,section(current))+
    group(select('row','Row',[],''),select('place','Seat',[],''))+
    '<canvas class="sp-view sp-map" width="780" height="325" aria-label="Select a seat"></canvas>'+
    note('Choose any blue seat. Amber is the viewer. Green is the target.')+
    group(length('eye','Eye height',old.eye??1.2),num('fov','Horizontal field (°)',old.fov??77),
      num('letter','Letter height (% screen)',old.letter??4),num('minutes','Target arcmin',old.minutes??16))+
    toggle('crowd','Include seated head envelopes',old.crowd!==false)+
    toggle('mesh','Trace against imported venue mesh',!!old.mesh)+
    row(button('preview','Check seat','primary'),button('save','Remember view'),button('csv','Seat CSV'))),
    result(ui,'Seat perspective'));
  let generation=0;
  const sectionSeats=()=>seats.filter(p=>section(p)===q('[name=section]').value);
  function setSeats(value){
    const r=q('[name=row]').value,f=q('[name=place]'),choose=sectionSeats().filter(p=>String(p.row||0)===r);
    f.replaceChildren(...choose.map(p=>new Option(p.seat,p.id)));
    if(value)f.value=value;
  }
  function setRows(p){
    const r=q('[name=row]');
    r.replaceChildren(...Array.from(new Set(sectionSeats().map(p=>p.row||0)),i=>new Option(i||'—',i)));
    if(p)r.value=p.row||0;
    setSeats(p?.id);
  }
  function jump(p){q('[name=section]').value=section(p);setRows(p);run(false).catch(err=>ui.notice(err.message))}
  async function run(commit){
    const token=++generation,v=read(),s=seats.find(p=>p.id===v.place),goal=goals.find(d=>d.id===v.target);
    check(s&&goal,'Choose a seat and a target.');
    const eye=number(u.from(v.eye,'length'),.1,5,'eye height'),fov=number(v.fov,12,140,'view angle');
    const n=number(v.letter,.01,100,'letter height'),threshold=number(v.minutes,.1,1800,'target arcminutes');
    const origin=add(vec(s),[0,0,eye]),view=point(origin),end=vec(goal),range=dist(origin,end);
    const projection=makeProjection(origin,end,fov,1152,648);
    const direction=projection.dir;
    const others=v.crowd?seats.filter(p=>p.id!==s.id&&dot(sub(vec(p),origin),direction)>0&&dist(vec(p),origin)<range+3)
      .map(p=>human({...p,z:p.z+eye})):[];
    const blockers=items.filter(b=>b.kind!=='Keep clear').concat(others);
    seatMap(q('.sp-map'),seats,s,goal,jump);
    const sight=sightTargets(goal),results=[],a=analysis(),e=engineering();
    for(const t of sight){
      let venue;
      if(v.mesh){
        const r=await ctx.venueTrace({...point(vec(t)),eyes:[view]});
        check(r.parts&&r.hits?.length===1,'No venue collision data. Uncheck the venue option or refresh the imported mesh.');
        venue=r.hits;
      }
      results.push(a.sightlines([view],t,blockers,0,venue)[0]);
    }
    const covered=results.filter(r=>r.blocker),blockersByName=[...new Set(covered.map(x=>x.blocker))];
    const cover=get('Coverage','coverage'),beams=scene(ctx).filter(d=>d.speaker&&d.cabinets?.length).map(d=>cover.prepare(d,ctx.state.coverage||{}));
    const pa=cover.inspect(beams,view),beam=lightEstimate(scene(ctx),origin);
    const listening=study(ctx).listening;
    let audio='No saved frequency study.',warnings=[];
    if(listening){
      try{
        const model=e.modelSound(ctx,listening.hz,listening);
        const [hit]=await e.sound(ctx,model,listening.venue>0,undefined,[view]);
        audio=fmt(hit.level,1)+' dB SPL at '+listening.hz+' Hz · '+fmt(hit.first,1)+' ms first arrival.';
      }catch(err){audio='Update the sound study. '+err.message}
    }
    if(!ui.current()||token!==generation||JSON.stringify(read())!==JSON.stringify(v))return;
    let size=null;
    if(goal.height){
      const high=unit(sub(add(end,goal.up,n/200),origin)),low=unit(sub(add(end,goal.up,-n/200),origin));
      size=Math.acos(clamp(dot(high,low),-1,1))/DEG*60;
      if(size<threshold)warnings.push('Letter height falls below the entered target. Test larger text on the final display.');
    }
    if(covered.length)warnings.push('Sightline obstruction • '+blockersByName.join(', '));
    if(!pa.count&&beams.length)warnings.push('No enabled cabinet pattern covers this seat.');
    out(stats(['Trace points clear',(results.length-covered.length)+' / '+results.length],['To target',u.fmt(range,'length')],['Letter arcmin',fmt(size,1)],['Active beams',beam.count?beam.hits.length:'—'])+
      canvas('View from selected seat')+alert(warnings)+
      note('Audio • '+pa.count+' PA groups in pattern. '+audio)+
      note(beam.count?'Light • '+fmt(beam.index,4)+' relative output / m². '+(beam.hits.slice(0,6).join(', ')||'No direct beam at eye height.'):'Refresh the room with supported lighting fixtures to measure beam intersections.')+
      note('Perspective uses simplified envelopes. Sight checks sample the center and four inset points on each display. Light exposure sums normalized levels over squared distance without masks, shadows or photometric calibration.'));
    const visible=blockers.filter(b=>b.kind!=='Head'||dist(origin,b.centre)<14).slice(0,9000);
    drawRoom(q('.eng-result canvas'),projection,visible,{seat:true,title:seatName(s)+'     /     '+goal.name});
    act.csv=()=>{
      check(JSON.stringify(read())===JSON.stringify(v),'Check seat again after changing settings.');
      ctx.csv('Seat-perspective.csv',[['Seat','Target','Range m','Clear','Samples','Blockers','Letter arcmin','PA groups','Sound model','Active beams','Relative light / m²'],[seatName(s),goal.name,range,results.length-covered.length,results.length,blockersByName.join(', '),size,pa.count,audio,beam.count?beam.hits.length:'',beam.count?beam.index:'']]);
    };
    if(commit){ui.write({seatView:{seat:s.id,target:goal.id,eye,fov,letter:n,minutes:threshold,crowd:v.crowd,mesh:v.mesh}});ui.message('View saved. Refresh after moving equipment.')}
  }
  setRows(current);
  const refresh=()=>run(false).catch(err=>ui.notice(err.message));
  watch(ui,'section',()=>{setRows();refresh()});watch(ui,'row',()=>{setSeats();refresh()});
  for(const k of ['target','place','mesh','crowd'])watch(ui,k,refresh);
  act.preview=()=>run(false);act.save=()=>run(true);refresh();
}

const address=(c,r)=>'R'+(r+1)+' C'+(c+1);
function ledPlan(ctx,d){
  const p=list(study(ctx).videoPlans).find(x=>x.id===d.id);
  const cells=new Map(d.panelGrid.map(([c,r],i)=>[address(c,r),i]));
  if(p){
    return get('AV62','av62').route(d,p).tiles.map(t=>({...t,i:cells.get(t.label),basis:'Processor study'}));
  }
  return d.panelGrid.map(([c,r],i)=>{
    const primary=d.cabinetMap?.[9*i+7],seq=d.cabinetMap?.[9*i+8],patched=primary>0&&seq>0;
    return {c,r,i,label:address(c,r),primary:patched?String(primary):'',backup:'',seq:patched?seq:0,basis:patched?'Manual patch':'Unassigned'};
  });
}
function faultState(tiles,faults){
  const by=new Map(tiles.map(t=>[t.label,t])),paths=new Map(),bad=new Map();
  const port=(id)=>{
    if(!paths.has(id))paths.set(id,{first:Infinity,last:-Infinity});
    return paths.get(id);
  };
  for(const f of faults){
    const t=by.get(f.label);
    check(t,'A saved fault targets a cabinet that is no longer present. Clear or remove it.');
    if(f.kind==='primary'||f.kind==='backup'){
      check(t.primary&&t.seq,'Set the manual patch or save an LED processor study before testing a data break.');
      const p=port(t.primary);
      if(f.kind==='primary')p.first=Math.min(p.first,t.seq);
      else {check(t.backup,'Choose a redundant processor layout to test the return.');p.last=Math.max(p.last,t.seq)}
    }else{
      const issue=bad.get(t.label)||{pixels:[]};
      if(f.kind==='pixel')issue.pixels.push(f);
      else if(f.kind==='level')issue.level=number(f.value,0,150,'brightness');
      else if(f.kind==='tint')issue.tint=f.value;
      else if(f.kind==='dark')issue.dark=true;
      else throw Error('Unknown cabinet fault.');
      bad.set(t.label,issue);
    }
  }
  return tiles.map(t=>{
    const cut=paths.get(t.primary),primary=!(cut&&t.seq>=cut.first),backup=!!t.backup&&!(cut&&t.seq<=cut.last);
    const f=bad.get(t.label)||{pixels:[]},lost=!primary&&!backup;
    const state=f.dark?'Cabinet dark':lost?'Data lost':!primary?'On return':t.backup&&!backup?'Return lost':!t.primary?'Unpatched':'Primary';
    let color=f.tint==='Green'?[34,215,80]:f.tint==='Magenta'?[239,67,160]:f.tint==='Amber'?[246,165,84]:!primary?[45,201,162]:[44,128,196];
    color=color.map(x=>Math.round(Math.min(255,x*(f.level??100)/100)));
    return {...t,...f,state,off:lost||!!f.dark||f.level===0,active:!primary||!!bad.get(t.label)||!!t.backup&&!backup,
      color:lost||f.dark?'#080d18':'rgb('+color.join(',')+')'};
  });
}
function ledQuad(d,t){
  const m=d.cabinetMap||[],i=t.i*9,actual=m.length===d.panelGrid.length*9;
  const w=number(d.cabinetWidth,.01,40,'cabinet width'),h=number(d.cabinetHeight,.01,40,'cabinet height'),yaw=d.yaw||0;
  const center=actual?m.slice(i+2,i+5):add(vec(d),local(0,(t.c-(d.columns-1)/2)*w,((d.rows-1)/2-t.r)*h,yaw));
  const angle=yaw+(actual?m[i+5]:0),pitch=actual?m[i+6]:0;
  const right=local(0,w,0,angle),up=local(-sin(pitch)*h,0,cos(pitch)*h,angle);
  return {center,at:(x,y)=>add(add(center,right,x-.5),up,.5-y)};
}
function faultUI(ui){
  const {ctx,body,act,q,button,select,group,note,panel,number:num,read,split,out,stats,details,alert,write}=ui;
  const walls=scene(ctx).filter(led),d=walls.find(x=>x.id===ui.selected)||walls[0];
  if(!d){body.innerHTML=panel('Cabinet rehearsal',note('Add an LED wall to the room.'));return}
  const old=ui.saved('faultStudies').find(x=>x.id===d.id),savedFaults=list(old?.faults);
  let tiles,invalid;
  try{tiles=ledPlan(ctx,d)}catch(err){invalid=err.message}
  const pick=spSelect(ui,'Room wall',walls,d.id);
  if(invalid){body.innerHTML=panel('Review processor study',pick+alert([invalid])+nav(ui,'walllab','LED processor'));return}
  const basis=signature(tiles.map(t=>[t.label,t.primary,t.seq,t.backup]));
  let faults=savedFaults.slice();
  const changes=old&&old.basis!==basis;
  const type=[['dark','Dark cabinet'],['level','Brightness'],['tint','Color shift'],['pixel','Dead pixel'],['primary','Break primary before tile'],['backup','Break return before tile']];
  split(panel('Fault rehearsal',pick+
    group(num('col','Column',tiles[0].c+1),num('row','Row',tiles[0].r+1))+
    select('kind','Fault',type,'dark')+
    '<div class="sp-adjust"></div>'+
    row(button('add','Add fault','primary'),button('undo','Undo last'),button('reset','Clear'))+
    group(num('yaw','Orbit angle (°)',old?.yaw??-17),num('pitch','Elevation (°)',old?.pitch??13))+
    row(button('run','Rotate view'),button('save','Save scenario'),button('csv','Status CSV'))+
    note('A cabinet failure still passes data. Add a break to stop the chain. Return paths feed in reverse order from the opposite end. Check the assumed wiring against the real wall.')+
    nav(ui,'walllab','LED processor')),
    result(ui,'LED wall simulation',changes?alert(['Cabinet layout changed. Check fault positions and resave.']):''));
  function adjust(){
    const v=read();
    q('.sp-adjust').innerHTML=v.kind==='level'?num('brightness','Brightness (%)',55):v.kind==='tint'?select('color','Tint',['Amber','Magenta','Green'],'Amber'):v.kind==='pixel'?group(num('px','Pixel X (from 1)',1),num('py','Pixel Y (from 1)',1)):'';
  }
  const current=()=>{
    const v=read();
    const t=tiles.find(t=>t.c===v.col-1&&t.r===v.row-1);
    check(t,'Select an active cabinet position.');return t;
  };
  function render(){
    const v=read(),state=faultState(tiles,faults),target=current();
    const angle=number(v.yaw,-80,80,'orbit angle'),pitch=number(v.pitch,-70,70,'elevation');
    const world=state.map(t=>({t,...ledQuad(d,t)})),selected=world.find(o=>o.t.label===target.label);
    const center=tools().limits(world.map(o=>o.center)).center;
    const range=Math.max(d.columns*d.cabinetWidth,d.rows*d.cabinetHeight*1.78)*1.45;
    const eye=add(center,local(-range*cos(pitch),0,range*sin(pitch),(d.yaw||0)+angle));
    const view=makeProjection(eye,center,51,1152,648);
    const faces=[],pixels=[];
    for(const {at,t} of world){
      faces.push({verts:[at(0,0),at(1,0),at(1,1),at(0,1)],color:t.color,stroke:t.label===target.label?'#ffe093':'#132435',label:t.label});
      if(!t.off)for(const f of t.pixels)pixels.push({xyz:at((f.px-.5)/d.tileWidth,(f.py-.5)/d.tileHeight),color:'#ff5980',size:4});
    }
    const data=state.filter(t=>t.active||t.label===target.label);
    const status=t=>[t.label,t.primary||'—',t.seq||'—',t.backup||'—',t.state,t.level??100,t.tint||'—',t.pixels.map(f=>f.px+' × '+f.py).join(', ')];
    const columns=['Tile','Primary','Step','Return','State','Level %','Color','Dead pixels'];
    out(stats(['Cabinets',state.length],['Dark',state.filter(t=>t.off).length],['On return',state.filter(t=>!t.off&&t.state==='On return').length],['Faults',faults.length])+
      canvas('Simulated LED cabinet faults')+note('Select a tile in the 3D view. Teal uses the return feed. Pink dots mark individual dead pixels at exaggerated size.')+
      note('Selected '+target.label+' • '+target.basis+' • '+(target.primary?'step '+target.seq+' on '+target.primary:'no port')+' • input raster '+d.tileWidth+' × '+d.tileHeight+' px.')+
      details(columns,data.slice(0,200).map(status))+
      (faults.length?details(['#','Cabinet','Injected fault'],faults.map((f,i)=>[i+1,f.label,type.find(([k])=>k===f.kind)[1]])):''));
    const c=q('.eng-result canvas');
    drawRoom(c,view,[],{faces,points:pixels,title:nm(d)+'    /    '+target.label+'    /    '+selected.t.state});
    c.onclick=ev=>{
      const [x,y]=coords(ev,c),g=c.getContext('2d');
      let best=Infinity,pick;
      for(const o of world){
        g.beginPath();for(const p of [o.at(0,0),o.at(1,0),o.at(1,1),o.at(0,1)])g.lineTo(...view.project(p).slice(0,2));g.closePath();
        const depth=view.project(o.center)[2];if(depth>0&&depth<best&&g.isPointInPath(x,y)){best=depth;pick=o.t}
      }
      if(pick){q('[name=col]').value=pick.c+1;q('[name=row]').value=pick.r+1;render()}
    };
    act.csv=()=>ctx.csv('Cabinet-failures.csv',[columns,...state.map(status)]);
  }
  adjust();watch(ui,'kind',()=>{adjust();render()});
  act.run=render;
  act.add=()=>{
    const v=read(),t=current(),f={kind:v.kind,label:t.label};
    if(f.kind==='level')f.value=number(v.brightness,0,150,'brightness');
    if(f.kind==='tint')f.value=v.color;
    if(f.kind==='pixel'){f.px=integer(v.px,1,d.tileWidth,'pixel X');f.py=integer(v.py,1,d.tileHeight,'pixel Y')}
    check(faults.length<100,'Use up to 100 faults.');
    faultState(tiles,[...faults,f]);faults.push(f);render();
  };
  act.undo=()=>{faults.pop();render()};
  act.reset=()=>{faults=[];render()};
  act.save=()=>{
    render();
    const {yaw,pitch}=read(),other=ui.saved('faultStudies').filter(p=>p.id!==d.id);
    write({faultStudies:faults.length?[...other,{id:d.id,name:nm(d),faults:faults.slice(),basis,yaw,pitch}]:other});
    ui.message('Scenario saved. The live wall and processor settings are unchanged.');
  };
  try{render()}catch(err){out(alert([err.message]))}
}

// A shot represents one camera occupying an interval on a common clock.
// Reframing and travel are tested against that camera's last release.
// The 180-degree check uses the operator's action-axis bearing.
function frameShot(d,p){
  check(camera(d)&&valid(vec(d)),'Camera missing. Assign a current camera.');
  const lens=number(p.lens,2,3000,'focal length'),sensor=number(p.sensor,1,120,'sensor width');
  const range=dist(vec(d),p.aim),width=range*sensor/lens,fov=2*Math.atan(sensor/(2*lens))/DEG;
  check(range>.1&&valid(p.aim),'Aim away from the camera.');
  const dir=unit(sub(p.aim,vec(d)));
  number(p.start,0,604800,'start');number(p.duration,.1,86400,'duration');
  number(p.speed,1,720,'pan speed');number(p.walk,.01,50,'camera speed');
  number(p.axis,-360,360,'axis');number(p.move,0,600,'travel');
  const start=vec(d),end=add(start,local(p.move,0,0,p.heading));
  check(valid(end),'Check the planned camera move.');
  check(dist(end,p.aim)>.1,'Movement ends inside target.');
  const delta=sub(end,start),rel=sub(p.aim,start),t=clamp(dot(delta,rel)/Math.max(dot(delta,delta),1e-8),0,1);
  check(dist(add(start,delta,t),p.aim)>.1,'Movement crosses the target.');
  return {start,end,width,range,fov,dir,finish:unit(sub(p.aim,end)),yaw:Math.atan2(dir[1],dir[0])/DEG,pitch:Math.asin(dir[2])/DEG};
}
function shotReview(ctx,shots){
  const cameras=scene(ctx).filter(isCamera),seen=new Map();
  const rows=[];
  for(const p of shots.slice().sort((a,b)=>a.start-b.start)){
    const d=cameras.find(d=>d.id===p.camera),previous=rows.at(-1),warnings=[];
    let frame;
    try{
      check(d,'Missing camera. Reassign this shot.');frame=frameShot(d,p);
      if(p.pose&&dist(p.pose,frame.start)>.01)warnings.push('Camera position changed');
      if(p.move>0&&d.key==='ptz-camera')warnings.push('PTZ position would move');
      if(p.duration*p.walk<p.move)warnings.push('Travel exceeds planned speed');
      if(previous?.frame&&previous.p.camera!==p.camera&&dist(previous.p.aim,p.aim)<1.5){
        const axis=local(1,0,0,p.axis);
        const facing=v=>cross(axis,sub(v,p.aim))[2];
        if(facing(previous.frame.end)*facing(frame.start)<-.001)warnings.push('Crosses action axis');
        const angle=Math.acos(clamp(dot(previous.frame.finish,frame.dir),-1,1))/DEG;
        if(angle<12&&Math.abs(Math.log(previous.frame.width/frame.width))<.14)warnings.push('Similar consecutive framing');
      }
      const prior=seen.get(p.camera);
      if(prior){
        const gap=p.start-prior.free;
        const motion=dist(prior.frame.end,frame.start)/p.walk;
        const pan=Math.acos(clamp(dot(prior.frame.finish,frame.dir),-1,1))/DEG/p.speed;
        if(gap<0)warnings.push('Camera double-booked');
        else if(Math.max(motion,pan)>gap+1e-7)warnings.push('Reset needs '+Math.max(motion,pan).toFixed(1)+' s');
      }
      const free=p.start+p.duration;
      if(!prior||prior.free<=free)seen.set(p.camera,{frame,free});
    }catch(err){warnings.push(err.message)}
    rows.push({p,d,frame,warnings});
  }
  return rows;
}
function shotUI(ui){
  const {ctx,body,saved,selected,act,q,u,lu,fmt,panel,note,button,text,number:num,group,select,stats,length,alert}=ui;
  const cameras=scene(ctx).filter(isCamera),items=roomShapes(ctx),goals=aims(ctx,items),shots=saved('shots');
  const old=shots.find(s=>s.id===selected),sorted=shotReview(ctx,shots);
  const picker=select('selection','Shot',[['','New shot'],...sorted.map(({p},i)=>[p.id,(i+1)+' • '+p.name])],old?.id||'');
  if(!cameras.length&&!old){
    body.innerHTML=panel('Camera positions',picker+note('Add a camera to the room and refresh before planning a shot.'));return;
  }
  const names=cameras.map(d=>[d.id,nm(d)]);
  if(old&&!cameras.some(d=>d.id===old.camera))names.push([old.camera,'Missing • reassign']);
  const a=old?.aim||goals[0]&&vec(goals[0])||[0,0,1.55];
  function table(rows){
    return rows.length?'<div class="eng-table"><table><thead><tr><th>Shot</th><th>Start</th><th>Camera</th><th>Lens</th><th>Checks</th></tr></thead><tbody>'+
      rows.map(({p,d,warnings},i)=>{
        const k='shot'+i;act[k]=()=>ui.focus(p.id);
        return '<tr><td>'+button(k,(i+1)+' • '+p.name,'small')+'</td><td>'+fmt(p.start)+' s</td><td>'+ui.e(d?nm(d):'Missing')+'</td><td>'+fmt(p.lens)+' mm</td><td class="sp-feedback">'+ui.e(warnings.join(' • ')||'—')+'</td></tr>';
      }).join('')+'</tbody></table></div>':note('Save shots to build the numbered list.');
  }
  ui.split(panel('Camera and cue',picker+group(text('name','Shot title',old?.name||'Shot '+(shots.length+1)),select('camera','Camera',names,old?.camera))+
    group(num('start','Start (s)',old?.start??Math.max(0,...shots.map(s=>s.start+s.duration))),num('duration','Duration (s)',old?.duration??10),
      num('lens','Lens (mm)',old?.lens??35),num('sensor','Sensor width (mm)',old?.sensor??36))+
    select('anchor','Copy aim from',[['','Manual aim'],...goals.map((p,i)=>[String(i),p.name])],'')+
    group(...['X','Y','Z'].map((k,i)=>length('p'+i,'Aim '+k,a[i])))+
    group(length('move','Travel',old?.move||0),num('heading','Move heading (°)',old?.heading??0),num('axis','Action axis (°)',old?.axis??90),
      num('speed','Reframe (°/s)',old?.speed??40),num('walk','Travel speed (m/s)',old?.walk??1))+
    text('instructions','Operator instructions',old?.instructions||'',500)+
    row(button('preview','Preview','primary'),button('save','Save shot'),old?button('remove','Delete shot'):'',button('csv','Shot list CSV'))),
    result(ui,'16:9 framing')+panel('Shooting order',table(sorted)+note('Axis is measured from room +X toward +Y. Reposition checks use the time since this camera was released. Add time for lens, focus and operator resets.')));
  watch(ui,'anchor',()=>{
    const s=ui.read().anchor;if(!s)return;
    vec(goals[+s]).forEach((value,i)=>q('[name=p'+i+']').value=u.to(value,'length',5));
    run(false);
  });
  const run=commit=>{
    const v=ui.read(),d=cameras.find(d=>d.id===v.camera);
    check(d,'Select a camera.');
    const p={id:old?.id||'preview',name:name(v.name),instructions:v.instructions,camera:v.camera,pose:vec(d),aim:[0,1,2].map(i=>u.from(v['p'+i],'length')),
      start:v.start,duration:v.duration,lens:v.lens,sensor:v.sensor,speed:v.speed,walk:v.walk,axis:v.axis,heading:number(v.heading,-360,360,'move heading'),move:u.from(v.move,'length')};
    const f=frameShot(d,p),all=shots.filter(s=>s.id!==p.id).concat(p);
    const {warnings}=shotReview(ctx,all).find(r=>r.p.id===p.id);
    const hits=analysis().sightlines([point(f.start),point(f.end)],point(p.aim),items.filter(b=>b.id!==p.camera&&b.kind!=='Keep clear'&&!screen(scene(ctx).find(x=>x.id===b.id)||{})),0);
    if(hits.some(h=>h.blocker))warnings.push('Framing check • '+[...new Set(hits.map(x=>x.blocker).filter(Boolean))].join(', '));
    ui.out(stats(['Frame width',u.fmt(f.width,'length')],['Field of view',fmt(f.fov,1)+'°'],['Pan',fmt(f.yaw,1)+'°'],['Tilt',fmt(f.pitch,1)+'°'])+
      canvas('Planned camera framing')+(p.move?'<label data-keep-result class="field">Move progress<input type="range" min="0" max="100" value="0" data-move></label>':'')+alert(warnings)+
      note('Camera anchor used as lens center. Aim stays fixed during a linear move. Verify placement, path and actual lens on site.'));
    const c=q('.eng-result canvas'),slider=q('[data-move]');
    const render=t=>{
      const origin=add(f.start,sub(f.end,f.start),t);
      const view=makeProjection(origin,p.aim,f.fov,c.width,c.height);
      drawRoom(c,view,items.filter(b=>b.id!==p.camera&&b.kind!=='Keep clear'),{
        framing:true,title:nm(d)+'    /    '+p.lens+' mm     /     '+u.fmt(dist(origin,p.aim),'length')+'     /     '+fmt(p.start+t*p.duration,1)+' s'});
    };
    render(0);if(slider)slider.oninput=()=>render(+slider.value/100);
    if(commit){
      check(all.length<=600,'Save up to 600 shots.');
      if(!old)p.id=ctx.uid();
      ui.write({shots:all});ui.focus(p.id);ui.message('Shot saved. Camera output remains unchanged.');
    }
  };
  act.preview=()=>run(false);act.save=()=>run(true);
  act.remove=()=>{ui.write({shots:shots.filter(s=>s.id!==old.id)});ui.focus('')};
  act.csv=()=>ctx.csv('Camera-shots.csv',[['#','Title','Camera','Start s','Duration s','Lens mm','Sensor mm','Aim X m','Aim Y m','Aim Z m','Move m','Heading deg','Width m','Pan deg','Tilt deg','Instructions','Review'],
    ...sorted.map(({p,d,frame:f,warnings},i)=>[i+1,p.name,d?nm(d):'Missing',p.start,p.duration,p.lens,p.sensor,...p.aim,p.move,p.heading,f?.width,f?.yaw,f?.pitch,p.instructions,warnings.join(', ')])]);
  try{run(false)}catch(err){ui.out(alert([err.message]))}
}

// A projection is a finite pyramid from the lens to the screen corners.
// Separating axes cover both solids' face normals and edge cross-products.
const edges=[[1,2],[2,3],[3,4],[4,1],[0,1],[0,2],[0,3],[0,4]];
function projectionPyramid(id,name,lens,target,right,up){
  const verts=[lens,...[[-.5,-.5],[-.5,.5],[.5,.5],[.5,-.5]].map(([x,y])=>add(add(target,right,x),up,y))];
  check(verts.every(valid)&&Math.abs(dot(sub(lens,target),cross(right,up)))>.00001,'Review lens and screen positions for '+name+'.');
  const axes=[cross(right,up)];
  for(const [a,b] of edges.slice(0,4))axes.push(cross(sub(verts[a],lens),sub(verts[b],lens)));
  const bounds=tools().limits(verts);
  return {id,name,verts,axes,lo:bounds.lo,hi:bounds.hi,edges:edges.map(([a,b])=>sub(verts[b],verts[a])),kind:'Beam'};
}
function span(verts,axis){
  let lo=Infinity,hi=-Infinity;
  for(const p of verts){const d=dot(p,axis);lo=Math.min(lo,d);hi=Math.max(hi,d)}
  return [lo,hi];
}
function inBeam(beam,obstacle,margin=0){
  const line=Array.isArray(obstacle),a=beam.verts,b=line?obstacle:boxVerts(obstacle);
  const directions=line?[sub(b[1],b[0])]:[[obstacle.c,obstacle.s,0],[-obstacle.s,obstacle.c,0],[0,0,1]];
  const axes=beam.axes.concat(line?[]:directions);
  for(const u of directions)for(const v of beam.edges)axes.push(cross(u,v));
  for(const axis of axes){
    const length=norm(axis);if(length<1e-8)continue;
    const [l,r]=span(a,axis),[x,y]=span(b,axis);
    if(r+margin*length<x||y+margin*length<l)return false;
  }
  return true;
}
function beamsFor(ctx,notes=[]){
  const result=[],t=tools();
  for(const d of scene(ctx).filter(x=>x.key?.startsWith('screen:'))){
    const pair=t.screenPair(ctx,d.id);
    if(!pair){notes.push('Missing projector for '+nm(d));continue}
    const studyRow=list(study(ctx).projection).find(p=>p.id===d.id);
    try{
      if(studyRow){
        const o=t.optics(pair,studyRow);
        o.tiles.forEach(({source,center},i)=>result.push(projectionPyramid(d.id,nm(d)+' • '+(i+1),source,center,o.U.map(x=>x*o.imageW),o.V.map(x=>x*o.imageH))));
      }else result.push(projectionPyramid(d.id,nm(d),vec(pair.lens),vec(d),d.rightEdge?vec(d.rightEdge):local(0,d.width,0,d.yaw||0),d.upEdge?vec(d.upEdge):[0,0,d.height]));
    }catch(err){notes.push(err.message)}
  }
  return result;
}
function segmentHits(box,a,b,margin){
  const inLocal=p=>{
    const v=sub(p,box.centre);
    return {x:v[0]*box.c+v[1]*box.s,y:v[1]*box.c-v[0]*box.s,z:v[2]};
  };
  const [x,y,z]=box.half.map(n=>n+margin);
  return engineering().crosses(inLocal(a),inLocal(b),{x1:-x,x2:x,y1:-y,y2:y,z1:-z,z2:z});
}
function clashStudy(ctx,gap,rows){
  number(gap,0,5,'clearance');
  const notes=[],boxes=roomShapes(ctx),beams=beamsFor(ctx,notes),A=analysis(),hits=[],seen=new Set();
  const skip=new Set(['Furniture','Head','Audience']);
  const pool=boxes.filter(b=>!skip.has(b.kind)).sort((a,b)=>a.lo[0]-b.lo[0]);
  const collides=(a,b)=>a.lo.every((v,i)=>v<=b.hi[i]+gap&&a.hi[i]+gap>=b.lo[i]);
  const record=(kind,a,b,fix,r)=>{
    const key=JSON.stringify([kind,a.id,b.id]);if(seen.has(key))return;
    hits.push({kind,a,b,fix,r});seen.add(key);
  };
  const runRows=rows||cable().crewRows(ctx);
  let counts=0;
  const cap=()=>check(++counts<=5000000&&hits.length<3500,'Large study. Reduce clearance or compare a smaller room section.');
  for(let i=0;i<pool.length;i++){
    const a=pool[i];
    for(let j=i+1;j<pool.length;j++){
      const b=pool[j];
      if(b.lo[0]>a.hi[0]+gap)break;
      cap();
      if(a.id===b.id||!collides(a,b)||!A.overlap(a,b,'x',0,0,gap))continue;
      const physical=A.overlap(a,b,'x',0,0,-.0001);
      const deltas=a.lo.map((v,k)=>[b.hi[k]+gap-v,b.lo[k]-gap-a.hi[k]]);
      const [i,move]=deltas.flatMap((x,i)=>x.map(m=>[i,m])).sort((a,b)=>Math.abs(a[1])-Math.abs(b[1]))[0];
      const fix='Review mount or offset first envelope '+(move>=0?'+':'')+move.toFixed(3)+' m along '+'XYZ'[i];
      record(physical?'Overlap':'Gap',a,b,fix);
    }
  }
  for(const beam of beams)for(const b of pool){
    cap();if(b.id.split(' / ')[0]===beam.id||!collides(beam,b)||!inBeam(beam,b,gap))continue;
    record('Projection',beam,b,'Review lens position and rerun Projection');
  }
  for(const {r,g} of runRows){
    if(g.invalid||g.provisional||!g.points?.length){notes.push('Reconnect '+(r.name||r.id)+' before checking.');continue}
    const line={name:r.name||r.id,id:r.id,kind:'Cable',points:g.points.map(vec)};
    const box=tools().limits(line.points);
    for(const b of [...pool,...beams]){
      cap();if(b.id===r.from?.id||b.id===r.to?.id||!collides(box,b))continue;
      for(let k=1;k<line.points.length;k++){
        cap();const a=line.points[k-1],end=line.points[k];
        if(!(b.verts?inBeam(b,[a,end],gap):segmentHits(b,a,end,gap)))continue;
        record('Cable',line,b,r.wallPlan?'Review LED wiring':'Preview alternate path',r);break;
      }
    }
  }
  return {hits,notes,boxes:pool,beams,rows:runRows};
}
function alternate(ctx,r,gap,height,proposal=null){
  check(!r.wallPlan,'Use LED wiring to edit a cabinet chain.');
  const existing=list(study(ctx).routes).find(v=>v.id===r.id);
  const cfg={id:r.id,name:r.name||r.id,loop:r.loop||0,slack:r.slack||0,separation:existing?.separation||0,
    clearance:Math.max(.002,gap+.002),turn:existing?.turn??.5,scene:true,perimeter:existing?.perimeter??true,height};
  // The existing router knows room solids and zones. Include conservative
  // footprints for projected light, traced walls and otherwise missing bodies.
  const extra=roomShapes(ctx).filter(b=>['Trace','Hoist','Camera','Projector','Light'].includes(b.kind)).concat(beamsFor(ctx))
    .filter(b=>b.id!==r.from?.id&&b.id!==r.to?.id)
    .map(b=>({name:b.name,type:'Obstacle',...point(add(b.lo,sub(b.hi,b.lo),.5)),
      dx:Math.max(.001,b.hi[0]-b.lo[0]),dy:Math.max(.001,b.hi[1]-b.lo[1]),dz:Math.max(.001,b.hi[2]-b.lo[2]),loss:0}));
  const temp={...ctx,state:{...ctx.state,engineering:{...study(ctx),zones:[...list(study(ctx).zones),...extra]}}};
  const e=engineering(),result=e.route(temp,cfg);
  const checkRow=clashStudy(ctx,gap,[result.preview]);
  check(!checkRow.hits.some(h=>h.kind==='Cable'),'Proposed route still intersects equipment. Change the height or endpoints.');
  if(proposal){
    e.applyRoute(temp,cfg,proposal);
    ctx.state.cable=temp.state.cable;
  }
  return {cfg,result};
}
function clashUI(ui){
  const {ctx,body,act,read,stats,button,panel,length,note,alert,group,u,fmt,q,select}=ui;
  const v=ui.db().coordination||{};
  body.innerHTML=panel('Coordination review',group(length('gap','Equipment gap',v.gap??.08),length('height','New cable height',v.height??0),
    select('filter','Show',['All','Overlap','Gap','Cable','Projection'],'All'))+
    row(button('run','Check room','primary'),button('save','Save settings'),button('csv','Findings CSV'),button('paths','Cable paths'))+
    '<div class="eng-result"></div>');
  act.paths=()=>ctx.go('cable');
  function run(commit){
    const initial=read(),gap=number(u.from(initial.gap,'length'),0,5,'gap'),height=number(u.from(initial.height,'length'),-1000,1000,'height');
    const result=clashStudy(ctx,gap),{boxes,beams,hits,rows}=result;
    const filtered=hits.filter(h=>initial.filter==='All'||initial.filter===h.kind);
    const unchanged=()=>check(JSON.stringify(read())===JSON.stringify(initial),'Refresh this review after changing settings.');
    function render(i=0,proposal=null){
      const hit=filtered[i],run=hit?.r,err=proposal?.preview.lines.some(c=>c.level==='error');
      const actions=run&&!run.wallPlan?button('solve','Propose reroute','primary'):'';
      const suggestion=!proposal?'':stats(['Current',u.fmt(proposal.old.route,'length')],['Proposed',u.fmt(proposal.preview.g.route,'length')],['Required',u.fmt(proposal.preview.g.need,'length')])+
        note('Green proposal replaces intermediate bends and follow points. Original endpoints, labels and service types remain. Check physical clearance before routing.')+
        (err?alert(['Resolve cable stock errors before applying.']):button('apply','Apply reroute','primary'));
      const start=Math.floor(i/70)*70;
      const table=filtered.slice(start,start+70).map(({a,b,kind},index)=>{
        const id='pick'+(index+start);act[id]=()=>render(index+start);
        return '<tr '+(index+start===i?'class="sp-selected"':'')+'><td>'+button(id,(index+start+1)+' • '+kind,'small')+'</td><td>'+ui.e(a.name)+'</td><td>'+ui.e(b.name)+'</td></tr>';
      }).join('');
      const summary=stats(['Bodies',boxes.length],['Projectors',beams.length],['Cable runs',rows.length],['Findings',hits.length])+
        (result.notes.length?alert(result.notes.slice(0,5)):'');
      const control=filtered.length>70?row(button('prev','Previous page'),note((1+start)+' – '+Math.min(start+70,filtered.length)+' of '+filtered.length),button('next','Next page')):'';
      const focus=hit?'<div class="eng-split"><div>'+control+
          '<div class="eng-table"><table><thead><tr><th>Check</th><th>First</th><th>Second</th></tr></thead><tbody>'+table+'</tbody></table></div>'+
          note(hit.fix)+actions+'</div><div>'+canvas('Equipment conflict in 3D')+suggestion+'</div></div>':
          note('No findings for this filter. Check the scope and assumptions before installation.');
      ui.out(summary+focus+note('Planning envelopes include traced walls, PA, stage, truss, camera, hoists, projector beams and paths. Connected parts may intentionally touch. Furniture, individual seats, unloaded geometry and unknown sizes need field review.')+
        note('Default dimensions where missing, depth × width × height in meters • camera 0.55 × 0.32 × 0.36, hoist 0.45 × 0.30 × 0.55, fixture 0.35 × 0.35 × 0.50, projector 0.60 × 0.55 × 0.35.'));
      if(!hit)return;
      const {a,b}=hit;
      const solids=boxes.filter(x=>x.id===a.id||x.id===b.id);
      const beam=[a,b].find(x=>x.verts),faces=[],links=[];
      if(beam){
        for(const [j,k] of edges.slice(0,4))faces.push({verts:[beam.verts[0],beam.verts[j],beam.verts[k]],color:'#40b3fb',alpha:.25,stroke:'#65d1ff'});
      }
      function wire(points,color){
        for(let k=1;k<points.length;k++)links.push({a:points[k-1],b:points[k],color,thickness:5});
      }
      if(a.points)wire(a.points,'#ffb14d');
      if(proposal)wire(proposal.preview.g.points.map(vec),'#6fffb7');
      const bounds=tools().limits([...solids.flatMap(boxVerts),...links.flatMap(l=>[l.a,l.b]),...beam?.verts||[]]);
      const eye=add(bounds.center,[-1.08,-.82,.92],Math.max(1,norm(bounds.size)));
      drawRoom(q('.eng-result canvas'),makeProjection(eye,bounds.center,65,1152,648),solids,{links,faces,highlight:b.id,title:a.name+'     /     '+b.name});
      act.prev=()=>render(Math.max(0,start-70));act.next=()=>render(start+70>=filtered.length?start:start+70);
      act.solve=()=>{unchanged();render(i,alternate(ctx,run,gap,height).result)};
      act.apply=()=>{
        unchanged();
        check(proposal,'Preview a reroute first.');
        const {cfg,result}=alternate(ctx,run,gap,height,proposal);
        cfg.basis=JSON.stringify([result.preview.g.points,result.preview.g.need,study(ctx).zones||[]]);
        ui.write({routes:[...ui.saved('routes').filter(r=>r.id!==run.id),cfg]});
        runAgain();ui.message('Cable path updated. Check lengths, inventory and paperwork before saving the room.');
      };
    }
    const runAgain=()=>run(false);
    render();
    if(commit){ui.write({coordination:{gap,height}});ui.message('Settings saved. Findings recalculate on each visit.')}
    act.csv=()=>ctx.csv('Coordination.csv',[['Type','First','ID','Second','ID','Suggested review','Gap m'],...hits.map(h=>[h.kind,h.a.name,h.a.id,h.b.name,h.b.id,h.fix,gap]),...result.notes.map(n=>['Scope',n])]);
  }
  act.run=()=>run(false);act.save=()=>run(true);
  try{run(false)}catch(err){ui.out(alert([err.message]))}
}
function review(ctx,warn){
  const db=study(ctx);
  for(const p of list(db.traces)){
    const source=list(db.surveys).find(s=>s.id===p.scan);
    if(!source||signature(source)!==p.source)warn(p.name+' • Registration changed or missing. Check trace alignment.');
    tracePoints(p);
  }
  for(const p of list(db.faultStudies)){
    const d=scene(ctx).find(x=>x.id===p.id&&led(x));
    if(!d||p.basis!==signature(ledPlan(ctx,d).map(t=>[t.label,t.primary,t.seq,t.backup])))warn(p.name+' • Recheck cabinet failures after wall or wiring changes.');
  }
  for(const r of shotReview(ctx,list(db.shots)))if(r.warnings.length)warn(r.p.name+' • '+r.warnings.join(', '));
}
const labels={tracing:'Scan tracing',seatview:'Seat view',faults:'LED failures',shotlist:'Shot planner',clashes:'Clash review'};
const api={labels,review,fitCloud,tracePoints,roomShapes,makeProjection,sightTargets,lightEstimate,ledPlan,ledQuad,faultState,frameShot,shotReview,projectionPyramid,inBeam,segmentHits,clashStudy,alternate,
  render:ui=>({tracing:traceUI,seatview:seatUI,faults:faultUI,shotlist:shotUI,clashes:clashUI})[ui.mode](ui)};
root.TSAVSpatial=api;
if(typeof module!=='undefined')module.exports=api;
})(typeof window==='undefined'?globalThis:window);
