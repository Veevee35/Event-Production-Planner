// Design checks work in room metres, kilograms and seconds. Only display
// fields and printable output follow the current units. Room snapshots and the
// operator's saved plan remain separate from temporary calculation results.
(function(global){
'use strict';
const Units=global.TSAVUnits || require('./units.js');
const esc=value=>String(value??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const list=v=>Array.isArray(v)?v:[];
const n=(v,fallback=0)=>v===''||v==null||!Number.isFinite(+v)?fallback:+v;
const clamp=(v,lo,hi)=>Math.max(lo,Math.min(hi,v));
const num=(v,places=2)=>v!=null&&Number.isFinite(+v)?Number(v).toFixed(places):'—';
const label=d=>String(d.name||d.model||d.key||'Untitled');
const xyz=p=>[n(p.x),n(p.y),n(p.z)];
const point=([x,y,z])=>({x,y,z});
const dist=(a,b)=>Math.hypot(a.x-b.x,a.y-b.y,a.z-b.z);
const deg=Math.PI/180;
function seatList(devices){
  const seats=[];
  for(const d of devices){
    const p=list(d.seats);
    for(let i=0;i+2<p.length;i+=3){
      const index=i/3,row=d.seatsPerRow?Math.floor(index/d.seatsPerRow)+1:null;
      seats.push({id:d.id+'/'+index,section:label(d),row,seat:1+(row?index%d.seatsPerRow:index),x:p[i],y:p[i+1],z:p[i+2]});
    }
  }
  return seats;
}
function seatName(s){return s.section+(s.row?' · row '+s.row:'')+' · seat '+s.seat}
// Yaw-oriented envelopes. Box coordinates use X depth and Y width, with
// bottom or centre pivot as appropriate to the original room actor.
function box(d,p,depth,width,height,yaw=0){
  const a=yaw*deg,c=Math.cos(a),s=Math.sin(a);
  const half=[depth/2,width/2,height/2],centre=xyz(p);
  const reach=[Math.abs(c)*half[0]+Math.abs(s)*half[1],Math.abs(s)*half[0]+Math.abs(c)*half[1],half[2]];
  return {id:d.id,name:label(d),c,s,half,centre,yaw,lo:centre.map((x,i)=>x-reach[i]),hi:centre.map((x,i)=>x+reach[i])};
}
function shapes(devices){
  const result=[];
  for(const d of devices){
    if(d.part||d.venueMesh||d.seats||['Audience','Venue','Hoist','Truss Section'].includes(d.category))continue;
    const add=(p,D=d.depth,W=d.width,H=d.height,Y=n(d.yaw))=>{
      if(D>0&&W>0&&H>0)result.push(box(d,p,D,W,H,Y));
    };
    if(d.scenicBounds){const b=d.scenicBounds;add(b,b.depth,b.width,b.height,0);continue}
    if(d.movingBody){
      const m=d.movingBody;
      result.push({...box(d,m,m.depth,m.width,m.height,m.yaw),motion:m});
      continue;
    }
    if(d.key?.startsWith('scenic:')){
      const centred=d.key.startsWith('scenic:Truss');
      add({...d,z:d.z+(centred?0:d.height/2)},d.width,d.key.startsWith('scenic:TrussRing')?d.width+d.depth:d.depth,d.height);
      continue;
    }
    if(d.furniturePoints){
      const p=d.furniturePoints;
      for(let i=0;i+2<p.length;i+=3)add({x:p[i],y:p[i+1],z:p[i+2]+d.height/2});
      continue;
    }
    const rack=list(d.cabinets);
    if(d.speaker&&rack.length&&d.cabinetDepth){
      for(const face of rack){
        const pitch=n(face.tilt)*deg,yaw=n(face.yaw)*deg;
        const D=d.cabinetDepth,H=d.cabinetHeight,c=Math.cos(pitch),s=Math.sin(pitch);
        add({x:face.x+D*c*Math.cos(yaw)/2,y:face.y+D*c*Math.sin(yaw)/2,z:face.z+D*s/2},
          Math.abs(D*c)+Math.abs(H*s),d.cabinetWidth,Math.abs(D*s)+Math.abs(H*c),n(face.yaw));
      }
      continue;
    }
    if(d.cabinetMap?.length){
      const p=d.cabinetMap;
      for(let i=0;i+8<p.length;i+=9){
        const a=p[i+6]*deg,D=d.cabinetDepth,H=d.cabinetHeight;
        // Include a cabinet depth on both sides of its measured rear socket.
        add({x:p[i+2],y:p[i+3],z:p[i+4]},2*D+H*Math.abs(Math.sin(a)),
          d.cabinetWidth,H*Math.abs(Math.cos(a))+D*Math.abs(Math.sin(a)),n(d.yaw)+p[i+5]);
      }
      continue;
    }
    if(d.rig?.start&&d.rig.end&&!d.rig.arcDeg){
      const a=d.rig.start,b=d.rig.end;
      add({x:(a.x+b.x)/2,y:(a.y+b.y)/2,z:(a.z+b.z)/2},dist(a,b),.29,.29+Math.abs(a.z-b.z),Math.atan2(b.y-a.y,b.x-a.x)/deg);
      if(!d.drape)continue;
    }
    const base=['Stage','Staging','Scenery','Stage asset'].includes(d.category)||d.key?.startsWith('set:');
    add({...d,z:n(d.z)+(d.drape?-d.height/2:base?d.height/2:0)});
  }
  return result;
}
function beforeHit(origin,delta,lo,hi,best){
  let enter=0,exit=best;
  for(let i=0;i<3;i++){
    if(Math.abs(delta[i])<1e-10){
      if(origin[i]<lo[i]||origin[i]>hi[i])return 1;
    }else{
      let a=(lo[i]-origin[i])/delta[i],b=(hi[i]-origin[i])/delta[i];
      if(a>b)[a,b]=[b,a];
      enter=Math.max(enter,a);exit=Math.min(exit,b);
      if(enter>exit)return 1;
    }
  }
  return enter;
}
// Limit per-seat work for large walls and densely furnished shows.
function tree(group){
  if(!group.length)return null;
  const lo=[Infinity,Infinity,Infinity],hi=[-Infinity,-Infinity,-Infinity];
  for(const b of group)for(let i=0;i<3;i++){lo[i]=Math.min(b.lo[i],lo[i]);hi[i]=Math.max(b.hi[i],hi[i])}
  if(group.length<=6)return {lo,hi,group};
  const lengths=hi.map((v,i)=>v-lo[i]),axis=lengths.indexOf(Math.max(...lengths)),mid=group.length>>1;
  const items=[...group].sort((a,b)=>a.centre[axis]-b.centre[axis]);
  return {lo,hi,left:tree(items.slice(0,mid)),right:tree(items.slice(mid))};
}
function sightlines(seats,goal,items,eye,mesh=[]){
  const root=tree(items.filter(b=>b.id!==goal.id)),to=xyz(goal);
  return seats.map((seat,i)=>{
    const o=[seat.x,seat.y,seat.z+eye],delta=to.map((v,j)=>v-o[j]);
    let t=clamp(n(mesh[i],1),0,1),blocker=t<1?'Imported venue':'';
    function visit(node){
      if(!node||beforeHit(o,delta,node.lo,node.hi,t)>=t)return;
      if(!node.group){visit(node.left);visit(node.right);return}
      for(const b of node.group){
        const x=o[0]-b.centre[0],y=o[1]-b.centre[1],z=o[2]-b.centre[2];
        const h=beforeHit([x*b.c+y*b.s,y*b.c-x*b.s,z],
          [delta[0]*b.c+delta[1]*b.s,delta[1]*b.c-delta[0]*b.s,delta[2]],
          b.half.map(v=>-v),b.half,t);
        if(h<t){blocker=b.name;t=h}
      }
    }
    visit(root);
    return {...seat,blocker,at:t<1?Math.hypot(...delta)*t:null};
  });
}
function targets(devices,items){
  const out=[];
  for(const d of devices){
    if(d.part)continue;
    const add=(k,name,p)=>out.push({...point(xyz(p)),key:d.id+'/'+k,id:d.id,name:label(d)+' · '+name});
    if(d.category==='Stage'&&d.depth&&d.width){
      const a=n(d.yaw)*deg;
      for(const side of [-1,0,1]){
        const x=-d.depth/2,y=side*d.width/2;
        add('stage'+side,['downstage −Y','downstage centre','downstage +Y'][side+1],
          {x:d.x+x*Math.cos(a)-y*Math.sin(a),y:d.y+x*Math.sin(a)+y*Math.cos(a),z:d.z+d.height+.02});
      }
    }else if(d.panelGrid?.length||d.key?.startsWith('screen:')){
      const group=items.filter(b=>b.id===d.id);
      if(!group.length)continue;
      const bottom=group.reduce((v,b)=>Math.min(v,b.lo[2]),Infinity),top=group.reduce((v,b)=>Math.max(v,b.hi[2]),-Infinity);
      for(const ratio of [0,1/3,.5]){
        const z=bottom+(top-bottom)*ratio;
        const score=b=>Math.abs(b.centre[2]-z)+.05*Math.hypot(b.centre[0]-d.x,b.centre[1]-d.y);
        const b=group.reduce((v,b)=>score(v)<score(b)?v:b);
        add('screen'+ratio,ratio===0?'bottom edge':ratio===.5?'centre':'lower third',
          {x:b.centre[0],y:b.centre[1],z:clamp(z,b.lo[2],b.hi[2])});
      }
    }else if(/podium|lectern/i.test([d.key,d.name,d.model].join(' ')))add('podium','speaker',{...d,z:d.z+1.55});
  }
  return out;
}

// Exact overlap intervals for pure translation of two yaw-oriented envelopes.
// Solving each separating axis over the full path catches collisions between
// slider positions, including reverse travel and stationary axes.
const vector=axis=>Array.isArray(axis)?axis:axis==='x'?[1,0,0]:axis==='y'?[0,1,0]:[0,0,1];
function overlap(a,b,axis,start,end,margin=0){
  let enter=0,exit=1;
  const velocity=end-start,dx=b.centre[0]-a.centre[0],dy=b.centre[1]-a.centre[1];
  const clip=(gap,radius,factor)=>{
    const g=gap-factor*start,v=velocity*factor,r=radius+margin;
    if(Math.abs(v)<1e-10)return Math.abs(g)<=r;
    const p=(g-r)/v,q=(g+r)/v;
    enter=Math.max(enter,Math.min(p,q));exit=Math.min(exit,Math.max(p,q));
    return enter<=exit;
  };
  const v=vector(axis);
  if(!clip(b.centre[2]-a.centre[2],a.half[2]+b.half[2],v[2]))return;
  const radius=(t,c,s)=>Math.abs(c*t.c+s*t.s)*t.half[0]+Math.abs(s*t.c-c*t.s)*t.half[1];
  for(const t of [a,b]){
    for(const [c,s] of [[t.c,t.s],[-t.s,t.c]]){
      if(!clip(dx*c+dy*s,radius(a,c,s)+radius(b,c,s),v[0]*c+v[1]*s))return;
    }
  }
  return {enter,exit};
}
function sweep(items,id,axis,start,end,margin){
  const staticTree=tree(items.filter(b=>b.id!==id)),hits=new Map(),v=vector(axis);
  function test(a,node){
    if(!node)return;
    for(let i=0;i<3;i++){
      const lo=a.lo[i]+Math.min(start*v[i],end*v[i]),hi=a.hi[i]+Math.max(start*v[i],end*v[i]);
      if(lo-2*margin>node.hi[i]||hi+2*margin<node.lo[i])return;
    }
    if(!node.group){test(a,node.left);test(a,node.right);return}
    for(const b of node.group){
      const h=overlap(a,b,axis,start,end,margin);
      if(!h)continue;
      if(!hits.has(b.id))hits.set(b.id,[]);
      hits.get(b.id).push({...h,id:b.id,name:b.name});
    }
  }
  for(const b of items)if(b.id===id)test(b,staticTree);
  const result=[];
  for(const group of hits.values()){
    let prev;
    for(const h of group.sort((a,b)=>a.enter-b.enter)){
      if(prev&&h.enter<=prev.exit+1e-9)prev.exit=Math.max(prev.exit,h.exit);
      else {result.push(h);prev=h}
    }
  }
  return result.sort((a,b)=>a.enter-b.enter);
}
// An elevation through the movement axis gives a spatial reference for the
// time intervals. Only the 3D test above decides what is actually in contact.
function elevation(canvas,items,id,axis,start,end,hits){
  const moving=items.filter(b=>b.id===id),ids=new Set(hits.map(h=>h.id));
  const fixed=items.filter(b=>ids.has(b.id));
  const v=vector(axis),horizontal=Math.abs(v[0])>Math.abs(v[1])?0:1;
  const c=canvas.getContext('2d'),w=canvas.width,h=canvas.height;
  let left=Infinity,right=-Infinity,bottom=Infinity,top=-Infinity;
  function include(b,t){
    const dx=v[horizontal]*t,dz=v[2]*t;
    left=Math.min(left,b.lo[horizontal]+dx);right=Math.max(right,b.hi[horizontal]+dx);
    bottom=Math.min(bottom,b.lo[2]+dz);top=Math.max(top,b.hi[2]+dz);
  }
  for(const b of fixed)include(b,0);
  for(const b of moving){include(b,start);include(b,end)}
  const scale=Math.min((w-60)/(right-left),(h-60)/(top-bottom));
  const cx=w/2-scale*(left+right)/2,cy=h/2+scale*(bottom+top)/2;
  function draw(b,t,fill){
    const dx=v[horizontal]*t,dz=v[2]*t;
    const x=cx+(b.lo[horizontal]+dx)*scale,y=cy-(b.hi[2]+dz)*scale;
    const width=Math.max(1,(b.hi[horizontal]-b.lo[horizontal])*scale),height=Math.max(1,(b.hi[2]-b.lo[2])*scale);
    if(fill){c.fillStyle=fill;c.fillRect(x,y,width,height)}
    else c.strokeRect(x,y,width,height);
  }
  return (progress,current)=>{
    c.fillStyle='#0c1928';c.fillRect(0,0,w,h);
    const now=new Set(current.map(v=>v.id));
    for(const b of fixed)draw(b,0,now.has(b.id)?'#fa6975':'#976735');
    c.strokeStyle='#4493c6';c.lineWidth=1;
    for(const b of moving){draw(b,start);draw(b,end)}
    for(const b of moving)draw(b,start+(end-start)*progress,'#4eacedd9');
    c.fillStyle='#ccddee';c.font='18px sans-serif';
    c.fillText('+Z ↑     +'+(horizontal===0?'X':'Y')+' →',16,h-12);
  };
}
function alignment(devices,reference,listener,speed,latency={},bias=0){
  if(!(speed>0&&Number.isFinite(speed)))throw Error('Set a positive speed of sound.');
  const rows=devices.map(d=>{
    const faces=list(d.cabinets);
    const source=faces.length?faces.reduce((a,v)=>dist(v,listener)<dist(a,listener)?v:a):d;
    const path=dist(source,listener),ms=1000*path/speed+n(latency[d.id]);
    return {id:d.id,name:label(d),face:faces.indexOf(source)+1,path,ms};
  });
  const ref=rows.find(d=>d.id===reference);
  if(!ref)throw Error('Choose a reference speaker.');
  for(const r of rows)r.delta=r===ref?0:ref.ms-r.ms+bias;
  const common=rows.reduce((v,r)=>Math.max(v,-r.delta),0);
  for(const r of rows)r.delay=r.delta+common;
  return {rows,common,ref};
}
// Validate against the same active cabinets, routing permutation, card limits
// and current Power grouping used by Cable paths before releasing a packet.
function processor(ctx,d){
  const runs=list(ctx.state.cable?.runs).filter(r=>r.ledWall===d.id);
  const plan=runs.find(r=>r.wallPlan)?.wallPlan;
  if(!plan)throw Error('Route this wall in Cable paths first.');
  if(!d.canvasMapped||!d.canvasValid||!d.canvasWidth||!d.canvasHeight)
    throw Error('Enable a valid processor canvas in the LED wall configurator before issuing a pixel map.');
  if(d.cabinetMap?.length!==d.panelGrid.length*9||d.tileWidth*d.tileHeight!==d.tilePixels)
    throw Error('Refresh the room to read the current raster and panel coordinates.');
  const info=global.TSAVLED.verify(ctx,d,plan,{ports:[],runs});
  const model=ctx.nova.processors.find(p=>p.model===plan.model),tiles=[];
  const manual=d.panelGrid.some((_,i)=>d.cabinetMap[i*9+7]||d.cabinetMap[i*9+8]);
  if(manual!==Array.isArray(info.order))
    throw Error('The manual cabinet patch changed. Preview and apply routing again in Cable paths.');
  let j=0;
  for(const line of info.loads){
    let prior=0;
    for(let step=1;step<=line.pixels/info.tilePixels;step++,j++){
      const i=info.order?.[j]??j,[c,r]=d.panelGrid[i];
      const [x,y,,,,,,port,slot]=d.cabinetMap.slice(i*9,i*9+9);
      // Manual sequence numbers may have gaps after a cabinet is removed.
      // The native router sorts those numbers and never mixes auto and
      // manual links on a port. Compare the ordering, not the numeric gaps.
      if((port||slot)&&(port!==(line.unit-1)*model.ports+line.port||slot<=prior||(step>1&&!prior))||!port&&prior)
        throw Error('The manual cabinet patch changed. Preview and apply routing again in Cable paths.');
      prior=slot;
      if(x<0||y<0||x+d.tileWidth>d.canvasWidth||y+d.tileHeight>d.canvasHeight)throw Error('A cabinet is outside the configured canvas.');
      tiles.push({i,c,r,x,y,unit:line.unit,port:line.port,step,slot:slot||'',circuit:1+Math.floor(i/info.size),
        label:'R'+(r+1)+' C'+(c+1),code:line.unit+'.'+line.port+'.'+step});
    }
  }
  const data=runs.filter(r=>r.panel&&r.pixels);
  const wires=new Map(data.map(r=>[r.panel,r]));
  if(wires.size!==tiles.length||data.length!==tiles.length||
    tiles.some(t=>{const wire=wires.get(t.i+1);return !wire||wire.pixels!==t.step*d.tilePixels||wire.chain!==info.model+' '+t.unit+' / port '+t.port}))
    throw Error('Applied data runs differ from the cabinet patch. Reapply this wall in Cable paths.');
  return {info,tiles};
}
function pattern(d,tiles,physical=false){
  const w=physical?d.columns*d.tileWidth:d.canvasWidth,h=physical?d.rows*d.tileHeight:d.canvasHeight;
  const tw=d.tileWidth,th=d.tileHeight,size=Math.max(1,Math.min(tw/9,th/4));
  const cells=tiles.map(t=>{
    const x=physical?t.c*tw:t.x,y=physical?t.r*th:t.y;
    const text=(pos,txt)=>'<text x="'+(x+tw/2)+'" y="'+(y+th*pos)+'">'+esc(txt)+'</text>';
    return '<g><rect x="'+x+'" y="'+y+'" width="'+tw+'" height="'+th+'" fill="hsl('+((t.unit*53+t.port*137)%360)+',70%,25%)"/>'+
      '<rect x="'+(x+.5)+'" y="'+(y+.5)+'" width="'+(tw-1)+'" height="'+(th-1)+'" fill="none" stroke="white"/>'+
      '<path d="M'+x+' '+y+'h'+(tw*.16)+'l-'+(tw*.16)+' '+(th*.16)+'Z" fill="'+(t.step===1?'#ffb349':'white')+'"/>'+
      text(.33,t.label)+text(.6,t.code)+text(.86,t.x+','+t.y)+'</g>';
  });
  return '<svg xmlns="http://www.w3.org/2000/svg" role="img" aria-label="'+(physical?'Physical cabinet layout':'Source test raster')+'" width="'+w+'" height="'+h+'" viewBox="0 0 '+w+' '+h+'"><rect width="100%" height="100%" fill="#000"/><g font-family="monospace" text-anchor="middle" fill="white" font-size="'+size+'">'+cells.join('')+'</g></svg>';
}

// A proposal is evaluated on isolated branches of the saved planning state.
// Reuse Power and Rigging for compatibility checks, reactions, limits and flags.
function trial(ctx,proposal){
  const state={...ctx.state};
  for(const key of ['inventory','power','rigging','pa','cable'])if(state[key])state[key]=JSON.parse(JSON.stringify(state[key]));
  const sim={...ctx,state};
  sim.baseItems=()=>global.TSAVInventory.collect(sim,false);
  sim.items=()=>global.TSAVInventory.collect(sim,true);
  const power=global.TSAVPower.state(sim);
  if(proposal){
    const {key,name,mass,watts,pf,input}=proposal;
    if(!(mass>0&&mass<=100000&&watts>=0&&watts<=1e7&&pf>0&&pf<=1&&name.trim()))throw Error('Enter a model, positive mass, maximum input watts and true power factor between 0 and 1.');
    const products=sim.baseItems();
    const product=products.find(r=>r.key===key);
    if(!product)throw Error('Select a product in the current plan.');
    const walls=ctx.scene.devices.filter(d=>d.key===key&&d.panelWatts!=null);
    if((walls.length||product.powered!==false)&&!watts)throw Error('Enter nonzero maximum input watts for powered equipment.');
    if(!['120','208','230','240','400',...(!walls.length?['208x3','400x3']:[])].includes(input))throw Error('Choose a supported input.');
    const list=state.inventory.list;
    let record=list.find(r=>r.key===key);
    if(!record){record={key};list.push(record)}
    Object.assign(record,{name:name.trim(),model:name.trim(),massKg:mass,watts,va:watts/pf});
    power.ratings=power.ratings.filter(r=>r.key!==key);
    power.ratings.push({key,mode:watts?'stockW':'off',input,pf});
    for(const wall of walls){
      let cfg=power.led.find(p=>p.id===wall.id);
      if(!cfg){cfg={id:wall.id};power.led.push(cfg)}
      Object.assign(cfg,{watts,pf,volts:+input,confirmed:false,panels:[]});
    }
    state.power=power;
  }
  const electrical=global.TSAVPower.analysis(sim),rig=global.TSAVRigging.analyze(sim),pa=global.TSAVPA.loads(sim);
  const cells=new Map(),add=(id,tag,value,unit,limit=null,flags='')=>cells.set(id,{id,tag,value,unit,limit,flags});
  add('va','All rated loads',electrical.va,'VA');
  for(const s of [...electrical.services,...electrical.panels]){
    const prefix=s.circuits?'panel:':'service:';
    for(const [leg,v] of Object.entries(s.legs))add(prefix+s.ref.id+leg,s.ref.name+' · '+leg,v.amps,'A',v.limit,!v.valid?'Check input':'');
  }
  for(const v of electrical.branches)add('branch:'+v.ref.id,v.name+' · '+v.phase,v.amps,'A',v.limit,
    v.members.map(m=>m.problem).filter(Boolean).join(', ')||(!v.valid?'Check breaker':''));
  for(const v of electrical.loads.filter(l=>l.item.led))add(v.key,v.name,v.reason?null:v.amps,'A',v.item.led.wall.limit,v.reason||(!v.assigned?'Unassigned':''));
  for(const r of rig.rigs){
    add('rig:'+r.d.id,r.d.name+' · with motors',r.total,'mass');
    r.picks.forEach((p,i)=>add('rig:'+r.d.id+'/'+i,r.d.name+' · P'+(i+1),p.support,'mass',p.limit||p.wll,!r.solved?'Review reactions':''));
  }
  for(const r of rig.assemblies)add('assembly:'+r.id,r.name+' · assembly',r.total,'mass');
  for(const r of pa)add('pa:'+r.d.id,r.d.name+' · PA group',r.total,'mass',r.limit,r.missing.join(', '));
  const flags=[...electrical.errors,...electrical.warnings,...rig.issues.map(m=>m.message)];
  return {state,cells,flags,electrical};
}
function comparison(a,b){
  return [...b.cells].map(([k,after])=>{
    const before=a.cells.get(k)||{},delta=after.value==null||before.value==null?null:after.value-before.value;
    const warning=after.flags||(!after.limit?'':after.value>after.limit?'Over entered limit':
      after.unit==='A'&&after.value>after.limit*b.electrical.target/100?'Above target':'');
    return {...after,before:before.value,delta,warning,changed:Math.abs(delta)>1e-6||before.flags!==after.flags||before.value==null&&after.value!=null};
  });
}
const opt=(v,l,selected)=>'<option value="'+esc(v)+'"'+(String(v)===String(selected)?' selected':'')+'>'+esc(l)+'</option>';
const field=(k,title,v,type='number',extra='')=>'<label>'+esc(title)+'<input data-k="'+k+'" type="'+type+'" value="'+esc(v)+'" '+(type==='number'?'step="any" ':'')+extra+'></label>';
const choose=(k,title,rows,value)=>'<label>'+esc(title)+'<select data-k="'+k+'">'+rows.map(([v,t])=>opt(v,t,value)).join('')+'</select></label>';
const btn=(k,title,primary=false)=>'<button data-act="'+k+'"'+(primary?' class="primary"':'')+'>'+esc(title)+'</button>';
const fields=(...strings)=>'<div class="dc-fields">'+strings.join('')+'</div>';
const note=t=>'<p class="dc-note">'+esc(t)+'</p>';
const stats=values=>'<div class="dc-key">'+values.map(x=>'<span>'+esc(x)+'</span>').join('')+'</div>';
const table=(header,rows)=>'<div class="dc-table"><table><thead><tr>'+header.map(h=>'<th>'+esc(h)+'</th>').join('')+'</tr></thead><tbody>'+
  rows.map(row=>'<tr>'+row.map(v=>'<td>'+esc(v)+'</td>').join('')+'</tr>').join('')+'</tbody></table></div>';
function report(ctx,stem,title,body){
  const policy=ctx.embedded?'':'<!doctype html><meta charset="utf-8"><title>'+esc(title)+'</title>';
  const html=policy+'<style>body{font:14px/1.45 system-ui;color:#14243a;margin:24px auto;width:94%}h1{border-bottom:3px solid #dd781d;padding-bottom:10px}section{page-break-before:always}table{border-collapse:collapse;width:100%;font-size:12px}td,th{padding:5px;border:1px solid #9da6b7;text-align:left;overflow-wrap:anywhere}th{background:#d7e8f8}h2,h3{break-after:avoid}tr,svg,img{break-inside:avoid}svg,img{width:100%;height:auto;max-height:68vh;object-fit:contain}.dc-key span{margin-right:20px}.dc-key{margin:12px 0} @media print{body{width:100%;margin:0}a{display:none}*{print-color-adjust:exact;-webkit-print-color-adjust:exact}}</style>'+
    '<strong>'+esc(ctx.scene.name)+' · '+esc(new Date().toLocaleString())+'</strong><h1>'+esc(title)+'</h1>'+body;
  return ctx.download(stem+'.html',new Blob([html],{type:'text/html;charset=utf-8'}));
}
function render(root,ctx){
  const devices=ctx.scene.devices,items=shapes(devices),seats=seatList(devices),u=Units.forScene(ctx);
  const tabs={view:'Sightlines',trim:'Clearance sweep',led:'Processor packet',delay:'Delay alignment',load:'What-if loads'};
  let mode=Object.hasOwn(tabs,ctx.designMode)?ctx.designMode:'view',level=0,action={},update,change,scrub;
  const preferences=()=>ctx.state.designChecks||{};
  const save=values=>{ctx.state.designChecks={...preferences(),[mode]:values};ctx.save()};
  const q=s=>root.querySelector(s);
  const val=k=>q('[data-k="'+k+'"]').value;
  const read=k=>{const f=q('[data-k="'+k+'"]');if(f.value===''||!f.checkValidity()||!Number.isFinite(+f.value))throw Error('Check '+f.parentNode.textContent.trim()+'.');return +f.value};
  const length=k=>u.from(read(k),'length'),fmt=m=>u.fmt(m,'length');
  const distance=(k,title,v)=>field(k,title+' ('+u.suffix('length')+')',u.to(v,'length',4));
  const coord=p=>['x','y','z'].map(k=>distance(k,k.toUpperCase(),p[k])).join('');
  const position=()=>({x:length('x'),y:length('y'),z:length('z')});
  const empty=message=>{q('.dc-card').innerHTML=note(message)+btn('refresh','Refresh room');action.refresh=()=>document.getElementById('refresh').click()};
  const body=html=>{q('.dc-card').innerHTML=html};
  const result=html=>{q('[data-results]').innerHTML=html};
  const print=btn('report','Export print view');
  function draw(){
    ++level;action={};update=change=scrub=null;
    root.innerHTML='<div class="spread dc-head"><div><small class="eyebrow">DESIGN CHECKS</small><h1>'+tabs[mode]+'</h1></div><span class="muted">From the current room · '+esc(ctx.scene.name)+'</span></div>'+
      '<div class="dc-tabs">'+Object.entries(tabs).map(([k,t])=>'<button data-mode="'+k+'" aria-pressed="'+(mode===k)+'">'+t+'</button>').join('')+'</div>'+
      '<div class="card dc-card"></div><p class="bad" role="alert" data-error></p>';
    ({view:sightUI,trim:trimUI,delay:delayUI,led:ledUI,load:loadUI})[mode](preferences()[mode]||{});
  }
  function run(fn){
    const generation=level;
    const show=e=>{if(level===generation&&q('[data-error]'))q('[data-error]').textContent=e.message};
    const notice=q('[data-error]');if(notice)notice.textContent='';
    try{Promise.resolve(fn()).catch(show)}catch(e){show(e)}
  }
  root.onclick=e=>{
    const m=e.target.closest('[data-mode]')?.dataset.mode;
    if(m){mode=ctx.designMode=m;run(draw);return}
    const k=e.target.closest('[data-act]')?.dataset.act;
    if(k&&action[k])run(action[k]);
  };
  root.onchange=e=>{if(e.target.dataset.k)run(()=>change?.(e.target.dataset.k)??update?.())};
  root.oninput=e=>{if(e.target.matches('[data-scrub]'))run(scrub)};

  function sightUI(cfg){
    if(!seats.length)return empty('Place seated sections or individual chairs in the room to check their sightlines. Standing areas have no seat marks.');
    const goals=targets(devices,items),mesh=devices.some(d=>d.venueMesh);
    const selected=goals.find(g=>g.key===cfg.target)||(cfg.target==='point'?null:goals[0]);
    const goal=selected||cfg.point||{x:0,y:0,z:1.6};
    body(fields(choose('target','Target',[...goals.map(g=>[g.key,g.name]),['point','Custom point']],selected?.key||'point'),
       distance('eye','Eye above seat floor',cfg.eye??1.15),coord(goal))+
      '<div class="row">'+(mesh?btn('trace','Include venue mesh',true):'')+btn('csv','Seat results CSV')+print+'</div>'+
      note('Each floor contact is tested against one target. Red marks are blocked, green marks are clear in this model. Hover or select a seat for the first blocker. Edits to X, Y or Z create a custom target. A couch uses one centre mark.')+
      '<div data-results></div>');
    let meshHits=[],seq=0;
    function paint(){
      const target=val('target'),eye=length('eye');
      if(!(eye>0&&eye<=5))throw Error('Use a positive eye height up to '+fmt(5)+'.');
      const g=goals.find(x=>x.key===target),goal=g||position(),name=g?.name||'Custom point';
      const rows=sightlines(seats,goal,items,eye,meshHits);
      const counts=new Map();
      let blocked=0;
      for(const s of rows)if(s.blocker){blocked++;counts.set(s.blocker,(counts.get(s.blocker)||0)+1)}
      const scope='Equipment uses approximate envelopes. Guests and individual heads are excluded.'+
        (mesh?(meshHits.length?' Imported venue collision mesh included.':' Run Include venue mesh to test imported architecture.'):'');
      const metrics=stats([rows.length+' seats',(rows.length-blocked)+' clear',blocked+' blocked',num(100*blocked/rows.length,1)+'% blocked']);
      const labels=['Section','Row','Seat','X '+u.suffix('length'),'Y '+u.suffix('length'),'Floor '+u.suffix('length'),'First obstruction','Distance '+u.suffix('length')];
      const data=rows.map(s=>[s.section,s.row||'–',s.seat,...xyz(s).map(x=>u.to(x,'length',3)),s.blocker||'Clear',u.to(s.at,'length',3)]);
      const blockers=[...counts].sort((a,b)=>b[1]-a[1]);
      result(metrics+'<canvas class="dc-map" width="1200" height="650" aria-label="Seat map with target and blocked positions"></canvas>'+
        '<p data-seat class="dc-note" aria-live="polite">Top view · +X upstage · +Y to the right · amber target</p><p class="muted">'+esc(scope)+'</p>'+
        (blockers.length?table(['First blocker','Affected seats'],blockers):''));
      const canvas=q('canvas'),c=canvas.getContext('2d');
      const xs=rows.reduce((v,s)=>[Math.min(v[0],s.x),Math.max(v[1],s.x)],[goal.x,goal.x]);
      const ys=rows.reduce((v,s)=>[Math.min(v[0],s.y),Math.max(v[1],s.y)],[goal.y,goal.y]);
      const scale=Math.min(1140/Math.max(1,ys[1]-ys[0]),590/Math.max(1,xs[1]-xs[0]));
      const project=p=>[600+(p.y-(ys[0]+ys[1])/2)*scale,325-(p.x-(xs[0]+xs[1])/2)*scale];
      const aim=project(goal),dots=rows.map(project);
      c.fillStyle='#0c1928';c.fillRect(0,0,1200,650);
      c.fillStyle='#354762';
      for(const b of items){
        if(b.id===goal.id)continue;
        const centre=project(point(b.centre));
        c.save();c.translate(...centre);c.rotate(b.yaw*deg);
        c.fillRect(-b.half[1]*scale,-b.half[0]*scale,2*b.half[1]*scale,2*b.half[0]*scale);c.restore();
      }
      const rad=clamp(.19*scale,1.65,8);
      for(let i=0;i<rows.length;i++){
        c.beginPath();c.arc(...dots[i],rad,0,Math.PI*2);
        c.fillStyle=rows[i].blocker?'#ff737f':'#65dac0';c.fill();
      }
      c.lineWidth=3;c.strokeStyle='#ffad48';c.beginPath();c.arc(...aim,10,0,Math.PI*2);c.stroke();
      c.fillStyle='#ffad48';c.fillRect(aim[0]-4,aim[1]-4,8,8);
      const base=c.getImageData(0,0,1200,650);
      let last=-1;
      canvas.onpointermove=canvas.onclick=event=>{
        const r=canvas.getBoundingClientRect(),x=(event.clientX-r.left)*1200/r.width,y=(event.clientY-r.top)*650/r.height;
        let nearest=-1,best=Infinity;
        for(let i=0;i<dots.length;i++){
          const d=(dots[i][0]-x)**2+(dots[i][1]-y)**2;
          if(d<best){best=d;nearest=i}
        }
        if(last===nearest)return;last=nearest;
        const s=rows[nearest];
        q('[data-seat]').textContent=seatName(s)+' → '+name+' · '+(s.blocker?'Blocked by '+s.blocker+' at '+fmt(s.at):'Clear');
        c.putImageData(base,0,0);c.strokeStyle='white';c.lineWidth=2;
        c.beginPath();c.moveTo(...dots[nearest]);c.lineTo(...aim);c.stroke();
        c.beginPath();c.arc(...dots[nearest],rad+3,0,Math.PI*2);c.stroke();
      };
      const intro=name+' · '+xyz(goal).map(fmt).join(' / ')+' · eye '+fmt(eye);
      action.csv=()=>ctx.csv('Sightlines.csv',[[ctx.scene.name,intro,scope],labels,...data]);
      action.report=()=>{c.putImageData(base,0,0);last=-1;return report(ctx,'Sightlines','Sightlines',note(intro)+metrics+
        '<img alt="Seat map" src="'+canvas.toDataURL()+'">'+note(scope)+table(labels,data.filter((_,i)=>rows[i].blocker)))};
      action.trace=async()=>{
        const gen=level,ticket=++seq,button=q('[data-act="trace"]');
        button.disabled=true;
        try{
          const hits=[];
          for(let i=0;i<seats.length;i+=512){
            button.textContent='Testing '+i+' / '+seats.length;
            const answer=await ctx.venueTrace({...point(xyz(goal)),eyes:seats.slice(i,i+512).map(s=>({x:s.x,y:s.y,z:s.z+eye}))});
            if(gen!==level||seq!==ticket)return;
            if(!answer.parts||answer.hits?.length!==Math.min(512,seats.length-i))throw Error('No available venue collision geometry. Check the imported room and refresh.');
            hits.push(...answer.hits);
          }
          meshHits=hits;paint();
        }finally{button.disabled=false;button.textContent='Include venue mesh'}
      };
    }
    change=k=>{
      ++seq;meshHits=[];
      if(k==='target'){
        const g=goals.find(x=>x.key===val(k));
        if(g)for(const t of ['x','y','z'])q('[data-k="'+t+'"]').value=u.to(g[t],'length',4);
      }else if(k!=='eye')q('[data-k="target"]').value='point';
      paint();save({target:val('target'),eye:length('eye'),point:position()});
      return true;
    };
    paint();
  }
  function trimUI(cfg){
    const actors=[...new Map(items.map(x=>[x.id,x])).values()];
    if(actors.length<2)return empty('Place at least two objects with physical dimensions, such as a wall, PA, stage, scenery or truss.');
    const current=actors.find(b=>b.id===cfg.id)||actors.find(b=>b.motion)||actors[0],motion=current.motion;
    const axes=[['z','Z · trim'],['x','X · depth'],['y','Y · across']];
    if(motion&&!motion.lift)axes.unshift(['rail','Along rail']);
    const defaults=motion?{start:-motion.position*motion.stroke,end:(1-motion.position)*motion.stroke}:{start:0,end:5};
    body(fields(choose('object','Moving object',actors.map(b=>[b.id,b.name]),current.id),choose('axis','Motion axis',axes,cfg.axis),
      distance('start','Start offset',cfg.start??defaults.start),distance('end','End offset',cfg.end??defaults.end),distance('gap','Extra space',cfg.gap??0))+
      (motion?note((motion.lift?'Lift deck':'Rail trolley')+' · stroke '+fmt(motion.stroke)+' · '+
        (motion.animated?'Animation uses a fixed reference at the start of travel.':'Position '+num(motion.position*100,1)+'%.'))+btn('stroke','Use full stroke'):'')+
      '<label>Scrub motion <output data-distance></output><input data-scrub aria-label="Motion progress" type="range" min="0" max="1000" value="0"></label>'+
      '<div class="row">'+btn('jump','First contact',true)+btn('csv','Contact intervals CSV')+print+'</div><div data-results></div>'+
      note('Simulates one moving body. Uses yaw-oriented equipment envelopes and imported scenic bounds. Building surfaces, people, cables, lift posts and hoist chains are excluded. Touch counts as contact. Check actual clearances on site.'));
    function paint(){
      const id=val('object'),axis=val('axis'),start=length('start'),end=length('end'),gap=length('gap');
      if(gap<0)throw Error('Extra space must be zero or greater.');
      const direction=axis==='rail'?[current.c,current.s,0]:axis;
      const hits=sweep(items,id,direction,start,end,gap);
      const offset=t=>start+(end-start)*t,slider=q('[data-scrub]'),name=actors.find(b=>b.id===id).name;
      const title=name+' · '+axis.toUpperCase()+' · '+fmt(start)+' to '+fmt(end)+' · margin '+fmt(gap);
      const labels=['Object','Contact begins','Contact ends','Travel %'],data=hits.map(h=>[h.name,fmt(offset(h.enter)),fmt(offset(h.exit)),num(h.enter*100)+' – '+num(h.exit*100)]);
      const summary=hits.length?'First contact with '+hits[0].name+' at '+fmt(offset(hits[0].enter)):'No modeled contact in the tested range.';
      const tracks=hits.slice(0,60).map(h=>'<div>'+esc(h.name)+' · '+esc(fmt(offset(h.enter)))+'<div class="dc-track"><span style="left:'+(h.enter*100)+'%;width:'+((h.exit-h.enter)*100)+'%"></span><i></i></div></div>').join('');
      const legend=note('Elevation · blue moves between outlined limits. Amber objects enter the clearance range during travel. Red marks contact at this position. Projected shapes may overlap at different depths.');
      result('<output class="dc-note" data-contact></output>'+note(summary)+'<canvas class="dc-map" width="1200" height="350" aria-label="Elevation of the moving object and possible contacts"></canvas>'+
        legend+'<div class="dc-chart">'+tracks+'</div>'+(hits.length?table(labels,data):''));
      const canvas=q('canvas'),preview=elevation(canvas,items,id,direction,start,end,hits);
      q('[data-act="jump"]').disabled=!hits.length;
      scrub=(t=+slider.value/1000)=>{
        const current=hits.filter(h=>h.enter<=t+1e-9&&h.exit>=t-1e-9);
        preview(t,current);
        q('[data-distance]').textContent=num(t*100,1)+'% · '+fmt(offset(t));
        const readout=q('[data-contact]');
        readout.textContent=current.length?'Contact · '+current.map(h=>h.name).join(', '):'Clear at this offset';
        readout.classList.toggle('bad',!!current.length);
        q('.dc-chart').querySelectorAll('.dc-track').forEach((bar,i)=>{
          bar.querySelector('i').style.left=t*100+'%';bar.querySelector('span').classList.toggle('now',current.includes(hits[i]));
        });
      };
      scrub();
      action.jump=()=>{if(hits.length){slider.value=Math.round(hits[0].enter*1000);scrub(hits[0].enter)}};
      action.report=()=>report(ctx,'Clearance','Clearance sweep',note(title)+note(summary)+note(q('[data-distance]').textContent)+
        '<img alt="Equipment envelopes" src="'+canvas.toDataURL()+'">'+legend+table(labels,data)+note('Approximate equipment envelopes only. Review actual motion and venue clearance on site.'));
      action.csv=()=>ctx.csv('Clearance.csv',[[title],labels,...data]);
      return {id,axis,start,end,gap};
    }
    action.stroke=()=>{save({id:current.id,gap:length('gap')});draw()};
    change=k=>{
      if(k==='object'){save({id:val('object'),gap:length('gap')});draw()}
      else save(paint());
      return true;
    };
    paint();
  }

  function ledUI(cfg){
    const walls=global.TSAVLED.devices(ctx);
    if(!walls.length)return empty('Add an LED wall to the room. A packet uses its source canvas, active panels and applied cable patch.');
    const id=cfg.id||walls[0].id;
    const counter=Object.fromEntries(list(cfg.issues).map(x=>[x.id,x.number]));
    const next=id=>Math.max(1,n(counter[id],0)+1);
    body(fields(choose('wall','LED wall',walls.map(d=>[d.id,label(d)]),id),field('number','Issue number',next(id),'number','min="1" max="999999"'))+
      '<div class="row">'+btn('wire','Open Cable paths')+'</div><div data-results></div>');
    action.wire=()=>ctx.go('cable');
    function paint(){
      const d=walls.find(x=>x.id===val('wall')),issue=read('number');
      if(!Number.isInteger(issue)||issue<next(d.id)){
        result(note('Choose the next available issue number, '+next(d.id)+', or higher.'));
        return;
      }
      let map;
      try{map=processor(ctx,d)}
      catch(e){result(note(e.message));return}
      const {info,tiles}=map;
      const code='LED-'+String(walls.indexOf(d)+1).padStart(2,'0')+'-R'+String(issue).padStart(2,'0');
      const title=code+' · '+label(d),summary=stats([d.canvasWidth+' × '+d.canvasHeight+' source',d.tileWidth+' × '+d.tileHeight+' px per tile',
        tiles.length+' cabinets',info.units+' × '+info.model,info.ports+' ports',info.extender||info.mode]);
      const legend=note('Top-left origin. Labels read physical row and column, processor.port.sequence and source X,Y in pixels. Orange corners start each chain. Blank cells have no cabinet. Power follows its own traversal.');
      const ports=['Processor','Port','First cabinet','Last cabinet','Pixels','Budget','Used'];
      const loads=info.loads.map(l=>[l.unit,l.port,l.first,l.last,l.pixels,info.capacity,num(100*l.pixels/info.capacity,1)+'%']);
      const labels=['Unit','Port','Step','Manual slot','Panel','Source X','Source Y','Width','Height','Power chain'];
      const data=tiles.map(t=>[t.unit,t.port,t.step,t.slot,t.label,t.x,t.y,d.tileWidth,d.tileHeight,t.circuit]);
      const diagram=pattern(d,tiles,true),raster=pattern(d,tiles);
      const packet=summary+legend+'<h3>01 · Physical cabinet positions</h3><div class="dc-preview">'+diagram+'</div>'+
        '<h3>02 · Port loads and first cabinets</h3>'+table(ports,loads)+'<h3>03 · Signal and power order</h3>'+table(labels,data);
      result('<div class="row"><h2>'+esc(title)+'</h2>'+btn('issue','Export packet + test pattern',true)+btn('csv','Cabinet CSV')+'</div>'+
        packet+'<h3>04 · Processor source</h3><div class="dc-preview">'+raster+'</div>');
      action.csv=()=>ctx.csv(code+'.csv',[[title,d.canvasWidth,d.canvasHeight,info.model],labels,...data]);
      action.issue=async()=>{
        const ticket=level;
        const button=q('[data-act="issue"]');button.disabled=true;
        try{
          const src='data:image/svg+xml;base64,'+btoa(raster);
          const output=packet+'<section><h2>04 · Source test pattern</h2><p>Open at native resolution. Verify crop, orientation, numbering and any overlapping source regions before routing content.</p>'+
            '<a href="'+src+'" download="'+code+'-pattern.svg">Save '+d.canvasWidth+' × '+d.canvasHeight+' test pattern (SVG)</a><img alt="Test pattern" src="'+src+'"></section>';
          const saved=await report(ctx,code,title,output);
          if(ctx.embedded&&!saved)return;
          counter[d.id]=issue;
          const ledger=Object.entries(counter).filter(([key])=>walls.some(w=>w.id===key)).map(([id,number])=>({id,number}));
          ctx.state.designChecks={...preferences(),led:{id:d.id,issues:ledger}};ctx.save();
          if(ticket===level){q('[data-k="number"]').value=next(d.id);paint()}
        }finally{button.disabled=false}
      };
    }
    change=k=>{if(k==='wall')q('[data-k="number"]').value=next(val('wall'));paint();return true};
    paint();
  }
  function delayUI(cfg){
    const loud=devices.filter(d=>d.speaker&&!d.part);
    if(loud.length<2)return empty('Add two loudspeakers or arrays in the room to compare arrivals.');
    const marks=new Map();
    const stride=Math.max(1,Math.ceil(seats.length/180));
    for(let i=0;i<seats.length;i+=stride)marks.set(seats[i].id,seats[i]);
    if(seats.length)marks.set(seats.at(-1).id,seats.at(-1));
    const mark=marks.get(cfg.mark)||(cfg.mark==='custom'?null:marks.values().next().value);
    const eye=n(cfg.eye,1.15);
    const listener=mark?{...mark,z:mark.z+eye}:cfg.listener||{x:n(ctx.scene.room?.cx),y:n(ctx.scene.room?.cy),z:eye};
    const sourceRows=loud.map(d=>[d.id,label(d)]);
    const drawFields=()=>fields(choose('reference','Reference',sourceRows,cfg.reference),
      choose('listener','Listener mark',[['custom','Custom XYZ'],...[...marks].map(([k,s])=>[k,seatName(s)])],mark?.id||'custom'),
      distance('ear','Ear above floor',eye),coord(listener),
      field('speed','Sound speed (m/s)',cfg.speed??343,'number','min="100" max="1000"'),
      field('bias','Non-reference offset (ms)',cfg.bias??0,'number','min="-1000" max="1000"'));
    body(drawFields()+'<details><summary>Existing DSP and processing time per source</summary>'+fields(...loud.map((d,i)=>field('lat'+i,label(d)+' (ms)',cfg.latency?.[d.id]??0,'number','min="0" max="5000"')))+'</details>'+
      '<div class="row">'+btn('csv','Delay worksheet CSV')+print+'</div><div data-results></div>'+
      note('Uses the nearest cabinet face of each group. Relative delay compares each arrival to the reference. A negative value means the source arrives late. The last column shifts every source by the same amount to keep all added delays nonnegative. Verify with measurements on site. No DSP settings are transmitted.'+
      (stride>1?' Listener mark choices sample every '+stride+' seats. Enter custom XYZ for other positions.':'')));
    function paint(){
      const listener=position(),speed=read('speed'),bias=read('bias'),reference=val('reference'),mark=val('listener');
      const latency=Object.fromEntries(loud.map((d,i)=>[d.id,read('lat'+i)]));
      const {rows,common,ref}=alignment(loud,reference,listener,speed,latency,bias);
      const labels=['Source','Face','Path '+u.suffix('length'),'Existing ms','Arrival ms','Relative ms','Add ms'];
      const data=rows.map(r=>[r.name+(r.id===reference?' · reference':''),r.face||'Origin',u.to(r.path,'length',3),num(latency[r.id]),num(r.ms),num(r.delta),num(r.delay)]);
      const title='Reference '+ref.name+' · listener '+(marks.has(mark)?seatName(marks.get(mark)):'custom')+' · '+xyz(listener).map(fmt).join(' / ')+' · '+speed+' m/s · non-reference offset '+bias+' ms';
      const summary=note(title)+stats(['Reference arrival '+num(ref.ms)+' ms','Common addition '+num(common)+' ms'])+table(labels,data);
      result(summary);
      action.csv=()=>ctx.csv('Delay.csv',[[title],labels,...data]);
      action.report=()=>report(ctx,'Delay','Delay alignment',summary+note('Estimates from the nearest cabinet face and entered latency. Verify at the listener with a measurement system.'));
      return {reference,listener,speed,bias,latency,mark,eye:length('ear')};
    }
    change=k=>{
      const seat=marks.get(val('listener'));
      if(['listener','ear'].includes(k)&&seat){
        for(const axis of ['x','y','z'])q('[data-k="'+axis+'"]').value=u.to(seat[axis]+(axis==='z'?length('ear'):0),'length',4);
      }else if(['x','y','z'].includes(k))q('[data-k="listener"]').value='custom';
      save(paint());return true;
    };
    paint();
  }

  function loadUI(cfg){
    const products=ctx.baseItems().filter(p=>p.qty&&!p.part&&!p.generated&&!['Furniture','Venue','Stage','Scenery'].includes(p.category));
    if(!products.length)return empty('Place an LED wall, fixtures or speakers in the room, or add inventory with a required quantity.');
    const old=products.find(p=>p.key===cfg.key)||products[0];
    const replacements=ctx.baseItems().filter(p=>!p.generated&&!p.part&&p.key!==old.key&&p.category===old.category);
    const d=devices.find(r=>r.key===old.key),led=d?.panelWatts!=null;
    const rating=list(ctx.state.power?.ratings).find(r=>r.key===old.key);
    const wall=led?list(ctx.state.power?.led).find(r=>r.id===d.id):null;
    const seed=cfg.key===old.key?cfg:{};
    const volts=led?['120','208','230','240','400']:['120','208','230','240','400','208x3','400x3'];
    const voltage=seed.input||wall?.volts||d?.circuitVolts||rating?.input;
    body(fields(choose('product','Replace planning profile',products.map(p=>[p.key,label(p)+' × '+p.qty]),old.key),
      choose('template','Fill from inventory',[['','Custom proposal'],...replacements.map(p=>[p.key,label(p)])],''),
      field('name','Proposed model',seed.name||label(old),'text','maxlength="140"'))+
      fields(field('mass','Mass per unit ('+u.suffix('mass')+')',u.to(seed.mass??(old.massKg||''),'mass',5),'number','min="0"'),
        field('watts','Maximum W per unit',seed.watts??wall?.watts??(old.watts||d?.panelWatts||(old.powered===false?0:'')),'number','min="0"'),
        field('pf','True power factor',seed.pf??wall?.pf??d?.panelPowerFactor??rating?.pf??(old.powered===false?1:''),'number','min="0" max="1"'),
        choose('input','Supply',[['','Choose input'],...volts.map(v=>[v,v.replace('x3',' V · 3φ')+(v.endsWith('x3')?'':' V')])],voltage||(old.powered===false?'120':'')))+
      note('All '+old.qty+' units with this inventory key use the proposed profile. Existing breaker assignments, truss stations and geometry stay in place. '+
        (led?'Every matching wall is included. Applying clears individual panel watt overrides and resets confirmation. ':'')+
        'The model compares static ratings only. Verify demand, support limits, fittings and rigging separately.')+
      '<div class="row">'+btn('preview','Compare loads',true)+btn('power','Open Power')+btn('rigging','Open Truss & motors')+'</div><div data-results></div>');
    action.power=()=>ctx.go('power');action.rigging=()=>ctx.go('rigging');
    const proposed=()=>({key:old.key,name:val('name').trim(),mass:u.from(read('mass'),'mass'),watts:read('watts'),pf:read('pf'),input:val('input')});
    const display=(x,t)=>x==null?'Unknown':t==='mass'?u.fmt(x,'mass',3):num(x)+' '+t;
    function paint(remember){
      result('');
      const p=proposed(),a=trial(ctx),b=trial(ctx,p),changes=comparison(a,b);
      if(remember)save(p);
      const alerts=b.flags.filter(x=>!a.flags.includes(x)),rows=changes.filter(r=>r.changed||r.warning||r.id.startsWith('service:')||r.id==='va');
      const labels=['Circuit or group','Current','Proposal','Change','Entered limit','Review'];
      const data=rows.map(r=>[r.tag,display(r.before,r.unit),display(r.value,r.unit),display(r.delta,r.unit),r.limit?display(r.limit,r.unit):'–',r.warning]);
      const summary=stats(['Rated '+num(a.electrical.va)+' → '+num(b.electrical.va)+' VA',b.electrical.unassigned+' unassigned',b.electrical.missing+' incomplete ratings',alerts.length+' new flags']);
      const title=label(old)+' → '+p.name+' × '+old.qty+' · '+display(p.mass,'mass')+' each · '+p.watts+' W · PF '+p.pf+' · '+p.input+' V';
      const noCircuits=!b.electrical.branches.length?' Set up breakers and patch the circuits in Power to see phase changes.':'';
      const noRig=!b.state.rigging?.links?.length&&!b.cells.has('assembly:'+d?.id)?' Check unsuspended or unassigned equipment separately.':'';
      const impact=note('Product mass · '+(old.massKg?display(old.qty*old.massKg,'mass'):'Unknown')+' → '+display(p.mass*old.qty,'mass')+'.'+noCircuits+noRig);
      const flags=alerts.length?'<h3>New flags</h3><ul class="dc-issue">'+alerts.map(m=>'<li class="warn">'+esc(m)+'</li>').join('')+'</ul>':'';
      const output=summary+impact+table(labels,data)+flags;
      result(output+'<div class="row">'+btn('apply','Apply planning ratings')+print+'</div>');
      action.report=()=>report(ctx,'Load-comparison','What-if load comparison',note(title)+output+note('Static estimates. Confirm all limits and existing unresolved flags in Power and Truss & motors.'));
      action.apply=()=>{
        if(JSON.stringify(p)!==JSON.stringify(proposed()))throw Error('Compare the current settings before applying.');
        if(!confirm('Apply '+p.name+' mass and power ratings to all '+old.qty+' units of '+label(old)+' in the plan? This updates inventory display fields and power ratings.'+
          (led?' Panel watt overrides and confirmations for these walls will be cleared.':'')+
          ' The model in the room stays unchanged. Review any new load flags.'))return;
        const current=trial(ctx,p);
        ctx.state.inventory=current.state.inventory;ctx.state.power=current.state.power;
        save({key:old.key});ctx.toast('Updated inventory and Power. Review circuit and rigging flags before issuing paperwork.');
        draw();
      };
    }
    action.preview=()=>paint(true);
    change=k=>{
      result('');
      if(k==='product'){save({key:val(k)});draw();return true}
      if(k==='template'){
        const p=replacements.find(r=>r.key===val(k));
        if(p){
          const newRating=list(ctx.state.power?.ratings).find(v=>v.key===p.key);
          for(const [name,v] of Object.entries({name:label(p),mass:u.to(p.massKg||'','mass'),watts:p.watts||p.panelWatts||'',
            pf:p.panelPowerFactor||newRating?.pf||'',input:p.circuitVolts||newRating?.input||''}))q('[data-k="'+name+'"]').value=v;
        }
      }
      return true;
    };
    if(seed.name)paint(false);
  }
  draw();
  return ()=>{++level;root.onclick=root.oninput=root.onchange=null};
}
// The packaged QA room includes actual seats, a projection screen and walls.
// Open every page in the embedded renderer without committing a proposal.
function review(page){
  for(const mode of ['view','trim','delay','led','load','view']){
    const tab=page.querySelector('[data-mode="'+mode+'"]');
    if(!tab)throw Error('Missing design check '+mode);
    tab.click();
    const error=page.querySelector('[data-error]')?.textContent;
    if(error)throw Error(mode+' / '+error);
    if(mode==='view'&&!page.querySelector('.dc-map'))throw Error('Missing seat map');
    if(mode==='trim'){
      const f=page.querySelector('[data-scrub]');
      if(!f)throw Error('Missing trim scrubber');
      f.value=500;f.dispatchEvent(new Event('input',{bubbles:true}));
      if(!page.querySelector('[data-distance]').textContent.includes('50.0%'))throw Error('Trim scrubber failed');
    }
    if(mode==='led'&&!page.querySelector('[data-k="wall"]'))throw Error('Missing processor wall picker');
    if(mode==='load'&&!page.querySelector('[data-k="product"]'))throw Error('Missing proposal products');
  }
  console.log('TSAV_DESIGN_CHECKS_PASS');
}
const api={render,review,seatList,box,shapes,sightlines,targets,overlap,sweep,alignment,processor,pattern,trial,comparison};
global.TSAVAnalysis=api;
if(typeof module!=='undefined'&&module.exports)module.exports=api;
})(typeof window!=='undefined'?window:globalThis);
