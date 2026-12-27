// Planning studies use room coordinates and SI internally. Each worksheet is
// opt-in. No calculations issue device commands or change the warehouse.
(function(root){
'use strict';
const get=(name,file)=>root['TSAV'+name]||require('./'+file+'.js');
const list=x=>Array.isArray(x)?x:[], clamp=(x,a,b)=>Math.min(b,Math.max(a,x));
const finite=Number.isFinite, rad=Math.PI/180;
const e=x=>String(x??'').replace(/[<>&"']/g,v=>({'<':'&lt;','>':'&gt;','&':'&amp;','"':'&quot;',"'":'&#39;'}[v]));
const fmt=(v,n=2)=>finite(v)?Number(v.toFixed(n)):'—';
const req=(ok,m)=>{if(!ok)throw Error(m)};
const check=(n,a,b,name)=>{req(finite(n)&&n>=a&&n<=b,'Check '+name+'.');return n};
const title=d=>d?.name||d?.key||d?.id||'Missing';
const sources=['Manufacturer','Measured','Estimated'];
const keyOf=x=>JSON.stringify(x);
const data=ctx=>ctx.state.engineering||{};
const records=(db,name)=>list(db[name]);
const by=(db,name,id)=>records(db,name).find(x=>x.id===id);
const audio=ctx=>ctx.scene.devices.filter(d=>d.speaker&&d.cabinets?.length);
const lookup=(obs,id)=>obs.find(x=>x.id===id);
const xyz=p=>[p.x,p.y,p.z];
const distance=(a,b)=>Math.hypot(a.x-b.x,a.y-b.y,a.z-b.z);
function proof(config){
  req(sources.includes(config.kind),'Choose the data origin.');
  req(config.kind==='Estimated'||String(config.source||'').trim(),'Identify a data sheet and revision, or a field test and date.');
}
function confidence(v){return !v?'Unclassified':v.kind+(v.source?' · '+v.source:'')}
function evidence(ctx,key,field,value){
  const record=by(data(ctx),'notes',keyOf([key,field]));
  return !record?'Unclassified':record.value!==value?'Changed · review':confidence(record);
}
function validZone(z){
  req(z&&['Wall','Balcony','Audience','Obstacle','Tray','Ramp','Keep clear'].includes(z.type),'Unknown zone.');
  req(typeof z.name==='string'&&z.name.trim(),'Name the zone.');
  xyz(z).forEach(v=>check(v,-100000,100000,'zone center'));
  [z.dx,z.dy,z.dz].forEach(v=>check(v,.001,100000,'zone dimensions'));
  check(z.loss,0,160,'insertion loss');
  return z;
}
function bounds(z,pad=0){
  validZone(z);
  return {x1:z.x-z.dx/2-pad,x2:z.x+z.dx/2+pad,y1:z.y-z.dy/2-pad,y2:z.y+z.dy/2+pad,
    z1:z.z-z.dz/2-pad,z2:z.z+z.dz/2+pad};
}
function crosses(a,b,r){
  let start=0,end=1;
  for(const k of ['x','y','z']){
    const move=b[k]-a[k],lo=r[k+'1'],hi=r[k+'2'];
    if(Math.abs(move)<1e-9){if(a[k]<lo||a[k]>hi)return false;continue}
    const t=(lo-a[k])/move,u=(hi-a[k])/move;
    start=Math.max(start,Math.min(t,u));end=Math.min(end,Math.max(t,u));
    if(start>end)return false;
  }
  return start<1-1e-7&&end>1e-7;
}

// One measured point-source response per cabinet, modelled at band centres.
// The horizontal and vertical pattern is a smooth fit through the -6 dB points.
// Tones sum complex pressures; independent feeds sum mean-square pressures.
function bands(text){
  const rows=String(text||'').trim().split(/\r?\n/).map(s=>s.trim().split(/[\s,;]+/).map(Number));
  req(rows.length<=64&&new Set(rows.map(r=>r[0])).size===rows.length,'Use up to 64 unique frequencies.');
  for(const row of rows){
    req(row.length===6,'Each response row needs Hz, dB SPL, H°, V°, phase° and air loss dB/m.');
    const [f,s,h,v,p,loss]=row;
    check(f,10,40000,'frequency');check(s,-80,200,'reference SPL');
    check(h,1,360,'horizontal pattern');check(v,1,360,'vertical pattern');
    check(p,-3600,3600,'phase');check(loss,0,10,'air loss');
  }
  return rows;
}
function sourceProfile(s){
  proof(s);check(s.delay,0,60000,'delay');check(s.gain,-120,60,'gain');check(s.reference,.01,1000,'reference distance');
  return bands(s.response);
}
function modelSound(ctx,hz,options){
  const devices=audio(ctx),configured=records(data(ctx),'speakers');
  const sources=[],missing=[];
  for(const s of configured){
    const d=lookup(devices,s.id);
    if(!d||!s.on)continue;
    req(s.key===d.key,title(d)+' changed model. Resave the response.');
    const row=sourceProfile(s).find(r=>r[0]===hz);
    if(!row){missing.push(title(d));continue}
    for(const b of d.cabinets)sources.push({b,s,row});
  }
  req(!missing.length,'Add this frequency to all enabled profiles. Missing on '+missing.join(', '));
  req(sources.length,'Save and enable a speaker response first.');
  check(options.speed,250,400,'speed of sound');check(options.eye,0,10,'listener height');
  check(options.scenic,0,160,'scenic loss');check(options.venue,0,160,'venue loss');
  const zones=records(data(ctx),'zones').filter(z=>z.loss>0).map(z=>({...z,r:bounds(z)}));
  return {sources,zones,hz,options};
}
function pressure(emitter,p,speed,loss=0){
  const {b,s,row:[f,db,h,v,phase,air]}=emitter;
  const dx=b.x-p.x,dy=b.y-p.y,dz=b.z-p.z;
  const range=Math.hypot(dx,dy,dz);
  const yaw=Math.atan2(dy,dx)/rad-(b.yaw||0);
  const az=Math.acos(clamp(Math.cos(yaw*rad),-1,1))/rad;
  const el=Math.atan2(dz,Math.hypot(dx,dy))/rad-(b.tilt||0);
  const attenuation=Math.min(120,6*((h===360?0:(2*az/h)**2)+(v===360?0:(2*el/v)**2)));
  const travel=range/speed+s.delay/1000;
  const level=db+s.gain-20*Math.log10(Math.max(range,s.reference)/s.reference)-Math.max(0,range-s.reference)*air-attenuation-loss;
  return {amplitude:10**(level/20),angle:phase*rad-2*Math.PI*f*travel,travel,level,near:range<s.reference};
}
function listeners(ctx,eye){
  const seats=get('Analysis','analysis').seatList(ctx.scene.devices);
  if(seats.length)return seats.map(p=>({...p,z:p.z+eye,label:[p.section,p.row,p.seat].filter(Boolean).join(' / ')}));
  const r=ctx.scene.room||{};
  req(r.depth>0&&r.width>0,'Add seating or set room dimensions.');
  return Array.from({length:24*16},(_,i)=>({
    x:(r.cx||0)+r.depth*((Math.floor(i/16)+.5)/24-.5),y:(r.cy||0)+r.width*((i%16+.5)/16-.5),
    z:eye,label:'Grid '+(i+1)
  }));
}
async function sound(ctx,model,mesh=false,progress=()=>{},samples=null){
  const {sources,zones,hz,options:o}=model;
  const A=get('Analysis','analysis'),points=samples||listeners(ctx,o.eye);
  req(sources.length*points.length<=4000000,'Use fewer sources per pass for this audience.');
  const items=o.scenic?A.shapes(ctx.scene.devices.filter(d=>!d.speaker)):[];
  const result=points.map(p=>({...p,re:0,im:0,energy:0,first:Infinity,near:0,blocked:0,inside:0,contributors:0}));
  for(const [n,emitter] of sources.entries()){
    const {b}=emitter;
    progress(n,sources.length);
    if(n%4===0)await new Promise(done=>setTimeout(done,0));
    const scenic=items.length?A.sightlines(points,b,items,0):[];
    const hits=[];
    if(mesh)for(let i=0;i<points.length;i+=512){
      const eyes=points.slice(i,i+512).map(({x,y,z})=>({x,y,z}));
      const r=await ctx.venueTrace({x:b.x,y:b.y,z:b.z,eyes});
      req(r.parts&&r.hits?.length===eyes.length,'Venue trace unavailable. Verify imported collision geometry.');
      hits.push(...r.hits);
    }
    for(const [i,p] of result.entries()){
      let loss=scenic[i]?.blocker?o.scenic:0;
      if(hits[i]<1)loss+=o.venue;
      for(const z of zones)if(crosses(b,p,z.r))loss+=z.loss;
      const {amplitude:a,angle,travel,near,level}=pressure(emitter,p,o.speed,loss);
      p.re+=a*Math.cos(angle);p.im+=a*Math.sin(angle);p.energy+=a*a;
      p.first=Math.min(p.first,travel*1000);p.near+=Number(near);p.blocked+=Number(loss>0);
      if(p.peak==null||level>p.peak)p.peak=level;
      if(level>=o.threshold)p.contributors++;
    }
  }
  return result.map(p=>{
    const sum=10*Math.log10(Math.max(1e-16,p.energy)),tone=20*Math.log10(Math.max(1e-8,Math.hypot(p.re,p.im)));
    return {...p,hz,sum,tone,interference:tone-sum,level:o.coherent?tone:sum};
  });
}

// Constant-EI continuous beam with vertical, level simple supports. Force
// method using the two outer picks as the primary structure. Two Gauss
// points per interval integrate each M*m polynomial exactly for patch UDLs.
function linear(matrix,rhs){
  const n=rhs.length,a=matrix.map((r,i)=>[...r,rhs[i]]);
  for(let k=0;k<n;k++){
    let p=k;
    for(let j=k+1;j<n;j++)if(Math.abs(a[j][k])>Math.abs(a[p][k]))p=j;
    [a[k],a[p]]=[a[p],a[k]];
    const scale=a[k][k];
    req(Math.abs(scale)>1e-10,'Unstable pickup spacing. Request engineering review.');
    for(let j=k;j<=n;j++)a[k][j]/=scale;
    for(let i=0;i<n;i++)if(i!==k){
      const t=a[i][k];for(let j=k;j<=n;j++)a[i][j]-=t*a[k][j];
    }
  }
  return a.map(r=>r[n]);
}
function beam(length,picks,points=[],strips=[]){
  check(length,.01,10000,'span');
  const order=picks.map((x,i)=>({x:check(x,0,length,'station'),i})).sort((a,b)=>a.x-b.x);
  req(order.length>=2&&order.length<=48,'Use 2 to 48 pickups.');
  req(order.every((p,i)=>!i||p.x-order[i-1].x>.001),'Use distinct pickup stations.');
  const left=order[0].x,right=order.at(-1).x,sp=right-left;
  const lines=strips.map(({a,b,q})=>{
    check(a,0,length,'start');check(b,0,length,'end');check(q,0,1e7,'distributed load');
    req(b>a,'The end station must follow the start.');return {a,b,q};
  });
  const masses=[...points,...lines.map(({a,b,q})=>({x:(a+b)/2,m:(b-a)*q}))];
  let sum=0,moment=0;
  for(const {x,m} of masses){sum+=check(m,0,1e8,'mass');moment+=m*check(x,0,length,'point station')}
  const primary=(moment-left*sum)/sp;
  const dx=(x,a)=>Math.max(0,x-a);
  const actions=x=>{
    let M=(sum-primary)*dx(x,left)+primary*dx(x,right);
    for(const p of points)M-=p.m*dx(x,p.x);
    for(const {a,b,q} of lines)M-=q/2*(dx(x,a)**2-dx(x,b)**2);
    return M;
  };
  const inner=order.slice(1,-1).map(p=>p.x);
  const unit=(x,t)=>dx(x,t)-(right-t)/sp*dx(x,left)-(t-left)/sp*dx(x,right);
  const breaks=[...new Set([0,length,...picks,...points.map(p=>p.x),...lines.flatMap(s=>[s.a,s.b])])].sort((a,b)=>a-b);
  const F=inner.map(()=>inner.map(()=>0)),D=inner.map(()=>0);
  const intervals=breaks.slice(1).map((b,i)=>[breaks[i],b]);
  for(const [a,b] of intervals)for(const k of [-1,1]){
    const h=(b-a)/2,x=a+h*(1+k/Math.sqrt(3)),m=inner.map(t=>unit(x,t)),applied=actions(x);
    for(let i=0;i<m.length;i++){
      D[i]-=h*m[i]*applied;
      for(let j=0;j<m.length;j++)F[i][j]+=h*m[i]*m[j];
    }
  }
  const reactions=Array(picks.length).fill(0);
  reactions[order[0].i]=sum-primary;reactions[order.at(-1).i]=primary;
  linear(F,D).forEach((r,i)=>{
    reactions[order[i+1].i]=r;
    reactions[order[0].i]-=r*(right-inner[i])/sp;
    reactions[order.at(-1).i]-=r*(inner[i]-left)/sp;
  });
  req(reactions.every(finite)&&Math.abs(sum-reactions.reduce((a,b)=>a+b,0))<.001,'Check the support solution.');
  const M=x=>actions(x)+inner.reduce((v,t,i)=>v+reactions[order[i+1].i]*unit(x,t),0);
  let peak=0,station=0;
  for(const [a,b] of intervals){
    const l=M(a),r=M(b),mid=M((a+b)/2),A=2*(l+r-2*mid),B=r-l-A;
    const t=A?clamp(-B/(2*A),0,1):0;
    for(const x of [a,a+t*(b-a),b]){const value=M(x);if(Math.abs(value)>Math.abs(peak)){peak=value;station=x}}
  }
  return {sum,reactions,peak,station};
}
function bridle(load,angle){
  check(load,0,1e8,'support load');check(angle,.01,90,'leg angle from horizontal');
  const tension=load/(2*Math.sin(angle*rad));
  return {tension,horizontal:tension*Math.cos(angle*rad)};
}
function distribution(text,length){
  if(!String(text||'').trim())return [];
  return String(text).trim().split(/\r?\n/).map(line=>{
    const row=line.trim().split(/[ ,;]+/).map(Number);
    req(row.length===3,'Use one distribution per line. Supply start m, end m and kg/m.');
    return {a:check(row[0],0,length,'start'),b:check(row[1],0,length,'end'),q:check(row[2],.00001,1e7,'kg/m')};
  });
}
function rigStudy(t,cfg){
  req(!t.r.scaled&&!t.r.arcDeg&&Math.abs((t.r.start?.z||0)-(t.r.end?.z||0))<.001,'Use a level, straight, unscaled run.');
  req(t.items.every(i=>i.valid&&!i.missing.length)&&!t.r.incomplete&&t.structure>0,'Check component masses and load stations in Truss & motors.');
  const positions=t.picks.map(p=>p.p.station),L=t.length,lines=distribution(cfg.strips,L);
  req(lines.length<=64,'Use up to 64 load strips.');
  req(t.r.centerM==null||Math.abs(t.r.centerM-L/2)<.001,'Asymmetric truss structure requires a separate analysis.');
  const additional=lines.reduce((s,p)=>s+p.q*(p.b-p.a),0);
  const inputs=t.items.map(i=>({x:i.link.station,m:i.mass}));
  const result=beam(L,positions,inputs,[...lines,{a:0,b:L,q:t.tare/L}]);
  const warnings=[];
  const checks=t.picks.map((p,i)=>{
    const reaction=result.reactions[i],support=reaction+t.motor;
    if(reaction<-.001)warnings.push('P'+(i+1)+' would lift off. This load case is invalid.');
    if(p.wll&&support>p.wll)warnings.push('P'+(i+1)+' over motor rating including chain.');
    if(p.limit&&support>p.limit)warnings.push('P'+(i+1)+' over venue point limit.');
    let leg=null;
    if(cfg.angle&&reaction>=0){
      leg=bridle(support,cfg.angle);
      if(leg.tension>check(cfg.leg,.01,1e8,'leg limit'))warnings.push('P'+(i+1)+' exceeds entered bridle leg limit.');
    }
    return {reaction,support,leg};
  });
  let comparison='No table selected';
  if(cfg.table){
    req(cfg.source?.trim(),'Enter the manufacturer and load table revision.');
    check(cfg.span,.01,1e4,'table span');check(cfg.rating,.01,1e8,'table value');
    const centred=inputs.every(p=>Math.abs(p.x-L/2)<1e-5);
    const applicable=positions.length===2&&Math.abs(L-cfg.span)<1e-6&&positions.includes(0)&&positions.includes(L)&&
      !t.r.extraKg&&(cfg.table==='UDL'?!inputs.length&&lines.every(p=>p.a===0&&p.b===L):cfg.table==='Center'&&centred&&!lines.length);
    if(!applicable){comparison='No match for load arrangement or span';warnings.push('Manufacturer row does not match the load case.')}
    else{
      const load=cfg.table==='UDL'?additional/L:result.sum-t.tare;
      comparison=fmt(load)+' / '+cfg.rating+(cfg.table==='UDL'?' kg/m':' kg')+' payload only';
      if(load>cfg.rating)warnings.push('Manufacturer payload row exceeded.');
    }
  }
  return {...result,additional,checks,warnings,comparison};
}

// Full-load end-of-line model, lagging displacement PF. Enter hot conductor
// values. A pulse limit is always paired with a duration in the user's source.
function electricalLength(path){
  return Math.max(path.requiredM,...list(path.cables).filter(c=>services({cables:[c]}).power).map(c=>c.orderedM||0));
}
function electric(c,params,paths=[]){
  const p=params;
  req(c.valid&&!c.child&&c.amps>0&&!c.members.some(a=>a.problem),'Select an assigned, valid final circuit under Power.');
  const path=p.run?lookup(paths,p.run):null;
  req(!p.run||path&&services(path).power,'Power cable removed. Select a replacement length.');
  const length=check(path?electricalLength(path):p.length,.001,1e5,'one-way distance');
  const R=check(p.resistance,.000001,1e5,'resistance'),X=check(p.reactance,0,1e5,'reactance');
  const pf=check(p.pf,.001,1,'displacement power factor');
  const drop=(c.ref.poles===3?Math.sqrt(3):2)*c.amps*length*(R*pf+X*Math.sqrt(1-pf**2))/1000;
  const total=drop+check(p.upstream,0,c.volts,'upstream loss'),pct=total*100/c.volts;
  const limit=Math.min(check(p.limit,.01,1e6,'circuit cap'),check(p.connector,.01,1e6,'connector limit'),c.limit);
  const pulse=c.amps*check(p.factor,1,10000,'simultaneous surge ratio');
  check(p.duration,.001,60000,'surge duration');
  const warnings=[];
  if(pct>check(p.maxDrop,.001,100,'allowed drop'))warnings.push('Voltage drop exceeds the study target.');
  if(c.amps>limit)warnings.push('Assigned load exceeds the breaker, conductor cap or connector limit.');
  if(pulse>check(p.surge,.01,1e8,'permitted surge'))warnings.push('Inrush exceeds the entered pulse limit at '+p.duration+' ms.');
  return {length,drop,total,pct,volts:c.volts-total,amps:c.amps,limit,pulse,warnings};
}

function services(run){
  const power=c=>['ac','pc','true1','soc'].includes(c.profile)||/power/i.test(c.signal||'');
  return {power:list(run.cables).some(power),signal:list(run.cables).some(c=>!power(c))};
}
function between(a,x,b){return x>a+1e-7&&x<b-1e-7}
function inside(p,b){return between(b.x1,p.x,b.x2)&&between(b.y1,p.y,b.y2)}
// Rectilinear shortest path with an incoming direction per vertex. The grid
// splits at all barrier and tray edges, so a mid-edge check cannot skip a
// thin wall. Every obstacle and each vertical drop is checked before applying.
function shortest(start,end,bounds,blocks,ways,options){
  const {x1,x2,y1,y2}=bounds;
  req([start,end].every(p=>p.x>=x1&&p.x<=x2&&p.y>=y1&&p.y<=y2),'An endpoint is outside the room.');
  for(const p of [start,end]){
    const hit=blocks.find(b=>inside(p,b));
    req(!hit,'Blocked endpoint at '+hit?.name+'. Adjust the drop, height or exclusion.');
  }
  const coords=(k,lo,hi)=>[...new Set([lo,hi,start[k],end[k],...blocks.flatMap(r=>[r[k+'1'],r[k+'2']]),...ways.flatMap(r=>[r[k+'1'],r[k+'2'],(r[k+'1']+r[k+'2'])/2])])]
    .filter(x=>x>=lo&&x<=hi).sort((a,b)=>a-b);
  const xs=coords('x',x1,x2),ys=coords('y',y1,y2),W=ys.length,N=W*xs.length;
  req(N<=60000&&N*(blocks.length+ways.length)<=15000000,'Too many obstacles at this height. Simplify zones or split the run.');
  const index=p=>xs.indexOf(p.x)*W+ys.indexOf(p.y);
  const point=i=>({x:xs[Math.floor(i/W)],y:ys[i%W],z:options.height});
  const prev=new Int32Array(N*2).fill(-1),cost=new Float64Array(N*2).fill(Infinity);
  const queue=[];
  function put(id,val){
    let k=queue.length;
    while(k&&queue[(k-1)>>1].val>val){queue[k]=queue[(k-1)>>1];k=(k-1)>>1}
    queue[k]={id,val};
  }
  function pop(){
    const a=queue[0],last=queue.pop();
    if(queue.length){
      let k=0;
      while(k*2+1<queue.length){
        let i=k*2+1;
        if(i+1<queue.length&&queue[i+1].val<queue[i].val)i++;
        if(queue[i].val>=last.val)break;
        queue[k]=queue[i];k=i;
      }
      queue[k]=last;
    }
    return a;
  }
  for(let i=0;i<2;i++){const first=index(start)*2+i;cost[first]=0;put(first,0)}
  const target=index(end);
  while(queue.length){
    const {id,val}=pop();
    if(val>cost[id])continue;
    const i=id>>1;
    if(i===target){
      const path=[];
      for(let k=id;k>=0;k=prev[k]){
        const p=point(k>>1),a=path.at(-1),b=path.at(-2);
        if(a&&b&&((a.x===p.x&&b.x===p.x)||(a.y===p.y&&b.y===p.y)))path.pop();
        path.push(p);
      }
      return path.reverse();
    }
    const a=point(i);
    for(const [j,dir] of [[i+W,0],[i-W,0],[i+1,1],[i-1,1]]){
      if(j<0||j>=N||dir&&Math.floor(i/W)!==Math.floor(j/W))continue;
      const b=point(j),mid={x:(a.x+b.x)/2,y:(a.y+b.y)/2};
      if(blocks.some(r=>inside(mid,r)))continue;
      const way=ways.some(r=>inside(mid,r)),edge=Math.min(mid.x-x1,x2-mid.x,mid.y-y1,y2-mid.y);
      const factor=way?.45:options.perimeter&&edge>.6?1.7:1;
      const next=val+distance(a,b)*factor+(dir!==(id&1)?options.turn:0),key=j*2+dir;
      if(next<cost[key]){cost[key]=next;prev[key]=id;put(key,next)}
    }
  }
  throw Error('No route through the current exclusions. Split the run or choose another height.');
}
function route(ctx,cfg,reviewRows){
  const C=get('Cable','cable'),r=ctx.scene.room;
  req(r?.width>0&&r?.depth>0,'Set room dimensions first.');
  const rows=reviewRows||C.crewRows(ctx),row=rows.find(o=>o.r.id===cfg.id);
  req(row&&!row.g.invalid&&!row.g.provisional,'Reconnect or confirm both endpoints under Cable paths.');
  const active=row.r,{a,b}=row.g;
  req(!active.wallPlan,'Use the LED wiring editor for panel chains.');
  const z=check(cfg.height,-1000,1000,'route height'),pad=check(cfg.clearance,.001,100,'clearance');
  check(cfg.separation,0,100,'separation');check(cfg.loop,0,10000,'end loop');check(cfg.slack,0,500,'slack');check(cfg.turn,0,100,'turn cost');
  const type=services(active);
  req(!cfg.separation||!type.signal||!type.power,'Split the mixed power and signal run before enforcing separation.');
  const cx=r.cx||0,cy=r.cy||0;
  const room={x1:cx-r.depth/2+pad,x2:cx+r.depth/2-pad,y1:cy-r.width/2+pad,y2:cy+r.width/2-pad};
  const blocks=[],ways=[];
  function add(name,h,way=false){
    if(h.x2<room.x1||h.x1>room.x2||h.y2<room.y1||h.y1>room.y2)return;
    if(!way)for(const p of [a,b])if(inside(p,h)&&Math.min(p.z,z)<h.z2&&Math.max(p.z,z)>h.z1)
      throw Error('Vertical drop intersects '+name+'. Adjust the drop or route constraints.');
    if(z>=h.z1&&z<=h.z2)(way?ways:blocks).push({...h,name});
  }
  for(const v of records(data(ctx),'zones')){
    const way=['Tray','Ramp'].includes(v.type);
    add(v.name,bounds(v,way?0:pad),way);
  }
  if(cfg.scene){
    const items=get('Analysis','analysis').shapes(ctx.scene.devices);
    for(const o of items)if(o.id!==active.from?.id&&o.id!==active.to?.id)
      add(o.name,{x1:o.lo[0]-pad,x2:o.hi[0]+pad,y1:o.lo[1]-pad,y2:o.hi[1]+pad,z1:o.lo[2]-pad,z2:o.hi[2]+pad});
  }
  if(cfg.separation)for(const {r,g} of rows){
    if(r.id===active.id)continue;
    const other=services(r);
    if(!(type.signal&&other.power||type.power&&other.signal))continue;
    for(let i=1;i<g.points.length;i++){
      const p=g.points[i-1],q=g.points[i],d=cfg.separation;
      add(r.name,{x1:Math.min(p.x,q.x)-d,x2:Math.max(p.x,q.x)+d,y1:Math.min(p.y,q.y)-d,y2:Math.max(p.y,q.y)+d,z1:Math.min(p.z,q.z)-d,z2:Math.max(p.z,q.z)+d});
    }
  }
  if(reviewRows){
    req([a,b].every(p=>p.x>=room.x1&&p.x<=room.x2&&p.y>=room.y1&&p.y<=room.y2),'Review room boundaries.');
    // Restoring the same run after another cable or stage moved must still
    // re-evaluate clearance. Touching the padded boundary is permitted.
    for(const h of blocks){
      const inset={...h,x1:h.x1+1e-7,x2:h.x2-1e-7,y1:h.y1+1e-7,y2:h.y2-1e-7};
      for(let i=1;i<row.g.points.length;i++)
        req(!crosses(row.g.points[i-1],row.g.points[i],inset),'Path intersects '+h.name+'. Preview again.');
    }
    return;
  }
  const path=shortest(a,b,room,blocks,ways,cfg);
  req(path.length>1||a.z!==b.z,'Choose distinct endpoints.');
  const run={...active,via:path.slice(1,-1),direct:false,height:z,slack:cfg.slack,loop:cfg.loop};
  const runs=ctx.state.cable.runs.map(x=>x.id===active.id?run:x);
  const test={...ctx,state:{...ctx.state,cable:{...ctx.state.cable,runs}}};
  const preview=C.crewRows(test).find(t=>t.r.id===active.id);
  req(!preview.g.invalid&&!preview.g.outside,'Route extends outside the room.');
  return {room,blocks,ways,path,old:row.g,run,preview,original:active,signature:keyOf(active)};
}
function applyRoute(ctx,cfg,proposal){
  const fresh=route(ctx,cfg);
  req(!fresh.preview.lines.some(c=>c.level==='error'),'Resolve cable errors before applying.');
  req(keyOf(fresh.run)===keyOf(proposal.run)&&keyOf(fresh.preview.g)===keyOf(proposal.preview.g)&&keyOf(fresh.original)===proposal.signature,
    'Run or room changed. Preview again.');
  ctx.state.cable={...ctx.state.cable,runs:ctx.state.cable.runs.map(x=>x.id===cfg.id?fresh.run:x)};
  return fresh;
}

function catalog(ctx){
  const out=[];
  for(const p of ctx.baseItems())for(const [field,t] of [['massKg','kg each'],['watts','W each'],['va','VA each']]){
    if(p[field]>0)out.push({id:keyOf([p.key,field]),key:p.key,field,name:title(p),value:p[field],unit:t});
  }
  return out;
}
function issues(ctx){
  const db=data(ctx),result=[];
  if(!ctx.state.engineering)return result;
  // Snapshot checks are read-only even if the inventory and panel helpers
  // would initialize missing plan fields when opened for the first time.
  const state={...ctx.state};
  if(state.power)state.power=JSON.parse(JSON.stringify(state.power));
  ctx={...ctx,state,baseItems:()=>get('Inventory','inventory').collect(ctx,false)};
  const warn=(message,level='warn')=>result.push({message,level});
  const inspect=(name,fn)=>{try{fn()}catch(err){warn(name+' · '+err.message,'error')}};
  for(const z of records(db,'zones'))inspect('Obstacles',()=>{
    validZone(z);proof(z);
    if(z.kind==='Estimated')warn(z.name+' · estimated dimensions or acoustic loss.');
  });
  for(const p of records(db,'speakers'))if(p?.on)inspect('Sound',()=>{
    sourceProfile(p);
    const current=lookup(audio(ctx),p.id);
    if(!current||current.key!==p.key)warn((p.name||'Speaker')+' · response needs review after equipment change.');
    else if(p.kind==='Estimated')warn(title(current)+' · estimated acoustic response.');
  });
  if(records(db,'rigs').length)inspect('Rigging',()=>{
    const rigs=get('Rigging','rigging').analyze(ctx).rigs;
    for(const p of db.rigs){
      const t=rigs.find(x=>x.d.id===p.id),name=p.name||'Truss';
      if(!t){warn(name+' · missing run. Remove the study.');continue}
      inspect(name,()=>{
        proof(p);
        if(p.basis!==t.basis)warn(name+' · picks or loads changed. Review the beam study.');
        if(p.kind==='Estimated')warn(name+' · estimated rigging inputs.');
        for(const w of rigStudy(t,p).warnings)warn(name+' · '+w,'error');
      });
    }
  });
  if(records(db,'circuits').length)inspect('Electrical',()=>{
    const circuits=get('Power','power').analysis(ctx).branches,paths=get('Cable','cable').paths(ctx);
    for(const p of db.circuits){
      const branch=circuits.find(x=>x.ref.id===p.id),name=p.name||'Circuit';
      if(!branch){warn(name+' · missing circuit. Remove the study.');continue}
      inspect(name,()=>{
        proof(p);
        const row=electric(branch,p,paths);
        if(p.kind==='Estimated')warn(name+' · estimated electrical inputs.');
        if(p.basis!==circuitKey(branch,row))warn(name+' · assignments or length changed. Review the study.');
        for(const w of row.warnings)warn(name+' · '+w,'error');
      });
    }
  });
  if(records(db,'notes').length)inspect('Evidence',()=>{
    const fields=new Map(catalog(ctx).map(r=>[r.id,r]));
    for(const p of db.notes){
      proof(p);
      if(fields.get(p.id)?.value!==p.value)warn(p.name+' · '+p.unit+' changed or removed. Confirm the reference.');
      else if(p.kind==='Estimated')warn(p.name+' · estimated '+p.unit+'.');
    }
  });
  if(records(db,'routes').length)inspect('Routing',()=>{
    const runs=get('Cable','cable').crewRows(ctx);
    for(const p of db.routes){
      const row=runs.find(x=>x.r.id===p.id);
      if(!row||routeKey(row.g,db)!==p.basis)warn(p.name+' · route or zones changed. Recheck the path.');
      else inspect(p.name,()=>route(ctx,p,runs));
    }
  });
  inspect('Engineering tools',()=>get('EngineeringTools','engineering-tools').review(ctx,warn));
  if(root.TSAVAV62)inspect('Room studies',()=>root.TSAVAV62.review(ctx,warn));
  if(root.TSAVAV64)inspect('A/V systems',()=>root.TSAVAV64.review(ctx,warn));
  if(root.TSAVSpatial)inspect('Spatial studies',()=>root.TSAVSpatial.review(ctx,warn));
  return result;
}
function circuitKey(b,row){return keyOf([b.volts,b.amps,b.limit,b.ref.poles,row.length,b.members.map(m=>[m.ref.key,m.ref.qty])])}
function routeKey(g,db){return keyOf([g.points,g.need,db.zones||[]])}

const labels={sound:'Sound',zones:'Obstacles',rigs:'Rigging',circuits:'Electrical',routes:'Routing',notes:'Evidence',designs:'Design options',surveys:'Survey',projection:'Projection',radio:'Wireless RF',measurements:'Measured audio',...root.TSAVAV62?.labels,...root.TSAVSpatial?.labels,...root.TSAVAV64?.labels};
const button=(act,label,tone='')=>'<button type="button" class="'+tone+'" data-eng="'+act+'">'+e(label)+'</button>';
const note=text=>'<p class="muted">'+e(text)+'</p>';
const alert=arr=>arr.map(s=>'<div class="eng-alert">'+e(s)+'</div>').join('');
const group=(...items)=>'<div class="eng-form">'+items.join('')+'</div>';
const panel=(title,body)=>'<section class="card"><h2>'+e(title)+'</h2>'+body+'</section>';
const stats=(...items)=>'<div class="eng-stats">'+items.map(([name,v])=>'<div><small>'+e(name)+'</small><strong>'+e(v)+'</strong></div>').join('')+'</div>';
const field=(name,content)=>'<label class="field">'+e(name)+content+'</label>';
const text=(k,label,v='',limit=160)=>field(label,'<input name="'+k+'" maxlength="'+limit+'" value="'+e(v)+'">');
const number=(k,label,v)=>field(label,'<input name="'+k+'" type="number" step="any" value="'+e(v)+'">');
const multi=(k,label,v,example)=>field(label,'<textarea name="'+k+'" rows="4" maxlength="12000" placeholder="'+e(example)+'">'+e(v)+'</textarea>');
const toggle=(k,label,v)=>'<label class="eng-check"><input name="'+k+'" type="checkbox" '+(v?'checked':'')+'> '+e(label)+'</label>';
const select=(k,label,options,v)=>field(label,'<select name="'+k+'">'+options.map(o=>{
  const [key,name]=Array.isArray(o)?o:[o,o];
  return '<option value="'+e(key)+'" '+(String(key)===String(v)?'selected':'')+'>'+e(name)+'</option>';
}).join('')+'</select>');
const details=(names,rows)=>'<div class="eng-table"><table><thead><tr>'+names.map(t=>'<th>'+e(t)+'</th>').join('')+'</tr></thead><tbody>'+
  rows.map(r=>'<tr>'+r.map(x=>'<td>'+e(x)+'</td>').join('')+'</tr>').join('')+'</tbody></table></div>';
const origin=p=>group(select('kind','Origin',sources,p.kind||'Estimated'),text('source','Sheet / revision or test and date',p.source));
const actions=(label,old,more='')=>'<div class="row">'+button('save',label,'primary')+more+(old?button('remove','Remove study','small'):'')+'</div>';
const part=(form,keys)=>Object.fromEntries(keys.split(' ').map(k=>[k,form[k]]));
const optionalBase='Planning study only. Review all site conditions and manufacturer limits with a qualified professional.';
function formValues(el){
  const values={};
  for(const f of el.querySelectorAll('[name]')){
    values[f.name]=f.type==='number'?(f.value===''?null:Number(f.value)):f.type==='checkbox'?f.checked:f.value.trim();
  }
  return values;
}
function routePlot(plan){
  const {room:r,ways,blocks,path,old}=plan;
  const scale=Math.min(680/(r.y2-r.y1),360/(r.x2-r.x1));
  const x=v=>360+(v-(r.y1+r.y2)/2)*scale,y=v=>200-(v-(r.x1+r.x2)/2)*scale;
  const rect=(b,color)=>'<rect x="'+x(b.y1)+'" y="'+y(b.x2)+'" width="'+((b.y2-b.y1)*scale)+'" height="'+((b.x2-b.x1)*scale)+'" fill="'+color+'"><title>'+e(b.name)+'</title></rect>';
  const line=(pts,c,dash='')=>'<polyline points="'+pts.map(p=>x(p.y)+','+y(p.x)).join(' ')+'" fill="none" stroke="'+c+'" stroke-width="3" '+dash+'/>';
  return '<svg viewBox="0 0 720 400" role="img" aria-label="Proposed cable path in plan">'+rect(r,'#243f54')+
    ways.map(b=>rect(b,'#376aaa')).join('')+blocks.map(b=>rect(b,'#883f4c')).join('')+line(old.points,'#efa552','stroke-dasharray="5 5"')+
    line(path,'#73ffe0')+[path[0],path.at(-1)].map((p,i)=>'<circle cx="'+x(p.y)+'" cy="'+y(p.x)+'" r="6" fill="'+(i?'#fff':'#79dbfb')+'"/>').join('')+'</svg>'+
    note('Top view · +X upstage · +Y right. Green proposal, dashed amber current run, red exclusions, blue trays and ramps.');
}
function soundPlot(canvas,target,rows){
  const c=canvas.getContext('2d'),bounds=key=>rows.reduce((a,r)=>[Math.min(a[0],r[key]),Math.max(a[1],r[key])],[Infinity,-Infinity]);
  const [a,b]=bounds('x'),[l,r]=bounds('y'),[min,max]=bounds('level');
  const scale=Math.min(864/Math.max(.1,r-l),480/Math.max(.1,b-a));
  const points=rows.map(p=>[450+(p.y-(l+r)/2)*scale,258-(p.x-(a+b)/2)*scale]);
  c.fillStyle='#0a1624';c.fillRect(0,0,900,520);
  for(const [i,p] of rows.entries()){
    c.fillStyle='hsl('+fmt(218-200*(p.level-min)/Math.max(max-min,1),0)+',85%,62%)';
    c.beginPath();c.arc(...points[i],clamp(194/Math.sqrt(rows.length),1.35,8),0,2*Math.PI);c.fill();
  }
  const show=i=>{
    const p=rows[i];
    target.textContent=p.label+'  ·  '+fmt(p.level,1)+' dB SPL  ·  '+fmt(p.first)+' ms earliest  ·  '+fmt(p.interference)+' dB phase change  ·  '+p.blocked+' paths attenuated';
  };
  show(rows.findIndex(p=>p.level===min));
  canvas.onpointermove=canvas.onclick=ev=>{
    const rect=canvas.getBoundingClientRect(),x=(ev.clientX-rect.left)*900/rect.width,y=(ev.clientY-rect.top)*520/rect.height;
    let best=Infinity,near=0;
    for(let i=0;i<points.length;i++){
      const dist=(points[i][0]-x)**2+(points[i][1]-y)**2;
      if(dist<best){near=i;best=dist}
    }
    show(near);
  };
}
function render(el,ctx){
  const u=get('Units','units').forScene(ctx),lu=u.suffix('length'),mu=u.suffix('mass');
  const q=s=>el.querySelector(s);
  const length=(k,label,v)=>number(k,label+' ('+lu+')',u.to(v,'length',6));
  const mass=(k,label,v)=>number(k,label+' ('+mu+')',u.to(v,'mass',5));
  const notice=(message)=>{if(q('.eng-status'))q('.eng-status').textContent=message};
  let mode=Object.hasOwn(labels,ctx.engineeringMode)?ctx.engineeringMode:'sound',selected=ctx.engineeringFocus;
  delete ctx.engineeringFocus;
  let act={},generation=0;
  const db=()=>data(ctx),saved=k=>records(db(),k);
  const write=patch=>{ctx.state.engineering={...db(),...patch};ctx.save()};
  function save(k,p,extra={}){
    const items=saved(k).slice(),index=items.findIndex(x=>x.id===p.id);
    if(index<0)items.push(p);else items[index]=p;
    write({...extra,[k]:items});
    selected=p.id;
  }
  function message(t){notice(t);ctx.toast(t)}
  function choose(k,label,items,opts={}){
    const choices=items.map(i=>[i.id,i.label]);
    if(opts.new)choices.unshift(['','+ New zone']);
    for(const p of saved(k))if(!choices.some(([id])=>id===p.id))choices.push([p.id,'Missing · '+p.name]);
    if(!choices.some(([id])=>id===selected))selected=choices[0]?.[0];
    const old=by(db(),k,selected),item=lookup(items,selected);
    if(old)act.remove=()=>{
      write({[k]:saved(k).filter(p=>p.id!==old.id)});
      if(opts.new)selected='';
      draw();message('Study removed. Room equipment and cable paths were kept.');
    };
    const chooser=choices.length?select('selection',label,choices,selected):'';
    if(!item&&!(opts.new&&selected==='')){
      q('.eng-body').innerHTML=panel(label,chooser+note(old?'This linked item is missing. Keep or remove its saved study.':opts.empty||'No available items.')+
        (old?button('remove','Remove study'):'')+(opts.link?button('go',opts.link[1]):''));
      if(opts.link)act.go=()=>ctx.go(opts.link[0]);
      return;
    }
    return {chooser,item,old,p:old||{}};
  }
  const read=()=>formValues(q('.eng-body'));
  const set=html=>{q('.eng-body').innerHTML=html};
  const out=html=>{q('.eng-result').innerHTML=html};
  const split=(left,right)=>set('<div class="eng-split"><div>'+left+'</div><div>'+right+'</div></div>');
  function soundUI(){
    const a=choose('speakers','Speaker group',audio(ctx).map(d=>({id:d.id,label:title(d)+' · '+d.qty+' cabinets',d})),{empty:'Place at least one speaker in the room.',link:['coverage','Open PA coverage']});
    if(!a)return;
    const {p,item:{d},chooser,old}=a,o=db().listening||{},presets=get('Coverage','coverage').settings(d,ctx.state.coverage||{});
    const on=saved('speakers').filter(s=>s.on&&lookup(audio(ctx),s.id));
    const rows=on.map(s=>[s.name,s.delay+' ms',s.gain+' dB',confidence(s)]);
    split(panel('Cabinet response',chooser+note('Use one row per test frequency at a known drive level and distance. All cabinets in this group share the same on-axis data. Aim comes from the room.')+
      note('PA coverage preview angles are '+fmt(presets.h)+'° × '+fmt(presets.v)+'°. Verify measured −6 dB angles at each frequency. Use 360 for omnidirectional.')+
      multi('response','Hz, SPL dB, H°, V°, phase°, air dB/m',p.response,'One line per frequency · all six values required')+
      group(length('reference','Test distance',p.reference||1),number('gain','Gain trim (dB)',p.gain??0),number('delay','Delay (ms)',p.delay??0))+
      origin(p)+toggle('on','Include group in calculation',p.on!==false)+actions('Save response',old,button('copy','Copy to same model','small')))+
      panel('Included sources',rows.length?details(['Group','Delay','Gain','Origin'],rows):note('Save responses for every group to include. Other speakers stay silent in this study.')),
      panel('Listener map',group(number('hz','Test frequency (Hz)',o.hz||(on.length?bands(on[0].response)[0][0]:1000)),
        length('eye','Height above seat',o.eye??1.2),number('speed','Sound speed (m/s)',o.speed??343),
        number('scenic','Scenery loss per path (dB)',o.scenic??0),number('venue','Venue loss per path (dB)',o.venue??0),number('threshold','Overlap threshold (dB SPL)',o.threshold??70))+
        toggle('coherent','Sum phase-locked tones',!!o.coherent)+note('Uses saved responses only. Independent sources sum energy. Each cabinet uses spherical spreading beyond the measured distance, a smooth off-axis fit and entered air losses. This excludes reflections, diffraction and array coupling.')+
        note('Uses actual seat heights or a level room grid. Obstacles stack their entered insertion losses. Nonzero scenery and venue losses add one term each. Venue requires a mesh trace. Avoid duplicate obstacles.')+
        '<div class="row">'+button('map','Calculate map','primary')+button('zones','Edit obstacles')+'</div><div class="eng-result"></div>'));
    act.zones=()=>change('zones');
    function profile(){
      const v=read(),s={id:d.id,key:d.key,name:title(d),...part(v,'kind source gain delay response on'),reference:u.from(v.reference,'length')};
      sourceProfile(s);return s;
    }
    act.save=()=>{save('speakers',profile());draw();message('Response saved in the room plan.')};
    act.copy=()=>{
      const s=profile();
      const others=audio(ctx).filter(x=>x.id!==s.id&&s.key&&x.key===s.key&&!by(db(),'speakers',x.id));
      req(others.length,'There are no matching groups without responses.');
      const profiles=[s,...others.map(x=>({...s,id:x.id,name:title(x),delay:0,gain:0}))];
      write({speakers:[...saved('speakers').filter(p=>p.id!==s.id),...profiles]});
      draw();message('Copied response to '+others.length+' new groups. Check trims and delays.');
    };
    act.map=async()=>{
      const v=read(),params={...part(v,'hz speed scenic venue threshold coherent'),eye:u.from(v.eye,'length')};
      req(old&&Object.entries(profile()).every(([k,value])=>k==='reference'?Math.abs(value-old[k])<1e-5:value===old[k]),'Save this response before mapping.');
      check(params.threshold,-120,200,'overlap threshold');
      const model=modelSound(ctx,v.hz,params);
      const gen=++generation;
      out(note('Calculating…'));
      const points=await sound(ctx,model,v.venue>0,(n,count)=>{
        req(gen===generation&&el.isConnected,'Study changed. Recalculate.');
        notice('Calculating cabinet '+(n+1)+' of '+count);
      });
      if(gen!==generation)return;
      write({listening:params});
      const values=points.map(r=>r.level).sort((a,b)=>a-b);
      const low=values[0],high=values.at(-1);
      out(stats(['Listeners',points.length],['Overlap ≥ 2',points.filter(x=>x.contributors>=2).length],['Obstructed',points.filter(x=>x.blocked).length],['Spread',fmt(high-low,1)+' dB'])+
        '<canvas class="eng-map" width="900" height="520" aria-label="Sound level by listening position"></canvas>'+
        note('Blue '+fmt(low,1)+' to orange '+fmt(high,1)+' dB SPL at '+v.hz+' Hz · +X upstage · select a listener.')+
        '<p class="eng-probe"></p>'+alert(points.some(p=>p.near)?['Some listeners are inside the measurement distance. Their distance gain is capped.']:[])+button('export','Export listeners CSV'));
      soundPlot(q('canvas'),q('.eng-probe'),points);
      act.export=()=>ctx.csv('Listeners.csv',[
        ['Scene',ctx.scene.name,params.coherent?'Coherent':'Independent','Speed m/s',params.speed,'Overlap dB',params.threshold],
        ['Group','Delay','Gain','Origin'],...rows,
        ['Position','X m','Y m','Z m','Hz','Energy dB SPL','Tone dB SPL','Phase delta dB','First ms','Attenuated paths','Above threshold','Near source'],
        ...points.map(p=>[p.label,...xyz(p),v.hz,fmt(p.sum),fmt(p.tone),fmt(p.interference),fmt(p.first),p.blocked,p.contributors,p.near?'Review':''])]);
      notice('Calculated from '+on.length+' enabled groups. Check against on-site measurements.');
    };
  }
  function zonesUI(){
    const a=choose('zones','Obstacle or preferred corridor',saved('zones').map(z=>({id:z.id,label:z.name})),{new:true});
    const {chooser,p,old}=a;
    const rows=saved('zones').map(z=>[z.name,z.type,[z.dx,z.dy,z.dz].map(t=>u.to(t,'length',2)).join(' × '),z.loss,confidence(z)]);
    split(panel('Room zones',chooser+group(text('name','Label',p.name),select('type','Treatment',['Wall','Balcony','Audience','Obstacle','Tray','Ramp','Keep clear'],p.type))+
      group(...['x','y','z'].map(k=>length(k,'Center '+k.toUpperCase(),p[k]??0)))+
      group(...['dx','dy','dz'].map((k,i)=>length(k,['Depth X','Width Y','Height Z'][i],p[k])))+
      number('loss','Insertion loss per crossing (dB)',p.loss??0)+origin(p)+actions('Save zone',old,button('new','New zone'))),
      panel('Sound and cable model',note('Use world coordinates. Obstacles are axis-aligned boxes. For a balcony, enter the slab rather than the full space beneath it. For an audience, enter its occupied height range.')+
      note('Every positive loss affects Sound. Routing prefers trays and ramps and avoids every other type at the selected height. Draw keep-clear zones for walls and seating without envelopes.')+
      (rows.length?details(['Label','Type','Size '+lu,'dB','Origin'],rows):note('Add the first obstacle to start.'))+
      '<div class="row">'+button('sound','Sound map')+button('routes','Route cable')+'</div>'));
    act.new=()=>{selected='';draw()};
    act.sound=()=>change('sound');act.routes=()=>change('routes');
    act.save=()=>{
      const v=read(),z={id:old?.id||ctx.uid(),...part(v,'name type loss kind source')};
      for(const k of ['x','y','z','dx','dy','dz'])z[k]=u.from(v[k],'length');
      proof(z);validZone(z);save('zones',z);draw();message('Zone saved. Recalculate affected studies.');
    };
  }
  function rigsUI(){
    const rigs=get('Rigging','rigging').analyze(ctx).rigs;
    const a=choose('rigs','Run',rigs.map(t=>({id:t.d.id,label:title(t.d),t})),{empty:'Place supported truss in the room and assign loads first.',link:['rigging','Truss & motors']});
    if(!a)return;
    const {chooser,item:{t},p,old}=a;
    split(panel('Continuous beam',chooser+note('The room supplies pickups, truss mass, hardware and linked loads. Additional distributed loads below affect this worksheet only. Do not repeat assigned devices.')+
      multi('strips','Additional strips · start m, end m, kg/m',p.strips,'Optional · one line per distributed load')+
      group(number('angle','Leg angle from horizontal (°)',p.angle),mass('leg','Individual leg limit',p.leg))+
      note('Blank angle omits bridles. A nonzero angle applies equal symmetric legs to all picks. Use the entered individual leg limit for that configuration.')+
      '<h3>Manufacturer load table</h3>'+select('table','Payload row',[['','Do not compare'],['UDL','Uniform payload · full span'],['Center','Single center payload']],p.table)+
      group(length('span','Published span',p.span),number('rating','Payload limit (kg/m or kg)',p.rating))+
      note('Use a row for the exact product, arrangement and span, net of truss weight. Only two end supports can match. Never interpolate or combine rows.')+
      origin(p)+actions('Save study',old,button('preview','Preview'))),
      panel('Support reactions',stats(['Span',u.fmt(t.length,'length')],['Current suspended mass',u.fmt(t.load,'mass')],['Pickups',t.picks.length])+
      note('Ideal straight beam with constant stiffness, level supports and uniform structure plus rig extras. Motor and chain are added at each support. Forces are static mass equivalents. No joint compliance, motion or unequal trim.')+
      alert(t.flags.map(f=>f.message))+'<div class="eng-result"></div>'+note(optionalBase)));
    function calculate(commit){
      const v=read();
      const cfg={id:t.d.id,name:title(t.d),basis:t.basis,...part(v,'angle rating strips table source kind'),span:u.from(v.span,'length'),leg:u.from(v.leg,'mass')};
      proof(cfg);const result=rigStudy(t,cfg);
      const names=['Pick','Station '+lu,'Reaction '+mu,'Including motor '+mu,'Each leg '+mu,'Horizontal / leg '+mu];
      const rows=result.checks.map((c,i)=>['P'+(i+1),u.to(t.picks[i].p.station,'length'),u.to(c.reaction,'mass',3),u.to(c.support,'mass',3),u.to(c.leg?.tension,'mass',3),u.to(c.leg?.horizontal,'mass',3)]);
      out(stats(['Additional',u.fmt(result.additional,'mass')],['Peak moment',fmt(result.peak*9.80665/1000,3)+' kN·m'],['At',u.fmt(result.station,'length')])+
        details(names,rows)+note('Table · '+result.comparison)+alert(result.warnings)+button('export','Export reactions CSV'));
      act.export=()=>ctx.csv('Beam-study.csv',[[cfg.name,confidence(cfg),optionalBase],['Additional loading (m, m, kg/m)',cfg.strips],['Table',result.comparison],['Leg angle',cfg.angle],names,...rows,...[...result.warnings,...t.flags.map(f=>f.message)].map(w=>[w])]);
      if(commit){save('rigs',cfg);draw();message('Beam study saved. Check the entered limits and review flags.')}
    }
    act.save=()=>calculate(true);act.preview=()=>calculate(false);
    if(old)calculate(false);
  }

  function circuitUI(){
    const circuits=get('Power','power').analysis(ctx).branches;
    const a=choose('circuits','Final circuit',circuits.filter(c=>!c.child&&(c.amps||by(db(),'circuits',c.ref.id))).map(c=>({id:c.ref.id,label:c.name,c})),
      {empty:'Assign power loads to final branch circuits before studying voltage and surge.',link:['power','Open Power']});
    if(!a)return;
    const {chooser,item:{c},p,old}=a;
    const paths=get('Cable','cable').paths(ctx).filter(r=>services(r).power);
    const choices=[['','Manual one-way length'],...paths.map(r=>[r.id,r.name+' · '+u.fmt(electricalLength(r),'length')])];
    if(p.run&&!lookup(paths,p.run))choices.push([p.run,'Missing cable']);
    split(panel('Conductor and connector',chooser+select('run','Power run for length',choices,p.run)+
      group(length('length','Manual length',p.length),number('upstream','Upstream loss (V)',p.upstream??0),
        number('resistance','Hot R (Ω/km)',p.resistance),number('reactance','X (Ω/km)',p.reactance),
        number('pf','Lagging displacement PF',p.pf),number('maxDrop','Maximum drop (%)',p.maxDrop),
        number('limit','Cable / site cap (A)',p.limit),number('connector','Lowest connector (A)',p.connector))+
      '<h3>Simultaneous start</h3>'+group(number('factor','Inrush × running A',p.factor),number('duration','Duration (ms)',p.duration),number('surge','Limit at duration (A)',p.surge))+
      origin(p)+actions('Save study',old,button('preview','Preview'))),
      panel('Circuit screen',stats(['Supply',fmt(c.volts)+' V'],['Assigned',fmt(c.amps)+' A'],['Breaker',fmt(c.limit)+' A'])+
        note('Uses the assigned current at nominal voltage, full load at the far end and the selected cable length including loops or longer physical stock. Verify the actual cable, conductor data, connector, equipment surge and trip curve separately.')+
        note(c.ref.poles===3?'Balanced three-phase, line-to-line drop.':'Two-conductor round trip. Includes the return path.')+
        note('Use the same current basis for the pulse and device limit. This screen excludes unbalance, source sag, harmonics, cable heating and protective-device coordination.')+
        '<div class="eng-result"></div>'+note(optionalBase)));
    function calculate(commit){
      const v=read(),cfg={id:c.ref.id,name:c.name,...part(v,'kind source run resistance reactance pf upstream limit connector maxDrop factor duration surge'),length:u.from(v.length,'length')};
      proof(cfg);
      const r=electric(c,cfg,paths);
      cfg.basis=circuitKey(c,r);
      const names=['Run '+lu,'Supply V','Load A','Allowed A','Drop V','Total %','End V','Surge A','Duration ms','Limit A'];
      const rows=[[u.to(r.length,'length',3),c.volts,fmt(r.amps),r.limit,fmt(r.total,3),fmt(r.pct),fmt(r.volts),fmt(r.pulse),cfg.duration,cfg.surge]];
      out(stats(['Drop',fmt(r.pct)+'%'],['At load',fmt(r.volts)+' V'],['Inrush',fmt(r.pulse)+' A'])+details(names,rows)+
        note('Cable only '+fmt(r.drop,3)+' V. Includes '+cfg.upstream+' V upstream in total.')+alert(r.warnings)+button('export','Export circuit CSV'));
      act.export=()=>ctx.csv('Circuit-study.csv',[[c.name,confidence(cfg),optionalBase],['Conductor R Ω/km',cfg.resistance,'X Ω/km',cfg.reactance,'PF',cfg.pf,'Connector A',cfg.connector,'Upstream V',cfg.upstream],names,...rows,...r.warnings.map(x=>[x])]);
      if(commit){save('circuits',cfg);draw();message('Circuit saved. Changes to breaker assignments require review.')}
    }
    act.save=()=>calculate(true);act.preview=()=>calculate(false);
    if(old)calculate(false);
  }
  function routeUI(){
    const C=get('Cable','cable');
    const a=choose('routes','Physical run',C.crewRows(ctx).filter(x=>!x.r.wallPlan).map(row=>({id:row.r.id,label:row.r.name||row.r.id,row})),
      {empty:'Create at least one route in Cable paths. LED panel chains use their wiring editor.',link:['cable','Cable paths']});
    if(!a)return;
    const {chooser,p,old,item:{row:{r,g}}}=a;
    split(panel('Route constraints',chooser+
      group(length('height','Route height',r.height||0),length('clearance','Wall / obstacle gap',p.clearance??.1),
        length('separation','Power / signal gap',p.separation??0),length('turn','Cost per bend',p.turn??.5),
        length('loop','Loop per end',r.loop||0),number('slack','Extra length (%)',r.slack||0))+
      toggle('scene','Avoid equipment envelopes',p.scene!==false)+toggle('perimeter','Prefer room perimeter',p.perimeter!==false)+
      note('Draw trays, ramps, walls and audience areas under Obstacles. The solver favors trays and ramps inside their elevation ranges. A zero power / signal gap disables separation.')+
      note('Each endpoint drops vertically to a common plane. Attached devices are exempt from equipment exclusions. Building meshes and individual chairs require manual exclusion boxes. Check bends, floor crossings and venue requirements on site.')+
      '<div class="row">'+button('preview','Preview route','primary')+button('zones','Edit obstacles')+(old?button('remove','Forget constraints','small'):'')+'</div>'),
      panel('Path preview',stats(['Current',u.fmt(g.route,'length')],['With allowances',u.fmt(g.need,'length')],['Zones',saved('zones').length])+
      '<div class="eng-result">'+note('Preview keeps your existing cable, ports, endpoints and labels. Applying replaces intermediate bends including follow points. Check new quantities and packing after saving.')+'</div>'));
    act.zones=()=>change('zones');
    act.preview=()=>{
      const v=read(),cfg={id:r.id,name:r.name||r.id,...part(v,'perimeter scene slack')};
      for(const k of ['height','clearance','separation','turn','loop'])cfg[k]=u.from(v[k],'length');
      const plan=route(ctx,cfg),{preview:x}=plan;
      plan.signature=keyOf(r);
      const errs=x.lines.filter(c=>c.level==='error'),rows=x.g.points.map((v,i)=>[i+1,...xyz(v).map(x=>u.to(x,'length',4))]);
      out(routePlot(plan)+stats(['Proposed',u.fmt(x.g.route,'length')],['Required',u.fmt(x.g.need,'length')],['Change',u.fmt(x.g.need-g.need,'length')])+
        details(['Media','Qty','Stock each','Check'],x.lines.map(c=>[c.media,c.qty,u.fmt(c.packed,'length'),c.status]))+
        alert(errs.length?['Resolve cable errors in Cable paths or revise the plan before applying.']:[])+
        '<div class="row">'+(errs.length?'':button('apply','Apply to Cable paths','primary'))+button('export','Export bends CSV')+'</div>');
      act.export=()=>ctx.csv('Route-preview.csv',[[cfg.name,'Proposal',x.g.need,'m including allowances'],['Point','X '+lu,'Y '+lu,'Z '+lu],...rows]);
      act.apply=()=>{
        req(!errs.length&&keyOf(read())===keyOf(v),'Preview again after changing settings.');
        const fresh=applyRoute(ctx,cfg,plan);
        cfg.basis=routeKey(fresh.preview.g,db());
        save('routes',cfg);draw();message('Route updated. Save the room, then refresh linked gear and paperwork.');
      };
    };
  }
  function notesUI(){
    const items=catalog(ctx);
    const a=choose('notes','Inventory specification',items.map(v=>({...v,label:v.name+' · '+v.value+' '+v.unit})),{empty:'Add unit mass, watts or VA to Inventory to track a reference.',link:['inventory','Open inventory']});
    if(!a)return;
    const {chooser,p,old,item}=a;
    const rows=items.map(r=>[r.name,r.key,r.value,r.unit,evidence(ctx,r.key,r.field,r.value)]);
    const columns=['Product','Key','Value','Units','Basis'];
    split(panel('Evidence ledger',chooser+note('Every reference is attached to the exact value at the last review. A change to weight or electrical rating invalidates that reference.')+
      origin(p)+(old?note('Last recorded value · '+old.value+' '+old.unit):'')+actions('Record value',old,button('go','Open inventory'))),
      panel('Inventory confidence',stats(['Values',items.length],['Unclassified',rows.filter(r=>r[4]==='Unclassified').length],['Changed',rows.filter(r=>r[4].startsWith('Changed')).length])+
        note('These are operator classifications. Verify manufacturer sheets and measurements independently. Unclassified values have no recorded basis.')+
        text('filter','Filter products or sources')+'<div class="eng-result"></div>'+button('export','Export all values CSV')));
    const fill=()=>{
      const search=q('[name=filter]').value.toLowerCase(),found=rows.filter(r=>r.join(' ').toLowerCase().includes(search));
      out(note(found.length+' result(s) · showing up to 250')+details(columns,found.slice(0,250)));
    };
    q('[name=filter]').oninput=fill;fill();
    act.go=()=>ctx.go('inventory');
    act.export=()=>ctx.csv('Engineering-evidence.csv',[columns,...rows]);
    act.save=()=>{
      const {label,...r}=item,record={...r,...part(read(),'kind source')};
      proof(record);save('notes',record);draw();message('Rationale recorded for the current value.');
    };
  }
  function change(k){selected=undefined;mode=ctx.engineeringMode=k;draw()}
  function draw(){
    generation++;act={};
    el.innerHTML='<div class="eng"><div class="spread"><div><small class="eyebrow">ENGINEERING</small><h1>'+labels[mode]+'</h1></div>'+
      '<span class="muted">Planning studies · '+e(ctx.scene.name)+'</span></div>'+
      '<div class="row eng-nav">'+Object.entries(labels).map(([k,l])=>'<button data-view="'+k+'" aria-pressed="'+(k===mode)+'">'+l+'</button>').join('')+'</div>'+
      '<p class="eng-status" role="status"></p><div class="eng-body"></div></div>';
    try{
      const external=[root.TSAVAV62,root.TSAVSpatial,root.TSAVAV64].find(m=>Object.hasOwn(m?.labels||{},mode));
      const tools=external?{modes:[mode],render:external.render}:get('EngineeringTools','engineering-tools');
      if(tools.modes.includes(mode)){
        const body=q('.eng-body');
        tools.render({ctx,mode,selected,q,act,u,lu,body,db,saved,write,save,read,split,out,message,notice,change,draw,labels,
          e,fmt,group,stats,button,panel,details,number,text,toggle,select,note,length,alert,multi,field,
          focus:id=>{selected=id;draw()},current:()=>q('.eng-body')===body});
        return;
      }
      ({sound:soundUI,zones:zonesUI,rigs:rigsUI,circuits:circuitUI,routes:routeUI,notes:notesUI})[mode]()}
    catch(err){notice(err.message)}
  }
  el.onclick=ev=>{
    const b=ev.target.closest('button');if(!b)return;
    const k=b.dataset.eng,v=b.dataset.view;
    if(v&&Object.hasOwn(labels,v))return change(v);
    if(!act[k])return;
    const gen=generation;
    notice('');
    try{Promise.resolve(act[k]()).catch(err=>{if(gen===generation||k==='map'&&gen+1===generation)notice(err.message)})}
    catch(err){notice(err.message)}
  };
  el.onchange=ev=>{if(ev.target.name==='selection'){selected=ev.target.value;draw()}};
  el.oninput=ev=>{
    if(!ev.target.name||['filter','selection'].includes(ev.target.name))return;
    generation++;
    if(ev.target.closest('[data-keep-result]'))return;
    if(q('.eng-result')&&mode!=='notes')q('.eng-result').innerHTML=note('Inputs changed. Update the preview or save before exporting.');
    delete act.export;delete act.apply;
  };
  draw();
  return ()=>{generation++;el.onclick=el.onchange=el.oninput=null};
}
function review(el){
  req(el.querySelectorAll('.eng-nav button').length===Object.keys(labels).length,'Missing engineering studies.');
  for(const b of ['zones','rigs','circuits','routes','notes',...get('EngineeringTools','engineering-tools').modes,...Object.keys(root.TSAVAV62?.labels||{}),...Object.keys(root.TSAVSpatial?.labels||{}),...Object.keys(root.TSAVAV64?.labels||{}),'sound']){
    el.querySelector('[data-view="'+b+'"]').click();
    req(el.querySelector('.eng-body h2')&&!el.querySelector('.eng-status').textContent,'Engineering page failed · '+b+' '+el.querySelector('.eng-status').textContent);
  }
  req(Math.abs(beam(10,[0,5,10],[],[{a:0,b:10,q:10}]).reactions[1]-62.5)<.0001,'Support review failed.');
  console.log('TSAV_ENGINEERING_PASS');
}
const api={render,issues,review,sourceProfile,modelSound,sound,listeners,pressure,beam,bridle,rigStudy,electric,route,applyRoute,shortest,validZone,bounds,crosses,evidence,catalog};
root.TSAVEngineering=api;
if(typeof module!=='undefined')module.exports=api;
})(typeof window==='undefined'?globalThis:window);
