// Warehouse and commercial extensions apply to real booking lines. The plan,
// estimates and invoices remain independent until reviewed by their owners.
(function(root){
'use strict';
const B=root.TSAVBooking||require('./booking.js'),A=root.TSAVAssets||require('./assets.js');
const costs=['Equipment','Labor','Transportation','Hotel','Per diem','Cross-rental','Other'];
const num=(n,max=1e9)=>Number.isFinite(n)&&n>=0&&n<=max;
const whole=(n,max=1000000)=>num(n,max)&&Number.isInteger(n);
const text=(s,length=300)=>typeof s==='string'&&s.length<=length;
const requireOk=(b,m='Check production planning data.')=>{if(!b)throw Error(m)};
const unique=(xs,key)=>Array.isArray(xs)&&new Set(xs.map(x=>x[key])).size===xs.length;
const money=n=>n==null?'Unknown':n.toLocaleString('en-US',{style:'currency',currency:'USD'});
const round=n=>Math.round(n*100)/100;
const sum=(a,f=x=>x)=>round(a.reduce((n,v)=>n+f(v),0));
const percent=x=>x==null?'—':x.toFixed(1)+'%';
const norm=v=>String(v||'').trim().toLowerCase();
const specs={power:'Peak W',weight:'Weight kg',width:'Width mm',height:'Height mm',depth:'Depth mm',output:'Output rating',cost:'Show cost $',capital:'Purchase $',hire:'Rental revenue $'};
const validDay=s=>text(s)&&/^\d{4}-\d\d-\d\dT\d\d:\d\d$/.test(s)&&Number.isFinite(Date.parse(s+'Z'))&&new Date(s+'Z').toISOString().slice(0,16)===s;
// The native snapshot stores zero-based [column,row] pairs. Printed
// positions count from one. Legacy snapshots have a rectangular envelope.
function wallPositions(wall){
 const cells=new Set();
 if(wall.panelGrid!==undefined){
  requireOk(Array.isArray(wall.panelGrid),'Invalid LED wall grid.');
  for(const cell of wall.panelGrid){
   requireOk(Array.isArray(cell)&&cell.length===2&&whole(cell[0],wall.columns-1)&&whole(cell[1],wall.rows-1),
     'Cabinet outside the linked LED wall.');
   const index=cell[1]*wall.columns+cell[0];
   requireOk(!cells.has(index),'Duplicate LED cabinet position.');
   cells.add(index);
  }
 }
 return (row,col)=>whole(row,wall.rows)&&row>0&&whole(col,wall.columns)&&col>0&&
   (wall.panelGrid===undefined||cells.has((row-1)*wall.columns+col-1));
}
function validate(db){
 for(const p of db.stock)if(p.spec){
  const x=p.spec;
  requireOk(text(x.family,90)&&text(x.io,90)&&Object.keys(specs).every(k=>x[k]==null||num(x[k])));
 }
 for(const s of db.shows){
  if(s.allocations)requireOk(unique(s.allocations,'id')&&s.allocations.every(a=>text(a.name,90)&&num(a.cost)&&num(a.revenue)));
  const plan=s.loadPlan;
  if(plan){
   requireOk(validDay(plan.start)&&whole(plan.crew,500)&&plan.crew&&whole(plan.unload,180)&&unique(plan.steps,'id'));
   for(const t of plan.steps)requireOk(text(t.id)&&text(t.label)&&t.label.trim()&&whole(t.minutes,1440)&&t.minutes&&whole(t.people,500)&&t.people&&
    text(t.dept)&&text(t.caseId)&&text(t.area)&&text(t.who)&&Array.isArray(t.after)&&t.after.every(id=>text(id))&&(!t.ready||validDay(t.ready)));
  }
  if(s.forecast)requireOk(costs.every(k=>s.forecast[k]==null||num(s.forecast[k]))&&num(s.forecast.reserve,100));
  for(const x of s.production?.walls||[]){
   requireOk(text(x.id)&&text(x.key)&&text(x.name,500)&&whole(x.columns,10000)&&whole(x.rows,10000)&&x.columns*x.rows>0);
   wallPositions(x);
  }
  if(s.tileMap){
   requireOk(unique(s.tileMap,'asset')&&new Set(s.tileMap.map(t=>JSON.stringify([t.wall,t.row,t.col]))).size===s.tileMap.length);
   for(const t of s.tileMap)requireOk(text(t.wall)&&text(t.asset)&&text(t.batch)&&whole(t.row,10000)&&whole(t.col,10000)&&t.row&&t.col);
  }
  for(const h of s.tileHistory||[])requireOk(text(h.action)&&text(h.wall)&&text(h.code)&&text(h.reason,500)&&text(h.batch)&&text(h.at)&&whole(h.row)&&whole(h.col));
  for(const h of s.substitutions||[])requireOk(text(h.from)&&text(h.to)&&text(h.at)&&whole(h.qty)&&h.qty&&Number.isFinite(h.delta));
 }
}
// The output metric is user-defined per family. Missing data is never scored
// as a match. A larger housing or higher draw needs a separate design review.
function alternatives(db,s,key){
 const plan=B.analyze(db,s),source=plan.products.get(key),line=plan.lines.get(key);
 if(!source||!line)return [];
 const a=source.spec||{},missing=B.balance(source,line,plan.peak.get(key)?.qty||0).missing;
 return [...plan.products.values()].filter(p=>p.key!==key&&p.category===source.category).map(p=>{
  const x=p.spec||{},problems=[],unknown=[];
  for(const k of ['family','io']){
   if(!a[k]||!x[k])unknown.push(k==='io'?'interface':'family');
   else if(norm(a[k])!==norm(x[k]))problems.push(k==='io'?'different interface':'different family');
  }
  for(const k of ['power','weight','width','height','depth','output','cost']){
   if(x[k]==null||a[k]==null)unknown.push(specs[k]);
   else if(k==='output'?x[k]<a[k]:k!=='cost'&&x[k]>a[k])problems.push(specs[k]);
  }
  const own=plan.lines.get(p.key);
  const stock=B.balance(p,own,plan.peak.get(p.key)?.qty||0);
  const free=stock.free==null?null:Math.max(0,stock.free-B.demandOf(own));
  if(free==null||!s.start||!s.end)unknown.push('dated stock');
  if(!free&&free!==null)problems.push('no free units');
  if(own?.tentative||line.tentative)problems.push('tentative hold');
  const cost=x.cost==null||a.cost==null?null:round(x.cost-a.cost);
  return {p,free,missing,unknown,problems,cost,
   rank:problems.length?4:unknown.length?3:free<(missing||1)?2:1};
 }).sort((x,y)=>x.rank-y.rank||(x.cost??Infinity)-(y.cost??Infinity)||y.free-x.free);
}
function substitute(db,s,from,to,qty,now=new Date()){
 const option=alternatives(db,s,from).find(a=>a.p.key===to),all=B.linesFor(s);
 const a=s.items.find(i=>i.key===from),b=s.items.find(i=>i.key===to);
 const count=db.assets?.filter(i=>i.showId===s.id&&i.key===from).length||0;
 requireOk(option?.rank<=2&&qty&&whole(qty)&&qty<=option.free&&qty<=B.demandOf(all.get(from))-count,'Check compatibility, confirmed demand, checked-out units and availability.');
 requireOk(!(s.seals||[]).some(x=>x.status==='sealed')&&!s.picks?.length,'Review sealed cases and picks before swapping.');
 requireOk(whole((b?.qty||0)+qty),'Quantity exceeds the inventory limit.');
 B.setReservation(s,from,a.qty-qty,a.ordered||0);
 B.setReservation(s,to,(b?.qty||0)+qty,b?.ordered||0);
 (s.substitutions??=[]).push({id:crypto.randomUUID(),from,to,qty,delta:round(qty*option.cost),at:now.toISOString()});
}
function cabinet(db,s,wallId,row,col,code,batch,reason='',action='Place'){
 const wall=s.production?.walls?.find(w=>w.id===wallId),slots=s.tileMap||[];
 const indexed=slots.find(x=>x.wall===wallId&&x.row===row&&x.col===col);
 const unit=id=>db.assets?.find(a=>a.id===id);
 const old=unit(indexed?.asset);
 const history=[];
 const log=(action,a,b)=>history.push({id:crypto.randomUUID(),at:new Date().toISOString(),action,wall:wallId,row,col,
   code:a?.serial||a?.barcode||indexed?.asset,batch:b,reason});
 requireOk(text(reason,500)&&text(batch)&&['Place','Remove','Fault'].includes(action),'Check cabinet operation.');
 if(action==='Place'){
  requireOk(wall&&wallPositions(wall)(row,col),'Select an occupied position on a linked wall.');
  const a=db.assets?.find(a=>norm(code)&&(norm(a.barcode)===norm(code)||norm(a.serial)===norm(code)));
  requireOk(a&&a.key===wall.key&&a.condition==='ready'&&(!a.showId||a.showId===s.id)&&!a.sealId,'Scan a matching, available cabinet. Open its sealed case first.');
  requireOk(!slots.some(x=>x.asset===a.id&&x!==indexed),'That cabinet already has a position.');
  requireOk(!db.shows.some(t=>t!==s&&t.start&&s.start&&t.start<s.end&&t.end>s.start&&t.tileMap?.some(x=>x.asset===a.id)),'That cabinet is mapped on an overlapping show.');
  requireOk(batch.trim(),'Enter the cabinet batch.');
  if(indexed&&indexed.asset!==a.id){requireOk(reason.trim(),'Record why this cabinet is being replaced.');log('Replaced',old,indexed.batch)}
  log(indexed?.asset===a.id?'Updated':'Installed',a,batch.trim());
  s.tileMap=[...slots.filter(x=>x!==indexed),{id:indexed?.id||crypto.randomUUID(),asset:a.id,wall:wallId,row,col,batch:batch.trim()}];
 }else{
  requireOk(indexed&&reason.trim(),'Choose an occupied position and enter the reason.');
  if(action==='Fault'){
   requireOk(old&&old.condition==='ready','Check the unit in Assets before reporting damage.');
   A.scan(db,s,old.barcode,'damaged',{inspectedFor:s,note:reason});
  }
  log(action==='Fault'?'Failed':'Removed',old,indexed.batch);
  s.tileMap=slots.filter(x=>x!==indexed);
 }
 (s.tileHistory??=[]).push(...history);
}
const minute=t=>Date.parse(t+'Z')/60000;
const date=m=>new Date(m*60000).toISOString().slice(0,16);
function task(t){
 return {id:t.id,label:t.name,dept:t.department||'',who:t.who||'',area:'',caseId:'',minutes:30,people:1,after:t.requires||[],ready:''};
}
function loadPlan(s){
 return s.loadPlan||{start:s.start||'',crew:Math.max(1,(s.roster||[]).length),unload:4,
  steps:(s.production?.tasks||[]).map(task)};
}
function arrivals(s,minutes){
 const plans=root.TSAVFleet.analyze(s),cases=[],warnings=[];
 for(const trip of plans.trips.filter(t=>t.dir==='out')){
  for(const issue of trip.issues)warnings.push(trip.event.title+' · '+issue);
  for(const c of trip.manifest){
   const available=c.unload&&trip.event.end?date(minute(trip.event.end)+Number(c.unload)*minutes):'';
   cases.push({id:c.id,name:c.name,available,area:c.destination,truck:trip.event.vehicle||trip.event.title});
  }
 }
 for(const c of plans.free.out)cases.push({id:c.id,name:c.name,available:'',area:c.destination||'',truck:'Unassigned'});
 return {cases,warnings};
}
// Serial schedule generation with insertion into gaps. Account for simultaneous
// staffing, one operator on two tasks, exclusive work areas and case arrivals.
function sequence(plan,cases=[]){
 requireOk(validDay(plan.start)&&whole(plan.crew,500)&&plan.crew>0,'Set venue access time and available crew.');
 const pool=[...plan.steps],result=[],done=new Map();
 const earliest=t=>{
  const waits=t.after.map(k=>done.get(k));
  if(waits.some(x=>!x))return null;
  requireOk(t.people<=plan.crew&&t.people>0&&t.minutes>0,'Insufficient crew or missing duration for '+t.label+'.');
  const load=cases.find(c=>c.id===t.caseId);
  if(t.caseId)requireOk(load?.available,'Assign and pack case '+t.caseId+' on an outbound truck before scheduling '+t.label+'.');
  let start=Math.max(minute(plan.start),t.ready?minute(t.ready):0,load?minute(load.available):0,...waits.map(x=>x.end));
  for(;;){
   const end=start+t.minutes;
   const touching=result.filter(x=>x.start<end&&x.end>start);
   const changes=[start,...touching.map(x=>x.start).filter(m=>m>start)].sort((a,b)=>a-b);
   let conflict=false;
   for(const at of changes){
    const busy=touching.filter(x=>x.start<=at&&x.end>at);
    if(sum(busy,x=>x.people)+t.people>plan.crew||busy.some(x=>t.area&&norm(t.area)===norm(x.area)||t.who&&norm(t.who)===norm(x.who))){
     start=Math.min(...busy.map(x=>x.end));conflict=true;break;
    }
   }
   if(!conflict)return {...t,start,end,truck:load?.truck||'',arrival:load?.available||''};
  }
 };
 while(pool.length){
  const options=pool.map(earliest).filter(Boolean).sort((a,b)=>a.start-b.start||b.minutes-a.minutes);
  requireOk(options.length,'Missing or circular prerequisites · '+pool.map(x=>x.label).join(', '));
  const x=options[0];result.push(x);done.set(x.id,x);pool.splice(pool.findIndex(t=>t.id===x.id),1);
 }
 return result.map(x=>({...x,start:date(x.start),end:date(x.end)}));
}

function forecast(db,s,now=Date.now()){
 const biz=root.TSAVBusiness,current=root.TSAVOperations.summary(db,s);
 const plan=biz.estimate(db,s),pay=biz.labor(s),bills=root.TSAVOffice.billTotals(s),ledger=root.TSAVLogistics.actuals(db,s);
 const billing=root.TSAVOffice.billing(s,B.warehouseTime(db,new Date(now)).slice(0,10));
 let labor=pay.cost,ot=pay.ot,hours=pay.regular+pay.ot;
 const staff=new Map();
 for(const c of pay.list){
  let value=c;
  if(!c.clockOut){
   // Accrue open timecards to now, including explicit unpaid breaks.
   const source=s.timecards.find(x=>x.id===c.id);
   const unpaid=source.deduct+sum(source.breaks,b=>Math.max(0,Math.min(now,b.end?root.TSAVRoster.instant(b.end,c.zone):now)-root.TSAVRoster.instant(b.start,c.zone))/60000);
   const h=Math.max(0,(now-c.start)/3600000-unpaid/60),extra=Math.max(0,h-c.threshold);
   value={regular:h-extra,ot:extra,cost:round((h-extra+extra*c.factor)*c.rate)};
   labor+=value.cost;ot+=extra;hours+=h;
  }
  const key=norm(c.person),w=staff.get(key)||{name:c.person,hours:0,ot:0,cost:0};
  w.hours+=value.regular+value.ot;w.ot+=value.ot;w.cost+=value.cost;staff.set(key,w);
 }
 const profile=new Map(db.stock.map(p=>[p.key,p.spec]));
 const equipment=sum([...B.linesFor(s).values()],i=>B.demandOf(i)*(profile.get(i.key)?.cost||0));
 const repair=sum((db.tickets||[]).filter(t=>t.showId===s.id),t=>t.parts||0);
 const extra=repair+ledger.adjustment+ledger.supplies;
 const breakdown=costs.map(k=>{
  const planned=plan.costs[k]||0,live=current.totals.get(k)||0;
  let committed=Math.max(bills[k]||0,s.actuals?.costs?.[k]||0);
  if(k==='Labor')committed=labor;
  if(k==='Cross-rental')committed=Math.max(committed,live);
  const target=Math.max(planned,live,k==='Equipment'?equipment:0);
  const open=k==='Labor'?target*Math.max(0,1-(plan.hours?hours/plan.hours:labor?1:0)):Math.max(0,target-committed);
  const override=s.forecast?.[k];
  const remaining=override??(s.actuals?0:open);
  const add=k==='Other'?extra:0;
  return {k,planned,target,committed:round(committed),remaining:round(remaining),auto:override==null,add,forecast:round(committed+remaining+add)};
 });
 const reserve=round(sum(breakdown,x=>x.remaining)*(s.forecast?.reserve||0)/100);
 const revenue=s.actuals?.revenue??plan.revenue,cost=round(sum(breakdown,x=>x.forecast)+reserve);
 return {revenue,plan,breakdown,staff,reserve,hours,ot,open:pay.open,billing,cost,profit:round(revenue-cost),margin:revenue?(revenue-cost)*100/revenue:null,
  unpriced:[...B.linesFor(s).values()].filter(i=>B.demandOf(i)&&profile.get(i.key)?.cost==null&&!current.all.some(l=>l.ref===i.key&&l.rate)).length};
}
function analytics(db,shows=db.shows,now=Date.now()){
 const stock=new Map(db.stock.map(p=>[p.key,{p,units:0,revenue:0,parts:0,cost:0}]));
 const month=new Map(),crew=new Map(),departments=new Map(),bookings=[];
 const ids=new Set(shows.map(s=>s.id));
 const assets=new Map((db.assets||[]).map(a=>[a.id,a.key]));
 for(const t of db.tickets||[]){
  if(t.showId&&!ids.has(t.showId)||!t.showId&&shows!==db.shows)continue;
  const row=stock.get(assets.get(t.assetId));if(row)row.parts+=t.parts||0;
 }
 let first=Infinity,last=-Infinity;
 function dept(name,revenue,cost){
  const x=departments.get(name)||{name,revenue:0,cost:0};
  x.revenue+=revenue;x.cost+=cost;departments.set(name,x);
 }
 for(const s of shows){
  const f=forecast(db,s,now),key=s.start?.slice(0,7)||'Unscheduled';
  const m=month.get(key)||{key,n:0,revenue:0,profit:0};
  m.n++;m.revenue+=f.revenue;m.profit+=f.profit;month.set(key,m);
  bookings.push({name:s.name,month:key,...f});
  const names=new Map((s.roster||[]).map(m=>[norm(m.name),m.name]));
  for(const [k,w] of f.staff)names.set(k,w.name);
  for(const [k,name] of names){
   const c=crew.get(k)||{name,n:0,hours:0,ot:0,cost:0};c.n++;
   const w=f.staff.get(k);if(w){c.hours+=w.hours;c.ot+=w.ot;c.cost+=w.cost}
   crew.set(k,c);
  }
  if(s.start&&s.end){
   const days=(minute(s.end)-minute(s.start))/1440;
   first=Math.min(first,minute(s.start));last=Math.max(last,minute(s.end));
   for(const i of B.linesFor(s).values()){
    const row=stock.get(i.key),n=B.demandOf(i);if(!row||!n)continue;
    row.units+=n*days;row.revenue+=n*(row.p.spec?.hire||0);row.cost+=n*(row.p.spec?.cost||0);
   }
  }
  for(const x of s.allocations||[])dept(x.name,x.revenue,x.cost);
  dept('Unallocated',f.revenue-sum(s.allocations||[],x=>x.revenue),f.cost-sum(s.allocations||[],x=>x.cost));
 }
 const span=(last-first)/1440;
 for(const x of stock.values()){
  const p=x.p,spec=p.spec;
  x.use=p.owned&&span>0?x.units*100/(p.owned*span):null;
  x.roi=p.owned&&spec?.capital&&spec.hire!=null&&spec.cost!=null?(x.revenue-x.parts-x.cost)*100/(p.owned*spec.capital):null;
 }
 return {stock:[...stock.values()],months:[...month.values()].sort((a,b)=>a.key.localeCompare(b.key)),crew:[...crew.values()],bookings,departments:[...departments.values()]};
}
const esc=v=>String(v??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const btn=(key,name,disabled=false)=>'<button type="button" data-prod="'+esc(key)+'" '+(disabled?'disabled':'')+'>'+esc(name)+'</button>';
const field=(k,title,v='',attrs='')=>'<label>'+esc(title)+'<input name="'+k+'" value="'+esc(v??'')+'" '+attrs+'></label>';
const number=(k,t,v,extra='')=>field(k,t,v,'type="number" min="0" max="1000000000" step="0.01" '+extra);
const choose=(k,t,options,selected)=>'<label>'+esc(t)+'<select name="'+k+'">'+options.map(([v,name])=>'<option '+(v===selected?'selected':'')+' value="'+esc(v)+'">'+esc(name)+'</option>').join('')+'</select></label>';
const card=(title,body)=>'<section><h3>'+esc(title)+'</h3>'+body+'</section>';
const tile=(t,v)=>'<div><small>'+esc(t)+'</small><strong>'+esc(v)+'</strong></div>';
const header=(title,text,actions='')=>'<div class="pt-row"><div><h2>'+esc(title)+'</h2><p>'+esc(text)+'</p></div>'+actions+'</div>';
const table=(cols,rows,actions)=>'<div class="pt-table"><table><thead><tr>'+cols.map(c=>'<th>'+esc(c)+'</th>').join('')+(actions?'<th>Actions</th>':'')+'</tr></thead><tbody>'+rows.map((r,i)=>'<tr>'+r.map(v=>'<td>'+esc(v)+'</td>').join('')+(actions?'<td>'+actions(i)+'</td>':'')+'</tr>').join('')+'</tbody></table>'+(rows.length?'':'<p>No records yet.</p>')+'</div>';
function render(ctx,work,key){
 const {db,show:s,ui}=ctx;
 if(!s&&key!=='analytics'){work.innerHTML='<p>Select a booking or create a show first.</p>';return}
 const name=k=>db.stock.find(p=>p.key===k)?.name||k;
 const redraw=()=>render(ctx,work,key);
 const commit=msg=>{document.getElementById('modal')?.close();ctx.save(msg)};
 const dialog=(title,body,action,save)=>ctx.openDialog(title,'<div class="pt-fields">'+body+'</div>',action,save);
 const actions={};
 const csv=(file,cols,rows)=>()=>ctx.csv(file+'.csv',[cols,...rows]);
 let body='';
 function profile(p){
  const x=p.spec||{};
  dialog('Product profile · '+p.name,'<p>Use matching family and interface names. Define one comparable output unit per family, such as lumens. Enter zero when a specification does not apply. Blank means unknown.</p>'+
   field('family','Family and output unit',x.family,'maxlength="90"')+field('io','Interface and mode',x.io,'maxlength="90"')+
   Object.entries(specs).map(([k,title])=>number(k,title,x[k])).join(''),'Save profile',v=>{
    p.spec={family:v.family.trim(),io:v.io.trim(),...Object.fromEntries(Object.keys(specs).map(k=>[k,v[k]===''?null:+v[k]]))};commit('Product profile updated.');
   });
 }
 if(key==='swaps'){
  const lines=s.items.filter(i=>i.qty),from=lines.find(i=>i.key===ui.fromSku)||lines[0];
  const list=from?alternatives(db,s,from.key):[],products=[...db.stock].sort((a,b)=>a.name.localeCompare(b.name));
  body=header('Equipment substitutions','Compare dated availability and physical limits. The booking changes only after your review.',btn('inventory','Inventory'))+
   card('Reserved equipment','<div class="pt-row">'+choose('from','Requested product',lines.map(i=>[i.key,name(i.key)+' × '+i.qty]),from?.key)+btn('source','Edit requested profile',!from)+'</div>'+
   '<p>Confirm mounting, patch, optical and electrical requirements with the department lead. Alternatives use the same stock category and must fit the requested profile.</p>')+
   table(['Alternative','Available','Need','Cost difference each','Checks'],list.map(x=>[x.p.name,x.free??'Unknown',x.missing??'Unknown',money(x.cost),
    [...x.problems,x.unknown.length?'Verify '+x.unknown.join(', '):'',x.rank===1?'Matches profile':x.rank===2?'Partial coverage':''].filter(Boolean).join(' · ')]),
    i=>btn('spec'+i,'Profile')+btn('swap'+i,'Substitute',list[i].rank>2))+
   card('Stock profiles','<div class="pt-row">'+choose('profile','Product',products.map(p=>[p.key,p.name]))+btn('product','Edit profile',!products.length)+'</div>')+
   card('Approved substitutions',table(['Date','From','To','Units','Cost change'],(s.substitutions||[]).map(x=>[x.at.slice(0,10),name(x.from),name(x.to),x.qty,money(x.delta)])));
  actions.inventory=()=>ctx.go('inventory');actions.product=()=>profile(products.find(p=>p.key===work.querySelector('[name=profile]').value));
  actions.source=()=>profile(db.stock.find(p=>p.key===from.key));
  list.forEach((x,i)=>{
   actions['spec'+i]=()=>profile(db.stock.find(p=>p.key===x.p.key));
   actions['swap'+i]=()=>dialog('Substitute '+x.p.name,'<p>This applies a manual reservation override. Review the linked room, budget, picks, paperwork and patch separately.</p>'+
    field('qty','Units to replace',Math.min(x.free,x.missing||1),'type="number" required min="1" max="'+x.free+'"'),'Update booking',v=>{
     substitute(db,s,from.key,x.p.key,+v.qty);commit('Reservation updated. Review Change impact.');
    });
  });
 }else if(key==='tiles'){
  const walls=s.production?.walls||[],wall=walls.find(w=>w.id===ui.tileWall)||walls[0];
  const slots=s.tileMap||[],units=new Map((db.assets||[]).map(a=>[a.id,a]));
  const grids=new Map(walls.map(w=>[w.id,wallPositions(w)]));
  const inGrid=t=>grids.get(t.wall)?.(t.row,t.col);
  const side=wall?slots.filter(x=>x.wall===wall.id&&inGrid(x)):[],batches=new Set(side.map(x=>x.batch)),map=new Map(side.map(x=>[x.row+':'+x.col,x]));
  const page=Math.max(0,Math.min(ui.tilePage||0,Math.ceil((wall?.rows||1)/20)-1)),first=page*20+1;
  body=header('LED cabinet register','Front view · rows from top, columns from audience left. Serial assignments follow the booking.',btn('assets','Assets & returns')+btn('service','Maintenance')+btn('history','History CSV'));
  if(wall){
   body+=card('Wall map','<div class="pt-row">'+choose('wall','Linked LED wall',walls.map(w=>[w.id,w.name]),wall.id)+
    btn('prev','Earlier rows',!page)+btn('next','Later rows',first+20>wall.rows)+'</div><p>'+esc(name(wall.key))+' · '+wall.columns+' × '+wall.rows+' · '+side.length+' assigned · '+
    (batches.size>1?'<b class="pt-alert">Mixed batches · verify calibration</b>':esc([...batches][0]||'Select a position'))+'</p>'+
    '<div class="pt-map"><div style="grid-template-columns:repeat('+wall.columns+',100px)">'+
    Array.from({length:Math.min(20,wall.rows-first+1)*wall.columns},(_,i)=>{
     const row=first+Math.floor(i/wall.columns),col=1+i%wall.columns,t=map.get(row+':'+col),a=units.get(t?.asset);
     if(!grids.get(wall.id)(row,col))return '<button disabled>'+row+' / '+col+'<small>No panel</small></button>';
     return '<button data-prod="pos'+i+'" class="'+(t?a?.condition==='ready'&&a?.key===wall.key?'pt-assigned':'pt-bad':'')+'">'+row+' · '+col+'<small>'+esc(a?.serial||a?.barcode||(t?'Missing':'Assign'))+'</small><small>'+esc(t?.batch)+'</small></button>';
    }).join('')+'</div></div>');
   actions.pos=i=>{
    const row=first+Math.floor(i/wall.columns),col=1+i%wall.columns,t=map.get(row+':'+col),a=units.get(t?.asset);
    const available=(db.assets||[]).filter(a=>a.key===wall.key&&a.condition==='ready'&&!a.sealId&&(!a.showId||a.showId===s.id)&&!slots.some(x=>x.asset===a.id&&x!==t));
    dialog('Row '+row+' · Column '+col,choose('op','Action',[['Place','Assign or replace'],...(t?[['Fault','Report fault and quarantine'],['Remove','Remove from map']]:[])])+
     field('code','Scan serial or barcode',a?.serial||a?.barcode,'list="pt-tags"')+'<datalist id="pt-tags">'+available.map(v=>'<option value="'+esc(v.serial||v.barcode)+'"></option>').join('')+'</datalist>'+
     field('batch','Manufacturing batch',t?.batch,'maxlength="300"')+field('reason','Reason for change','','maxlength="500"')+
     '<p>Reporting a fault removes the cabinet from the wall and marks the asset damaged. Use Maintenance for inspection and repair. Mapping alone leaves physical checkout unchanged.</p>','Save cabinet',v=>{
      cabinet(db,s,wall.id,row,col,v.code,v.batch,v.reason,v.op);commit('Cabinet history saved.');
     });
   };
  }else body+='<p>Link or refresh a saved room with an LED wall. Register cabinets under the corresponding panel product in Assets & returns.</p>';
  const stale=slots.filter(t=>!inGrid(t));
  if(stale.length)body+=card('Positions outside the refreshed design',table(['Serial','Row','Column'],stale.map(t=>[units.get(t.asset)?.barcode||t.asset,t.row,t.col]),i=>btn('drop'+i,'Remove from map')));
  stale.forEach((t,i)=>actions['drop'+i]=()=>ctx.confirmAction('Remove old position?','The cabinet history will remain available.',()=>{cabinet(db,s,t.wall,t.row,t.col,'','','Position removed from design','Remove');ctx.save()},'Remove'));
  const cols=['Time (UTC)','Action','Wall','Row','Column','Serial / code','Batch','Notes'],rows=(s.tileHistory||[]).slice().reverse().map(h=>[h.at,h.action,walls.find(w=>w.id===h.wall)?.name||h.wall,h.row,h.col,h.code,h.batch,h.reason]);
  body+=card('Service and replacement history',table(cols,rows.slice(0,100)));
  Object.assign(actions,{assets:()=>ctx.go('assets'),service:()=>ctx.go('maintenance'),history:csv('Cabinet-history',cols,rows),prev:()=>{ui.tilePage=page-1;redraw()},next:()=>{ui.tilePage=page+1;redraw()}});
 }
 else if(key==='loadin'){
  const plan=loadPlan(s),trucks=arrivals(s,plan.unload);
  let schedule=[],message='';
  try{schedule=sequence(plan,trucks.cases)}catch(e){message=e.message}
  const cols=['Start','Finish','Task','Department','Lead','Crew','Exclusive area','Case','Truck','Earliest unload'];
  const rows=schedule.map(t=>[t.start,t.end,t.label,t.dept,t.who,t.people,t.area,t.caseId,t.truck,t.arrival]);
  const latest=schedule.map(x=>x.end).sort().at(-1);
  body=header('Load-in sequence','A proposed order in warehouse time. Compare dependencies and truck arrivals before issuing crew calls.',
    btn('settings','Constraints')+btn('step','Add task')+btn('export','Sequence CSV',!schedule.length))+
   '<div class="pt-tiles">'+tile('Venue access',plan.start||'Set access')+tile('Available crew',plan.crew)+tile('Minutes per case',plan.unload)+tile('Estimated finish',latest||'Unscheduled')+'</div>'+
   (message?'<p class="pt-alert">'+esc(message)+'</p>':'')+
   (trucks.warnings.length?'<details><summary>'+trucks.warnings.length+' truck warnings</summary>'+trucks.warnings.map(t=>'<p>'+esc(t)+'</p>').join('')+'</details>':'')+
   card('Proposed order',table(cols,rows)+btn('apply','Add to calendar',!schedule.length))+
   card('Tasks and constraints',btn('pull','Import new room tasks')+table(['Task','Minutes','People','Requires','Case','Area','Earliest start'],plan.steps.map(x=>[x.label,x.minutes,x.people,x.after.map(id=>plan.steps.find(t=>t.id===id)?.label||'Missing').join(', '),x.caseId,x.area,x.ready]),i=>btn('edit'+i,'Edit')+btn('remove'+i,'Remove')));
  const persist=(data,msg)=>{const updated={...plan,...data};validate({stock:[],shows:[{loadPlan:updated}]});s.loadPlan=updated;commit(msg)};
  const edit=t=>{
   const other=plan.steps.filter(x=>x!==t);
   const form=dialog(t?'Edit task':'Add installation task',field('label','Task',t?.label,'required maxlength="300"')+field('dept','Department',t?.dept,'maxlength="300"')+
    field('who','Assigned lead',t?.who,'maxlength="300" list="pt-roster"')+'<datalist id="pt-roster">'+(s.roster||[]).map(m=>'<option value="'+esc(m.name)+'"></option>').join('')+'</datalist>'+
    field('minutes','Duration (minutes)',t?.minutes||30,'type="number" min="1" max="1440" required')+field('people','People needed',t?.people||1,'type="number" min="1" max="500" required')+
    field('area','Exclusive work area',t?.area,'maxlength="300"')+field('ready','Not before',t?.ready,'type="datetime-local"')+
    choose('caseId','Required case',[['','No case dependency'],...trucks.cases.map(c=>[c.id,[c.id,c.name,c.truck,c.area].filter(Boolean).join(' · ')])],t?.caseId)+
    '<fieldset><legend>Finish first</legend>'+other.map(x=>'<label><input type="checkbox" name="after" value="'+esc(x.id)+'" '+(t?.after.includes(x.id)?'checked':'')+'>'+esc(x.label)+'</label>').join('')+'</fieldset>',
    'Save task',v=>{
     const row={...v,id:t?.id||ctx.uid(),minutes:+v.minutes,people:+v.people,after:new FormData(form).getAll('after')};
     persist({steps:[...other,row]},'Installation tasks updated.');
    });
  };
  actions.settings=()=>dialog('Load-in constraints',field('start','Venue access',plan.start,'type="datetime-local" required')+
   field('crew','Available crew',plan.crew,'type="number" min="1" max="500" required')+field('unload','Minutes per case',plan.unload,'min="0" type="number" max="180" required')+
   '<p>Each case becomes available after its truck arrival and estimated unload position. Assign the same area or lead to prevent overlapping tasks.</p>','Recalculate',v=>persist({start:v.start,crew:+v.crew,unload:+v.unload},'Sequence updated.'));
  actions.step=()=>edit(null);
  actions.export=csv('Load-in',cols,rows);
  actions.pull=()=>persist({steps:plan.steps.concat((s.production?.tasks||[]).filter(x=>!plan.steps.some(t=>t.id===x.id)).map(task))},'Imported missing tasks. Existing constraints retained.');
  actions.apply=()=>ctx.confirmAction('Add proposed load-in to the calendar?','Add new entries and refresh the times for previously scheduled tasks. Check calls and notify the crew separately.',()=>{
   for(const t of schedule){
    const record=s.events.find(e=>e.installTask===t.id),info={start:t.start,end:t.end,title:t.label,location:t.area,people:t.who,notes:[t.dept,t.caseId,t.truck,t.people+' crew'].filter(Boolean).join(' · ')};
    if(record)Object.assign(record,info);
    else s.events.push({...info,id:ctx.uid(),installTask:t.id,type:'setup',allDay:false});
   }
   s.loadPlan=plan;ctx.save('Installation sequence added to the calendar.');
  },'Add to calendar');
  plan.steps.forEach((t,i)=>{
   actions['edit'+i]=()=>edit(t);
   actions['remove'+i]=()=>ctx.confirmAction('Remove '+t.label+'?','This clears the dependency from other tasks. Existing calendar entries stay in place.',()=>persist({steps:plan.steps.filter(x=>x!==t).map(x=>({...x,after:x.after.filter(id=>id!==t.id)}))},'Task removed.'),'Remove task');
  });
 }else if(key==='forecast'){
  const x=forecast(db,s);
  const cols=['Category','Approved','Current target','Incurred or committed','Remaining','Other changes','Forecast'],rows=x.breakdown.map(l=>[l.k,money(l.planned),money(l.target),money(l.committed),money(l.remaining)+(l.auto?'':' *'),money(l.add),money(l.forecast)]);
  body=header('Profit forecast','Recalculated when this view opens or booking data changes. Refresh to accrue active shifts.',btn('refresh','Refresh')+btn('adjust','Adjust remaining')+btn('csv','Forecast CSV'))+
   '<div class="pt-tiles">'+tile('Revenue',money(x.revenue))+tile('Cost at completion',money(x.cost))+tile('Gross profit',money(x.profit))+tile('Gross margin',percent(x.margin))+'</div>'+
   card('Cost to complete',table(cols,rows)+'<p>Remaining estimates marked * are manual. The reserve of '+money(x.reserve)+' applies to remaining costs. Other changes include parts, consumables and net claim costs.</p>'+
   '<p>Confirmed rentals and billed costs use the higher figure in each category to avoid counting the same invoice twice. The equipment target includes current reservation quantities at profile rates. Open timecards accrue labor and overtime. Adjust remaining costs when bills or shifts cover only part of a line.</p>')+
   '<div class="pt-tiles">'+tile('Labor to date',round(x.hours)+' h')+tile('Overtime',round(x.ot)+' h')+tile('Open shifts',x.open)+tile('Outstanding invoices',money(x.billing.balance))+'</div>'+
   (x.unpriced?'<p class="pt-alert">'+x.unpriced+' equipment lines have no matching unit cost. Review the estimate.</p>':'')+
   card('Department allocations',btn('allocate','Add allocation')+table(['Department','Revenue','Cost','Contribution'],(s.allocations||[]).map(a=>[a.name,money(a.revenue),money(a.cost),money(a.revenue-a.cost)]),i=>btn('delete'+i,'Remove'))+'<p>Allocations feed company analytics. The unallocated balance reconciles to the current forecast.</p>');
  actions.refresh=redraw;actions.csv=csv('Forecast',cols,rows);
  actions.adjust=()=>dialog('Remaining costs','<p>Blank fields use the automatic estimate. Enter zero for a fully paid category with no further costs.</p>'+
   costs.map((k,i)=>number('n'+i,k+' remaining $',s.forecast?.[k])).join('')+field('reserve','Reserve %',s.forecast?.reserve||0,'type="number" required min="0" max="100" step=".01"'),'Apply forecast',v=>{
    s.forecast={reserve:+v.reserve,...Object.fromEntries(costs.map((k,i)=>[k,v['n'+i]===''?null:+v['n'+i]]))};commit('Remaining costs updated.');
   });
  actions.allocate=()=>dialog('Allocate margin',field('name','Department','','maxlength="90" required')+number('revenue','Revenue $',0,'required')+number('cost','Cost $',0,'required'),'Add allocation',v=>{
   requireOk(v.name.trim()&&sum(s.allocations||[],a=>a.revenue)+Number(v.revenue)<=x.revenue&&sum(s.allocations||[],a=>a.cost)+Number(v.cost)<=x.cost,'Check the department and available revenue and costs.');
   (s.allocations??=[]).push({id:ctx.uid(),name:v.name.trim(),revenue:+v.revenue,cost:+v.cost});commit('Allocated costs and revenue.');
  });
  (s.allocations||[]).forEach((a,i)=>actions['delete'+i]=()=>ctx.confirmAction('Remove allocation?',a.name,()=>{s.allocations.splice(i,1);ctx.save()},'Remove'));
 }else{
  const x=analytics(db),profit=sum(x.bookings,f=>f.profit),revenue=sum(x.bookings,f=>f.revenue);
  const stock=x.stock.sort((a,b)=>(b.use||0)-(a.use||0));
  const cols=['Product','Owned','Unit-days','Utilization','Repair parts','Estimated hire','Return on cost'],rows=stock.map(r=>[r.p.name,r.p.owned??'Unknown',round(r.units),percent(r.use),money(r.parts),r.p.spec?.hire==null?'—':money(r.revenue),percent(r.roi)]);
  body=header('Company analytics','All bookings · forecast gross profit before tax. Months follow checkout dates.',btn('csv','Utilization CSV'))+
   '<div class="pt-tiles">'+tile('Bookings',x.bookings.length)+tile('Revenue',money(revenue))+tile('Gross profit',money(profit))+tile('Parts cost',money(sum(stock,r=>r.parts)))+'</div>'+
   card('Booking trends',table(['Month','Bookings','Revenue','Profit','Margin'],x.months.map(m=>[m.key,m.n,money(m.revenue),money(m.profit),percent(m.revenue?100*m.profit/m.revenue:null)])))+
   card('Department contribution',table(['Department','Allocated revenue','Allocated cost','Gross profit'],x.departments.map(d=>[d.name,money(d.revenue),money(d.cost),money(d.revenue-d.cost)]))+'<p>Set department shares under Forecast. Review negative unallocated balances when forecasts change.</p>')+
   card('Equipment utilization',table(cols,rows,i=>btn('profile'+i,'Profile'))+'<p>Confirmed owned demand divided by owned capacity between first checkout and last return. Over 100% indicates conflicting demand. Estimated return uses profile hire less show costs and recorded parts divided by purchase cost for owned units. Use this estimate for planning. See Invoices for actual receipts.</p>')+
   card('Crew workload',table(['Person','Bookings','Hours','Overtime','Cost'],x.crew.map(c=>[c.name,c.n,round(c.hours),round(c.ot),money(c.cost)])));
  stock.forEach((r,i)=>actions['profile'+i]=()=>profile(r.p));actions.csv=csv('Equipment-utilization',cols,rows);
 }
 work.innerHTML='<div class="pt">'+body+'</div>';
 work.onclick=e=>{
  const action=e.target.closest('[data-prod]')?.dataset.prod;if(!action)return;
  try{if(/^pos\d+$/.test(action))actions.pos(+action.slice(3));else actions[action]?.()}catch(err){ctx.toast(err.message)}
 };
 work.onchange=e=>{
  if(e.target.name==='wall'){ui.tileWall=e.target.value;ui.tilePage=0;redraw()}
  if(e.target.name==='from'){ui.fromSku=e.target.value;redraw()}
 };
}
const api={validate,render,alternatives,substitute,cabinet,loadPlan,sequence,forecast,analytics,arrivals};
root.TSAVProductionTools=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
