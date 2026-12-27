// One modeled fleet change at a time. This page never reserves stock,
// commits purchase orders or changes the physical condition of any unit.
(function(root){
'use strict';
const booking=root.TSAVBooking||require('./booking.js');
const DAY=86400000;
const cash=new Intl.NumberFormat('en-US',{style:'currency',currency:'USD',maximumFractionDigits:2});
const money=x=>x==null?'—':cash.format(x);
const value=x=>Number.isFinite(x)&&x>=0&&x<=1e9;
const count=x=>Number.isSafeInteger(x)&&x>0&&x<=1000000;
const pct=x=>Number.isFinite(x)&&x>=0&&x<=100;
const round=x=>Math.round(x*100)/100;
const stamp=s=>Date.parse(s+'Z');
const day=s=>typeof s==='string'&&/^\d{4}-\d\d-\d\d$/.test(s)&&Number.isFinite(stamp(s))&&new Date(stamp(s)).toISOString().slice(0,10)===s;
const defaults=()=>({qty:1,horizon:24,repeat:100,rate:null,overhead:0,opportunities:[]});
const settings=p=>p.sourcing||defaults();
function check(b,msg){if(!b)throw Error(msg)}
function validate(db){
 for(const p of db.stock)if(p.sourcing!=null){
  const x=p.sourcing;
  check(count(x.qty)&&count(x.horizon)&&x.horizon<=120&&pct(x.repeat)&&value(x.overhead)&&
    (x.rate===null||value(x.rate))&&Array.isArray(x.opportunities),'Check purchase quantity, rates and payback target.');
  const ids=new Set();
  for(const a of x.opportunities){
   check(a&&typeof a.id==='string'&&a.id&&!ids.has(a.id)&&typeof a.label==='string'&&a.label.trim()&&a.label.length<=140&&
     day(a.date)&&['Lost','Pipeline','Closed'].includes(a.kind)&&count(a.qty)&&value(a.margin)&&pct(a.chance),
    'Check opportunity name, date, units, probability and net margin.');
   ids.add(a.id);
  }
 }
}
// Model checkout priority in chronological order, releasing returns before
// simultaneous checkouts. Compare owned stock with the same schedule plus Q.
// A later short job cannot displace an earlier reservation in this simulation.
function schedule(jobs,owned,qty){
 const events=[];
 for(const job of jobs){
  events.push({at:job.start,job,open:1},{at:job.end,job,open:0});
 }
 events.sort((a,b)=>a.at-b.at||a.open-b.open||a.job.id.localeCompare(b.job.id));
 const inUse=new Map();
 let active=0,fleet=0,extra=0,peak=0,gain=0,unknown=0,units=0;
 for(const {job,open} of events){
  if(!open){
   const used=inUse.get(job);
   fleet-=used.first;extra-=used.delta;active-=job.units;inUse.delete(job);
   continue;
  }
  const first=Math.min(job.units,owned-fleet);
  const delta=Math.min(job.units-first,qty-extra);
  inUse.set(job,{first,delta});fleet+=first;extra+=delta;
  active+=job.units;peak=Math.max(peak,active);
  if(!delta||job.active)continue;
  units+=delta;
  if(job.rate==null)unknown+=delta;
  else gain+=delta*job.rate;
 }
 return {peak,gain,unknown,units};
}
function analyze(db,now=new Date()){
 const date=booking.warehouseTime(db,new Date(now)).slice(0,10);
 const today=stamp(date),since=today-365*DAY,until=today+365*DAY;
 const labels=new Map((db.assets||[]).map(a=>[a.id,a.key])),totals=booking.assetTotals(db);
 const rows=new Map(db.stock.map(p=>[p.key,{p,usage:0,past:[],future:[],rental:0,rentalUnits:0,spend:0,parts:0,repairs:0,
  reserve:false,known:false,watch:0,open:0,unassigned:0,lost:0,pipeline:0}]));
 for(const ticket of db.tickets||[]){
  const r=rows.get(labels.get(ticket.assetId));if(!r)continue;
  if(ticket.status!=='closed')r.open++;
  const date=stamp(ticket.closed||ticket.opened);
  if(date>=since&&date<today){r.parts+=ticket.parts||0;r.repairs++}
 }
 for(const s of db.shows){
  const start=stamp(s.start),end=stamp(s.end);
  const dated=Number.isFinite(start)&&Number.isFinite(end)&&start<end;
  const relevant=dated&&end>since&&start<until;
  const historic=dated&&end<=today;
  const quotes=new Map();
  for(const order of s.rentals||[]){
   const r=rows.get(order.key),quote=order.quotes?.find(q=>q.id===order.quoteId);
   if(!r||!quote||!['out','returned','confirmed'].includes(order.status))continue;
   if(!historic)r.reserve=true;
   if(!relevant)continue;
   const cost=quote.unit*order.qty;
   if(historic){
    r.rental+=cost;r.rentalUnits+=order.qty;r.spend+=cost+(quote.fees||0);
   }
   const x=quotes.get(order.key)||{cost:0,qty:0};
   x.cost+=cost;x.qty+=order.qty;quotes.set(order.key,x);
  }
  for(const line of booking.linesFor(s).values()){
   const r=rows.get(line.key);if(!r||!line.qty)continue;
   if(line.tentative){
    if(!historic&&line.tentative.status!=='Released'){r.watch+=line.qty;r.reserve=true}
    continue;
   }
   if(!historic)r.reserve=true;
   if(!dated){r.unassigned+=line.qty;continue}
   if(start<=since)r.known=true;
   if(!relevant)continue;
   r.usage+=booking.demandOf(line)*Math.max(0,Math.min(end,today)-Math.max(start,since))/DAY;
   const q=quotes.get(line.key);
   r[historic?'past':'future'].push({start,end,id:s.id,units:line.qty,rate:q?.qty?q.cost/q.qty:null,active:start<today&&!historic});
  }
 }
 for(const r of rows.values()){
  const p=r.p,a=settings(p),spec=p.spec||{},stock=totals.get(p.key);
  const owned=p.owned??null;
  r.util=owned?100*r.usage/(365*owned):null;
  r.rate=a.rate??(r.rentalUnits?r.rental/r.rentalUnits:null);
  r.reserve ||= !!(stock?.checkedOut||stock?.quarantined||p.service||p.reserved||r.open);
  for(const job of [...r.past,...r.future]){
   if(a.rate!=null||job.rate==null)job.rate=r.rate;
   job.rate=job.rate==null||spec.cost==null?null:Math.max(0,job.rate-spec.cost);
  }
  const previous=schedule(r.past,owned||0,a.qty),next=schedule(r.future,owned||0,a.qty);
  r.peak=next.peak;
  r.pastSavings=round(previous.gain*a.repeat/100);
  r.futureSavings=round(next.gain);
  r.unknown=(a.repeat>0?previous.unknown:0)+next.unknown;
  for(const op of a.opportunities){
   const t=stamp(op.date),contribution=Math.min(a.qty,op.qty)*op.margin*op.chance/100;
   if(op.kind==='Lost'&&t>=since&&t<today){r.lost+=contribution;r.reserve=true}
   if(op.kind==='Pipeline'&&t>=today&&t<until){r.pipeline+=contribution;r.reserve=true}
  }
  r.lost=round(r.lost);r.pipeline=round(r.pipeline);
  // Use the greater of historical repeat demand and the forward calendar
  // to avoid counting the same recurring business twice.
  r.upkeep=round(a.qty*(a.overhead+(owned?r.parts/owned:0)));
  r.annual=owned===null?null:round(Math.max(r.pastSavings,r.futureSavings)+r.lost+r.pipeline-r.upkeep);
  r.capital=spec.capital>0?round(spec.capital*a.qty):null;
  r.months=r.capital&&r.annual>0?12*r.capital/r.annual:null;
  const advise=(decision,reason)=>Object.assign(r,{decision,reason});
  if(owned===null)advise('Review','Verify the owned count.');
  else if(owned>0&&r.known&&!r.reserve&&!r.past.length&&!r.usage&&!r.spend)
   advise('Retire review','No booked use in the last year or future commitments. Verify spare requirements.');
  else if(r.unknown)advise('Review','Enter an external rate and per-show cost for uncovered dates.');
  else if(r.annual>0&&!r.capital)advise('Review','Enter the purchase price per unit.');
  else if(r.months!=null&&r.months<=a.horizon)
   advise('Buy '+a.qty,(r.lost+r.pipeline>0?'Includes weighted leads. ':'')+'Estimated recovery within '+a.horizon+' months.');
  else if(!owned)advise('Rent','Modeled benefit does not justify this purchase.');
  else if(r.open||stock?.quarantined||p.service)advise('Service review','Reconcile unavailable units and open repairs before changing fleet size.');
  else advise('Retain',r.reserve?'Check future commitments before releasing stock.':'No additional investment justified by current data.');
  if(r.unknown||owned===null){r.annual=null;r.months=null}
 }
 const rank=r=>r.decision.startsWith('Buy ')?0:r.decision==='Retire review'?1:r.decision==='Retain'?3:2;
 return {date,rows:[...rows.values()].sort((a,b)=>rank(a)-rank(b)||(b.annual||0)-(a.annual||0)||a.p.name.localeCompare(b.p.name))};
}

function render(ctx,work){
 const {db,ui,esc:e}=ctx,{rows,date}=analyze(db),sum=key=>rows.reduce((n,x)=>n+(x[key]||0),0);
 const btn=(id,title)=>'<button type="button" data-buy="'+id+'">'+e(title)+'</button>';
 const field=(name,title,v,props='')=>'<label>'+e(title)+'<input name="'+name+'" value="'+e(v??'')+'" '+props+'></label>';
 const number=(n,t,v,extra='')=>field(n,t,v,'type="number" step="0.01" min="0" max="1000000000" '+extra);
 const qty=(n,t,v,max=1000000)=>field(n,t,v,'type="number" required step="1" min="1" max="'+max+'"');
 const percent=(n,t,v)=>field(n,t,v,'type="number" required step=".01" min="0" max="100"');
 const table=(cols,data,control)=>'<div class="pt-table"><table><thead><tr>'+cols.map(c=>'<th>'+e(c)+'</th>').join('')+
  '<th></th></tr></thead><tbody>'+data.map((row,i)=>'<tr>'+row.map(v=>'<td>'+e(v)+'</td>').join('')+'<td>'+control(i)+'</td></tr>').join('')+
  '</tbody></table>'+(data.length?'':'<p>No records yet.</p>')+'</div>';
 const tile=(name,v)=>'<div><small>'+e(name)+'</small><strong>'+e(v)+'</strong></div>';
 const selected=rows.find(x=>x.p.key===ui.buyKey)||rows[0];
 const columns=['Product','Recommendation','Owned','Use','Rental spend','Parts','Next peak','Investment','Annual net','Payback'];
 const data=rows.map(x=>[x.p.name,x.decision,x.p.owned??'Unknown',x.util==null?'—':x.util.toFixed(1)+'%',
   money(x.spend),money(x.parts),x.peak,money(x.capital),money(x.annual),x.months==null?'—':x.months.toFixed(1)+' mo']);
 let html='<div class="pt" data-purchasing><div class="pt-row"><div><h2>Equipment purchasing</h2>'+
   '<p>Last 365 days and next 365 days in warehouse time • '+e(date)+'</p></div>'+btn('stock','Inventory')+btn('csv','Decisions CSV')+'</div>'+
   '<div class="pt-tiles">'+tile('Purchase candidates',rows.filter(x=>x.decision.startsWith('Buy ')).length)+tile('Modeled purchase cost',
    money(rows.reduce((n,x)=>n+(x.decision.startsWith('Buy ')?x.capital:0),0)))+tile('Prior cross-rentals',money(sum('spend')))+tile('Repair parts',money(sum('parts')))+'</div>'+
   '<section><h3>Fleet review</h3>'+table(columns,data,i=>btn('model'+i,'Review'))+
   '<p>Use is reserved owned unit-days divided by current capacity. Rental spend includes fees on committed quotes. Next peak includes external hires, excluding tentative lines.</p></section>';
 const actions={stock:()=>ctx.go('inventory'),csv:()=>ctx.csv('Equipment-purchasing.csv',[
   ['Key',...columns,'Past annual savings','Forward savings','Weighted lost','Weighted pipeline','Annual upkeep','Reason'],
   ...rows.map((x,i)=>[x.p.key,...data[i],x.pastSavings,x.futureSavings,x.lost,x.pipeline,x.upkeep,x.reason])])};
 rows.forEach((r,i)=>actions['model'+i]=()=>{ui.buyKey=r.p.key;render(ctx,work);work.querySelector('[data-model]').scrollIntoView({block:'nearest'})});
 if(selected){
  const r=selected,p=r.p,a=settings(p),spec=p.spec||{};
  const dialog=(title,fields,save)=>ctx.openDialog(title,'<div class="pt-fields">'+fields+'</div>','Save',v=>{
   const next=save(v);
   validate({stock:[next]});
   Object.assign(p,next);
   document.getElementById('modal').close();
   ui.buyKey=p.key;ctx.save('Purchase model updated.');
  });
  const opp=a.opportunities.map(x=>[x.label,x.kind,x.date,x.qty,money(x.margin),x.chance+'%']);
  html+='<section data-model><div class="pt-row"><div><h3>'+e(p.name)+' · '+e(r.decision)+'</h3><p>'+e(r.reason)+'</p></div>'+
   btn('inputs','Model inputs')+btn('lead','Add opportunity')+'</div>'+
   '<div class="pt-tiles">'+tile('Repeat rental savings',money(r.pastSavings))+tile('Future replacement value',money(r.futureSavings))+
   tile('Weighted lost work',money(r.lost))+tile('Weighted pipeline',money(r.pipeline))+tile('Annual upkeep',money(r.upkeep))+'</div>'+
   '<p>Model for '+a.qty+' additional unit(s) • '+a.horizon+' month target • '+a.repeat+'% repeat demand • external rate '+money(r.rate)+
   (a.rate==null?' (historical mean where no quote)':' (override)')+' • '+r.repairs+' repair tickets • '+r.watch+' tentative units • '+r.unassigned+' undated units.</p>'+
   '<p>Use the greater of repeat or future savings, add distinct probability-weighted opportunities and subtract upkeep. Each rental estimate deducts the per-show cost. Current purchase orders stay committed. Check lead time, spare needs and resale value separately.</p>'+
   (opp.length?table(['Opportunity','Type','Date','Short','Margin each','Chance'],opp,i=>btn('edit'+i,'Edit')):'<p>No lost work or pipeline recorded for this product.</p>')+'</section>';
  actions.inputs=()=>dialog('Purchase model · '+p.name,
    '<p>Purchase price and per-show cost also update the product profile. Other assumptions apply only to this purchase scenario.</p>'+
    qty('qty','Additional units',a.qty)+number('capital','Purchase price per unit $',spec.capital,'required')+
    number('cost','Per unit per show $',spec.cost,'required')+number('rate','External rate override per unit $',a.rate)+
    number('overhead','Annual overhead per new unit $',a.overhead,'required')+qty('horizon','Target payback in months',a.horizon,120)+
    percent('repeat','Repeat share of past savings %',a.repeat)+
    '<p>Leave the external rate blank to use selected quotes, falling back to prior average quoted unit cost. Fees are excluded from savings. Annual upkeep adds one year of repair parts per owned unit.</p>',
    v=>({spec:{family:'',io:'',...spec,capital:+v.capital,cost:+v.cost},
     sourcing:{...a,qty:+v.qty,horizon:+v.horizon,overhead:+v.overhead,repeat:+v.repeat,rate:v.rate===''?null:+v.rate}}));
  function lead(existing){
   const x=existing||{kind:'Pipeline',qty:1,date,chance:50};
   dialog('Opportunity · '+p.name,
    '<p>Enter only incremental jobs outside booked demand. Use the missed date for Lost or the expected date for Pipeline. Close a record when booked, declined or obsolete.</p>'+
    field('label','Job or reference',x.label,'required maxlength="140"')+
    '<label>Status<select name="kind">'+['Lost','Pipeline','Closed'].map(k=>'<option '+(k===x.kind?'selected':'')+'>'+k+'</option>').join('')+'</select></label>'+
    field('date','Job date',x.date,'type="date" required')+qty('qty','Missing units',x.qty)+
    number('margin','Additional net margin per unit $',x.margin,'required')+percent('chance','Chance of winning or repeating %',x.chance)+
    '<p>Lost jobs in the past year and pipeline jobs in the next year count toward modeled net benefit. Do not include the same opportunity twice.</p>',v=>{
     const record={id:existing?.id||ctx.uid(),label:v.label.trim(),kind:v.kind,date:v.date,qty:+v.qty,margin:+v.margin,chance:+v.chance};
     return {sourcing:{...a,opportunities:existing?a.opportunities.map(t=>t.id===record.id?record:t):[...a.opportunities,record]}};
    });
  }
  actions.lead=()=>lead();
  a.opportunities.forEach((x,i)=>actions['edit'+i]=()=>lead(x));
 }else html+='<p>Add products in Inventory to begin.</p>';
 work.innerHTML=html+'</div>';
 work.onclick=event=>{
  const action=event.target.closest('[data-buy]')?.dataset.buy;
  if(action)try{actions[action]?.()}catch(error){ctx.toast(error.message)}
 };
}
const api={render,analyze,validate,schedule};
root.TSAVPurchasing=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
