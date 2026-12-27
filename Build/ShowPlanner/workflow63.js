// Booking comparisons, reusable operating standards, fleet renewal and production results.
(function(root){
'use strict';
const check=(v,m)=>{if(!v)throw Error(m)};
const numbers=(o,fields)=>fields.split(' ').every(k=>Number.isFinite(o[k])&&o[k]>=0&&o[k]<=1e8);
const text=x=>typeof x==='string'&&x.length<=300;
const date=s=>typeof s==='string'&&/^\d{4}-\d\d-\d\d$/.test(s)&&Number.isFinite(Date.parse(s))&&new Date(s).toISOString().slice(0,10)===s;
const total=(a,fn)=>a.reduce((n,r)=>n+fn(r),0);
const round=x=>Math.round(x*100)/100;
const cash=x=>x==null?'—':x.toLocaleString('en-US',{style:'currency',currency:'USD',maximumFractionDigits:0});
const today=db=>root.TSAVBooking.warehouseTime(db).slice(0,10);
const arr=(v,cb)=>Array.isArray(v)&&v.length<=10000&&v.every(cb);
const defaults=()=>({crew:4,window:60,move:5,clear:4,install:8,check:10});
const standardOk=t=>text(t.id)&&text(t.name)&&t.name.trim()&&text(t.prefix)&&text(t.drawing)&&text(t.cable)&&
 arr(t.departments,k=>text(k)&&k.trim())&&t.departments.length&&numbers(t,'qty hours rate')&&Number.isInteger(t.qty)&&t.qty>0&&t.hours>0&&
 arr(t.gear,i=>typeof i.key==='string'&&Number.isInteger(i.qty)&&i.qty>0&&i.qty<1e7);
function validate(db){
 if(db.standards63!=null)check(arr(db.standards63,standardOk)&&new Set(db.standards63.map(s=>s.id)).size===db.standards63.length,'Invalid or repeated company standard.');
 for(const a of db.assets||[])if(a.life63!=null){
  const r=a.life63;
  check(date(r.bought)&&numbers(r,'hours rate life maxHours value')&&r.life>0&&r.maxHours>0,'Check acquisition date and lifetime limits.');
 }
 for(const s of db.shows){
  if(s.spec63)check(standardOk(s.spec63),'Invalid booking standard.');
  if(s.flip63)check(text(s.flip63.source)&&numbers(s.flip63,'crew window move clear install check')&&s.flip63.crew>=1&&Number.isInteger(s.flip63.crew),'Check crew and time allowances.');
  if(s.result63)check(numbers(s.result63,'plan setup late incidents')&&Number.isInteger(s.result63.incidents),'Use positive times and a whole incident count.');
 }
}
const position=d=>[d.x,d.y,d.z].map(v=>Number(v).toFixed(2)).join(', ')+' m / '+Math.round(d.yaw||0)+'°';
function turn(db,from,to,options){
 check(from&&to&&from.id!==to.id,'Select a different starting booking.');
 const jobs=[],names=new Map(db.stock.map(p=>[p.key,p.name]));
 const a=from.production?.placement||[],b=to.production?.placement||[];
 const space=a.length>0&&b.length>0;
 const add=(type,name,qty,old='',next='')=>{
  if(qty>0)jobs.push({type,name,qty,old,next,minutes:qty*({Keep:0,Clear:options.clear,Install:options.install,Move:options.move,Retain:0}[type])});
 };
 if(space){
  const prior=new Map(a.map(d=>[d.id,d]));
  const amt=d=>Math.max(1,d.qty||1);
  const byPosition=new Map();
  const fingerprint=d=>JSON.stringify([d.key,d.x,d.y,d.z,d.yaw||0]);
  for(const d of a){
   const id=fingerprint(d);
   if(!byPosition.has(id))byPosition.set(id,[]);
   byPosition.get(id).push(d);
  }
  const reserved=new Set(b.filter(d=>prior.get(d.id)?.key===d.key).map(d=>d.id));
  for(const d of b){
   let p=prior.get(d.id);
   if(p?.key!==d.key)p=byPosition.get(fingerprint(d))?.find(x=>prior.has(x.id)&&!reserved.has(x.id));
   if(!p){add('Install',d.name,amt(d),'',position(d));continue}
   prior.delete(p.id);
   const same=Math.hypot(p.x-d.x,p.y-d.y,p.z-d.z)<.01&&Math.abs((p.yaw||0)-(d.yaw||0))<.1;
   add(same?'Keep':'Move',d.name,Math.min(amt(p),amt(d)),position(p),position(d));
   add('Clear',p.name,amt(p)-amt(d),position(p));add('Install',d.name,amt(d)-amt(p),'',position(d));
  }
  for(const d of prior.values())add('Clear',d.name,amt(d),position(d));
 }else{
  const old=new Map(from.items.map(r=>[r.key,r.qty])),next=new Map(to.items.map(r=>[r.key,r.qty]));
  for(const k of new Set([...old.keys(),...next.keys()])){
   const x=old.get(k)||0,y=next.get(k)||0;
   add('Retain',names.get(k)||k,Math.min(x,y));add('Clear',names.get(k)||k,x-y);add('Install',names.get(k)||k,y-x);
  }
 }
 const effort=total(jobs,r=>r.minutes),duration=Math.ceil(effort/options.crew)+options.check;
 const required=effort===0?0:options.window<=options.check?null:Math.ceil(effort/(options.window-options.check));
 return {space,effort,duration,required,jobs:jobs.sort((x,y)=>['Clear','Move','Install','Keep','Retain'].indexOf(x.type)-['Clear','Move','Install','Keep','Retain'].indexOf(y.type))};
}
function applyStandard(db,s,t,uid){
 check(standardOk(t),'Check the template.');
 check(!s.spec63,'A company standard has already been applied to this booking.');
 const names=new Map(db.stock.map(p=>[p.key,p.name]));
 check(t.gear.every(i=>names.has(i.key)),'Recreate this standard with available warehouse products.');
 const prod=s.production||root.TSAVOperations.localProduction();
 const prefix=t.prefix||t.name;
 const extra=t.departments.map(department=>({id:uid(),name:(prefix+' · '+department+' · Review '+t.drawing+' and '+t.cable).slice(0,150),
   who:'',due:'',department,done:false,requires:[],local:true}));
 const line={id:uid(),name:prefix+' · Standard crew',category:'Labor',qty:t.qty,hours:t.hours,rate:t.rate,ot:0,factor:1.5};
 root.TSAVOperations.cost(line);
 const items=s.items.map(r=>({...r}));
 for(const g of t.gear){
  let i=items.find(x=>x.key===g.key);
  if(!i){i={key:g.key,qty:0,ordered:0};items.push(i)}
  if(i.qty<g.qty){i.manual=true;i.qty=g.qty}
 }
 const budget=s.budget||{lines:[],revenue:0};
 Object.assign(s,{items,production:{...prod,tasks:[...prod.tasks,...extra]},budget:{...budget,lines:[...budget.lines,line]},
  spec63:JSON.parse(JSON.stringify(t))});
}
function lifecycle(db,now){
 const day=86400000,anchor=Date.parse(now),products=new Map(db.stock.map(p=>[p.key,p]));
 const ticketMap=new Map();
 for(const t of db.tickets||[]){if(!ticketMap.has(t.assetId))ticketMap.set(t.assetId,[]);ticketMap.get(t.assetId).push(t)}
 return (db.assets||[]).map(a=>{
  const p=products.get(a.key),r=a.life63;
  const tickets=ticketMap.get(a.id)||[],parts=total(tickets,t=>t.parts||0);
  const days=new Set();
  for(const t of tickets){
   const end=Math.min(anchor,Date.parse(t.closed||now)),start=Math.max(anchor-364*day,Date.parse(t.opened));
   for(let d=start;d<=end;d+=day)days.add(d);
  }
  const trips=a.history.filter(x=>x.action==='checkout'&&Date.parse(x.when)>=anchor-365*day&&Date.parse(x.when)<anchor+day).length;
  const age=r?Math.max(0,(anchor-Date.parse(r.bought))/(day*365.25)):null;
  const left=r?Math.min((r.life-age)*12,r.hours>=r.maxHours?0:r.rate>0?(r.maxHours-r.hours)/r.rate:Infinity):null;
  const value=r?.value??p?.spec?.capital??null;
  const trouble=days.size>=30||tickets.length>=3||(value>0&&parts>=.5*value);
  const decision=!r?'Enter meter':left<=0?'Replacement due':trouble?'Repair review':left<=12?'Budget this year':'Monitor';
  return {a,product:p?.name||a.key,decision,age,parts,days:days.size,trips,left,value,repairs:tickets.length};
 }).sort((a,b)=>(a.left??Infinity)-(b.left??Infinity));
}
function score(db,s){
 const c=root.TSAVBusiness.closeout(db,s),actual=s.result63;
 const used=new Set((db.assets||[]).filter(a=>a.history.some(h=>h.showId===s.id&&h.action==='checkout')).map(a=>a.id));
 const demand=total(s.items,i=>i.qty);
 return {name:s.name,planned:c.planned.hours,hours:round(c.pay.regular+c.pay.ot),units:used.size,demand,incidents:actual?.incidents??s.incidents?.length??null,
   late:actual?.late??null,plan:actual?.plan??null,setup:actual?.setup??null,profit:c.profit,forecast:c.planned.profit,final:!c.provisional};
}

function render(ctx,work,key){
 const {show:s,db,esc:e,uid,ui}=ctx;
 const b=(k,name,primary=false)=>'<button type="button" data-wf="'+k+'" class="'+(primary?'wf-primary':'')+'">'+e(name)+'</button>';
 const f=(name,title,value,type='text',attrs='')=>'<label>'+e(title)+'<input required name="'+name+'" type="'+type+'" value="'+e(value??'')+'" '+(type==='text'?'maxlength="140"':'')+attrs+'></label>';
 const n=(k,t,v,min=0,step='0.01')=>f(k,t,v,'number','min="'+min+'" step="'+step+'" max="100000000"');
 const table=(head,rows,actions)=>'<div class="wf-table"><table><thead><tr>'+head.map(t=>'<th>'+e(t)+'</th>').join('')+(actions?'<th>Actions</th>':'')+'</tr></thead><tbody>'+
 rows.map((r,i)=>'<tr>'+r.map(v=>'<td>'+e(v??'—')+'</td>').join('')+(actions?'<td>'+actions(i)+'</td>':'')+'</tr>').join('')+'</tbody></table></div>';
 const cards=items=>'<div class="wf-tiles">'+items.map(([t,v])=>'<div><span>'+e(t)+'</span><strong>'+e(v)+'</strong></div>').join('')+'</div>';
 const start=(title,detail,buttons='')=>'<div class="wf-head"><div><h2>'+e(title)+'</h2><p>'+e(detail)+'</p></div><div>'+buttons+'</div></div>';
 const ask=(title,fields,apply,label='Save')=>ctx.openDialog(title,'<div class="wf-fields">'+fields+'</div>',label,v=>{
  apply(v);document.getElementById('modal').close();ctx.save(title+' saved.');
 });
 const actions={};
 const csv=(file,head,rows)=>{actions.csv=()=>ctx.csv(file+'.csv',[head,...rows]);return b('csv','Export CSV')};
 let out='';
 if(key==='flip63'){
  const others=db.shows.filter(o=>o.id!==s?.id);
  const previous=others.find(o=>o.id===ui.from63)||others.find(o=>o.id===s?.flip63?.source)||others[0];
  out=start('Room turnaround','The selected booking is the incoming setup. Choose the room being cleared below.');
  if(!s||!previous)out+='<p>Create two bookings for the same room. Refresh the linked designs to compare positions.</p>';
  else{
   const inputs={...defaults(),...s.flip63};
   const plan=turn(db,previous,s,inputs);
   const heads=['Action','Equipment','Count','From','To','Crew min'];
   const rows=plan.jobs.map(j=>[j.type,j.name,j.qty,j.old,j.next,round(j.minutes)]);
   out+='<div class="wf-head"><label>Starting booking<select data-source>'+others.map(o=>'<option value="'+e(o.id)+'" '+(previous===o?'selected':'')+'>'+e(o.name)+'</option>').join('')+'</select></label><div>'+b('set','Crew & timing',true)+csv('Turnaround',heads,rows)+'</div></div>'+
    cards([['Turn window',inputs.window+' min'],['At '+inputs.crew+' crew',plan.duration+' min'],['Minimum crew',plan.required??'Extend window'],['Time remaining',inputs.window-plan.duration+' min']])+
    '<p>'+(plan.space?'Linked drawings · positions in meters. A matching object can move. A new ID must match the product and pose to stay in place.':'Quantity comparison only. Retain means stock can stay on site. Verify placement or refresh both room links.')+'</p>'+
    (previous.venue!==s.venue?'<p class="wf-warn">Venue names differ. Check the room and coordinate system.</p>':'')+
    '<p>Allow '+e(inputs.check)+' minutes for final checks. Crew estimates assume parallel work. Confirm access, handoffs, rigging and task dependencies with leads.</p>'+table(heads,rows);
   actions.set=()=>ask('Turnaround settings',n('window','Available minutes',inputs.window,1)+n('crew','Crew available',inputs.crew,1,1)+
     ['move','clear','install','check'].map(k=>n(k,k==='check'?'Final checks (min)':k+' · crew minutes per unit',inputs[k])).join(''),v=>{
      s.flip63={source:previous.id,...Object.fromEntries(Object.entries(v).map(([k,x])=>[k,+x]))};
     });
   work.onchange=ev=>{if(ev.target.matches('[data-source]')){ui.from63=ev.target.value;render(ctx,work,key)}};
  }
 }
 if(key==='standards63'){
  const templates=db.standards63||[],names=new Map(db.stock.map(i=>[i.key,i.name]));
  out=start('Company standards','Reusable department checklists, labor allowances, naming and equipment minimums.',b('new','Create standard',true));
  const edit=t=>ask(t?'Edit company standard':'New company standard',
    f('name','Standard',t?.name||'Conference')+f('prefix','Name prefix',t?.prefix||'GS')+f('departments','Departments, comma separated',t?.departments.join(', ')||'Audio, Video, Lighting')+
    f('cable','Cable convention',t?.cable||'Source to destination, both ends')+f('drawing','Drawing standard',t?.drawing||'A3 / meters / revision in title')+
    n('qty','Crew count',t?.qty??4,1,1)+n('hours','Hours per person',t?.hours??8,.01)+n('rate','Hourly rate ($)',t?.rate??0)+
    (s?'<label><input type="checkbox" name="gear"> Capture required quantities from '+e(s.name)+' as minimums</label>':'')+
    '<p>Client names, crew identities, quotes and dates are excluded. An edit leaves previously applied copies intact.</p>',v=>{
     const spec={id:t?.id||uid(),name:v.name.trim(),prefix:v.prefix.trim(),departments:[...new Set(v.departments.split(',').map(v=>v.trim()).filter(Boolean))],
       cable:v.cable.trim(),drawing:v.drawing.trim(),qty:+v.qty,hours:+v.hours,rate:+v.rate,gear:v.gear?s.items.filter(i=>i.qty>0).map(({key,qty})=>({key,qty})):t?.gear||[]};
     check(standardOk(spec)&&spec.prefix&&spec.drawing&&spec.cable,'Fill out the standard including at least one department.');
     if(t)Object.assign(t,spec);else (db.standards63??=[]).push(spec);
    });
  actions.new=()=>edit(null);
  if(s?.spec63)out+='<p>Applied to '+e(s.name)+' · '+e(s.spec63.name)+' / '+e(s.spec63.cable)+' / '+e(s.spec63.drawing)+'</p>';
  templates.forEach((t,i)=>{
   out+='<section><div class="wf-head"><h3>'+e(t.prefix+' / '+t.name)+'</h3><div>'+b('edit'+i,'Edit')+b('delete'+i,'Remove')+(s&&!s.spec63?b('apply'+i,'Apply to booking',true):'')+'</div></div>'+
   cards([['Departments',t.departments.length],['Product lines',t.gear.length],['Crew hours',t.qty*t.hours],['Labor allowance',cash(t.qty*t.hours*t.rate)]])+
    '<p>'+e(t.departments.join(' · '))+'</p><p>'+e(t.cable)+' / '+e(t.drawing)+'</p>'+
    (t.gear.length?'<details><summary>Equipment minimums</summary>'+table(['Product','Units'],t.gear.map(x=>[names.get(x.key)||x.key,x.qty]))+'</details>':'')+'</section>';
   actions['edit'+i]=()=>edit(t);
   actions['delete'+i]=()=>ctx.confirmAction('Remove standard?',t.name+' will leave this library. Existing bookings retain their copies.',()=>{db.standards63.splice(i,1);ctx.save()},'Remove');
   actions['apply'+i]=()=>ctx.confirmAction('Apply to '+s.name+'?',t.departments.length+' new tasks, '+cash(t.qty*t.hours*t.rate)+' additional labor and '+t.gear.length+' product minimums. Existing higher counts stay in place. Apply once per booking.',()=>{
    try{applyStandard(db,s,t,uid);ctx.save('Standard applied. Review readiness, budget and availability.')}catch(err){ctx.toast(err.message)}
   },'Apply standard');
  });
  if(!templates.length)out+='<p>Create a standard from an example booking. Use a new booking to preview the result before applying it to a client project.</p>';
 }
 if(key==='lifecycle63'){
  const day=today(db),items=lifecycle(db,day);
  const head=['Asset','Product','Review','Age (yr)','Hours','Trips / yr','Repair tickets','Days in repair / yr','Parts','Months left','Replacement'];
  const rows=items.map(x=>[x.a.barcode,x.product,x.decision,x.age==null?null:round(x.age),x.a.life63?.hours,x.trips,x.repairs,x.days,cash(x.parts),x.left==null?null:Math.max(0,round(x.left)),cash(x.value)]);
  const due=items.filter(r=>r.left!=null&&r.left<=12);
  out=start('Equipment lifecycle','Meter readings, checkout history and repair costs by serialized unit.',csv('Fleet-lifecycle',head,rows))+
    cards([['Tagged assets',items.length],['Due within 12 months',due.length],['Known replacement cost',cash(total(due,x=>x.value||0))],['Missing meters',items.filter(r=>!r.a.life63).length]])+
    '<p>Earlier of calendar and running-hour limits. Repair review flags 30 days in repair this year, three tickets or parts reaching half of replacement cost. A zero monthly rate uses calendar life.</p>'+
    (items.length?table(head,rows,i=>b('meter'+i,'Update meter')):'<p>Register warehouse units to begin.</p>');
  items.forEach(({a,value},i)=>actions['meter'+i]=()=>{
   const r=a.life63||{};
   ask('Meter · '+a.barcode,f('bought','In service since',r.bought,'date','max="'+day+'"')+n('life','Expected years',r.life??5,.01)+n('hours','Current running hours',r.hours??0)+
    n('rate','Estimated hours per month',r.rate??0)+n('maxHours','Lifetime hour limit',r.maxHours??10000,1)+n('value','Replacement cost ($)',value,.01),v=>{
    check(date(v.bought)&&v.bought<=day,'Check the in-service date.');
    a.life63={bought:v.bought,life:+v.life,hours:+v.hours,rate:+v.rate,maxHours:+v.maxHours,value:+v.value};
   });
  });
 }
 if(key==='scores63'){
  const data=db.shows.map(x=>score(db,x)),done=data.filter(x=>x.final);
  const head=['Booking','Status','Plan labor h','Clocked h','Setup plan min','Actual min','Delayed min','Tagged out / planned','Incidents','Plan profit','Actual profit'];
  const rows=data.map(x=>[x.name,x.final?'Closed':'Provisional',x.planned,x.hours,x.plan,x.setup,x.late,x.units+' / '+x.demand,x.incidents,cash(x.forecast),cash(x.profit)]);
  out=start('Production scorecards','Compare the plan with recorded results. Dashes indicate missing results.',csv('Production-scorecards',head,rows))+
    cards([['Bookings',data.length],['Closed',done.length],['Closed labor variance',round(total(done,x=>x.hours-x.planned))+' h'],['Closed profit change',cash(total(done,x=>x.profit-x.forecast))]])+
    '<p>Closed totals exclude provisional closeouts. Equipment compares distinct serialized checkouts with planned units. Untagged gear and swaps can change the ratio. Record final incident totals from the caller log.</p>'+
    table(head,rows,i=>b('result'+i,'Record results'));
  db.shows.forEach((show,i)=>actions['result'+i]=()=>{
   const m=data[i];
   ask('Results · '+show.name,n('plan','Planned setup minutes',m.plan)+n('setup','Actual setup minutes',m.setup)+n('late','Schedule delay (min)',m.late)+n('incidents','Technical incidents',m.incidents??0,0,1),v=>{
    show.result63={plan:+v.plan,setup:+v.setup,late:+v.late,incidents:+v.incidents};
   });
  });
 }
 work.innerHTML='<div class="wf63">'+out+'</div>';
 work.onclick=ev=>{const action=actions[ev.target.closest('[data-wf]')?.dataset.wf];if(action)try{action()}catch(err){ctx.toast(err.message)}};
}
const api={turn,applyStandard,lifecycle,score,render,validate};
root.TSAVWorkflow63=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
