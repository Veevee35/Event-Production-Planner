// Per-booking logistics. The room owns its case definitions and cable routes.
// Bookings own departures, assignments, added cases, print profiles and tests.
(function(root){
'use strict';
const Truck=root.TSAVTruck||require('./truck.js');
const Thermal=root.TSAVThermal||require('./thermal.js');
const Calendar=root.TSAVCalendar||require('./calendar.js');
const e=x=>String(x??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const text=x=>String(x||'').trim();
const simple=x=>text(x).toLowerCase().replace(/\s+/g,' ');
const stamp=x=>text(x).replace('T',' ');
const tripName=run=>[stamp(run.start),run.vehicle||run.title].join(' · ');
const directions=[['out','Outbound'],['back','Return']];
const isBack=e=>/\b(return|backhaul|back to warehouse)\b/i.test(e.title);
const dirName=dir=>dir==='back'?'Return':'Outbound';
const unit=show=>show.production?.imperial===false?'cm':'in';
const fmt=show=>Truck.units(unit(show));
const lineContent=c=>[c.contents.map(r=>[r.qty+' ×',r.name].join(' ')).join(', '),c.description].filter(Boolean).join(' · ');
const allCases=show=>[...(show.production?.cases||[]),...(show.fleet?.extras||[])];
const safePositive=n=>typeof n==='number'&&Number.isFinite(n)&&n>0;
const vFields=['length','width','height','doorW','doorH','payload','reserve'];
const supports=[['none','Nothing on lid'],['any','Any group within rating'],['same','Matching group'],['list','Specified groups']];
const axleMeasures=[['frontX','Front axle position'],['rearX','Rear axle position'],
  ['emptyFront','Front empty weight'],['emptyRear','Rear empty weight'],
  ['limitFront','Front rating'],['limitRear','Rear rating'],['gross','Gross weight limit']];
function validateAxles(a){
  if(!a||typeof a.balance!=='boolean'||a.rearX-a.frontX<1||
     axleMeasures.some(([k],i)=>!Number.isFinite(a[k])||Math.abs(a[k])>1e8||i>=2&&a[k]<=0))
    throw Error('Enter axle positions from front to rear, measured empty weights and vehicle ratings.');
}
function validateVehicle(v){
  if(!v||vFields.some((k,i)=>(i<3||v[k]!=null)&&!safePositive(v[k]))||v.doorW>v.width||v.doorH>v.height||v.reserve>v.payload)
    throw Error('Check positive cargo dimensions, usable door opening, payload and reserve.');
  if(v.axles!=null)validateAxles(v.axles);
}
function validateRule(r){
  if(!r||typeof r.key!=='string'||!r.key||!['out','back'].includes(r.dir)||
     typeof r.floor!=='boolean'||!Number.isInteger(r.wave)||r.wave<0||r.wave>9999||
     ['destination','group','allow'].some(k=>typeof r[k]!=='string'||r[k].length>500)||
     !supports.some(([k])=>k===r.accepts)||r.accepts!=='none'&&!safePositive(r.top))
    throw Error('Check the unload wave, stacking policy and lid capacity.');
  if(r.accepts==='same'&&!text(r.group)||r.accepts==='list'&&!r.allow.split(',').some(text))
    throw Error('Enter a matching case group or a list of allowed groups.');
}
function validate(db){
  for(const s of db.shows){
    const f=s.fleet||{},src=s.production||{};
    if(!f||typeof f!=='object'||Array.isArray(f)||[src.cases,src.cables,src.truck?.cases,f.loads,f.extras,f.rules].some(v=>v!=null&&!Array.isArray(v)))
      throw Error('Invalid truck or cable records.');
    const keys=new Set(),ids=new Set(),events=new Set(),booked=new Set();
    for(const c of allCases(s)){
      if(!c||!text(c.key)||!text(c.id)||typeof c.key!=='string'||typeof c.id!=='string'||keys.has(c.key)||ids.has(c.id)||
         !Array.isArray(c.contents)||c.contents.some(x=>!x||typeof x!=='object')||!Array.isArray(c.dimensions)||
         c.dimensions.length!==3||c.dimensions.some(n=>typeof n!=='number'||!Number.isFinite(n)||n<0)||
         (c.mass!=null&&(!Number.isFinite(c.mass)||c.mass<0)))
        throw Error('Check case IDs, dimensions and weights.');
      ids.add(c.id);keys.add(c.key);
    }
    if(src.truck?.cases?.some(c=>!c||typeof c!=='object'))throw Error('Invalid case definitions.');
    const rules=new Set();
    for(const r of f.rules||[]){
      validateRule(r);
      if(rules.has(r.dir+r.key))throw Error('Duplicate case rules on the same leg.');
      rules.add(r.dir+r.key);
    }
    for(const load of f.loads||[]){
      if(!load||typeof load.event!=='string'||!load.event||events.has(load.event)||!Array.isArray(load.keys)||
         !['out','back'].includes(load.dir))throw Error('Invalid truck assignment.');
      events.add(load.event);
      if(load.v)validateVehicle(load.v);
      for(const key of load.keys){
        if(typeof key!=='string'||!key||booked.has(load.dir+key))throw Error('Duplicate case on the same leg.');
        booked.add(load.dir+key);
      }
    }
    Thermal.validate(s);
  }
}
function cases(show,dir){
  const source=show.production?.truck?.cases||[],original=new Map(source.filter(c=>c.id).map(c=>[c.id,c]));
  const rules=new Map((show.fleet?.rules||[]).filter(r=>r.dir===dir).map(r=>[r.key,r]));
  const extras=new Set((show.fleet?.extras||[]).map(c=>c.key));
  return allCases(show).map((c,i)=>{
    const spec=original.get(c.key)||c;
    const [length,width,height]=c.dimensions;
    const base={...c,no:i+1,tag:c.tag||c.id,length:spec.length||length,width:spec.width||width,height,
      mass:c.mass||0,known:c.known===true&&safePositive(c.mass),rotate:!!spec.rotate,group:spec.group||'',
      floor:!!spec.floor,top:spec.top,accepts:spec.accepts,allow:spec.allow};
    const rule=rules.get(c.key);
    if(!rule)return base;
    // A refreshed design may tighten an existing lid or floor constraint.
    // Only extra cases can acquire a new rating in the booking itself.
    const out={...base,wave:rule.wave,destination:rule.destination,custom:true};
    if(extras.has(c.key))return {...out,group:rule.group,allow:rule.allow,accepts:rule.accepts,floor:rule.floor,top:rule.top};
    out.floor=base.floor||rule.floor;
    if(rule.accepts==='none'||base.accepts!==rule.accepts||!base.top)out.accepts='none';
    else out.top=Math.min(base.top,rule.top);
    return out;
  });
}
function stacking(c,u){
  const group=c.accepts==='list'?c.allow:c.accepts==='same'?c.group:'';
  const cap=c.accepts&&c.accepts!=='none'&&c.top?'Lid '+u.weigh(c.top)+(group?' ('+group+')':''):'Clear lid';
  return [c.floor?'Floor only':'',c.group&&'Group '+c.group,cap].filter(Boolean).join(' · ');
}
function departures(show){
  const loads=new Map((show.fleet?.loads||[]).map(l=>[l.event,l])),truck=show.production?.truck;
  return show.events.filter(e=>e.type==='truck').map(event=>{
    const stored=loads.get(event.id),dir=stored?.dir||(isBack(event)?'back':'out');
    const v={...Truck.vehicleDefault(),...(stored?.v||truck?.vehicle),name:event.vehicle||event.title};
    const confirmed=!!stored?.v&&!!event.vehicle&&simple(stored.vehicle)===simple(event.vehicle);
    if(!confirmed)delete v.axles;
    return {event,id:event.id,v,dir,keys:stored?.keys||[],confirmed};
  }).sort((a,b)=>a.event.start.localeCompare(b.event.start));
}
// Cases are homogeneous boxes. In plan view the nose points left, so the
// top of the diagram is vehicle right. The rear door is at x = length.
function distribution(v,placed){
  const a=v.axles;
  let mass=0,x=0,y=0,z=0,right=0,nose=0,unknown=0;
  const share=(start,extent,half)=>Math.max(0,Math.min(1,(half-start)/extent));
  for(const c of placed){
    if(!c.known)unknown++;
    mass+=c.mass;
    x+=c.mass*(c.x+c.length/2);y+=c.mass*(c.y+c.width/2);z+=c.mass*(c.z+c.height/2);
    right+=c.mass*share(c.y,c.width,v.width/2);
    nose+=c.mass*share(c.x,c.length,v.length/2);
  }
  const center=mass?[x/mass,y/mass,z/mass]:null;
  const result={mass,unknown,center,left:mass-right,right,nose,tail:mass-nose,issues:[]};
  if(a)Object.assign(result,reactions(a,mass,x));
  return result;
}
function reactions(a,mass,moment){
  const arm=a.rearX-a.frontX;
  const rearCargo=(moment-mass*a.frontX)/arm;
  const loads={front:a.emptyFront+mass-rearCargo,rear:a.emptyRear+rearCargo,gross:a.emptyFront+a.emptyRear+mass};
  const result={loads,issues:[]};
  for(const [k,caption,limit] of [['front','Front axle',a.limitFront],['rear','Rear axle',a.limitRear],['gross','Gross weight',a.gross]]){
    if(loads[k]>limit+1e-6)result.issues.push(caption+' exceeds entered rating.');
    else if(loads[k]<=0)result.issues.push(caption+' is nonpositive. Check axle locations and load.');
  }
  return result;
}
// Removing weight beyond an axle can increase the reaction at the other
// axle. Track the remaining cases at each drop, assuming no re-packing.
function checkDrops(a,ordered){
  let mass=0,moment=0;
  const stops=[];
  for(let i=ordered.length-1;i>0;i--){
    const c=ordered[i],off=ordered[i-1];
    mass+=c.mass;moment+=c.mass*(c.x+c.length/2);
    if((c.wave||0)===(off.wave||0)&&simple(c.destination)===simple(off.destination))continue;
    stops.push({id:off.id,order:i,...reactions(a,mass,moment)});
  }
  return stops.reverse();
}
function pack(v,boxes){
  const p=Truck.pack(v,boxes),a=v.axles;
  if(!a?.balance||p.unknown||!p.mass)return p;
  // Translate the assembled layout as a single rigid load. Aim for equal
  // rating utilization without breaking any supports or changing orientation.
  const d=distribution(v,p.placed);
  const idealRear=d.loads.gross*a.limitRear/(a.limitFront+a.limitRear);
  const dx=Math.max(0,Math.min(v.length-p.end,(idealRear-d.loads.rear)*(a.rearX-a.frontX)/p.mass));
  const side=p.placed.reduce((n,c)=>Math.max(n,c.y+c.width),0);
  const dy=Math.max(0,Math.min(v.width-side,v.width/2-d.center[1]));
  for(const c of p.placed){c.x+=dx;c.y+=dy}
  p.end+=dx;
  const errors=Truck.validate(v,p);
  if(errors.length)throw Error('Balance failed. '+errors.join(', '));
  return p;
}
// Topological removal order. Pull straight to the rear door and unload
// lids before their bases. A conflicting requested wave cannot remove a blocker.
function sequence(placed){
  const overlaps=(l,w,p,q)=>Math.min(l+w,p+q)>Math.max(l,p)+1e-6;
  const waiting=new Map(),releases=new Map(placed.map(c=>[c,[]]));
  for(const c of placed){
    let n=0;
    for(const b of placed){
      if(c===b||!overlaps(c.y,c.width,b.y,b.width))continue;
      const above=b.z>=c.z+c.height-1e-6&&overlaps(c.x,c.length,b.x,b.length);
      const behind=b.x>=c.x+c.length-1e-6&&overlaps(c.z,c.height,b.z,b.height);
      if(above||behind){n++;releases.get(b).push(c)}
    }
    waiting.set(c,n);
  }
  const earlier=(a,b)=>((+a.wave||Infinity)-(+b.wave||Infinity)||b.order-a.order)<0;
  const order=[];
  while(waiting.size){
    let first;
    for(const [c,n] of waiting)if(!n&&(!first||earlier(c,first)))first=c;
    if(!first)break;
    waiting.delete(first);
    for(const c of releases.get(first))waiting.set(c,waiting.get(c)-1);
    order.push(first);
  }
  return order;
}
function forTrip(show,trip,boxes){
  const chosen=new Set(trip.keys),assigned=boxes.filter(c=>chosen.has(c.key)),u=fmt(show),v=trip.v;
  const plan=pack(v,assigned),issues=[];
  const balance=distribution(v,plan.placed),unloading=sequence(plan.placed);
  unloading.forEach((c,i)=>{c.unload=i+1});
  if(unloading.length!==plan.placed.length)issues.push('Some cases require repositioning to unload. Review placement.');
  if(plan.placed.some(c=>+c.wave)&&plan.placed.some(c=>!+c.wave))issues.push('Some cases have no unload wave. Confirm the suggested order.');
  if(balance.loads){
    issues.push(...balance.issues);
    if(balance.unknown)issues.push('Axle estimate incomplete. Weigh all loaded cases.');
    else if(unloading.length===plan.placed.length){
      balance.stops=checkDrops(v.axles,unloading);
      for(const stop of balance.stops)if(stop.issues.length)issues.push('After unloading '+stop.id+' · '+stop.issues.join(' '));
    }
  }
  if(!trip.event.vehicle)issues.push('Enter the vehicle ID on this departure.');
  if(!trip.confirmed)issues.push('Confirm actual cargo dimensions and limits for this vehicle.');
  if(!v.doorW||!v.doorH)issues.push('Door clearance unverified.');
  if(!v.payload)issues.push('Payload limit missing.');
  if(assigned.length!==chosen.size)issues.push('An assigned case is missing from the design. Review the refreshed load.');
  if(assigned.some(c=>!c.known))issues.push('Missing or estimated case weight. Verify before loading.');
  if(assigned.some(c=>c.contents.some(x=>x.missing)))issues.push('Case contents include removed items.');
  if(plan.rejected.length)issues.push(plan.rejected.length+' cases left off the truck. Review fit and payload.');
  if(plan.blocks.length)issues.push(plan.blocks.length+' unload conflicts. Review case waves.');
  if(v.payload&&v.reserve&&plan.mass+v.reserve>v.payload)issues.push('Load leaves less than the requested reserve.');
  const byNo=new Map(boxes.map(c=>[c.no,c]));
  const blockers=new Map();
  for(const b of plan.blocks){
    if(!blockers.has(b.caseNo))blockers.set(b.caseNo,[]);
    blockers.get(b.caseNo).push(byNo.get(b.blocker).id);
  }
  const manifest=[...plan.placed,...plan.rejected].map(c=>({
    id:c.id,name:c.name,order:c.order||'',weight:u.load(c),destination:c.destination||'',wave:c.wave||'',
    unload:c.unload||'',stack:stacking(c,u),onLid:c.above?u.weigh(c.above):'',
    contents:lineContent(c),status:c.reason?'OFF · '+c.reason:'Planned',
    tier:c.reason?'':c.tier,position:c.reason?'':[c.x,c.y,c.z].map(u.size).join(' / ')+' '+u.sizeUnit,
    support:c.base?.id||'',turned:c.turned?'Yes':'',department:c.department||'',blocked:(blockers.get(c.no)||[]).join(', ')
  }));
  const aboard=(plan.unknown?'At least ':'')+u.weigh(plan.mass)+(v.payload?' / '+u.weigh(v.payload):'');
  return {...trip,plan,u,truck:{unit:unit(show)},issues,manifest,aboard,balance};
}
function analyze(show){
  const legs={out:cases(show,'out'),back:cases(show,'back')};
  const trips=departures(show).map(t=>forTrip(show,t,legs[t.dir]));
  const pool=dir=>{
    const taken=new Set(trips.filter(t=>t.dir===dir).flatMap(t=>t.keys));
    return legs[dir].filter(c=>!taken.has(c.key));
  };
  const free={out:pool('out'),back:pool('back')};
  return {boxes:legs.out,legs,trips,free};
}
function issues(db,show){
  if(!show)return [];
  const {trips,free}=analyze(show),out=Thermal.issues(show);
  for(const dir of ['out','back']){
    if(free[dir].length&&(dir==='out'||trips.some(t=>t.dir===dir)))
      out.push(dirName(dir)+' · '+free[dir].length+' cases have no departure.');
  }
  for(const t of trips)if(t.keys.length&&t.issues.length)out.push(tripName(t.event)+' · '+t.issues.join(' '));
  return out;
}
function mobile(db,show){
  if(!show)return {trips:[],cables:[]};
  const trips=analyze(show).trips.map(t=>{
    const r=t.event;
    return {id:t.id,title:dirName(t.dir)+' · '+r.title,start:r.start,end:r.end,vehicle:r.vehicle||'',
      origin:r.location||'',destination:r.destination||'',driver:r.people||'',issues:t.issues,cases:t.manifest};
  });
  return {trips,cables:Thermal.rows(show)};
}
// Remove stale assignments only on a deliberate load edit. Return loads and
// outbound loads are independent, so each case can ride once in each direction.
function loadFor(show,t){
  const f=show.fleet??={};
  const runs=new Set(show.events.filter(e=>e.type==='truck').map(e=>e.id));
  f.loads=(f.loads||[]).filter(l=>runs.has(l.event));
  let load=f.loads.find(l=>l.event===t.id);
  if(!load){load={event:t.id,dir:t.dir,keys:[]};f.loads.push(load)}
  return load;
}
function assign(show,keys,tripId,dir){
  const t=departures(show).find(t=>t.id===tripId);
  if(!['out','back'].includes(dir)||(tripId&&(!t||t.dir!==dir)))throw Error('Choose a departure for this leg.');
  const all=new Set(allCases(show).map(c=>c.key)),moving=new Set(keys);
  for(const key of moving)if(!all.has(key))throw Error('Refresh the case list before assigning.');
  if(t)loadFor(show,t);
  for(const l of show.fleet?.loads||[])if(l.dir===dir){
    l.keys=l.keys.filter(k=>!moving.has(k));
    if(l.event===tripId)l.keys.push(...moving);
  }
}
function distribute(show,dir){
  const {legs,trips,free}=analyze(show),boxes=legs[dir];
  let waiting=free[dir],moved=0;
  for(const t of trips.filter(t=>t.dir===dir)){
    if(!waiting.length)break;
    const existing=new Set(t.keys),wanted=new Set([...existing,...waiting.map(c=>c.key)]);
    // Never displace a case the operator explicitly assigned to this truck.
    if(t.plan.rejected.length||!t.confirmed||!t.v.payload||!t.v.doorW||!t.v.doorH)continue;
    let chosen=boxes.filter(c=>wanted.has(c.key)),plan=pack(t.v,chosen);
    // Keep automatic additions off over-rated or unweighed loads. Try
    // progressively smaller batches before moving to the next departure.
    if(t.v.axles){
      const unsettled=()=>plan.unknown||distribution(t.v,plan.placed).issues.length||plan.rejected.some(c=>existing.has(c.key))||
        checkDrops(t.v.axles,sequence(plan.placed)).some(stop=>stop.issues.length);
      let adding=chosen.filter(c=>!existing.has(c.key)&&c.known);
      const prior=chosen.filter(c=>existing.has(c.key));
      while(adding.length&&unsettled()){
        plan=pack(t.v,[...prior,...adding]);
        adding=adding.slice(0,Math.floor(adding.length/2));
      }
      if(unsettled())continue;
    }
    if(plan.rejected.some(c=>existing.has(c.key)))continue;
    const accepted=plan.placed.filter(c=>!existing.has(c.key)).map(c=>c.key);
    if(accepted.length){
      const packed=new Set(accepted);
      assign(show,accepted,t.id,dir);moved+=accepted.length;
      waiting=waiting.filter(c=>!packed.has(c.key));
    }
  }
  return moved;
}
function axleRows(t){
  const {v:{axles:a},balance:d}=t;
  return a?[['Front axle',d.loads.front,a.limitFront],['Rear axle',d.loads.rear,a.limitRear],['Gross',d.loads.gross,a.gross]]:[];
}
function summary(t){
  const {balance:d,u}=t;
  const notes=d.center?['Cargo center X/Y/Z '+d.center.map(u.size).join(' / ')+' '+u.sizeUnit,
    'Left / right '+u.weigh(d.left)+' / '+u.weigh(d.right),
    'Front / rear half '+u.weigh(d.nose)+' / '+u.weigh(d.tail)]:[];
  if(d.unknown)notes.push('Incomplete weights');
  if(!d.loads)notes.push('Axles not configured');
  return notes;
}
function balanceSheet(t,printing=false){
  const {balance:d,u,v}=t,a=v.axles;
  const min=Math.min(0,a?.frontX||0),max=Math.max(v.length,a?.rearX||0);
  const pos=x=>56+688*(x-min)/(max-min);
  const sketch=`<svg viewBox="0 0 800 108" class="fl-centers" role="img" aria-label="Cargo deck with nose at left, axle locations and cargo center">
    <rect x="${pos(0)}" width="${pos(v.length)-pos(0)}" y="24" height="56" rx="4" fill="#52728e" fill-opacity=".22" stroke="#7394ac"/>
    ${a?[a.frontX,a.rearX].map((x,i)=>`<path d="M${pos(x)} 20v64" stroke="#7badca" stroke-width="3" stroke-dasharray="6 2"/>
        <text x="${pos(x)}" y="97">${i?'Rear axle':'Front axle'}</text>`).join(''):''}
    <text x="${pos(0)}" y="11">Nose</text><text x="${pos(v.length)}" y="11">Door</text>
    <path d="M${pos(0)} 52H${pos(v.length)}" stroke="#84a1b7" stroke-width="1" stroke-dasharray="3 4"/>
    ${d.center?`<circle cx="${pos(d.center[0])}" cy="${24+56*d.center[1]/v.width}" r="7" fill="#f9ae56" stroke="#142337"/>`:''}
  </svg>`;
  const bars=axleRows(t).map(([name,n,limit])=>`<div class="fl-meter${n<=0||n>limit+1e-6?' fl-over':''}">
    <strong>${name} · ${(n*100/limit).toFixed(1)}%</strong><progress max="${limit}" value="${Math.max(0,n)}"></progress>
    <span>${u.weigh(n)} / ${u.weigh(limit)}</span></div>`).join('');
  const pct=n=>(100*n/d.mass).toFixed(1)+'%';
  return `<div class="fl-balance"><h3>Weight distribution</h3>
    <p>${e(summary(t).join(' · '))}</p>
    ${d.center?sketch+'<p>Orange dot · Cargo center, from front right corner of deck. Left '+pct(d.left)+' · Right '+pct(d.right)+' · Front half '+pct(d.nose)+' · Rear half '+pct(d.tail)+'</p>':''}
    ${a?`<div class="fl-bars">${bars}</div>
      <p>Axle locations from bulkhead · ${u.measure(a.frontX)} / ${u.measure(a.rearX)} · Empty weights · ${u.weigh(a.emptyFront)} / ${u.weigh(a.emptyRear)}
        · ${a.balance?(d.unknown?'Balance paused until weighed':'Automatic balance'):'Front packed'}</p>`:
      '<p>Add axle measurements and ratings for this departure to estimate axle loads.</p>'}
    ${d.stops?.length?`<details${printing||d.stops.some(s=>s.issues.length)?' open':''}><summary>Remaining axle loads between drops</summary>
      ${d.stops.map(s=>`<p class="${s.issues.length?'fl-warn fl-over':''}">After #${s.order} · ${e(s.id)} · Front ${u.weigh(s.loads.front)} · Rear ${u.weigh(s.loads.rear)} · Gross ${u.weigh(s.loads.gross)}</p>`).join('')}</details>`:''}
    <p>Static estimate for the cases aboard. Assumes uniform contents, two supports and a level deck. Check ratings and actual scale weights before departure.</p></div>`;
}
function report(t){
  const r=t.event,row=[dirName(t.dir),r.vehicle,r.start,r.end,r.location,r.destination,r.people,r.title,t.aboard,t.issues.join(' / ')];
  const weights=axleRows(t).map(([k,n,limit])=>t.u.weigh(n)+' / '+t.u.weigh(limit));
  return [['Leg','Vehicle','Departure','Arrival','Origin','Destination','Driver / crew','Trip','Load','Checks',
    'Order','Case ID','Name','Department','Weight','Contents','Destination / drop','Wave','Status','Tier','Position X/Y/Z','On case','Turned','Blocked by',
    'Unload order','Stacking','Lid load','Front axle / rating','Rear axle / rating','Gross / rating','Cargo balance'],
    ...t.manifest.map(c=>[...row,c.order,c.id,c.name,c.department,c.weight,c.contents,c.destination,c.wave,c.status,c.tier,c.position,c.support,c.turned,c.blocked,
      c.unload,c.stack,c.onLid,weights[0]||'',weights[1]||'',weights[2]||'',summary(t).join(' / ')])];
}
function diagram(t,tier=0){
  return Truck.diagram(t,null,tier,e);
}
function print(show,t){
  const r=t.event,levels=[...new Set(t.plan.placed.map(c=>c.tier))].sort((a,b)=>a-b);
  const headers=['Order','Case','Weight','Load position','Contents','Unload','Status'];
  return `<title>Truck manifest</title><style>@page{size:landscape;margin:12mm}
  body{font:11pt Arial;color:#142337}h1{font-size:17pt}h2{font-size:14pt}p{margin:4px 0}
  section{break-inside:avoid}table{width:100%;border-collapse:collapse;font-size:9pt}tr{break-inside:avoid}
  th,td{padding:6px;text-align:left;vertical-align:top;border:1px solid #9daebb;overflow-wrap:anywhere}
  svg{width:100%;max-height:105mm}line{stroke:#65748a}.truck-deck{fill:#f1f3f5;stroke:#15222f}
  .truck-box polygon{stroke:#142337}.truck-mark,.truck-side,text{dominant-baseline:middle;text-anchor:middle;fill:#142337;font-weight:bold}
  .truck-limit{fill:none;stroke:#91a2ad;stroke-dasharray:5 6}.truck-door{stroke-width:5;stroke:#10735d}
  .warn,.fl-over{font-weight:bold;color:#922c08}.fl-bars{display:flex;gap:16px;flex-wrap:wrap}
  .fl-meter{display:grid;gap:3px}.fl-balance h3{margin:6px 0}.fl-balance{break-inside:avoid;font-size:9pt}</style>
  <h1>${e(show.name)} · ${dirName(t.dir)} · ${e(r.vehicle||'Vehicle pending')} · ${e(r.title)}</h1>
  <p>${e(stamp(r.start))} – ${e(stamp(r.end))} · Warehouse time · ${e(r.location)} → ${e(r.destination)}</p>
  <p>Driver / crew · ${e(r.people||'Unassigned')} · ${e(t.aboard)} aboard · ${t.plan.placed.length} loaded · ${t.plan.rejected.length} left off</p>
  <p>${e([r.reference,r.notes].filter(Boolean).join(' · '))}</p>
  <p class="warn">${e(t.issues.join(' '))}</p>
  ${balanceSheet(t,true)}
  <section>${diagram(t)}</section>
  <table><thead><tr>${headers.map(h=>'<th>'+h+'</th>').join('')}</tr></thead><tbody>
  ${t.manifest.map(c=>`<tr><td>${c.order||'—'}</td><td><b>${e(c.id)} · ${e(c.name)}</b><br>${e(c.department)}</td><td>${e(c.weight)}</td>
    <td>${e(c.position)}${c.support?'<br>On '+e(c.support):''}${c.turned?'<br>Turned 90°':''}<br>${e(c.stack)}${c.onLid?'<br>On lid '+e(c.onLid):''}</td><td>${e(c.contents)}</td>
    <td>${e([c.unload&&'#'+c.unload,c.destination,c.wave&&'Wave '+c.wave,c.blocked&&'Blocked by '+c.blocked].filter(Boolean).join(' · '))}</td>
    <td class="${c.order?'':'warn'}">${e(c.status)}</td></tr>`).join('')}</tbody></table>
   <h2>Suggested unload sequence</h2><ol>${t.manifest.filter(c=>c.unload).sort((a,b)=>a.unload-b.unload).map(c=>'<li>'+e([c.id,c.name,c.destination,c.wave&&'Wave '+c.wave].filter(Boolean).join(' · '))+'</li>').join('')}</ol>
   ${levels.length>1?levels.map(i=>'<section><h2>'+e(r.vehicle)+' · Tier '+i+'</h2>'+diagram(t,i)+'</section>').join(''):''}`;
}
const button=(action,name,cls='')=>`<button type="button" data-fl="${action}" class="${cls}">${e(name)}</button>`;
const field=(key,label,v='',type='text',attrs='')=>`<label>${e(label)}<input name="${key}" type="${type}" value="${e(v)}" ${attrs}></label>`;
const select=(key,label,choices,v,attrs='')=>`<label>${e(label)}<select name="${key}" ${attrs}>${choices.map(([k,n])=>'<option value="'+e(k)+'"'+(String(k)===String(v)?' selected':'')+'>'+e(n)+'</option>').join('')}</select></label>`;
function render(ctx,work,section){
  const show=ctx.show,labels=section==='labels';
  work.innerHTML='<div class="fl"></div>';
  const pane=work.querySelector('.fl');
  if(!show){
    pane.innerHTML='<div class="fl-card"><h2>'+(labels?'Cable labels':'Truck departures')+'</h2><p>Create a booking or link a saved design to begin.</p>'+button('new','New show','primary')+'</div>';
    pane.querySelector('button').onclick=()=>ctx.editShow();return;
  }
  if(ctx.ui.logisticsShow!==show.id){
    ctx.ui.logisticsShow=show.id;
    delete ctx.ui.lines;delete ctx.ui.trips;
  }
  function dialog(title,body,action,submit){
    const d=document.createElement('dialog');
    d.className='fl-dialog';
    d.innerHTML='<form><h2>'+e(title)+'</h2>'+body+'<output role="alert"></output><footer><button type="button" data-close>Cancel</button><button class="primary">'+e(action)+'</button></footer></form>';
    work.append(d);
    const form=d.querySelector('form');
    d.onclose=()=>d.remove();
    form.querySelector('[data-close]').onclick=()=>d.close();
    form.onsubmit=ev=>{
      ev.preventDefault();
      try{
        submit(Object.fromEntries(new FormData(form)));
        if(d.isConnected)d.close();
      }catch(err){form.querySelector('output').textContent=err.message}
    };
    d.showModal();return form;
  }
  function mutate(fn,message){fn(show.fleet??={});ctx.save(message)}
  const kit={button,field,select,dialog,mutate};
  if(labels)return Thermal.render(ctx,work,kit);
  const ui=ctx.ui.trips??={dir:'out'};
  const {legs,trips,free}=analyze(show),u=fmt(show);
  let available=trips.filter(t=>t.dir===ui.dir);
  if(!available.length&&trips.length&&!ui.explicit){ui.dir=trips[0].dir;available=trips.filter(t=>t.dir===ui.dir)}
  const selected=available.find(t=>t.id===ui.id)||available[0];
  const boxes=legs[ui.dir];
  const choices=available.map(t=>[t.id,tripName(t.event)]);
  const owner=new Map(available.flatMap(t=>t.keys.map(k=>[k,t])));
  const manual=new Set((show.fleet?.extras||[]).map(c=>c.key));
  const rerender=()=>render(ctx,work,section);
  const $=sel=>pane.querySelector(sel);
  const t=selected;
  if(ui.tier&&!t?.plan.placed.some(c=>c.tier===ui.tier))ui.tier=0;
  pane.innerHTML=`<div class="fl-head"><div><h2>Truck departures</h2><p>Schedule each load in warehouse time. Assign a case once outbound and once on return.</p></div>
      <div class="row">${button('calendar','Calendar')}${button('case','Add case')}${button('trip','Add departure','primary')}</div></div>
    <div class="fl-head"><div class="row">${directions.map(([key,name])=>`<button data-fl="${key}" aria-pressed="${ui.dir===key}">${name} · ${trips.filter(t=>t.dir===key).length}</button>`).join('')}</div>
      <div class="row"><strong>${free[ui.dir].length} of ${boxes.length} unassigned</strong>${button('auto','Distribute unassigned')}</div></div>
    <div class="fl-trips">${available.map((x,i)=>`<button data-fl="select" data-i="${i}" aria-pressed="${x===selected}">
      <small>${e(stamp(x.event.start))}</small><strong>${e(x.event.vehicle||'Vehicle pending')} · ${e(x.event.title)}</strong>
      <span>${x.plan.placed.length} aboard · ${e(x.aboard)}</span>
      <span class="${x.issues.length?'fl-warn':'fl-pass'}">${x.plan.rejected.length?x.plan.rejected.length+' left off':x.issues.length?x.issues.length+' checks':'Fit checked'}</span></button>`).join('')}</div>
    ${!t?'<section class="fl-card"><h3>Schedule a '+(ui.dir==='out'?'departure':'return')+'</h3><p>Add a departure here or a Truck run in Calendar. Each gets an independent vehicle and load diagram.</p></section>':
    `<section class="fl-card"><div class="fl-head"><div><h3>${e(t.event.vehicle||'Vehicle pending')} · ${e(t.event.title)}</h3>
      <p>${e(stamp(t.event.start))} – ${e(stamp(t.event.end))} · ${e(t.event.location||'Origin pending')} → ${e(t.event.destination||'Drop pending')} · ${e(t.event.people||'Driver pending')}</p></div>
      <div class="row">${button('configure','Trip & vehicle')}${button('axles','Axles & balance')}${button('manifest','CSV')}${button('print','Load sheet','primary')}</div></div>
      <div class="fl-grid"><div class="fl-drawing">${diagram(t,ui.tier||0)}</div>
       <div class="fl-detail"><h3>${e(t.aboard)}</h3><p>${e(u.dims(t.v))} · ${e(t.v.doorW&&t.v.doorH?'Door '+u.measure(t.v.doorW)+' × '+u.measure(t.v.doorH):'Door pending')}</p>
       ${select('tier','Diagram',[[0,'All tiers'],...[...new Set(t.plan.placed.map(c=>c.tier))].sort((a,b)=>a-b).map(n=>[n,'Tier '+n])],ui.tier||0)}
       ${t.issues.map(m=>'<span class="fl-warn">'+e(m)+'</span>').join('')}
       ${t.plan.rejected.length?button('overflow','Release overflow') :''}
       ${t.keys.length!==t.manifest.length?button('orphan','Clear missing cases'):''}</div></div>
       ${balanceSheet(t)}</section>`}
    <section class="fl-card"><div class="fl-head"><div><h3>Case assignments</h3>
    <p>Set stacking and unload waves separately for each leg. Earlier waves come off first where clearance permits.</p></div>
    <div class="row"><input name="search" placeholder="Case, wave or contents" aria-label="Search cases" value="${e(ui.q)}">
      ${select('order','Sort by',[['order','Load order'],['unload','Unload order']],ui.order||'order')}
      ${select('filter','Show',[['all','All cases'],['free','Unassigned'],['trip','This departure'],['off','Left off']],ui.filter||'all')}</div></div>
    <div class="fl-scroll"><table><thead><tr><th>Case</th><th>Size and weight</th><th>Departure</th><th>Load</th><th>Unload</th></tr></thead><tbody></tbody></table></div></section>`;
  $('[data-fl=auto]').disabled=!free[ui.dir].length||!available.length;
  const placed=new Map(available.flatMap(t=>[...t.plan.placed,...t.plan.rejected].map(c=>[c.key,c])));
  function draw(){
    const visible=boxes.filter(c=>{
      const trip=owner.get(c.key);
      if((ui.filter==='free'&&trip)||(ui.filter==='trip'&&(!trip||trip!==t))||(ui.filter==='off'&&!placed.get(c.key)?.reason))return false;
      return [c.id,c.name,c.department,c.wave,c.destination,lineContent(c)].join(' ').toLowerCase().includes((ui.q||'').trim().toLowerCase());
    }).sort((a,b)=>(owner.get(a.key)===t?0:1)-(owner.get(b.key)===t?0:1)||(placed.get(a.key)?.[ui.order||'order']||Infinity)-(placed.get(b.key)?.[ui.order||'order']||Infinity)||a.no-b.no);
    $('tbody').innerHTML=visible.map(c=>{
      const trip=owner.get(c.key),p=placed.get(c.key),i=c.no-1;
      const load=p?.reason|| (p?'#'+p.order+' · Tier '+p.tier:'—');
      return `<tr data-no="${c.no}" class="${ui.selected===c.no?'fl-active':''}"><td><strong>${e(c.id)} · ${e(c.name)}</strong>
       <small>${e([c.department,lineContent(c)].filter(Boolean).join(' · '))}</small>
       ${manual.has(c.key)?'<button type="button" class="small" data-fl="manual" data-i="'+i+'">Edit</button>':''}</td>
       <td>${e(u.dims(c))}<small>${e(u.load(c))}</small><small>${e(stacking(c,u))}${p?.above?' · On lid '+u.weigh(p.above):''}</small></td>
       <td>${select('assign','', [['','Unassigned'],...choices],trip?.id||'','data-i="'+i+'" aria-label="Assign '+e(c.id)+'"')}</td>
       <td class="${p?.reason?'fl-warn':''}">${e(load)}<small>${p&&!p.reason?e([p.x,p.y,p.z].map(u.size).join(' / ')+' '+u.sizeUnit):''}</small></td>
       <td>${p?.unload?'<strong>#'+p.unload+'</strong> ':''}${e(c.destination||'-')}${c.wave?'<small>Wave '+e(c.wave)+'</small>':''}
       <button type="button" class="small" data-fl="policy" data-i="${i}">${c.custom?'Edit rules':'Case rules'}</button></td></tr>`;
    }).join('')||'<tr><td colspan="5">'+(boxes.length?'No matching cases.':'Add a case or link a show with a Truck pack.')+'</td></tr>';
  }
  draw();
  function measure(key,name,number,kind='size',required=true){
    const factor=kind==='size'?u.sizeFactor:u.massFactor;
    return field(key,name+' · '+(kind==='size'?u.sizeUnit:u.weightUnit),number==null?'':Number((number/factor).toFixed(6)),'number',
      'min="0.000001" max="10000000" step="any" '+(required?'required':''));
  }
  function readNumber(value,old,factor){
    if(!value)return null;
    const n=+value;
    if(!safePositive(n))throw Error('Enter a positive measurement.');
    return old!=null&&n===Number((old/factor).toFixed(6))?old:n*factor;
  }
  function configure(original){
    const v=original?.v||selected?.v||{...Truck.vehicleDefault(),...show.production?.truck?.vehicle};
    const r=original?.event||{title:ui.dir==='back'?'Return run':'Truck run',start:show.start,end:''};
    const clocks=original?.event.allDay?'<p>Editing this all-day departure converts it to a timed truck run.</p>':'';
    dialog(original?'Trip & vehicle':'Add departure',clocks+`<div class="fl-pair">
      ${field('title','Run name',r.title,'text','required maxlength="90"')}${select('dir','Leg',directions,ui.dir)}
      ${field('vehicle','Vehicle ID',r.vehicle,'text','required maxlength="90"')}${field('people','Drivers & riders',r.people,'text','maxlength="500"')}
      ${field('start','Departure · warehouse',''+(r.start||''),'datetime-local','required')}${field('end','Arrival · warehouse',r.end,'datetime-local','required')}
      ${field('location','Origin',r.location,'text','maxlength="160"')}${field('destination','Destination',r.destination,'text','maxlength="160"')}
      </div><h3>Usable cargo space</h3><p>Check the suggested dimensions against this trip’s actual vehicle.</p>
      <div class="fl-pair">
      ${measure('length','Length',v.length)}${measure('width','Width',v.width)}${measure('height','Height',v.height)}
      ${measure('doorW','Door width',v.doorW)}${measure('doorH','Door height',v.doorH)}
      ${measure('payload','Payload limit',v.payload,'mass')}${measure('reserve','Warning reserve',v.reserve,'mass',false)}
      </div><p>Saving updates the truck run in Calendar. Remove departures there. Changing a leg releases cases assigned to this trip.</p>`,
    'Save departure',values=>{
      const update=Calendar.buildEntry({...r,...values,allDay:false,type:'truck'});
      if(!update.vehicle)throw Error('Enter a vehicle ID.');
      const vehicle={name:update.vehicle};
      for(const k of vFields)vehicle[k]=readNumber(values[k],v[k],['payload','reserve'].includes(k)?u.massFactor:u.sizeFactor);
      validateVehicle(vehicle);
      if(original&&simple(original.event.vehicle)===simple(update.vehicle)&&original.confirmed&&v.axles)vehicle.axles={...v.axles};
      const id=original?.id||ctx.uid();
      if(original)Object.assign(r,update);
      else show.events.push({...update,id});
      const load=loadFor(show,{id,dir:values.dir});
      if(load.dir!==values.dir)load.keys=[];
      Object.assign(load,{dir:values.dir,v:vehicle,vehicle:update.vehicle});
      Object.assign(ui,{dir:values.dir,id,tier:0,selected:0});
      ctx.save('Departure and vehicle saved.');
    });
  }
  function editAxles(){
    if(!t.confirmed)return ctx.toast('Confirm this departure in Trip & vehicle before adding axle data.');
    const previous=t.v.axles;
    const form=dialog('Axles & balance · '+t.event.vehicle,
      `<p>Use a rigid vehicle with two supports. Enter axle center positions from the front wall of the cargo deck, positive toward the rear door. Use a negative front position for an axle ahead of the box.</p>
       <div class="fl-pair">${axleMeasures.map(([k,label],i)=>i<2?
        field(k,label+' · '+u.sizeUnit,previous?Number((previous[k]/u.sizeFactor).toFixed(6)):'','number','step="any" required'):
        measure(k,label,previous?.[k],'mass')).join('')}</div>
       <p>Use scale weights for the ready-to-drive truck without these cases. Enter all ratings from the actual vehicle. Do not use a trailer or multi-axle combination.</p>
       <label><input type="checkbox" name="balance" ${previous?.balance!==false?'checked':''}> Shift the load within free deck space to balance axle use and center the weight across the truck.</label>
       ${previous?'<label><input type="checkbox" name="clear"> Remove measurements and restore front packing</label>':''}`,
      'Save axle setup',values=>{
        let axles;
        if(!values.clear){
          axles={balance:!!values.balance};
          for(const [i,[k]] of axleMeasures.entries()){
            if(i<2)axles[k]=previous&&+values[k]===Number((previous[k]/u.sizeFactor).toFixed(6))?previous[k]:+values[k]*u.sizeFactor;
            else axles[k]=readNumber(values[k],previous?.[k],u.massFactor);
          }
          validateAxles(axles);
        }
        const load=loadFor(show,t);
        if(axles)load.v.axles=axles;
        else delete load.v.axles;
        ctx.save('Weight distribution updated.');
      });
    if(previous)form.elements.clear.onchange=()=>{
      for(const [k] of axleMeasures)form.elements[k].disabled=form.elements.clear.checked;
    };
  }
  function editPolicy(c){
    const extra=manual.has(c.key),source=cases(show)[c.no-1],support=source.accepts&&source.accepts!=='none'&&source.top;
    const modes=extra?supports:support?supports.filter(([k])=>k==='none'||k===source.accepts):[supports[0]];
    const form=dialog('Case rules · '+c.id,`
      <p>${dirName(ui.dir)} · ${e(c.name)}. Lower waves unload first. Leave the wave blank for automatic ordering.</p>
      <div class="fl-pair">${field('wave','Unload wave',c.wave||'','number','min="1" max="9999" step="1"')}
      ${field('destination','Unload point',c.destination||'','text','maxlength="160"')}</div>
      <h3>Stacking limits</h3>
      ${extra?'<p>Enter a rated lid capacity only for cases designed to support other cases.</p>':
        '<p>Design · '+e(stacking(source,u))+'. Use Truck pack in the room to change the physical ratings.</p>'}
      <label><input type="checkbox" name="floor" ${c.floor?'checked':''} ${!extra&&source.floor?'disabled':''}> Must sit on the floor</label>
      <div class="fl-pair">${select('accepts','Allow on lid',modes,c.accepts||'none')}
      ${measure('top','Maximum lid load',c.top||source.top||null,'mass')}</div>
      ${extra?field('group','Case group',c.group||'','text','maxlength="90"')+field('allow','Allowed groups, comma separated',c.allow||'','text','maxlength="300"'):''}
      ${c.custom?'<label><input type="checkbox" name="reset"> Reset all rules for this leg</label>':''}`,
      'Apply rules',values=>{
        const rule={key:c.key,dir:ui.dir,wave:+values.wave||0,destination:text(values.destination),floor:!!values.floor||!extra&&source.floor,
          group:extra?text(values.group):text(source.group),allow:extra?text(values.allow):text(source.allow),
          accepts:values.accepts,top:null};
        if(!values.reset){
          if(rule.accepts!=='none'){
            rule.top=readNumber(values.top,c.top,u.massFactor);
            if(!extra&&rule.top>source.top+1e-6)throw Error('Lid limit exceeds the saved case rating.');
          }
          validateRule(rule);
        }
        mutate(f=>{
          f.rules=(f.rules||[]).filter(x=>x.key!==c.key||x.dir!==ui.dir);
          if(!values.reset)f.rules.push(rule);
        },'Case rules updated. Review loading and unloading order.');
      });
    const f=form.elements;
    form.onchange=()=>{
      const reset=!!f.reset?.checked;
      f.top.disabled=reset||f.accepts.value==='none';
      f.top.closest('label').hidden=f.top.disabled;
      f.wave.disabled=reset;
      if(extra)f.allow.closest('label').hidden=f.accepts.value!=='list';
    };
    form.onchange();
  }
  function editBox(row){
    const original=row&&show.fleet.extras.find(c=>c.key===row.key);
    const c=original?{...original,length:original.dimensions[0],width:original.dimensions[1],height:original.dimensions[2]}:Truck.newCase();
    dialog(row?'Edit extra case':'Add extra case',`<div class="fl-pair">${field('name','Case name',c.name,'text','required maxlength="90"')}
      ${field('department','Department',c.department,'text','maxlength="50"')}
      ${measure('length','Length',c.length)}${measure('width','Width',c.width)}
      ${measure('height','Height',c.height)}${measure('mass','Gross weight',c.mass,'mass')}
      ${field('destination','Unload point',c.destination,'text','maxlength="90"')}
      ${field('wave','Wave',c.wave||'','number','step="1" min="1" max="9999"')}</div>
      ${field('description','Contents',c.description,'text','maxlength="400"')}
      <label><input type="checkbox" name="rotate" ${c.rotate?'checked':''}> Allow a 90° turn</label>
      <p>Extra cases start on the floor. Use Case rules to set stacking and drop order per leg. These cases do not create inventory holds.</p>
      ${row?'<label><input type="checkbox" name="remove"> Remove this extra case from all departures</label>':''}`,
    'Save case',v=>{
      const name=v.name.trim();if(!name)throw Error('Name the case.');
      const dimensions=['length','width','height'].map(k=>readNumber(v[k],c[k],u.sizeFactor));
      const mass=readNumber(v.mass,c.mass,u.massFactor);
      mutate(f=>{
        f.extras=(f.extras||[]).filter(x=>x.key!==row?.key);
        if(v.remove){
          for(const l of f.loads||[])l.keys=l.keys.filter(k=>k!==row.key);
          if(f.rules)f.rules=f.rules.filter(x=>x.key!==row.key);
          return;
        }
        let tag=original?.tag||original?.id;
        if(!row){
          const taken=new Set(allCases(show).map(c=>c.id));
          let next=Number.isSafeInteger(f.nextCase)&&f.nextCase>0?f.nextCase:1;
          do{tag='X'+String(next++).padStart(2,'0')}while(taken.has(tag));
          f.nextCase=next;
        }
        f.extras.push({floor:true,contents:[],...original,name,id:original?.id||tag,tag,key:row?.key||ctx.uid(),
          department:v.department.trim(),dimensions,mass,known:true,wave:+v.wave||0,
          destination:v.destination.trim(),rotate:!!v.rotate,description:v.description.trim()});
      },v.remove?'Case removed.':'Extra case saved.');
    });
  }
  function highlight(no){
    Object.assign(ui,{selected:no,q:'',filter:'trip'});
    $('[name=search]').value='';$('[name=filter]').value='trip';draw();
    $('tr[data-no="'+no+'"]')?.scrollIntoView?.({block:'nearest'});
  }
  pane.onkeydown=ev=>{
    const item=ev.target.closest('[data-pick]');
    if(item&&(ev.key==='Enter'||ev.key===' ')){ev.preventDefault();highlight(+item.dataset.pick)}
  };
  pane.onclick=ev=>{
    const hit=ev.target.closest('[data-pick]');
    if(hit)return highlight(+hit.dataset.pick);
    const b=ev.target.closest('[data-fl]');if(!b)return;
    const key=b.dataset.fl;
    if(key==='calendar')ctx.go('calendar');
    if(key==='trip')configure();
    if(key==='configure')configure(t);
    if(key==='axles')editAxles();
    if(key==='policy')editPolicy(boxes[+b.dataset.i]);
    if(key==='case')editBox();
    if(key==='manual')editBox(boxes[+b.dataset.i]);
    if(key==='select'||key==='out'||key==='back'){
      Object.assign(ui,{dir:key==='select'?ui.dir:key,id:key==='select'?available[+b.dataset.i].id:'',tier:0,selected:0,explicit:true});
      rerender();
    }
    if(key==='auto'){
      const count=distribute(show,ui.dir);
      if(!count)return ctx.toast('No cases added. Confirm vehicle limits, weights and available space.');
      ui.filter='all';ctx.save(count+' cases assigned. Check each departure before loading.');
    }
    if(key==='overflow'){
      assign(show,t.plan.rejected.map(c=>c.key),'',ui.dir);
      ui.filter='free';ctx.save('Overflow released. Choose another truck or distribute again.');
    }
    if(key==='orphan'){
      const known=new Set(boxes.map(c=>c.key));
      loadFor(show,t).keys=t.keys.filter(k=>known.has(k));ctx.save('Removed missing cases from this departure.');
    }
    if(key==='print'||key==='manifest'){
      const base='Load-'+(t.event.vehicle||'Truck').replace(/[^A-Za-z0-9_-]+/g,'-').slice(0,42)+'-'+t.event.start.replace(/[^0-9]/g,'');
      if(key==='print')ctx.download(base+'.html',new Blob([print(show,t)],{type:'text/html'}));
      else ctx.csv(base+'.csv',report(t));
    }
  };
  $('[name=search]').oninput=ev=>{ui.q=ev.target.value;draw()};
  pane.onchange=ev=>{
    const el=ev.target;
    if(el.name==='order'){ui.order=el.value;draw()}
    if(el.name==='filter'){ui.filter=el.value;draw()}
    if(el.name==='tier'){ui.tier=+el.value;$('.fl-drawing').innerHTML=diagram(t,ui.tier)}
    if(el.name==='assign'){
      const box=boxes[+el.dataset.i];
      assign(show,[box.key],el.value,ui.dir);
      Object.assign(ui,{id:el.value||ui.id,tier:0,selected:box.no});
      ctx.save(el.value?'Case assigned. Fit and weight recalculated.':'Case released.');
    }
  };
}
function review(ctx,work){
  const show={id:'rehearsal',name:'Crew check',events:[1,2].map(n=>({type:'truck',title:'Run',vehicle:'Box '+n,id:'e'+n,start:'2027-04-01T10:00',end:'2027-04-01T12:00'})),
    production:{cables:[{id:'VID-001',from:'Camera 1',to:'Switcher'}],
      cases:[1,2].map(n=>({id:'C-0'+n,tag:n,key:'case'+n,dimensions:[100,80,60],known:true,mass:70,name:'Case '+n,contents:[]}))}};
  const db={shows:[show]},test={...ctx,db,show,ui:{},save:()=>{}};
  for(const t of departures(show))Object.assign(loadFor(show,t),{vehicle:t.event.vehicle,v:{length:180,width:100,height:100,doorW:90,doorH:80,payload:100}});
  const panel=document.createElement('div');
  show.fleet.loads[0].v.axles={frontX:0,rearX:180,emptyFront:200,emptyRear:200,limitFront:400,limitRear:400,gross:600,balance:true};
  show.fleet.rules=[{dir:'out',key:'case1',wave:1,destination:'Dock',floor:true,group:'',allow:'',accepts:'none',top:null}];
  if(distribute(show,'out')!==2||analyze(show).trips.some(t=>t.plan.placed.length!==1))throw Error('Truck allocation failed.');
  const first=analyze(show).trips[0];
  if(Math.abs(first.balance.loads.front-235)>1e-6||first.manifest[0].unload!==1)throw Error('Axle balance or unloading sequence failed.');
  render(test,panel,'fleet');
  if(!panel.querySelector('svg.truck-drawing')||!panel.querySelector('svg.fl-centers')||panel.querySelectorAll('.fl-meter').length!==3)throw Error('Load diagram missing.');
  Thermal.record(show,Thermal.rows(show)[0].qrB,'Pass','TP','');
  validate(db);render(test,panel,'labels');
  if(panel.querySelectorAll('.fl-label').length!==2||issues(db,show).length)throw Error('Cable checks failed.');
}
const api={render,validate,mobile,issues,analyze,assign,distribute,departures,report,print,review,distribution,sequence,recordTest:Thermal.record,recordBatch:Thermal.recordBatch};
root.TSAVFleet=api;
if(typeof module!=='undefined')module.exports=api;
})(typeof window==='undefined'?globalThis:window);
