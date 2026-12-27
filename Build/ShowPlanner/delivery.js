// Warehouse-local wall times mirror the existing load-in and fleet calendars.
(function(root){
'use strict';
const tools=root.TSAVProductionTools||require('./production-tools.js');
const check=(x,t)=>{if(!x)throw Error(t)};
const date=s=>typeof s==='string'&&/^\d{4}-\d\d-\d\dT\d\d:\d\d$/.test(s)&&Number.isFinite(Date.parse(s+'Z'))&&new Date(s+'Z').toISOString().slice(0,16)===s;
const add=(t,m)=>new Date(Date.parse(t+'Z')+m*60000).toISOString().slice(0,16);
const positive=n=>Number.isInteger(n)&&n>0&&n<=1440;
function validate(db){
 for(const s of db.shows)if(s.strike){
  const p=s.strike;
  check(date(p.start)&&positive(p.crew)&&p.crew<=500&&positive(p.load)&&Number.isInteger(p.travel)&&p.travel>=0&&p.travel<=10080&&
   typeof p.home==='string'&&p.home.length<=120&&Array.isArray(p.steps)&&p.steps.length<=500&&new Set(p.steps.map(t=>t.id)).size===p.steps.length,'Invalid strike plan.');
  for(const t of p.steps)check(['id','label','who','dept','area','caseId'].every(k=>typeof t[k]==='string'&&t[k].length<=240)&&t.id&&t.label.trim()&&
   positive(t.minutes)&&positive(t.people)&&Array.isArray(t.after)&&t.after.every(x=>typeof x==='string')&&(!t.ready||date(t.ready)),'Check strike task fields.');
 }
}
function reverse(s){
 const source=tools.loadPlan(s);
 const steps=source.steps.map(t=>({...t,label:'Strike · '+t.label,ready:'',after:source.steps.filter(x=>x.after.includes(t.id)).map(x=>x.id)}));
 return {start:s.end||'',crew:source.crew,load:source.unload||4,travel:60,home:'Warehouse',steps};
}
function schedule(db,s,p,fleet){
 validate({shows:[{strike:p}]});
 const warnings=[],steps=p.steps.map(t=>({...t,caseId:''})),loads=new Map(),seen=new Set();
 const back=fleet.trips.filter(t=>t.dir==='back');
 const next=db.shows.filter(t=>t.id!==s.id&&t.start&&t.start>=p.start).sort((a,b)=>a.start.localeCompare(b.start));
 for(const trip of back){
  const name=trip.event.vehicle||trip.event.title;
  for(const message of trip.issues)warnings.push(name+' · '+message);
  let prior;
  for(const c of [...trip.manifest].sort((a,b)=>Number(a.order)-Number(b.order))){
   if(!c.order||c.status!=='Planned'){warnings.push(c.name+' · Not packed for return.');continue}
   if(seen.has(c.id)){warnings.push(c.id+' appears on multiple trucks.');continue}
   seen.add(c.id);
   const deps=p.steps.filter(t=>t.caseId===c.id).map(t=>t.id);
   if(!deps.length){
    deps.push(...p.steps.map(t=>t.id));
    warnings.push(c.name+' has no assigned task. Loading waits for teardown.');
   }
   if(prior)deps.push(prior);
   const id='reload-'+trip.event.id+'-'+c.id;
   steps.push({id,label:'Load '+c.id+' · '+c.name,minutes:p.load,people:1,area:'Truck '+name,who:'',dept:'Truck',caseId:'',ready:'',after:deps});
   loads.set(id,{c,trip,name});prior=id;
  }
 }
 for(const c of fleet.free.back)warnings.push(c.id+' · Choose a return truck in Truck runs.');
 for(const t of p.steps)if(t.caseId&&!seen.has(t.caseId))warnings.push(t.label+' · '+t.caseId+' has no usable return slot.');
 const result=tools.sequence({...p,steps});
 const ends=new Map();
 for(const x of result)if(loads.has(x.id)){
  const {trip}=loads.get(x.id);
  if(!ends.has(trip)||ends.get(trip)<x.end)ends.set(trip,x.end);
 }
 for(const [t,finish] of ends)if(t.event.start&&finish>t.event.start)warnings.push((t.event.vehicle||t.event.title)+' finishes loading '+finish+' after dispatch at '+t.event.start+'.');
 for(const x of result){
  const data=loads.get(x.id);
  if(!data)continue;
  const {c,trip,name}=data;
  const arrive=add(ends.get(trip),p.travel);
  const available=trip.event.end>arrive?trip.event.end:arrive;
  const following=next.find(t=>[...(t.production?.cases||[]),...(t.production?.truck?.cases||[])].some(b=>b.id===c.id));
  Object.assign(x,{truck:name,order:c.order,caseId:c.id,destination:c.destination||p.home,next:following?.name||'',available});
  if(following&&available>following.start)warnings.push(c.id+' returns at '+available+' after '+following.name+' starts at '+following.start+'.');
 }
 return {result,warnings};
}
function render(ctx,work){
 const {esc:e,db,show:s}=ctx;
 if(!s){work.textContent='Choose a booking first.';return}
 const p=s.strike||reverse(s),fleet=root.TSAVFleet.analyze(s);
 let result=[],warnings=[];
 try{({result,warnings}=schedule(db,s,p,fleet))}catch(err){warnings=[err.message]}
 const action=(id,label)=>'<button data-strike="'+id+'">'+label+'</button>';
 work.innerHTML='<div class="st-plan"><div class="row"><h2>Strike &amp; reload</h2>'+action('settings','Crew & timing')+action('sync','Reverse load-in')+action('new','Add task')+action('csv','Sequence CSV')+'</div>'+
 '<p>Warehouse time · '+e(p.start?.replace('T',' ')||'Set a start')+' · '+p.crew+' crew · '+p.load+' min per case · '+e(p.home)+' · '+p.travel+' min transfer</p>'+
 '<p>'+(s.strike?'Saved plan. Review task dependencies after changing load-in.':'Preview from load-in. Check the reversed dependencies with the department leads before saving.')+'</p>'+
 warnings.map(x=>'<p class="st-warn">'+e(x)+'</p>').join('')+
 '<table><thead><tr><th>Start → end</th><th>Task</th><th>People / lead</th><th>Work area</th><th>Truck / stop</th><th>Available / next booking</th></tr></thead><tbody>'+
 result.map(t=>'<tr><td>'+e(t.start.replace('T',' '))+' → '+e(t.end.slice(0,10)===t.start.slice(0,10)?t.end.slice(11):t.end)+'</td><td>'+e(t.label)+'</td><td>'+t.people+' '+e(t.who)+'</td><td>'+e(t.area)+'</td><td>'+e(t.truck)+' '+e(t.order)+' '+e(t.destination)+'</td><td>'+e(t.available)+' '+e(t.next)+'</td></tr>').join('')+'</tbody></table>'+
 '<h3>Teardown tasks</h3><p>Match tasks to the same case when equipment is shared. Loading waits for every linked task. Check the return manifest and actual crew availability before dispatch.</p>'+
 p.steps.map((t,i)=>'<div class="row"><strong>'+e(t.label)+'</strong><span>'+t.minutes+' min · '+t.people+' crew · '+e(t.caseId||'No case')+'</span>'+action('edit-'+i,'Edit')+action('drop-'+i,'Remove')+'</div>').join('')+'</div>';
 const save=next=>{validate({shows:[{strike:next}]});s.strike=next;document.getElementById('modal').close();ctx.save('Strike plan updated.')};
 const input=(key,label,val,type='text',more='')=>'<label>'+label+'<input name="'+key+'" type="'+type+'" value="'+e(val)+'" '+more+'></label>';
 work.onclick=event=>{
  const mode=event.target.closest('[data-strike]')?.dataset.strike;if(!mode)return;
  const index=Number(mode.split('-')[1]),next=JSON.parse(JSON.stringify(p));
  if(mode==='csv')return ctx.csv('Strike-reload.csv',[['Start','End','Task','Crew','Lead','Area','Truck','Load order','Case','Return','Available','Next'],...result.map(x=>[x.start,x.end,x.label,x.people,x.who,x.area,x.truck,x.order,x.caseId,x.destination,x.available,x.next]),...warnings.map(x=>['Review',x])]);
  if(mode==='sync')return ctx.confirmAction('Reverse installation sequence','Replace the strike tasks with the reverse of the current installation dependencies? Check the times and staffing before use.',()=>save({...p,steps:reverse(s).steps}),'Rebuild');
  if(mode==='settings')return ctx.openDialog('Strike constraints',input('start','Strike begins',p.start,'datetime-local','required')+input('crew','Available crew',p.crew,'number','required min=1 max=500')+input('load','Loading minutes per case',p.load,'number','required min=1')+input('home','Default return location',p.home,'text','required maxlength=120')+input('travel','Transfer time (min)',p.travel,'number','required min=0'),'Save',v=>save({...next,...v,crew:+v.crew,load:+v.load,travel:+v.travel}));
  if(mode.startsWith('drop-'))return ctx.confirmAction('Remove task','Also remove dependencies on this task?',()=>{
   const [t]=next.steps.splice(index,1);for(const x of next.steps)x.after=x.after.filter(id=>id!==t.id);save(next);
  },'Remove');
  const t=next.steps[index]||{id:ctx.uid(),label:'',who:'',area:'',dept:'',caseId:'',minutes:15,people:1,after:[],ready:''};
  ctx.openDialog('Strike task',input('label','Task',t.label,'text','required maxlength=240')+input('minutes','Minutes',t.minutes,'number','required min=1')+input('people','Crew',t.people,'number','required min=1')+input('who','Lead',t.who)+input('area','Exclusive work area',t.area)+input('ready','Crew available after',t.ready,'datetime-local')+
   '<label>Case<select name="caseId"><option value="">None</option>'+fleet.legs.back.map(c=>'<option value="'+e(c.id)+'" '+(c.id===t.caseId?'selected':'')+'>'+e(c.id+' · '+c.name)+'</option>').join('')+'</select></label><h4>Wait for</h4>'+
   next.steps.map((x,j)=>x===t?'':'<label><input type="checkbox" name="after'+j+'" '+(t.after.includes(x.id)?'checked':'')+'> '+e(x.label)+'</label>').join(''),'Save',v=>{
    Object.assign(t,{label:v.label,minutes:+v.minutes,people:+v.people,who:v.who,area:v.area,ready:v.ready,caseId:v.caseId,after:next.steps.filter((x,j)=>v['after'+j]).map(x=>x.id)});
    if(!next.steps.includes(t))next.steps.push(t);save(next);
   });
 };
}
root.TSAVDelivery={render,validate,reverse,schedule};
if(typeof module!=='undefined')module.exports=root.TSAVDelivery;
})(globalThis);
