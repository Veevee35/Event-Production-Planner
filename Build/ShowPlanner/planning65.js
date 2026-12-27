// Project creation, resource planning, department handoff and retrospective analysis.
(function(root){
'use strict';
const B=root.TSAVBooking||require('./booking.js');
const O=root.TSAVOperations||require('./operations.js');
const Tools=root.TSAVProductionTools||require('./production-tools.js');
const assert=(ok,msg='Check the production plan.')=>{if(!ok)throw Error(msg)};
const iso=t=>new Date(t*60000).toISOString().slice(0,16);
const at=t=>Date.parse(t+'Z')/60000;
const stamp=t=>typeof t==='string'&&/^[1-9]\d{3}-\d\d-\d\dT\d\d:\d\d$/.test(t)&&Number.isFinite(at(t))&&iso(at(t))===t;
const round=n=>Math.round(n*100)/100;
const sum=(a,key)=>a.reduce((n,x)=>n+key(x),0);
const whole=(n,lo=0,hi=1e6)=>Number.isInteger(n)&&n>=lo&&n<=hi;
const amount=(n,lo=0,hi=1e8)=>Number.isFinite(n)&&n>=lo&&n<=hi;
const str=(s,n=160)=>typeof s==='string'&&s.length<=n;
const named=(s,n)=>str(s,n)&&s.trim().length>0;
const dates=t=>t?.replace('T',' ')||'—';
const cash=n=>n==null?'Unknown':n.toLocaleString('en-US',{style:'currency',currency:'USD',maximumFractionDigits:2});
const clone=v=>JSON.parse(JSON.stringify(v));
const escape=x=>String(x??'').replace(/[&<>"']/g,ch=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[ch]));
const types=['Conference','Concert','Worship','Banquet'];
const responsibilities={audio:'Audio',lighting:'Lighting',video:'Video',stream:'Stream recording'};
const bookFields={issue:'Issue or revision',address:'Venue and entrance',contact:'Emergency contact and phone',venue:'Venue duty manager',medical:'Medical point and contact',assembly:'Meeting point',details:'Distribution notes'};
function validateBrief(b){
 assert(b&&named(b.name,100)&&str(b.venue)&&types.includes(b.preset)&&whole(b.guests,1,20000)&&whole(b.cameras,1,12),'Enter a production name, event type, attendance and camera count.');
 assert(amount(b.width,20,3280)&&amount(b.depth,20,3280)&&amount(b.budget)&&stamp(b.start)&&whole(b.length,15,1440)&&amount(b.rate,0,50000),'Check dimensions in feet, start time, duration, budget and hourly rate.');
 assert(Object.keys(responsibilities).every(k=>typeof b[k]==='boolean')&&(!b.stream||b.video),'Enable video for a stream recording.');
 assert((b.stageW==null&&b.stageD==null)||(amount(b.stageW,.01,b.width+.02)&&amount(b.stageD,.01,b.depth+.02)),'Check the previewed stage dimensions.');
 assert(str(b.notes,1000)&&str(b.lead,90)&&!(/[,;\n\r]/.test(b.lead)),'Use one name for the production lead.');
}
function validate(db){
 for(const p of db.stock)if(p.setup65!=null)assert(amount(p.setup65,0,1440),'Check product setup minutes.');
 for(const s of db.shows){
  if(s.brief65!=null)validateBrief(s.brief65);
  if(s.book65!=null)assert(Object.keys(bookFields).every(k=>str(s.book65[k]??'',500))&&typeof s.book65.contacts==='boolean','Check book details.');
  if(s.critical65!=null){
   const v=s.critical65;
   assert(stamp(v.rehearsal)&&stamp(v.doors)&&v.rehearsal<=v.doors&&whole(v.rehearse,0,1440)&&whole(v.delay,0,1440)&&str(v.step,300),'Check rehearsal, doors and delay.');
  }
 }
}
function defaults(db){
 return {name:'New production',venue:'',preset:'Conference',guests:250,width:80,depth:110,budget:12000,rate:55,
  cameras:2,audio:true,lighting:true,video:true,stream:false,start:iso(at(B.warehouseTime(db).slice(0,10)+'T08:00')+7*1440),length:120,lead:'',notes:''};
}
function nativeRequest(b){
 validateBrief(b);
 return {name:b.name,guests:b.guests,preset:b.preset,widthCm:round(b.width*30.48),depthCm:round(b.depth*30.48),
  audio:b.audio,lighting:b.lighting,video:b.video,cameras:b.cameras};
}
function program(b){
 validateBrief(b);
 const live=['Concert','Worship'].includes(b.preset),banquet=b.preset==='Banquet';
 const size=b.guests<=150?1:b.guests<=500?2:b.guests<=1500?3:4;
 const stageW=b.stageW??Math.max(8,Math.min(8*Math.floor((b.width-8)/8),8*(size+1+(live?1:0))));
 const stageD=b.stageD??Math.min(4*Math.floor((b.depth-12)/4),live?16:8);
 const area=Math.max(0,b.width-8)*Math.max(0,b.depth-stageD-18);
 const planningSeats=Math.floor(area/(banquet?15:9));
 const equipment=[],roles=[],steps=[];
 const add=(category,id,name,qty,rate)=>equipment.push({category,key:id,name,qty,rate});
 const role=(name,count=1)=>{for(let i=1;i<=count;i++)roles.push(name+(count>1?' '+i:''))};
 const step=(id,label,dept,minutes,people,after,area='')=>steps.push({id,label,dept,minutes,people,area,after,ready:'',who:'',caseId:''});
 add('Staging','design65:deck','Stage deck 4 × 8 ft',Math.ceil(round(stageW*stageD/32)),35);
 add('Furniture','seat','Chair',b.guests,2);
 if(banquet)add('Furniture','round','Round table',Math.ceil(b.guests/8),14);
 role('Production lead');role('Stage technician',size+1);
 step('mark','Mark stage and audience','Stage',15+5*size,2,[],'Room');
 step('stage','Build stage','Stage',Math.min(1440,Math.ceil(20+stageW*stageD/8)),2,['mark'],'Stage');
 step('chairs','Set seating','Stage',Math.min(1440,Math.ceil(15+b.guests/(size*3))),size,['mark'],'Audience');
 const systems=['stage','chairs'];
 if(b.audio){
  add('Audio','design65:pa','Main speaker',size*2,95);
  add('Audio','design65:mixer','Audio console',1,280);
  add('Audio','design65:mic','Wireless microphone',live?8:4,50);
  role('Audio engineer');if(live)role('Monitor engineer');
  step('audio','Install and tune PA','Audio',35+20*size,2,['stage'],'Audio');systems.push('audio');
 }
 if(b.lighting){
  add('Lighting','design65:wash','LED wash',size*4+(live?8:0),40);
  add('Lighting','design65:desk','Lighting console',1,200);role('Lighting operator');
  step('light','Focus and program','Lighting',30+15*size,2,['stage'],'Lighting');systems.push('light');
 }
 if(b.video){
  add('Video','design65:screen','Presentation display',b.width>=60?2:1,365);
  add('Video','switcher','Video switcher',1,280);add('Video','camera','Camera',b.cameras,165);
  role('Video director');role('Camera operator',b.cameras);
  step('video','Patch cameras and displays','Video',35+10*b.cameras,2,['stage'],'Video');systems.push('video');
 }
 if(b.stream){
  add('Video','design65:encoder','Streaming encoder',1,175);role('Stream technician');
  step('stream','Test stream and recording','Video',20,1,['video']);systems.push('stream');
 }
 step('check','Integrated line check','Show',30,Math.min(roles.length,4),systems,'Room');
 const plan={start:b.start,crew:roles.length,unload:4,steps};
 const schedule=Tools.sequence(plan),setup=Math.max(...schedule.map(t=>at(t.end)))-at(b.start);
 const rehearse=at(b.start)+setup+15,doors=rehearse+60,show=doors+30,end=show+b.length,cut=end+Math.ceil(setup/2);
 assert(cut<at('9999-12-31T23:59'),'Choose an earlier show date.');
 return {equipment,stageW,stageD,planningSeats,plan,roles,setup,rehearse,doors,show,end,cut,hours:Math.ceil((cut-at(b.start))/15)/4};
}

function draft(db,b,uid,picks={}){
 const d=program(b),stock=new Map(db.stock.map(p=>[p.key,p]));
 const lines=[],items=[],additions=[],rows=[];
 for(const x of d.equipment){
  const pick=picks[x.key]||{},key=pick.key||x.key;
  let p=stock.get(key);
  if(!p){
   assert(key===x.key,'The selected product is no longer available.');
   p={key,name:x.name,category:x.category,owned:null};if(pick.qty!==0)additions.push(p);
  }
  const rate=pick.rate??p.spec?.cost??x.rate,qty=pick.qty??x.qty;
  assert(whole(qty,0,1e6)&&amount(rate),'Check order quantity and estimated unit cost.');
  const row={...x,key,original:x.key,qty,rate,product:p.name,profile:p.spec?.cost!=null};
  rows.push(row);
  if(!qty)continue;
  assert(!items.some(i=>i.key===key),'Use one row per warehouse product. Combine the quantities and zero the extra row.');
  items.push({key,qty,ordered:0,manual:false});
  lines.push({id:uid(),name:p.name,origin:'gear',ref:key,category:'Equipment',qty,rate});
 }
 const id=uid(),roster=d.roles.map((role,i)=>({id:uid(),name:(!i&&b.lead)||'Open '+role+' · '+id.slice(0,6),
  role,status:'pending',availability:'unknown',general:true,contact:'',notes:!i&&b.lead?'':'Assign a named crew member before issuing a packet.'}));
 for(const m of roster)lines.push({id:uid(),category:'Labor',origin:'people',ref:m.id,name:m.role,qty:1,hours:Math.min(8,d.hours),rate:b.rate,ot:Math.max(0,d.hours-8),factor:1.5});
 const keys=new Map(d.plan.steps.map(x=>[x.id,uid()]));
 const steps=d.plan.steps.map(t=>({...t,id:keys.get(t.id),after:t.after.map(k=>keys.get(k))}));
 if(b.lead)for(const t of steps)if(t.dept==='Show')t.who=b.lead;
 const tasks=steps.map(t=>({id:t.id,name:t.label,department:t.dept,who:t.who,due:'',requires:[...t.after],local:true,done:false}));
 const loadPlan={...d.plan,steps};
 const ev=(type,title,a,z,more={})=>({type,id:uid(),title,start:iso(a),end:iso(z),location:b.venue,people:'',...more});
 const events=[ev('call','Crew call',at(b.start),at(b.start)),...Tools.sequence(loadPlan).map(t=>ev('setup',t.label,at(t.start),at(t.end),{installTask:t.id,people:t.who,notes:t.dept+' · '+t.people+' crew'})),
  ev('rehearsal','Rehearsal',d.rehearse,d.rehearse+45),ev('custom','Doors',d.doors,d.doors,{doors65:true}),
  ev('show',b.name,d.show,d.end),ev('strike','Strike',d.end,d.cut),ev('cut','Crew cut',d.cut,d.cut)];
 const cost=round(sum(lines,O.cost));
 assert(amount(cost),'Reduce amounts or split this production into separate bookings.');
 const show={id,name:b.name,venue:b.venue,start:b.start,end:iso(d.cut),notes:b.notes,items,events,roster,loadPlan,
  production:{tasks,cases:[],cables:[],routes:[],power:[],checks:{},leads:{}},budget:{revenue:b.budget,lines},brief65:clone(b)};
 return {...d,show,cost,rows,additions};
}

// Optimize each independent family by minimum-cost flow. Keep current reservations
// fixed until approved. Only unused stock can supply the proposed replacements.
const metrics=['cost','cube','power','setup'];
const modes=['Balanced','Cost','Truck space','Power','Setup time'];
const weights=(priority,i)=>priority===modes[0]?1:priority===modes[i+1]?1:0;
function measures(p){
 const v=p.spec;
 if(!v||!named(v.family)||!named(v.io)||![v.width,v.height,v.depth,v.output,v.weight].every(x=>amount(x,.001,1e9))||
  !amount(v.power,0,1e9)||!amount(v.cost,0,1e9)||!amount(p.setup65,0,1440))return null;
 return [v.cost,v.width*v.depth*v.height/1e9,v.power,p.setup65];
}
function minFlow(count,start,end,arcs){
 const graph=Array.from({length:count},()=>[]);
 for(const a of arcs){
  const rev={to:a.from,n:0,cost:-a.cost};rev.back=a;a.back=rev;
  graph[a.from].push(a);graph[a.to].push(rev);
 }
 for(;;){
  const dist=Array(count).fill(Infinity),prev=Array(count);dist[start]=0;
  for(let k=0;k<count-1;k++){
   let changed=false;
   for(let i=0;i<count;i++){
    if(dist[i]===Infinity)continue;
    for(const a of graph[i]){
     if(!a.n||dist[a.to]<=dist[i]+a.cost)continue;
     dist[a.to]=dist[i]+a.cost;prev[a.to]=a;changed=true;
    }
   }
   if(!changed)break;
  }
  if(!prev[end])break;
  let n=Infinity;
  for(let j=end;j!==start;j=prev[j].back.to)n=Math.min(n,prev[j].n);
  for(let j=end;j!==start;j=prev[j].back.to){prev[j].n-=n;prev[j].back.n+=n}
 }
}
function optimize(db,s,mode='Balanced'){
 assert(modes.includes(mode));
 const warnings=[],candidates=[],moves=[],before=[0,0,0,0],after=[0,0,0,0];
 const group=new Map(),product=new Map(db.stock.map(p=>[p.key,p])),sel=B.analyze(db,s);
 const scanned=new Map();
 for(const a of db.assets||[])if(a.showId===s.id)scanned.set(a.key,(scanned.get(a.key)||0)+1);
 const locked=s.seals?.some(x=>x.status==='sealed')||!!s.picks?.length;
 if(!s.start||!s.end||locked)return {moves,warnings:[locked?'Review sealed cases and picks before swapping.':'Set both booking dates before optimizing.'],before,after,units:0};
 for(const i of sel.lines.values()){
  if(!i.qty)continue;
  const p=product.get(i.key),m=p&&measures(p);
  if(!m||i.tentative||!B.demandOf(i)){
   warnings.push((p?.name||i.key)+' · '+(!m?'Incomplete product profile':'Held or covered by an order'));continue;
  }
  const out=scanned.get(i.key)||0;
  const need=B.demandOf(i)-out;
  if(need<=0)continue;
  const others=sel.peak.get(i.key)?.qty||0,capacity=B.balance(p,i,others);
  const deficit=capacity.missing;
  if(deficit==null){warnings.push(p.name+' · Missing owned quantity');continue}
  const k=JSON.stringify([p.category,p.spec.family.trim().toLowerCase(),p.spec.io.trim().toLowerCase()]);
  if(!group.has(k))group.set(k,[]);
  group.get(k).push({p,m,need,missing:Math.min(need,deficit)});
 }
 for(const requests of group.values()){
  const supply=new Map(),pairs=[];
  if(requests.length>60){warnings.push('Split families larger than 60 requested SKUs for optimization.');continue}
  for(const r of requests){
   for(const alt of Tools.alternatives(db,s,r.p.key)){
    const m=measures(alt.p);
    if(alt.rank>2||!m)continue;
    if(!supply.has(alt.p.key))supply.set(alt.p.key,{p:alt.p,m,free:alt.free});
    pairs.push({r,a:supply.get(alt.p.key)});
   }
  }
  if(supply.size>120){warnings.push('Narrow the equipment family to 120 or fewer alternatives.');continue}
  const max=metrics.map((_,i)=>Math.max(...requests.map(r=>r.m[i]),...Array.from(supply.values(),v=>v.m[i]),.000001));
  const score=m=>Math.round(sum(metrics.map((_,i)=>weights(mode,i)*m[i]/max[i]),x=>x)*100000);
  const arcs=[];let n=1;
  for(const r of requests)r.id=n++;
  for(const v of supply.values())v.id=n++;
  const end=n++;
  for(const r of requests){
   arcs.push({from:0,to:r.id,n:r.need,cost:0},{from:r.id,to:end,n:r.need-r.missing,cost:score(r.m)});
  }
  for(const v of supply.values())arcs.push({from:v.id,to:end,n:v.free,cost:score(v.m)});
  for(const p of pairs)arcs.push(p.arc={from:p.r.id,to:p.a.id,n:p.r.need,cost:1});
  minFlow(n,0,end,arcs);
  for(const {r,a,arc} of pairs)if(arc.back.n){
   const qty=arc.back.n;
   moves.push({from:r.p.key,to:a.p.key,source:r.p.name,product:a.p.name,qty,deltas:r.m.map((x,i)=>(a.m[i]-x)*qty)});
  }
  for(const r of requests){
   const shortage=r.missing-sum(moves.filter(x=>x.from===r.p.key),x=>x.qty);
   if(shortage>0)warnings.push(r.p.name+' · '+shortage+' still short');
   candidates.push(r);
  }
 }
 metrics.forEach((_,i)=>{before[i]=sum(candidates,x=>x.m[i]*x.need);after[i]=Math.max(0,before[i]+sum(moves,x=>x.deltas[i]))});
 return {before,after,moves,warnings,units:sum(candidates,x=>x.need)};
}
function applyMoves(db,s,mode,expected){
 const {moves}=optimize(db,s,mode);
 assert(moves.length&&JSON.stringify(moves)===JSON.stringify(expected),'Availability or equipment changed. Review again.');
 const next=clone(s),temp={...db,shows:db.shows.map(t=>t===s?next:t)};
 for(const x of moves)Tools.substitute(temp,next,x.from,x.to,x.qty);
 return next;
}

// Build an acyclic resource order from the existing load-in scheduler. Each
// crew slot, named operator and exclusive area is a separate constraint.
function analyzePath(plan,cases=[],step='',delay=0){
 assert(plan.steps.length,'Create installation tasks in Load-in first.');
 assert(plan.steps.length<=300,'Split the load-in into groups of at most 300 steps before analyzing the path.');
 assert(whole(delay,0,1440)&&(!delay||step&&plan.steps.some(x=>x.id===step)),'Choose a current step for the delay.');
 const model={...plan,steps:plan.steps.map(x=>x.id===step?{...x,minutes:x.minutes+delay}:x)};
 const schedule=Tools.sequence(model,cases).map(x=>({...x,begin:at(x.start),finish:at(x.end),parents:new Set(x.after),resources:[]}))
  .sort((a,b)=>a.begin-b.begin||a.finish-b.finish);
 const crew=Array.from({length:plan.crew},()=>({end:-Infinity,task:null})),areas=new Map(),leads=new Map(),rows=new Map();
 const link=(x,task,label)=>{
  if(!task||x.parents.has(task.id))return;
  x.resources.push(label+' after '+task.label);x.parents.add(task.id);
 };
 for(const x of schedule){
  for(const [all,k,reason] of [[areas,x.area,'Area'],[leads,x.who,'Lead']]){
   const id=k?.trim().toLowerCase();if(!id)continue;
   link(x,all.get(id),reason);all.set(id,x);
  }
  const free=crew.filter(k=>k.end<=x.begin).sort((a,b)=>a.end-b.end);
  assert(free.length>=x.people,'Crew capacity conflict. Recheck the load-in.');
  for(const slot of free.slice(0,x.people)){
   link(x,slot.task,'Crew');slot.task=x;slot.end=x.finish;
  }
  rows.set(x.id,x);
 }
 const finish=Math.max(...schedule.map(x=>x.finish));
 for(const x of schedule)x.latest=finish-x.minutes;
 for(const x of schedule.slice().reverse()){
  x.float=x.latest-x.begin;
  assert(x.float>=0,'Recheck task prerequisites.');
  for(const id of x.parents){
   const p=rows.get(id);assert(p&&p.finish<=x.begin,'Missing or invalid predecessor.');
   p.latest=Math.min(p.latest,x.latest-p.minutes);
  }
 }
 return {schedule,finish,duration:finish-at(plan.start),critical:schedule.filter(x=>!x.float)};
}
function checkpoints(s,finish){
 const rehearsal=s.events.filter(e=>e.type==='rehearsal').sort((a,b)=>a.start.localeCompare(b.start))[0];
 const door=s.events.filter(e=>e.doors65||/^doors\b/i.test(e.title)).sort((a,b)=>a.start.localeCompare(b.start))[0];
 const start=rehearsal?at(rehearsal.start):finish+15;
 const rehearse=rehearsal?Math.min(1440,at(rehearsal.end)-start):45;
 return {rehearsal:iso(start),doors:door?.start||iso(start+rehearse+15),rehearse,step:'',delay:0};
}
function critical(plan,cases,targets){
 const base=analyzePath(plan,cases);
 const modified=targets.delay?analyzePath(plan,cases,targets.step,targets.delay):base;
 const assess=({finish})=>{
  const rehearsal=Math.max(at(targets.rehearsal),finish),doors=Math.max(at(targets.doors),rehearsal+targets.rehearse);
  return {rehearsal,doors,risk:doors-at(targets.doors),slip:rehearsal-at(targets.rehearsal),slack:at(targets.rehearsal)-finish};
 };
 return {base,modified,before:assess(base),after:assess(modified),impact:modified.finish-base.finish};
}
function scheduleEvents(s,schedule,uid){
 const events=clone(s.events);
 for(const t of schedule){
  const prior=events.find(e=>e.installTask===t.id);
  const line={start:t.start,end:t.end,title:t.label,location:t.area,people:t.who,notes:[t.dept,t.caseId,t.truck,t.people+' crew'].filter(Boolean).join(' · ')};
  if(prior)Object.assign(prior,line);
  else events.push({...line,id:uid(),installTask:t.id,type:'setup',allDay:false});
 }
 return events;
}

// Forecast from comparable completed bookings. Missing values never count as
// zero. Weight each metric separately so an unpriced show can still inform setup.
function comparison(s,t){
 const sameVenue=s.venue&&t.venue&&s.venue.trim()&&s.venue.trim().toLowerCase()===t.venue.trim().toLowerCase();
 const size=x=>sum(x.items,i=>i.qty),a=s.brief65,b=t.brief65;
 const ratio=(x,y)=>Math.min(x,y)/Math.max(1,x,y);
 const attendance=a&&b?ratio(a.guests,b.guests):ratio(size(t),size(s));
 const keys=new Set(s.items.filter(i=>i.qty).map(i=>i.key)),other=new Set(t.items.filter(i=>i.qty).map(i=>i.key));
 const common=[...other].filter(k=>keys.has(k)).length/Math.max(1,new Set([...keys,...other]).size);
 return round(.1+.25*attendance+.3*common+(sameVenue?.15:0)+(a&&b&&a.preset===b.preset?.2:0));
}
function summarize(history,get){
 const valid=history.filter(r=>Number.isFinite(get(r)));
 if(!valid.length)return null;
 const denom=sum(valid,r=>r.similarity),values=valid.map(get);
 return {value:round(sum(valid,r=>get(r)*r.similarity)/denom),count:valid.length,low:round(Math.min(...values)),high:round(Math.max(...values))};
}
function predict(db,s,business=root.TSAVBusiness){
 const history=[],today=B.warehouseTime(db);
 const records=db.shows.filter(t=>t.id!==s.id&&(t.actuals||t.result63)&&(!t.end||t.end<=today)&&(!t.end||!s.start||t.end<=s.start));
 const candidates=records.map(t=>({t,similarity:comparison(s,t)})).sort((a,b)=>b.similarity-a.similarity||String(b.t.end).localeCompare(String(a.t.end))).slice(0,12);
 for(const {t,similarity} of candidates){
  const c=business.closeout(db,t);
  if(c.pay.open)continue;
  const hours=c.pay.list.length?c.pay.regular+c.pay.ot:null;
  const ratio=c.planned.hours&&hours!=null?hours/c.planned.hours:null;
  const margin=!c.provisional&&c.recorded?.revenue?100*c.profit/c.recorded.revenue:null;
  const setup=t.result63?.setup??null;
  if(hours==null&&margin==null&&setup==null)continue;
  history.push({t,similarity,name:t.name,hours,ratio,ot:hours==null?null:c.pay.ot,setup,margin,crew:hours!=null?new Set(c.pay.list.map(v=>v.person.trim().toLowerCase())).size:null});
 }
 const plan=business.estimate(db,s),live=B.analyze(db,s);
 const matched=summarize(history,r=>plan.hours&&r.ratio!=null?r.ratio*plan.hours:r.hours);
 const setup=summarize(history,r=>r.setup),ot=summarize(history,r=>r.ot),crew=summarize(history,r=>r.crew);
 const margin=summarize(history,r=>r.margin);
 const profit=margin&&plan.revenue?round(plan.revenue*margin.value/100):null;
 const risk=[],historicalLines=history.map(r=>B.linesFor(r.t));
 for(const item of live.lines.values()){
  if(!item.qty||item.tentative)continue;
  const p=live.products.get(item.key),balance=B.balance(p,item,live.peak.get(item.key)?.qty||0);
  const seen=historicalLines.filter(lines=>lines.get(item.key)?.qty);
  const rental=seen.filter(lines=>lines.get(item.key).ordered>0).length;
  const missing=s.start?balance.missing:null;
  if(missing||missing==null||rental)risk.push({name:p.name,qty:item.qty,missing,rental,seen:seen.length,key:item.key});
 }
 return {history,matched,setup,ot,crew,margin,profit,risk,plan};
}

function table(head,rows,actions,empty='No records yet.'){
 if(!rows.length)return '<p>'+escape(empty)+'</p>';
 const row=(a,tag)=>a.map(x=>'<'+tag+'>'+escape(x??'—')+'</'+tag+'>').join('');
 return '<div class="wf-table"><table><thead><tr>'+row(head,'th')+(actions?'<th>Actions</th>':'')+'</tr></thead><tbody>'+
  rows.map((a,i)=>'<tr>'+row(a,'td')+(actions?'<td>'+actions(i)+'</td>':'')+'</tr>').join('')+'</tbody></table></div>';
}
function sketch(b){
 const d=program(b),x=Math.min(460/b.width,322/b.depth);
 const w=b.width*x,h=b.depth*x,left=(500-w)/2,top=(352-h)/2,stage=d.stageW*x;
 const depth=d.stageD*x,stand=top+Math.min(h,(d.stageD+8)*x);
 const house=Math.max(0,top+h-10*x-stand),seat=Math.max(0,(w-12*x)/2);
 const rec=(l,t,a,c,color)=>'<rect x="'+l+'" y="'+t+'" width="'+a+'" height="'+c+'" rx="2" fill="'+color+'"/>';
 const txt=(t,v)=>'<text x="250" y="'+t+'" text-anchor="middle" fill="#f5faff" font-size="13">'+escape(v)+'</text>';
 return '<svg xmlns="http://www.w3.org/2000/svg" role="img" aria-label="Conceptual seating and stage plan" viewBox="0 0 500 380">'+
  '<defs><pattern id="chairs65" width="9" height="9" patternUnits="userSpaceOnUse"><circle r="2.2" cx="4" cy="4" fill="#61b3dc"/></pattern></defs>'+
  rec(left-2,top-2,w+4,h+4,'#4f819c')+rec(left,top,w,h,'#112b42')+
  rec(250-stage/2,top+2*x,stage,depth,'#157c76')+
  rec(left+4*x,stand,seat,house,'url(#chairs65)')+rec(250+2*x,stand,seat,house,'url(#chairs65)')+
  (b.audio?[left+3*x,left+w-5*x].map(l=>rec(l,top+4*x,2*x,3*x,'#ffae62')).join(''):'')+
  rec(250-5*x,top+h-7*x,10*x,4*x,'#627694')+
  (b.video?Array.from({length:b.cameras},(_,i)=>rec(left+(i+1)*w/(b.cameras+1)-3,top+h-9*x,6,6,'#ffae62')).join(''):'')+
  (depth>=16&&stage>=50?txt(top+2*x+depth/2+4,'Stage'):'')+
  '<rect x="0" y="352" width="500" height="28" rx="5" fill="#162f47"/>'+txt(371,b.width+' × '+b.depth+' ft   /   '+b.preset+'   /   '+b.guests+' guests')+'</svg>';
}
function mapPlot(points,k='y'){
 if(!points.length)return '';
 const coord=(p,axis)=>Number(p[axis]);
 let xmin=Infinity,xmax=-Infinity,ymin=Infinity,ymax=-Infinity;
 for(const p of points){
  xmin=Math.min(xmin,p.x);xmax=Math.max(xmax,p.x);ymin=Math.min(ymin,p[k]);ymax=Math.max(ymax,p[k]);
 }
 const scale=Math.min(695/Math.max(1,xmax-xmin),330/Math.max(1,ymax-ymin));
 const x=p=>372+(coord(p,'x')-(xmin+xmax)/2)*scale;
 const y=p=>195-(coord(p,k)-(ymin+ymax)/2)*scale;
 const ticks=new Map();
 return '<svg xmlns="http://www.w3.org/2000/svg" role="img" aria-label="Room equipment positions" viewBox="0 0 744 408">'+
  '<rect x="2" y="2" width="740" height="404" rx="8" fill="#f1f6fc" stroke="#bacbde"/>'+
  Array.from({length:11},(_,i)=>'<path stroke="#d5e0ed" d="M22 '+(20+i*35)+'h700 M'+(22+i*70)+' 20v350"/>').join('')+
  points.map((p,i)=>{
   const cell=Math.round(x(p)/25)+','+Math.round(y(p)/22),mark=!ticks.has(cell);
   ticks.set(cell,i);
   return '<g><title>'+escape((i+1)+' · '+p.name)+'</title><circle fill="#146f9c" cx="'+x(p)+'" cy="'+y(p)+'" r="'+(mark?10:3)+'"/>'+
    (mark?'<text text-anchor="middle" fill="white" x="'+x(p)+'" y="'+(y(p)+3)+'" font-size="10">'+(i+1)+'</text>':'')+'</g>';
  }).join('')+'<text x="22" y="393" fill="#173655" font-size="12">X span '+round(xmax-xmin)+' m    /    '+k.toUpperCase()+' span '+round(ymax-ymin)+' m    /    Refer to number in position register</text></svg>';
}
function bookData(db,s){
 const p=s.production||{},crew=s.roster||[],stock=new Map(db.stock.map(x=>[x.key,x]));
 const trace=(root.TSAVTrace||require('./trace.js')).build(s),lines=trace.lines;
 const points=(p.placement||[]).filter(q=>[q.x,q.y,q.z].every(Number.isFinite));
 const cfg=s.book65||{},outgoing=new Map();
 for(const link of s.trace?.patches||[]){
  if(!trace.index.get(link.a)||!trace.index.get(link.b))continue;
  if(!outgoing.has(link.a))outgoing.set(link.a,[]);
  outgoing.get(link.a).push(link.name+' → '+link.last);
 }
 const events=s.events.slice().sort((a,b)=>a.start.localeCompare(b.start));
 const equipment=[...B.linesFor(s).values()].filter(x=>x.qty);
 const issues=[];
 if(!cfg.contact||!cfg.address)issues.push('Complete the emergency contact and address.');
 if(!points.length)issues.push('Link a saved room and refresh gear for surveyed positions.');
 if(!lines.length)issues.push('Add line checks or refresh cables from the linked room.');
 if(trace.stale.length)issues.push(trace.stale.length+' patch link(s) need verification.');
 if(!crew.length||crew.some(m=>m.status!=='accepted'))issues.push('Confirm the crew and review open positions.');
 if(!events.length)issues.push('Schedule the booking in Calendar.');
 return {cfg,events,points,crew,lines,equipment,issues,outgoing,stock};
}
function productionBook(db,s,now=new Date()){
 const {cfg,events,points,crew,lines,equipment,issues,outgoing,stock}=bookData(db,s),e=escape;
 const chapters=[];
 function add(title,body){chapters.push({title,body})}
 add('Emergency and venue information',table(['Item','Information'],Object.entries(bookFields).slice(1).map(([k,t])=>[t,cfg[k]||'Confirm on site']))+
  '<p>Share only with the authorized crew. Confirm all emergency instructions with venue management before distribution.</p>');
 add('Schedule',table(['Start','End','Call','Place','Assignment'],events.map(t=>[dates(t.start),dates(t.end),t.title,t.location,t.people]))+
  '<p>All times use the warehouse schedule clock. '+e(db.warehouseZone||'Confirm the local time zone.')+'</p>');
 add('Crew and assignments',table(['Name','Role','Response',...(cfg.contacts?['Contact']:[])],crew.map(m=>[m.name,m.role,m.status,...(cfg.contacts?[m.contact]:[])]))+
  '<h3>Readiness tasks</h3>'+table(['Task','Department','Owner','Due','Checked'],(s.production?.tasks||[]).map(r=>[r.name,r.department,r.who,r.due,r.done?'Yes':'Open'])));
 if(points.length){
  for(const [k,title] of [['y','Plan · X and Y'],['z','Elevation · X and Z']])
   add(title,mapPlot(points,k)+'<p>Equipment centers from '+e(s.project||'the linked design')+'. Nearby markers share label space. Verify dimensions in the room.</p>');
  add('Position register',table(['ID','Item','X m','Y m','Z m','Yaw °','Qty'],points.map((p,i)=>[i+1,p.name,round(p.x),round(p.y),round(p.z),round(p.yaw||0),p.qty])));
 }else add('Room plan',s.brief65?sketch(s.brief65)+'<p>Initial layout only. Seat symbols show the audience area. Link a saved room to issue actual positions.</p>':'<p>Room drawing pending.</p>');
 add('Signal diagrams',lines.length?lines.map(l=>'<div class="signal"><b>'+e(l.from)+'</b><span>→ '+e(l.id)+' · '+e(l.signal)+' →</span><b>'+e(l.to)+'</b></div>').join(''):'No routes recorded.');
 add('Patch and line check',table(['Line','End A','End B','Media','Via patch','Case','Test'],lines.map(l=>[l.id,l.from,l.to,l.media,outgoing.get(l.code)?.join(', '),l.caseId,l.status])));
 add('Equipment and cases',table(['Department','Product','Stock ID','Qty','Ordered','Status'],equipment.map(x=>{
  const p=stock.get(x.key);return [p?.category,p?.name,p?.stockId||x.key,x.qty,x.ordered,x.tentative?'Held':'Planned'];
 }))+'<h3>Case manifest</h3>'+table(['Case','Department','Destination','Contents'],(s.production?.cases||[]).map(c=>[c.id,c.department,c.destination,(c.contents||[]).map(x=>x.qty+' × '+x.name).join(', ')])));
 if(s.rider64?.length)add('Technical rider',table(['Department','Requirement','Qty','Decision','Notes'],s.rider64.map(r=>[r.department,r.name,r.qty,r.status,r.note])));
 const title=e(s.name)+' · '+e(cfg.issue||'Working copy');
 return '<!doctype html><html lang="en"><head><meta charset="utf-8"><title>'+title+'</title><style>'+
  '@page{size:auto;margin:13mm}*{box-sizing:border-box}body{font:14px/1.45 Segoe UI,Arial,sans-serif;color:#173655;max-width:1000px;margin:3% auto;overflow-wrap:anywhere}'+
  'h1{font-size:40px;margin:18px 0 5px}h2{font-size:26px;color:#164473}small,b{color:#176b78}header,section{padding:22px;border-top:5px solid #ec8e30}section{break-before:page;margin-top:25px}'+
  'a{color:#194a7b}li{margin:6px 0}svg{width:100%;max-height:60vh}table{width:100%;border-collapse:collapse;font:inherit;font-size:12px}th,td{padding:7px;text-align:left;border-bottom:1px solid #bccddd;max-width:225px}th{background:#e9f4fa}'+
  'tr,.signal,h3{break-inside:avoid}h3{break-after:avoid}.signal{display:grid;grid-template-columns:1fr 1.1fr 1fr;border-bottom:1px solid #cddde8;padding:10px;align-items:center;gap:10px}.signal span{text-align:center}'+
  '@media print{body{margin:0}header,section{padding:8px}svg{max-height:140mm}a{text-decoration:none}thead{display:table-header-group}table{table-layout:fixed}}'+
  '</style></head><body><header><small>EVENT PRODUCTION PLANNER &nbsp; / &nbsp; INTERNAL PRODUCTION BOOK</small><h1>'+title+'</h1><b>'+e(s.venue)+' · '+e(dates(s.start))+' — '+e(dates(s.end))+'</b><p>Prepared '+e(now.toISOString())+'</p>'+
  '<ol>'+chapters.map((c,i)=>'<li><a href="#part'+i+'">'+e(c.title)+'</a></li>').join('')+'</ol>'+
  (issues.length?'<h3>Open checks</h3><ul>'+issues.map(t=>'<li>'+e(t)+'</li>').join('')+'</ul>':'')+'</header>'+
  chapters.map((c,i)=>'<section id="part'+i+'"><small>'+title+' &nbsp; / &nbsp; '+(i+1)+' of '+chapters.length+'</small><h2>'+e(c.title)+'</h2>'+c.body+'</section>').join('')+'</body></html>';
}

function render(ctx,work,key){
 const {show:s,db,uid,esc:e}=ctx,actions=[],ui=ctx.ui.plan65??={};
 const button=(name,fn,main=false)=>'<button type="button" data-plan65="'+(actions.push(fn)-1)+'"'+(main?' class="wf-primary"':'')+'>'+e(name)+'</button>';
 const nav=(k,label)=>button(label,()=>ctx.go(k));
 const header=(title,desc,controls='')=>'<div class="wf-head"><div><h2>'+e(title)+'</h2><p>'+e(desc)+'</p></div><div>'+controls+'</div></div>';
 const band=(title,body,controls='')=>'<section>'+header(title,'',controls)+body+'</section>';
 const tiles=rows=>'<div class="wf-tiles">'+rows.map(([t,v])=>'<div><span>'+e(t)+'</span><strong>'+e(v)+'</strong></div>').join('')+'</div>';
 const text=(name,label,value='',extra='maxlength="160"')=>'<label>'+e(label)+'<input name="'+name+'" '+extra+' value="'+e(value)+'"></label>';
 const number=(name,label,value,min=0,max=1e8,step=.01)=>text(name,label,value,'required type="number" min="'+min+'" max="'+max+'" step="'+step+'"');
 const date=(name,label,value)=>text(name,label,value,'required type="datetime-local"');
 const box=(name,label,checked)=>'<label class="ops-check"><input type="checkbox" name="'+name+'" '+(checked?'checked':'')+'>'+e(label)+'</label>';
 const choose=(name,label,rows,sel)=>'<label>'+e(label)+'<select name="'+name+'">'+rows.map(([k,v])=>'<option value="'+e(k)+'"'+(k===sel?' selected':'')+'>'+e(v)+'</option>').join('')+'</select></label>';
 const note=(v,alert=false)=>'<p'+(alert?' class="wf-warn"':'')+'>'+e(v)+'</p>';
 const close=()=>document.getElementById('modal').close();
 const current=()=>assert(ctx.db===db&&ctx.show===s&&ctx.page===key,'This booking has changed. Reopen the tool.');
 const redraw=()=>render(ctx,work,key);
 const ask=(title,fields,action,fn)=>ctx.openDialog(title,'<div class="wf-fields">'+fields+'</div>',action,async v=>{current();await fn(v)});
 const exportRows=(filename,col,rows)=>button('Export CSV',()=>ctx.csv(filename+'.csv',[col,...rows]));
 const commit=(fields,message)=>{
  ctx.validate({...db,shows:db.shows.map(t=>t===s?{...s,...fields}:t)});
  Object.assign(s,fields);close();ctx.save(message);
 };
 let html='';
 if(key==='builder65'){
  if(ui.source!==s?.id||ui.session!==ctx.session?.id||!ui.brief){
   ui.brief=s?.brief65?{...s.brief65,name:s.name.slice(0,100),venue:(s.venue||'').slice(0,160)}:defaults(db);
   ui.source=s?.id;ui.session=ctx.session?.id;ui.picks={};ui.preview=null;
  }
  const b=ui.brief;
  const edit=()=>ask('Production brief',
   text('name','New booking name',b.name,'required maxlength="100"')+text('venue','Venue',b.venue)+
   choose('preset','Event type',types.map(t=>[t,t]),b.preset)+number('guests','Attendance',b.guests,1,20000,1)+
   number('width','Room width (ft)',b.width,20,3280)+number('depth','Room depth (ft)',b.depth,20,3280)+
   number('budget','Client budget ($)',b.budget)+number('rate','Crew rate ($/hour)',b.rate,0,50000)+
   date('start','Venue access',b.start)+number('length','Show minutes',b.length,15,1440,1)+
   text('lead','Production lead',b.lead,'maxlength="90"')+number('cameras','Cameras',b.cameras,1,12,1)+
   Object.entries(responsibilities).map(([k,v])=>box(k,v,b[k])).join('')+
   '<label class="wide64">Additional requirements<textarea name="notes" rows="2" maxlength="1000">'+e(b.notes)+'</textarea></label>'+
   note('Recalculating resets draft product overrides. Existing bookings stay unchanged.'),
   'Generate plan',v=>{
    const next={start:v.start,name:v.name.trim(),venue:v.venue.trim(),preset:v.preset,notes:v.notes.trim(),lead:v.lead.trim()};
    for(const k of ['guests','width','depth','budget','rate','length','cameras'])next[k]=+v[k];
    for(const k of Object.keys(responsibilities))next[k]=!!v[k];
    draft(db,next,uid);ui.brief=next;ui.picks={};ui.preview=null;close();redraw();
   });
  let d;
  try{d=draft(db,b,uid,ui.picks)}catch(err){
   html=header('Show builder','Review the current draft before proceeding.',button('Edit brief',edit,true))+note(err.message,true);
  }
  if(d){
  const create=()=>ask('Create a new booking?',note(b.name+' · '+dates(b.start)+' to '+dates(d.show.end)+'. This creates a new calendar reservation, gear lines, tasks, crew positions and a working budget.')+
   note(d.additions.length+' new products will have unverified quantities. Review gear and costs. Replace open positions before sending a packet.')+
   (db.shows.some(x=>x.name===b.name)?note('A booking already uses this name. Check for duplicate reservations.',true):''),
   'Create booking',()=>{
    const next={...db,stock:db.stock.concat(d.additions),shows:db.shows.concat(d.show)};
    ctx.validate(next);assert(new Blob([JSON.stringify(next)]).size<39000000,'Please archive older bookings first.');
    Object.assign(db,next);ctx.show=d.show;ui.source=d.show.id;ui.saved=d.show.id;close();ctx.save('Booking created. Edit the schedule, crew, inventory and budget from their tabs.');
   });
  async function send(preview){
   const result=await ctx.call('build65',{...nativeRequest(b),preview});
   assert(result.ok,result.message||'Open an empty room to generate the design.');
   current();
   if(preview){
    if(result.stageWidthCm>0&&result.stageDepthCm>0){
     const width=result.stageWidthCm/30.48,depth=result.stageDepthCm/30.48;
     const previewBrief={...b,stageW:round(width),stageD:round(depth)};
     draft(db,previewBrief,uid,ui.picks);ui.brief=previewBrief;
    }
    ui.preview=result;redraw();
   }else{close();ctx.toast(result.message||'Room generated. Save the room and link it to the booking.')}
  }
  const build=()=>ask('Build this room in Planner?',note('Create the '+b.preset.toLowerCase()+' layout for '+b.guests+' guests in the empty 3D project. Save and link the room separately. The brief controls the room. Stock substitutions apply to the booking.'),'Build room',()=>send(false));
  const product=r=>{
   const products=db.stock.filter(p=>p.category===r.category&&p.key!==r.original);
   const form=ask('Plan '+r.name,choose('key','Product',[[r.original,db.stock.find(p=>p.key===r.original)?.name||r.name],...products.map(p=>[p.key,p.name])],r.key)+
    number('qty','Quantity',r.qty,0,1e6,1)+number('rate','Estimated unit cost ($)',r.rate)+note('Set zero to omit a line from the booking. Review the 3D equipment independently.'),
    'Use product',v=>{
     const picks={...ui.picks,[r.original]:{key:v.key,qty:+v.qty,rate:+v.rate}};
     draft(db,b,uid,picks);ui.picks=picks;close();redraw();
    });
   form.elements.key.onchange=()=>{
    const rate=db.stock.find(p=>p.key===form.elements.key.value)?.spec?.cost;
    if(rate!=null)form.elements.rate.value=rate;
   };
  };
  const warnings=[];
  if(!b.stageW&&b.guests>d.planningSeats)warnings.push('Audience exceeds the rough seating allowance. Enlarge the room or review your layout.');
  if(d.cost>b.budget)warnings.push('Estimate exceeds the target by '+cash(d.cost-b.budget)+'. Review quantities, rates and scope.');
  const overview=band(b.name,note([b.preset,b.venue||'Venue pending',dates(b.start)].join(' · '))+
   tiles([[b.stageW?'Preview stage':'Stage allowance',d.stageW+' × '+d.stageD+' ft'],['Setup',d.setup+' min'],['Rehearsal',dates(iso(d.rehearse))],['Doors',dates(iso(d.doors))]])+
   note(Object.keys(responsibilities).filter(k=>b[k]).map(k=>responsibilities[k]).join('  /  ')+(b.video?'  /  '+b.cameras+' cameras':''))+
   note(b.notes||'Review the brief and confirm the layout with the venue.')+warnings.map(t=>note(t,true)).join('')+
   (ui.preview?note(ui.preview.message+' · Native stage '+round(ui.preview.stageWidthCm/30.48)+' × '+round(ui.preview.stageDepthCm/30.48)+' ft'):'')+
   '<div class="row">'+button('Preview native layout',()=>send(true))+button('Build 3D room',build,true)+(s?button('Link saved show',ctx.link):'')+'</div>');
  html=header('Show builder','Prepare a new booking from a brief. Building the 3D room is a separate step.',button('Edit brief',edit)+button('Create booking',create,true))+
   tiles([['Audience',b.guests],['Positions',d.roles.length],['Client budget',cash(b.budget)],['Estimated cost',cash(d.cost)],['Balance',cash(b.budget-d.cost)]])+
   '<div class="plan65-pair"><section class="plan65-plan">'+sketch(b)+note('Concept plan. Dots show the audience area.')+'</section>'+overview+'</div>'+
   (ui.saved===s?.id&&s?band('Edit the saved booking',note('Draft revisions create another booking. Use these tools to update the current one.'),nav('calendar','Calendar')+nav('inventory','Inventory')+nav('roster','Crew')+nav('budget','Budget')):'')+
   band('Equipment allowances',note('Use a profile cost or replace each example rate. New products start with unknown stock. Review the final pull again when linking a room.')+
    table(['Department','Requirement','Product','Units','Rate','Cost'],d.rows.map(r=>[r.category,r.name,r.product,r.qty,cash(r.rate),cash(r.qty*r.rate)]),i=>button('Edit line',()=>product(d.rows[i]))))+
   band('Proposed assignments',note(d.hours+' h each · Example overtime after 8 hours at 1.5×. Review terms in Budget. No invitations are sent.')+
    table(['Position','Assignment'],d.show.roster.map((m,i)=>[m.role,!i&&b.lead?b.lead:'Open'])))+
   band('Schedule',table(['Call','Start','Finish','Staffing'],d.show.events.map(t=>[t.title,dates(t.start),dates(t.end),t.notes])));
  }
 }else if(!s){
  html=header('Choose a booking','Create a booking in Show builder or Calendar to continue.',nav('builder65','Show builder')+nav('calendar','Calendar'));
 }else if(key==='optimize65'){
  const mode=ui.mode||modes[0],r=optimize(db,s,mode);
  const apply=()=>ask('Apply this combination?',note('This changes booking reservations and records substitutions. Verify the design, transport, budget, crew, power, patch and technical rider separately.'),
   'Apply combination',()=>commit(applyMoves(db,s,mode,r.moves),'Inventory updated. Review Change impact and update the budget.'));
  const profile=p=>{
   assert(p,'Choose a stock product first.');
   const v=p.spec||{};
   const numeric={cost:'Show cost ($)',setup:'Setup minutes per unit',power:'Peak watts',weight:'Weight (kg)',width:'Width (mm)',height:'Height (mm)',depth:'Depth (mm)',output:'Output rating'};
   ask('Equipment profile · '+p.name,text('family','Family',v.family,'required maxlength="90"')+text('io','Interface',v.io,'required maxlength="90"')+
    Object.entries(numeric).map(([k,t])=>number(k,t,k==='setup'?p.setup65??'':v[k]??'',['cost','setup','power'].includes(k)?0:.001,k==='setup'?1440:1e9,.001)).join('')+
    note('Use a common output measure per family. Confirm fit and performance before approving a combination.'),
    'Save profile',values=>{
     const spec={...v,family:values.family.trim(),io:values.io.trim()};
     for(const k of Object.keys(numeric))if(k!=='setup')spec[k]=+values[k];
     const updated={...p,spec,setup65:+values.setup};
     assert(measures(updated),'Check profile values.');
     ctx.validate({...db,stock:db.stock.map(x=>x===p?updated:x)});
     Object.assign(p,updated);close();ctx.save('Product profile saved.');
    });
  };
  const col=['Requested','Proposed','Qty','Cost change','Volume Δ m³','Power Δ W','Setup Δ min'];
  const rows=r.moves.map(m=>[m.source,m.product,m.qty,...m.deltas.map(round)]);
  const selected=new Set(s.items.map(i=>i.key)),active=db.stock.filter(p=>selected.has(p.key));
  const products=active.concat(db.stock.filter(p=>!selected.has(p.key)));
  const profiles=products.filter(p=>measures(p)).length;
  html=header('Equipment optimizer','Find compatible substitutions across the pull. Cover shortages first, then minimize the selected metric.',nav('inventory','Inventory')+nav('swaps','Substitutions'))+
   band('Priority','<div class="plan65-modes">'+modes.map(k=>button(k,()=>{ui.mode=k;redraw()},k===mode)).join('')+'</div>'+
    note('Balanced gives equal weight to cost, product volume, peak watts and setup after scaling each metric within a family. Truck volume excludes packaging.'))+
   tiles(['Show cost','Volume (m³)','Peak watts','Setup minutes'].map((t,i)=>[t,(i?round(r.before[i]):cash(r.before[i]))+' → '+(i?round(r.after[i]):cash(r.after[i]))]))+
   band('Proposed substitutions',note(r.units+' evaluated units. Totals exclude unprofiled, checked-out, ordered and held quantities.')+
    table(col,rows,null,'No eligible substitutions improve this plan. Check dates, missing profiles and available stock.')+
    (r.warnings.length?note(r.warnings.join(' • '),true):''),
    exportRows('Equipment-options',col,rows)+(rows.length?button('Review combination',apply,true):''))+
   band('Product profiles',note(profiles+' of '+products.length+' products have complete specifications. Use compatible ratings and matching family and interface names.')+
    (products.length?'<div class="row">'+choose('profile65','Warehouse product',products.map(p=>[p.key,p.name+(measures(p)?'':' · incomplete')]),'')+
     button('Edit profile',()=>profile(products.find(p=>p.key===work.querySelector('[name=profile65]').value)))+'</div>':''));

 }else if(key==='critical65'){
  const plan=Tools.loadPlan(s);
  html=header('Critical path','Trace what controls rehearsal and doors. Change tasks, staffing and case arrivals in Load-in.',nav('loadin','Load-in')+nav('calendar','Calendar'));
  try{
   const truck=Tools.arrivals(s,plan.unload);
   const base=analyzePath(plan,truck.cases),defaults=checkpoints(s,base.finish);
   const v=s.critical65?{...s.critical65}:defaults;
   const missing=v.step&&!plan.steps.some(t=>t.id===v.step);
   if(missing){v.step='';v.delay=0}
   const update=()=>ask('Simulate timing',date('rehearsal','Rehearsal target',v.rehearsal)+number('rehearse','Rehearsal minutes',v.rehearse,0,1440,1)+
    date('doors','Doors target',v.doors)+choose('step','Affected task',[['','No delay'],...base.schedule.map(t=>[t.id,t.label])],v.step)+
    number('delay','Extra minutes',v.delay,0,1440,1)+note('Save a scenario without moving the booked calls. Dependency, lead, area, crew and truck limits remain in effect.'),
    'Recalculate',values=>{
     const next={...values,rehearse:+values.rehearse,delay:+values.delay};
     assert(!next.delay||next.step,'Select a task to delay.');
     commit({critical65:next},'Scenario saved. Calendar unchanged.');
    });
   const result=critical(plan,truck.cases,v),after=result.after;
   const timeline=result.modified.schedule;
   const start=at(plan.start),size=Math.max(1,result.modified.finish-start);
   const titles=new Map(timeline.map(t=>[t.id,t.label]));
   const refresh=()=>ask('Update installation calls?',note('Update '+timeline.length+' installation calls using the calculated times. Rehearsal, doors and crew calls stay fixed. A simulated delay does not change base task durations.'),'Update calendar',()=>{
    commit({loadPlan:plan,events:scheduleEvents(s,timeline,uid)},'Installation calls refreshed. Check fixed calls in Calendar.');
   });
   const col=['Task','Start','Finish','Float (min)','Prerequisites','Shared resources','Arrival'];
   const rows=timeline.map(t=>[t.label,dates(t.start),dates(t.end),t.float,t.after.map(id=>titles.get(id)).join(', '),t.resources.join(', '),t.arrival]);
   const clear=s.critical65?button('Reset to calendar',()=>{delete s.critical65;ctx.save('Scenario cleared.')}):'';
   html+=tiles([['Finish',dates(iso(result.modified.finish))],['Setup change',result.impact+' min'],['Rehearsal margin',after.slack+' min'],['Doors delay',after.risk+' min']])+
    band('Timing scenario',note(v.delay?titles.get(v.step)+' +'+v.delay+' min. The extra time affects this scenario only.':'Showing the baseline schedule.')+
     table(['Milestone','Target','Baseline','Scenario','Slip (min)'],[
      ['Rehearsal',dates(v.rehearsal),dates(iso(result.before.rehearsal)),dates(iso(after.rehearsal)),after.slip],
      ['Doors',dates(v.doors),dates(iso(result.before.doors)),dates(iso(after.doors)),after.risk]])+
     (missing?note('Delayed task was removed. Using baseline durations.',true):'')+
     (truck.warnings.length?note(truck.warnings.join(' • '),true):'')+
     note('Rehearsal lasts '+v.rehearse+' min. Targets '+(s.critical65?'use the saved scenario. Reset to pick up calendar changes.':'use calendar entries where available and suggested times otherwise.')),clear+button('Simulate delay',update,true))+
    band('Installation sequence',note('Orange tasks have zero float for this finish time and resource order. Blue tasks can move by the indicated minutes if other tasks keep their order.')+
     '<div class="plan65-timeline">'+timeline.map(t=>'<div><span>'+e(t.label)+'</span><i><b class="'+(t.float?'':'p65hot')+'" style="left:'+((t.begin-start)*100/size)+'%;width:'+(t.minutes*100/size)+'%"></b></i><small>'+e(t.float?t.float+' min':'Critical')+'</small></div>').join('')+'</div>',
     exportRows('Critical-path',col,rows)+button('Review calendar update',refresh))+
    band('Constraints',table(col,rows));
  }catch(err){html+=band('Review the schedule',note(err.message,true),nav('loadin','Edit load-in'))}
 }else if(key==='book65'){
  const info=bookData(db,s),cfg=info.cfg;
  const details=()=>ask('Production book details',Object.entries(bookFields).map(([k,t])=>text(k,t,cfg[k],'maxlength="500"')).join('')+
    box('contacts','Include crew contact details',cfg.contacts)+note('Use verified venue details. Internal copies may contain private contact information.'),
    'Save details',values=>commit({book65:{...values,contacts:!!values.contacts}},'Production book details saved.'));
  const issue=()=>ask('Export the production book?',note('This creates an internal HTML file in Exports. Open it in a browser to print or save a PDF. '+(cfg.contacts?'Crew contact information is included.':'Crew contacts are hidden.'))+
   (info.issues.length?note(info.issues.join(' '),true):''),'Export HTML',async()=>{
    const data=new Blob([productionBook(db,s)],{type:'text/html'});
    assert(data.size<32e6,'Split the booking into smaller rooms before exporting.');
    const file=await ctx.download('Production-book.html',data);
    assert(file,'Could not write the production book. Check file access and available space.');close();
   });
  const chart=info.points.length?mapPlot(info.points):s.brief65?sketch(s.brief65):note('Link a saved room from Calendar to include a drawing.');
  html=header('Production book','Compile a self-contained crew document from the selected booking. Open the HTML in a browser to print or save a PDF.',button('Edit issue details',details)+button('Export book',issue,true))+
   tiles([['Equipment lines',info.equipment.length],['Crew',info.crew.length],['Calls',info.events.length],['Cable lines',info.lines.length],['Positions',info.points.length]])+
   '<div class="plan65-pair">'+band('Drawing preview',chart+note(info.points.length?'Plan and elevation use the linked room coordinates.':'Concept preview only.'))+
   band(cfg.issue||'Working copy',note([s.name,s.venue,dates(s.start)].filter(Boolean).join(' · '))+
    table(['Section','Contents'],[['Venue',cfg.contact||'Emergency contact needed'],['Crew',cfg.contacts?'Names and contact details':'Names and roles only'],['Systems','Signal diagrams and patch list'],['Warehouse','Equipment and case manifest']])+
    info.issues.map(t=>note(t,true)).join(''))+'</div>'+
   band('Signal preview',table(['Source','Line','Destination','Check'],info.lines.slice(0,5).map(l=>[l.from,l.id+' · '+l.signal,l.to,l.status])),nav('trace','Cable trace')+nav('roster','Crew'));
 }else if(key==='predict65'){
  const r=predict(db,s);
  const metrics=[['Labor',r.matched,'h'],['Setup',r.setup,'min'],['Overtime',r.ot,'h'],['Crew',r.crew,'people'],['Profit margin',r.margin,'%']];
  const format=(m,u)=>m?(u==='people'?Math.ceil(m.value):m.value)+' '+u:'No history';
  const col=['Comparable booking','Match','Labor h','Setup min','OT h','Crew','Margin %'];
  const rows=r.history.map(t=>[t.name,Math.round(t.similarity*100)+'%',t.hours==null?null:round(t.hours),t.setup,t.ot==null?null:round(t.ot),t.crew,t.margin==null?null:round(t.margin)]);
  const risk=['Product','Required','Dated shortage','Prior orders / shows using it'];
  const riskRows=r.risk.map(t=>[t.name,t.qty,t.missing??'Unverified',t.rental+' / '+t.seen]);
  const results=metrics.map(([t,m,u])=>[t,format(m,u),m?m.low+' – '+m.high:'—',m?.count||0]);
  html=header('Show predictions','Compare up to twelve earlier productions with recorded actuals or scorecards. The current booking stays unchanged.',
   button('Export CSV',()=>ctx.csv('Show-predictions.csv',[['Booking',s.name],['Estimated profit',r.profit],['Metric','Prediction','Observed range','Samples'],...results,[],risk,...riskRows,[],col,...rows])))+
   tiles([...metrics.map(([t,m,u])=>[t,format(m,u)]),['Predicted profit',r.profit==null?'Unavailable':cash(r.profit)]])+
   '<div class="plan65-pair">'+band('Evidence',table(['Estimate','Prediction','Sample range','Shows'],results)+
     note('Weights use shared products, production scale, venue and event type. Labor uses the historical actual-to-plan ratio when both budgets contain hours. Crew rounds up.'))+
    band('Equipment risk',table(risk,riskRows,null,'No shortages or prior orders identified for these lines.')+
     note('Prior orders flag a need for review. They may have been intentional rentals. Verify uncounted items and tentative holds separately.'),nav('inventory','Inventory'))+'</div>'+
   band('Comparable bookings',table(col,rows,null,'Complete a previous booking in Post-show or record actual setup in Scorecards.')+
    note('Estimates based on fewer than three shows are preliminary. Open shifts are excluded. Profit applies completed margins to the current planned revenue. Only reconciled actual costs contribute margins.'),nav('scores63','Scorecards')+nav('report','Post-show'));
 }
 work.innerHTML='<div class="wf63 plan65">'+html+'</div>';
 work.onclick=async event=>{
  const target=event.target.closest('[data-plan65]');if(!target||target.disabled)return;
  target.disabled=true;
  try{current();await actions[+target.dataset.plan65]()}catch(err){ctx.toast(err.message)}finally{target.disabled=false}
 };
}
const api={render,validate,defaults,program,nativeRequest,draft,measures,optimize,applyMoves,analyzePath,checkpoints,critical,scheduleEvents,comparison,summarize,predict,bookData,productionBook};
if(typeof module!=='undefined')module.exports=api;
root.TSAVPlanning65=api;
})(globalThis);
