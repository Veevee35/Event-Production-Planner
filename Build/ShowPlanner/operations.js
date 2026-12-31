// Operations project shared by the scheduling desk. Quantities come from
// inventory and the real planner, never from a second equipment catalog.
(function(root){
'use strict';
const esc=value=>String(value??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const rows=a=>Array.isArray(a)?a:[];
const same=(a,b)=>JSON.stringify(a)===JSON.stringify(b);
const str=x=>typeof x==='string';
const amount=x=>Number.isFinite(x)&&x>=0&&x<=100000000;
const money=n=>n.toLocaleString('en-US',{style:'currency',currency:'USD'});
const round=n=>Math.round((n+Number.EPSILON)*100)/100;
const categories=['Equipment','Labor','Transportation','Hotel','Per diem','Other'];
const tasksOf=s=>s.production?.tasks||[];
const banner=(name,copy,buttons='')=>'<div class="op-title"><div><h2>'+esc(name)+'</h2><p>'+esc(copy)+'</p></div><div class="row">'+buttons+'</div></div>';
const btn=(action,title,css='',disabled=false)=>'<button type="button" data-op="'+esc(action)+'" class="'+css+'" '+(disabled?'disabled':'')+'>'+esc(title)+'</button>';
const card=(key,value,text='',tone='')=>'<article class="op-tile '+tone+'"><span>'+esc(key)+'</span><strong>'+esc(value)+'</strong><small>'+esc(text)+'</small></article>';
const times=v=>String(v||'').replace('T',' ');
const empty='<p class="op-empty">Create a booking with <b>New show</b> or choose <b>Link saved show</b> to bring in a design.</p>';
const table=(headers,body)=>'<div class="op-table"><table><thead><tr>'+headers.map(h=>'<th>'+esc(h)+'</th>').join('')+'</tr></thead><tbody>'+body+'</tbody></table></div>';
function field(key,title,value='',attrs=''){
  return '<label>'+esc(title)+'<input name="'+key+'" value="'+esc(value)+'" '+attrs+'></label>';
}
const number=(key,title,value,attrs='')=>field(key,title,value,'type="number" step="0.01" min="0" max="100000000" required '+attrs);
const options=(options,value)=>options.map(([k,t])=>'<option value="'+esc(k)+'" '+(k===value?'selected':'')+'>'+esc(t)+'</option>').join('');
function assert(ok,msg='Invalid show operations data.'){if(!ok)throw Error(msg)}
function distinct(values,key){
  const known=new Set();
  assert(Array.isArray(values));
  for(const r of values){
    assert(r&&str(r[key])&&r[key]&&!known.has(r[key]));
    known.add(r[key]);
  }
}
function validate(db){
  for(const s of db.shows){
    const p=s.production;
    if(p){
      for(const key of ['tasks','cables','cases'])distinct(p[key], 'id');
      for(const t of p.tasks)assert(str(t.name)&&(t.requires==null||Array.isArray(t.requires)));
      root.TSAVCrew.taskPlan(p.tasks);
      for(const key of ['patch','media','verify'])assert(p.checks?.[key]==null||Array.isArray(p.checks[key])&&p.checks[key].every(str));
      assert(Array.isArray(p.routes)&&p.routes.every(str)&&Array.isArray(p.power)&&p.power.every(str));
    }
    if(s.production?.audit)for(const a of Object.values(s.production.audit))assert(Array.isArray(a)&&a.every(str),'Invalid design checks.');
    if(s.budget){
      const {revenue,lines}=s.budget;
      assert(amount(revenue));distinct(lines,'id');
      for(const line of lines)cost(line);
    }
  }
}
// Preserve event-specific progress across a gear refresh when the underlying
// task is unchanged. A revised assignment or dependency needs a fresh check.
function mergeSnapshot(before,after){
  const old=new Map(rows(before?.tasks).map(t=>[t.id,t]));
  const identity=t=>[t.name,t.department,t.who,t.due,t.requires];
  const tasks=after.tasks.map(t=>{
    const prev=old.get(t.id);
    if(prev?.handoffFrom!==undefined&&prev.handoffFrom===t.who&&prev.name===t.name&&prev.department===t.department)
      t={...t,who:prev.who,handoffFrom:prev.handoffFrom};
    return prev?.localDone!==undefined&&prev.sourceDone===!!t.done&&same(identity(t),identity(prev))?
      {...t,done:prev.localDone,localDone:prev.localDone,sourceDone:prev.sourceDone}:{...t,sourceDone:!!t.done};
  });
  tasks.push(...rows(before?.tasks).filter(t=>t.local&&!tasks.some(k=>k.id===t.id)));
  const plan=root.TSAVCrew.taskPlan(tasks);
  for(const t of tasks)if(t.done&&!plan.get(t.id).complete)t.done=t.localDone=false;
  const leads={...after.leads};
  for(const [role,l] of Object.entries(leads)){
    const prev=before?.leads?.[role];
    if(prev?.handoffFrom!==undefined&&prev.handoffFrom===l.lead)leads[role]={...l,lead:prev.lead,handoffFrom:prev.handoffFrom};
  }
  return {...after,tasks,...(after.leads?{leads}:{})};
}
function localProduction(){return {tasks:[],cases:[],cables:[],routes:[],power:[],checks:{},leads:{}}}
function snapshot(ctx,payload){
  if(!payload.scene)return localProduction();
  const {sheet}=root.TSAVCrew.draft(ctx);
  const {vehicle,custom,cases=[]}=ctx.state.truck||{};
  const truck={vehicle,custom,cases:cases.map(({id,tag,length,width,rotate,allow,accepts,floor,top,group})=>({id,tag,length,width,rotate,allow,accepts,floor,top,group}))};
  const warnings=mod=>{
    if(!mod?.issues)return ['Unavailable. Refresh with current Planner.'];
    try{
      const items=mod.issues(ctx).map(i=>i.message).filter(Boolean);
      return items.length>250?[...items.slice(0,250),(items.length-250)+' more issues in the room.']:items;
    }catch(e){return ['Could not verify. Open the saved plan. '+e.message]}
  };
  const audit={
    'Rigging':warnings(root.TSAVRigging),'PA loads':warnings(root.TSAVPA),'Room truck pack':warnings(root.TSAVTruck),
    'Engineering':warnings(root.TSAVEngineering),'Model data':ctx.scene.devices.filter(d=>d.review).map(d=>d.name+' / '+d.review)
  };
  if(payload.scene.planningVersion!==2)audit.Geometry=['This room uses an earlier snapshot. Save the room again and refresh gear before relying on the design checks.'];
  const floor=ctx.state.floor;
  if(floor&&root.TSAVFloor){
    try{const n=root.TSAVFloor.reconcile(ctx.scene,floor).exceptions.length;
      if(n)audit.Seating=[n+' guest assignments to review.'];
    }catch(e){audit.Seating=['Review the seating register. '+e.message]}
  }
  const walls=ctx.scene.devices.filter(d=>d.key?.startsWith('panel:')&&d.columns&&d.rows)
    .map(d=>({id:d.id,key:d.key,name:d.name||d.model,columns:d.columns,rows:d.rows,
      ...(d.panelGrid===undefined?{}:{panelGrid:d.panelGrid.map(cell=>cell.slice())})}));
  const placement=ctx.scene.devices.filter(d=>!d.part&&d.id&&d.key&&d.category!=='Venue'&&
    [d.x,d.y,d.z].every(Number.isFinite)).map(({id,key,name,model,x,y,z,yaw,qty})=>
    ({id,key,name:name||model||key,x,y,z,yaw:yaw||0,qty:qty??1}));
  return {walls,audit,placement,model:root.TSAVImpact?.room(ctx,payload),field:root.TSAVFieldTools?.snapshot(ctx),cases:sheet.cases,cables:sheet.runs,tasks:sheet.tasks,leads:sheet.leads,imperial:sheet.imperial,
    truck,checks:payload.checks||{},routes:warnings(root.TSAVCable),power:warnings(root.TSAVPower)};
}
function setDone(show,id,value){
  const t=tasksOf(show).find(x=>x.id===id);
  assert(t,'This task no longer exists.');
  if(value)assert(!root.TSAVCrew.taskPlan(tasksOf(show)).get(id).blocked.length,'Finish prerequisites first.');
  t.done=t.localDone=value;
  const plan=root.TSAVCrew.taskPlan(tasksOf(show));
  for(const x of tasksOf(show))if(x.done&&!plan.get(x.id).complete)x.done=x.localDone=false;
}
function readiness(db,s,projects,checks){
  const groups=[];
  const group=(title,page,items,detail)=>groups.push({title,page,items:items.filter(Boolean),detail});
  const design=projects?.find(f=>f.name===s.project),p=s.production||localProduction();
  const source=!s.project?'Link the saved design to verify patch and media.':!design?'Linked design is missing.':
    s.stamp!==design.stamp?'The design has changed. Refresh gear.':s.legacy?'Save this older room again, then refresh gear.':
    !p.checks?.patch?'Refresh gear to import patch, media and crew data.':'';
  const gear=root.TSAVBooking.conflicts(db).filter(c=>c.ids.includes(s.id));
  const stock=new Map(db.stock.map(i=>[i.key,i.name]));
  group('Equipment','inventory',[!s.start&&'Set checkout and warehouse return times.',!s.items.some(i=>i.qty)&&'No gear is reserved.',
    ...gear.map(c=>c.name+' · '+(c.shortage==null?'count unverified':'short '+c.shortage)+' · '+times(c.start)+' to '+times(c.end)),
    ...s.items.filter(i=>i.manual&&i.qty<i.sourceQty).map(i=>(stock.get(i.key)||i.key)+' · pull is below the design')],s.items.length+' line items');
  group('Returns & rentals','assets',root.TSAVAssets.issues(db,s),'Serialized equipment and booked rentals');
  if(root.TSAVWarehouse)group('Warehouse','maintenance',root.TSAVWarehouse.issues(db,s),'Service tickets and receiving');
  const calendar=root.TSAVCalendar.conflicts(db).filter(c=>c.ids.includes(s.id));
  group('Schedule','calendar',[!s.events.length&&'No schedule entries.',root.TSAVCalendar.gearSpan(s)&&'The work extends outside the gear hold.',
    ...calendar.map(c=>c.name+(c.outsideRental?' outside rental':' overlaps')+' · '+times(c.start)+' to '+times(c.end))],s.events.length+' entries');
  group('Crew','roster',root.TSAVRoster.issues(db,s),rows(s.roster).length+' crew members');
  const findings=Object.entries(p.audit||{}).flatMap(([k,v])=>rows(v).map(m=>k+' / '+m));
  if(!source&&!p.audit&&root.TSAVImpact)findings.push('Refresh gear for the complete engineering review.');
  group('Design','history',[source,...findings],s.project||'No room linked');
  if(root.TSAVImpact)group('Change impact','impact',root.TSAVImpact.issues(db,s),'Cross-department review');
  if(root.TSAVOffice)group('Accounts','invoices',root.TSAVOffice.issues(db,s),'Invoices and cost reconciliation');
  const c=checks||p.checks||{};
  const unverified=source?['Design check pending. '+source]:[];
  group('Patch & power','labels',[...unverified,...rows(c.patch),...p.routes,...p.power,
    ...p.cables.filter(r=>r.flag).map(r=>r.id+' · '+r.flag)],(c.lights||0)+' fixtures · '+p.cables.length+' cable ends paired');
  group('Media & inputs','history',[...unverified,...rows(c.media),...rows(c.verify)],(c.inputs||0)+' saved switcher inputs');
  group('Loads & line checks','fleet',root.TSAVFleet.issues(db,s),'Scheduled vehicles and cables');
  const plan=root.TSAVCrew.taskPlan(p.tasks);
  group('Outstanding work','ready',p.tasks.filter(t=>!plan.get(t.id).complete).map(t=>[t.name,t.who,t.due].filter(Boolean).join(' · ')),p.tasks.length+' tasks');
  for(const [title,page,mod,detail] of [
    ['Revision packets','sheets',root.TSAVSheets,'Changes since issue'],
    ['Sealed cases','seals',root.TSAVSeals,'Case contents and custody'],
    ['Network','network',root.TSAVNetwork,'Port links and traffic'],
    ['Cable trace','trace',root.TSAVTrace,'Patch continuity and fault checks']
  ])if(mod)group(title,page,mod.issues(db,s),detail);
  // Only show additional workflow cards when there is something to resolve.
  const checksByTool={'transfers': 'Room transfers', 'docks': 'Dock bookings', 'handoff': 'Crew handoff', 'holds': 'Holds', 'counts': 'Cycle counts', 'supplies': 'Consumables', 'rates': 'Day rates', 'claims': 'Claims', 'looms': 'Cable looms', 'printers': 'Printers', 'access': 'Venue access', 'racks': 'Racks', 'outage': 'Power loss', 'returns': 'Mix-minus', 'comms': 'Intercom', 'lipsync': 'Lip-sync'};
  for(const [key,title] of Object.entries(checksByTool)){
    const mod=['transfers', 'docks', 'handoff', 'holds', 'counts', 'supplies', 'rates', 'claims'].includes(key)?root.TSAVLogistics:root.TSAVFieldTools;
    const items=mod?.issues(db,s,key);
    if(items?.length)group(title,key,items,'Follow up before departure');
  }
  return groups;
}
function ready(ctx,work){
  const {db,show:s}=ctx;
  if(!s){work.innerHTML=banner('Departure readiness','Review equipment, schedule and systems before loading.')+empty;return}
  let checks,notice='';
  function draw(){
    const groups=readiness(db,s,ctx.projects,checks);
    const total=groups.reduce((n,g)=>n+g.items.length,0),tasks=tasksOf(s),plan=root.TSAVCrew.taskPlan(tasks);
    work.innerHTML=banner('Departure readiness','Checks use the latest linked design. Live video, network and hardware still require a signal test.',
      btn('check','Check files again','',!s.project)+btn('csv','Export checks')+btn('add','+ Task','primary'))+
      '<div class="op-tiles">'+card('Review items',total,groups.filter(g=>g.items.length).length+' areas to review',total?'amber':'green')+
      card('Completed work',tasks.filter(t=>plan.get(t.id).complete).length+' / '+tasks.length,'Includes crew packet tasks')+
      card('Warehouse checkout',times(s.start)||'No hold',s.venue||'Venue pending')+'</div>'+
      '<p class="op-message" role="status">'+esc(notice)+'</p><div class="op-groups">'+
      groups.map((g,i)=>'<div class="op-card"><div class="op-line"><b>'+esc(g.title)+'</b><span class="op-badge '+(g.items.length?'amber':'green')+'">'+(g.items.length||'Clear')+'</span></div><small>'+esc(g.detail)+'</small>'+
        (g.items.length?'<details '+(g.items.length<=2?'open':'')+'><summary>Review findings</summary><ul>'+g.items.map(x=>'<li>'+esc(x)+'</li>').join('')+'</ul></details>':'')+
        '<div class="row">'+btn('go'+i,g.page==='ready'?'View tasks':'Open '+g.title.toLowerCase(),'small')+(i===1?btn('rent','Rentals','small'):'')+(g.title==='Design'?btn(s.project?'refresh':'link',s.project?'Refresh gear':'Link saved show','small'):'')+'</div></div>').join('')+
      '</div><div id="op-tasks" class="op-card"><div class="op-line"><h3>Departure checklist</h3>'+btn('add','+ Task')+'</div>'+
      (tasks.length?tasks.map((t,i)=>'<div class="op-line"><label><input type="checkbox" data-task="'+i+'" '+(t.done?'checked ':'')+(plan.get(t.id).blocked.length?'disabled':'')+'> '+esc(t.name)+'</label><small>'+esc([...plan.get(t.id).blocked.map(x=>'Waiting on '+x),t.who,t.due,t.department].filter(Boolean).join(' · '))+'</small>'+(t.local?btn('remove'+i,'Remove','small'):'')+'</div>').join(''):'<p>Add checks here or link a design with crew packet tasks.</p>')+'</div>';
    work.onchange=e=>{if(e.target.dataset.task!=null){setDone(s,tasks[+e.target.dataset.task].id,e.target.checked);ctx.save('Checklist updated.')}};
    work.onclick=e=>{
      const a=e.target.closest('[data-op]')?.dataset.op;if(!a)return;
      if(a==='add')ctx.openDialog('Add departure check',field('name','Task','','required maxlength="150"')+field('who','Assigned to','','maxlength="100"')+field('due','Due','','type="datetime-local"'),'Add task',v=>{
        assert(v.name.trim(),'Enter a task.');
        (s.production??=localProduction()).tasks.push({id:ctx.uid(),name:v.name.trim(),who:v.who.trim(),due:v.due,department:'General',done:false,requires:[],local:true});
        document.getElementById('modal').close();ctx.save('Task added.');
      });
      if(a==='link')document.getElementById('link').click();
      if(a==='refresh')ctx.refresh();
      if(a==='rent')ctx.go('rentals');
      if(a==='check')recheck();
      if(a.startsWith('remove'))ctx.confirmAction('Remove check?',tasks[+a.slice(6)].name,()=>{tasks.splice(+a.slice(6),1);ctx.save()},'Remove');
      if(a.startsWith('go')){
        const g=groups[+a.slice(2)];
        if(g.page==='ready')work.querySelector('#op-tasks').scrollIntoView();
        else ctx.go(g.page);
      }
      if(a==='csv')ctx.csv('Departure-checks.csv',[['Show','Section','Finding'],...groups.flatMap(g=>(g.items.length?g.items:['Clear']).map(m=>[s.name,g.title,m]))]);
    };
  }
  async function recheck(){
    const marker=work.firstElementChild;
    try{
      await ctx.list();
      const result=await ctx.call('desk/gear',{name:s.project,checkOnly:true});
      if(result.stamp!==s.stamp)notice='The linked file changed. Refresh gear before relying on these checks.';
      else{checks=result.checks;notice='Rechecked saved patch and media files at '+new Date().toLocaleTimeString()+'.'}
    }catch(e){notice='Unable to recheck the saved design. '+e.message}
    if(work.firstElementChild===marker&&ctx.show===s)draw();
  }
  draw();if(s.project)recheck();
}

// Money stays at line-item precision. Crew hours and overtime are explicit
// per person, independent of local payroll rules or flight time.
function cost(line){
  const {category,qty,rate,hours,ot,factor}=line;
  assert(categories.includes(category)&&str(line.name)&&line.name.trim()&&amount(rate)&&amount(qty)&&qty>0,'Check the line name, quantity and rate.');
  if(category==='Labor')assert(amount(hours)&&amount(ot)&&amount(factor)&&hours+ot>0&&factor>=1,'Enter regular or overtime hours and a multiplier of at least one.');
  const total=round(qty*rate*(category==='Labor'?hours+ot*factor:1));
  assert(Number.isSafeInteger(Math.round(total*100)),'Reduce the line total.');
  return total;
}
function summary(db,s){
  const {lines=[],revenue=0}=s.budget||{};
  const all=lines.map(line=>({...line,amount:cost(line)}));
  if(s.logistics?.rates?.length)(root.TSAVLogistics||require('./logistics.js')).applyRates(db,s,all);
  for(const r of root.TSAVAssets.costs(db,s))all.push({category:'Cross-rental',name:r.name,amount:round(r.amount),linked:true});
  const totals=new Map();
  for(const line of all)totals.set(line.category,round((totals.get(line.category)||0)+line.amount));
  const total=round([...totals.values()].reduce((sum,n)=>sum+n,0));
  const profit=round(revenue-total);
  return {revenue,cost:total,profit,margin:revenue?profit/revenue*100:null,all,totals};
}
function budget(ctx,work){
  const {db,show:s}=ctx;
  if(!s){work.innerHTML=banner('Production budget','Estimate show costs and margin in USD.')+empty;return}
  const v=summary(db,s);
  const manual=s.budget?.lines||[];
  const stock=new Map(db.stock.map(p=>[p.key,p]));
  const candidates=[...root.TSAVBooking.linesFor(s).values()].filter(i=>i.qty>i.ordered&&stock.has(i.key));
  const showCrew=s.roster||[];
  const units={Equipment:'Units',Labor:'People',Hotel:'Room nights','Per diem':'Person days',Transportation:'Trips or miles',Other:'Units'};
  const spec=l=>l.schedule|| (l.linked?'Confirmed order':l.category==='Labor'?l.qty+' × ('+l.hours+' h + '+l.ot+' OT × '+l.factor+') × '+money(l.rate):l.qty+' × '+money(l.rate));
  const missing=v.all.filter(l=>!l.linked&&!l.schedule&&!l.rate).length;
  work.innerHTML=banner('Production budget','USD estimates. Confirmed cross-rental quotes flow in automatically. Use internal cost for owned gear.',
    btn('csv','Budget CSV')+btn('price','Set revenue')+btn('new','+ Cost','primary'))+
    '<div class="op-tiles">'+card('Client revenue',money(v.revenue),'Before tax')+card('Production cost',money(v.cost),v.all.length+' line items')+
    card('Gross profit',money(v.profit),v.margin===null?'Set a selling price':v.margin.toFixed(1)+'% margin',v.profit<0?'amber':'green')+'</div>'+
    '<div class="op-card"><div class="op-line"><div><h3>Build from this booking</h3><small>Import quantities at zero cost, set rates below and refresh after changes. Only imported lines are replaced.</small></div><div class="row">'+
      btn('gear','Sync equipment','',!candidates.length&&!manual.some(l=>l.origin==='gear'))+btn('people','Sync crew','',!showCrew.length&&!manual.some(l=>l.origin==='people'))+'</div></div>'+
    (missing?'<div class="ops-note">'+missing+' lines have zero rates. Check them before quoting.</div>':'')+
    '<div class="op-bars">'+[...v.totals.entries()].map(([k,n])=>'<div><span>'+esc(k)+'</span><strong>'+money(n)+'</strong><i style="width:'+(100*n/(v.cost||1))+'%"></i></div>').join('')+'</div></div>'+
    (v.all.length?table(['Category','Description','Calculation','Cost',''],v.all.map((l,i)=>'<tr><td>'+esc(l.category)+'</td><td>'+esc(l.name)+'</td><td>'+esc(spec(l))+'</td><td>'+money(l.amount)+'</td><td>'+btn(l.schedule?'rates':l.linked?'rental':'edit'+i,l.schedule?'Rate calendar':l.linked?'View rental':'Edit','small')+'</td></tr>').join('')):'<div class="op-empty">Add costs or import the booking’s crew and gear. For two hotel rooms over three nights enter 6 room nights.</div>');
  function persist(lines=manual,revenue=v.revenue){
    s.budget={revenue,lines};document.getElementById('modal').close();ctx.save('Budget updated.');
  }
  function sync(origin){
    const prior=manual.filter(l=>l.origin===origin);
    const items=origin==='gear'?candidates.map(i=>({ref:i.key,name:stock.get(i.key).name,category:'Equipment',qty:i.qty-i.ordered})):
      showCrew.map(m=>({ref:m.id,name:m.name,category:'Labor',qty:1}));
    const by=new Map(prior.map(x=>[x.ref,x]));
    const removed=prior.filter(p=>!items.some(x=>x.ref===p.ref));
    ctx.confirmAction('Update '+(origin==='gear'?'equipment':'crew')+' costs?',items.length+' imported lines. Existing rates and hours are kept. '+removed.length+' previously imported lines no longer on this list will be removed. New rates start at zero.',()=>{
      persist([...manual.filter(l=>l.origin!==origin),...items.map(x=>({id:ctx.uid(),rate:0,hours:8,ot:0,factor:1.5,...by.get(x.ref),...x,origin}))]);
    },'Update rates list');
  }
  function edit(i){
    const line=manual[i]||{category:'Equipment',name:'',qty:1,rate:0,hours:8,ot:0,factor:1.5};
    const form=ctx.openDialog(i<0?'Add cost':'Edit cost','<label>Category<select name="category">'+options(categories.map(x=>[x,x]),line.category)+'</select></label>'+
      field('name','Description',line.name,'required maxlength="160"')+
      '<div class="ops-two">'+number('qty','Quantity',line.qty)+number('rate','Unit cost ($)',line.rate)+'</div>'+
      '<div data-labor><div class="ops-two">'+number('hours','Regular hours per person',line.hours)+number('ot','Overtime hours',line.ot)+'</div>'+number('factor','Overtime multiplier',line.factor)+'</div><p data-total></p>',
      'Save cost',data=>{
        const next=read();cost(next);
        const lines=manual.slice();if(i<0)lines.push(next);else lines[i]=next;persist(lines);
      },i<0?'':'<button type="button" id="op-remove" class="ops-left danger">Remove</button>');
    const f=form.elements;
    if(line.origin)f.category.disabled=true;
    if(line.origin==='gear')f.qty.readOnly=true;
    const read=()=>({...line,id:line.id||ctx.uid(),name:f.namedItem('name').value.trim(),category:f.category.value,
      qty:+f.qty.value,rate:+f.rate.value,hours:+f.hours.value,ot:+f.ot.value,factor:+f.factor.value});
    const update=()=>{
      const labor=f.category.value==='Labor';
      form.querySelector('[data-labor]').hidden=!labor;
      for(const k of ['hours','ot','factor'])f[k].disabled=!labor;
      f.qty.parentElement.firstChild.textContent=units[f.category.value];f.rate.parentElement.firstChild.textContent=labor?'Hourly cost ($)':'Unit cost ($)';
      let value='Check quantity and rates';
      try{value='Line cost '+money(cost({...read(),name:'preview'}))}catch{}
      form.querySelector('[data-total]').textContent=value;
    };
    form.oninput=update;update();
    if(i>=0)form.querySelector('#op-remove').onclick=()=>ctx.confirmAction('Remove this cost?',line.name,()=>persist(manual.filter((_,j)=>j!==i)),'Remove');
  }
  work.onclick=e=>{
    const a=e.target.closest('[data-op]')?.dataset.op;if(!a)return;
    if(a==='price')ctx.openDialog('Set client revenue',number('amount','Total selling price ($)',v.revenue),'Save price',r=>persist(manual,+r.amount));
    if(a==='gear'||a==='people')sync(a);
    if(a==='new'||a.startsWith('edit'))edit(a==='new'?-1:+a.slice(4));
    if(a==='rental')ctx.go('rentals');
    if(a==='rates')ctx.go('rates');
    if(a==='csv')ctx.csv('Production-budget.csv',[['Show',s.name],['Category','Line','Units','Rate USD','Regular hours','Overtime hours','Multiplier','Cost USD'],
      ...v.all.map(r=>[r.category,r.name,r.qty,r.rate,...(r.category==='Labor'?[r.hours,r.ot,r.factor]:['','','']),r.amount]),
      ['Revenue USD',v.revenue],['Total cost USD',v.cost],['Gross profit USD',v.profit],['Margin %',v.margin?.toFixed(2)??'']]);
  };
}

function differences(before,after){
  const old=new Map(before.objects.map(o=>[o.id,o]));
  const changes=[];
  for(const o of after.objects){
    const prev=old.get(o.id);
    const why=!prev?'Added':[prev.move!==o.move&&'Moved or resized',(prev.settings!==o.settings||prev.kind!==o.kind||prev.name!==o.name)&&'Properties'].filter(Boolean).join(' + ');
    if(why)changes.push([why,o.name||o.id,o.kind]);
    old.delete(o.id);
  }
  for(const o of old.values())changes.push(['Removed',o.name||o.id,o.kind]);
  if(before.title!==after.title)changes.push(['Renamed',after.title,before.title]);
  for(const key of new Set([...Object.keys(before.sections),...Object.keys(after.sections)])){
    if(before.sections[key]!==after.sections[key])changes.push(['Section changed',key,key==='timeline'?before.cues+' → '+after.cues+' cues':'']);
  }
  return changes;
}
async function history(ctx,work){
  const session={};
  ctx.ui.history=session;
  const current=()=>ctx.ui.history===session&&ctx.page==='history';
  const request=(action,name,id)=>ctx.call('desk/history',{action,name,id});
  work.innerHTML=banner('Project revisions','Planner keeps the last 20 previous saves per room in Revisions. Restore creates a separate .tsav file.')+
    '<div class="op-card" data-revision>Reading projects…</div>';
  const panel=work.querySelector('[data-revision]');
  try{
    const {names}=await request('projects');
    if(!current())return;
    if(!names.length){panel.textContent='Save a room in TSAV Projects to start its revision history.';return}
    const selected=names.includes(ctx.show?.project)?ctx.show.project:names[0];
    panel.innerHTML='<label>Saved room<select data-project>'+options(names.map(n=>[n,n]),selected)+'</select></label><div data-versions></div>';
    const select=panel.querySelector('[data-project]'),versions=panel.querySelector('[data-versions]');
    async function load(){
      const name=select.value;
      versions.textContent='Loading saves…';
      try{
        const data=await request('list',name);
        if(!current()||select.value!==name)return;
        const opts=data.versions.map((v,i)=>[v.id,(v.id==='current'?'Current':v.id==='backup'?'Backup':'Previous '+(data.versions[0].id==='current'?i:i+1))+' · '+new Date(v.saved).toLocaleString()+' · '+(v.bytes/1048576).toFixed(2)+' MB']);
        if(!opts.length){versions.textContent='No recoverable saves found.';return}
        versions.innerHTML='<div class="op-split"><label>Earlier save<select data-before>'+options(opts,opts[1]?.[0]||opts[0][0])+'</select></label><label>Compare with<select data-after>'+options(opts,opts[0][0])+'</select></label></div>'+
          '<div class="row">'+btn('compare','Compare saves','primary')+btn('restore','Restore earlier as a copy')+'</div><div data-results aria-live="polite"></div>';
        const from=versions.querySelector('[data-before]'),to=versions.querySelector('[data-after]'),results=versions.querySelector('[data-results]');
        let serial=0;
        async function compare(){
          const n=++serial;
          if(to.value===from.value){results.textContent=opts.length===1?'Save this room again to create a comparison point.':'Choose two different saves.';return}
          results.textContent='Comparing room objects and plans…';
          try{
            const a=await request('read',name,from.value),b=await request('read',name,to.value);
            if(serial!==n||!current())return;
            const changes=differences(a,b);
            results.innerHTML='<p>'+a.objects.length+' → '+b.objects.length+' scene objects · '+changes.length+' changes</p>'+
              (changes.length?table(['Change','Object or section','Details'],changes.map(r=>'<tr>'+r.map(c=>'<td>'+esc(c)+'</td>').join('')+'</tr>').join(''))+btn('diff','Export differences','small'):'<small>No differences detected in the compared sections.</small>');
            const button=results.querySelector('button');
            if(button)button.onclick=()=>ctx.csv('Revision-changes.csv',[['Change','Item','Details'],...changes]);
          }catch(e){if(n===serial)results.textContent='Cannot compare this save. '+e.message}
        }
        from.onchange=to.onchange=compare;
        versions.querySelector('[data-op=compare]').onclick=compare;
        versions.querySelector('[data-op=restore]').onclick=()=>{
          const id=from.value;
          ctx.openDialog('Restore a copy?','<p>Copy '+esc(name)+' from '+esc(from.selectedOptions[0].textContent)+' into TSAV Projects? This leaves the current project and its booking untouched.</p>','Restore copy',async()=>{
            const result=await request('restore',name,id);
            document.getElementById('modal').close();ctx.toast('Saved '+result.file);await ctx.list();
            if(current()){select.append(new Option(result.file,result.file));results.textContent='Open '+result.file+' from Open a saved project. It has no new reservations.'}
          });
        };
        await compare();
      }catch(e){versions.textContent=e.message}
    }
    select.onchange=load;await load();
  }catch(e){panel.textContent=e.message}
}

// A field guide contains the selected booking only. No stock prices,
// address book, room model, file paths or active Planner credentials.
function taskKey(t){return JSON.stringify([t.name,t.department,t.who,t.due,t.requires||[],!!t.done])}
// Compact, stable equipment IDs for the same printer as case labels.
function equipmentCode(id){
  let a=0x811c9dc5,b=5381;
  for(const c of id){a=Math.imul(a^c.codePointAt(0),16777619);b=Math.imul(b,33)^c.codePointAt(0)}
  return 'EQ-'+[a,b].map(n=>(n>>>0).toString(36).toUpperCase().padStart(7,'0')).join('');
}
function equipment(db,s){
  const names=new Map(db.stock.map(p=>[p.key,p.name])),pull=new Set(s.items.filter(i=>i.qty).map(i=>i.key));
  const individual=(db.assets||[]).filter(a=>!a.sealId&&(a.showId===s.id||(!a.showId&&a.condition==='ready'&&pull.has(a.key)))).map(a=>({
    id:a.id,code:equipmentCode(a.id),name:names.get(a.key),barcode:a.barcode,serial:a.serial,location:a.location,out:a.showId===s.id,
    before:JSON.stringify([a.key,a.barcode,a.serial,a.showId,a.condition,a.location,a.history.length,a.history.at(-1)?.when])
  }));
  return [...(root.TSAVSeals?.mobile(s)||[]),...individual];
}
function tags(units){
  const qr=root.TSAVCrewQR;
  return '<style>@page{size:76mm 25mm;margin:0}body{margin:0;font:10pt system-ui}article{display:flex;box-sizing:border-box;width:76mm;height:25mm;align-items:center;gap:2mm;padding:1mm;overflow:hidden}article+article{break-before:page}svg{flex:none;width:22mm;height:22mm}div{overflow-wrap:anywhere}</style>'+
    units.map(u=>'<article>'+qr.svg(u.code)+'<div><b>'+esc(u.barcode)+'</b><br>'+esc(u.name)+'<br><small>'+esc(u.serial)+'</small></div></article>').join('');
}
function mobileData(db,s,issued=new Date().toISOString()){
  const {trips,cables}=root.TSAVFleet.mobile(db,s);
  const events=s.events.map(e=>({id:e.id,title:e.title,type:e.type,start:e.start,end:e.end,vehicle:e.vehicle,
    location:e.location,destination:e.destination,people:e.people,clocks:root.TSAVRoster.clocks(db,s,e)})).sort((a,b)=>a.start.localeCompare(b.start));
  const tasks=tasksOf(s).map(t=>({id:t.id,name:t.name,department:t.department,who:t.who,due:t.due,done:!!t.done,requires:t.requires||[],key:taskKey(t)}));
  return {version:1,id:s.id,show:s.name,venue:s.venue,issued,warehouse:root.TSAVRoster.warehouse(db),events,trips,cables,tasks,units:equipment(db,s)};
}
function progress(s,data){
  assert(data?.format==='planner-field-1'&&data.id===s.id,'Choose a progress file for this booking.');
  distinct(data.tasks,'id');distinct(data.lines,'code');
  distinct(data.units??[],'id');
  assert((data.tasks.length||data.lines.length||data.units?.length)&&str(data.initials)&&data.initials.trim()&&data.initials.length<=24,'No signed changes in this file.');
  const next=JSON.parse(JSON.stringify(s)),pending=new Map(data.tasks.map(t=>[t.id,t]));
  const tasks=tasksOf(next);
  for(const item of data.tasks){
    const t=tasks.find(t=>t.id===item.id);
    assert(t&&!t.done&&item.key===taskKey(t),'A task has changed or was already completed. Review the checklist.');
  }
  const ordered=[];
  function order(t){
    if(!pending.delete(t.id))return;
    for(const key of t.requires||[])if(pending.has(key))order(tasks.find(v=>v.id===key));
    ordered.push(t);
  }
  for(const t of tasks)order(t);
  for(const t of ordered)t.done=t.localDone=true;
  const plan=root.TSAVCrew.taskPlan(tasks);
  assert(ordered.every(t=>plan.get(t.id).complete),'Finish prerequisites before importing these tasks.');
  const cables=new Map(root.TSAVThermal.rows(next).map(r=>[r.code,r])),updates=[];
  for(const item of data.lines){
    const r=cables.get(item.code);
    assert(r&&r.at===item.before&&['Pass','Fault'].includes(item.status)&&str(item.notes)&&item.notes.length<=400,'A line has changed or was already tested. Check the latest labels.');
    assert(item.end==null||item.end===''||r.qrA===item.end||r.qrB===item.end,'A scanned end does not match this cable. Check the latest labels.');
    updates.push({input:item.end||r.id,status:item.status,initials:data.initials,notes:item.notes});
  }
  if(updates.length)root.TSAVFleet.recordBatch(next,updates);
  return next;
}
// Replay all scans against a private copy. Recheck checkout limits and serial
// history before applying any task, cable or unit to the live booking.
function reconcile(db,s,file){
  const next=progress(s,file);
  if(!file.units?.length)return {next,assets:db.assets};
  const preview={...db,assets:JSON.parse(JSON.stringify(db.assets||[])),shows:db.shows.map(row=>row.id===s.id?next:row)};
  const byId=new Map(equipment(preview,next).map(u=>[u.id,u]));
  for(const scan of file.units){
    const unit=byId.get(scan.id);
    assert(unit&&unit.before===scan.before&&scan.code===unit.code,'Tagged equipment changed. Export a fresh field guide.');
    if(unit.seal){
      assert(scan.action===(unit.out?'return':'checkout'),'Inspect seal exceptions in Sealed cases.');
      root.TSAVSeals.scan(preview,next,unit.code,scan.action,{note:'Field guide / '+file.initials});
      continue;
    }
    assert(unit.out?['return','damaged'].includes(scan.action):scan.action==='checkout','Invalid equipment movement.');
    const changed=root.TSAVAssets.scan(preview,next,unit.barcode,scan.action,{note:'Field guide / '+file.initials});
    assert(changed.id===unit.id,'Equipment label mismatch.');
  }
  root.TSAVAssets.validate(preview);
  return {next,assets:preview.assets};
}
// Review against a private copy. Keep intact seal scans atomic and let the
// same dependency planner used by the desk decide which tasks are eligible.
function reviewField(db,s,file){
  assert(file?.format==='planner-field-1' && file.id===s.id,'Choose results for this booking.');
  assert(Array.isArray(file.tasks)&&Array.isArray(file.lines)&&Array.isArray(file.units??[])&&
    (file.tasks.length||file.lines.length||file.units?.length)&&str(file.initials)&&file.initials.trim()&&file.initials.length<=24,'Choose a signed field file.');
  const tasks=new Map(tasksOf(s).map(t=>[t.id,t]));
  const cables=new Map(root.TSAVThermal.rows(s).map(r=>[r.code,r]));
  const stock=new Map(equipment(db,s).map(u=>[u.id,u]));
  const changes=[],ok={format:file.format,id:file.id,initials:file.initials,tasks:[],lines:[],units:[]};
  for(const kind of ['tasks','lines','units']){
    const groups=new Map();
    for(const item of file[kind]||[]){
      const key=kind==='lines'?item?.code:item?.id;
      assert(str(key)&&key,'Missing field result identifier.');
      if(!groups.has(key))groups.set(key,[]);
      groups.get(key).push(item);
    }
    for(const [key,items] of groups){
      const item=items[0],t=tasks.get(key),r=cables.get(key),u=stock.get(key);
      const name=kind==='tasks'?t?.name:kind==='lines'?(r?.id||key)+' / '+item.status+' '+(item.notes||''):(u?.barcode||u?.name||key)+' / '+item.action;
      const row={kind,item,label:name||key,status:'Ready',reason:''};
      changes.push(row);
      if(items.some(x=>!same(x,item)))Object.assign(row,{status:'Conflict',reason:'Different results for one ID'});
      else if(kind==='tasks'){
        if(!t||taskKey({...t,done:false})!==item.key)Object.assign(row,{status:'Conflict',reason:'Assignment changed or removed'});
        else if(t.done)Object.assign(row,{status:'Duplicate',reason:'Already complete'});
      }else if(kind==='lines'){
        if(r&&item.before!==r.at&&item.status===r.status&&item.notes===r.notes)Object.assign(row,{status:'Duplicate',reason:'Same result already recorded'});
        else if(!r||item.before!==r.at||!['Pass','Fault'].includes(item.status)||!str(item.notes)||item.notes.length>400||
          (item.end&&item.end!==r.qrA&&item.end!==r.qrB))Object.assign(row,{status:'Conflict',reason:'Cable changed, label mismatch or invalid reading'});
      }else if(!u||u.code!==item.code||u.before!==item.before){
        Object.assign(row,{status:'Conflict',reason:'Equipment moved or seal changed. Check custody.'});
      }
      if(items.length>1&&row.status==='Ready')row.reason='Repeated rows combined';
    }
  }
  const pending=new Set(changes.filter(c=>c.status==='Ready'&&c.kind==='tasks').map(c=>c.item.id));
  const plan=root.TSAVCrew.taskPlan([...tasks.values()].map(t=>pending.has(t.id)?{...t,done:true}:t));
  for(const c of changes)if(c.kind==='tasks'&&c.status==='Ready'&&!plan.get(c.item.id)?.complete){
    Object.assign(c,{status:'Conflict',reason:'Waiting on a prerequisite'});
  }
  // Retry a rejected batch in smaller groups so a single occupied asset
  // does not block independent rows. Each successful group carries forward.
  let scratch=db,current=s;
  function classify(batch){
    if(!batch.length)return;
    const part={...ok,tasks:[],units:[],lines:[]};
    for(const row of batch)part[row.kind].push(row.item);
    try{
      const result=reconcile(scratch,current,part);
      current=result.next;
      scratch={...scratch,assets:result.assets,shows:scratch.shows.map(x=>x.id===s.id?current:x)};
    }catch(error){
      if(batch.length===1){Object.assign(batch[0],{status:'Conflict',reason:error.message});return}
      const half=Math.floor(batch.length/2);
      classify(batch.slice(0,half));classify(batch.slice(half));
    }
  }
  for(const k of ['units','lines'])classify(changes.filter(c=>c.kind===k&&c.status==='Ready'));
  for(const c of changes)if(c.status==='Ready')ok[c.kind].push(c.item);
  return {changes,ok};
}
function reviewDialog(ctx,db,s,file){
  const {changes,ok}=reviewField(db,s,file);
  const ready=changes.filter(c=>c.status==='Ready').length;
  const summary=ready+' ready / '+changes.filter(c=>c.status==='Duplicate').length+' duplicates / '+changes.filter(c=>c.status==='Conflict').length+' conflicts';
  const form=ctx.openDialog('Review field results','<p>'+esc(s.name)+' / '+esc(file.initials)+'</p><p>'+summary+'</p>'+
    '<p>Choose completed work. Keep the original file for unresolved changes. Selected tasks must include their prerequisites. Seals move as one unit.</p>'+
    table(['Apply','Result','Review'],changes.map((c,i)=>'<tr><td>'+(c.status==='Ready'?'<input type="checkbox" aria-label="Apply '+esc(c.label)+'" name="row'+i+'" checked>':'')+
      '</td><td>'+esc(c.label)+'</td><td>'+esc([c.status,c.reason].filter(Boolean).join(' / '))+'</td></tr>').join('')),
    ready?'Apply selected':'',values=>{
      assert(s===ctx.show&&db===ctx.db,'Booking changed. Please review again.');
      const selected={...ok,tasks:[],lines:[],units:[]};
      changes.forEach((c,i)=>{if(c.status==='Ready'&&values['row'+i])selected[c.kind].push(c.item)});
      assert(selected.tasks.length+selected.lines.length+selected.units.length,'Select at least one result.');
      const verified=reconcile(db,s,selected);
      validate({shows:[verified.next]});
      if(selected.units.length)db.assets=verified.assets;
      Object.assign(s,verified.next);document.getElementById('modal').close();ctx.save('Selected field results applied.');
    },'<button type="button" id="fieldLog">Export review CSV</button>');
  form.querySelector('#fieldLog').onclick=()=>ctx.csv('Field-review.csv',[['Type','Result','Status','Reason'],...changes.map(c=>[c.kind,c.label,c.status,c.reason])]);
}
function mobile(ctx,work){
  const {db,show:s}=ctx;
  if(!s){work.innerHTML=banner('Offline field guide','Take a copy of one booking to the dock or venue.')+empty;return}
  const data=mobileData(db,s);
  const individual=data.units.filter(u=>!u.seal);
  work.innerHTML=banner('Offline field guide','One self-contained HTML file for a phone, tablet or laptop. No server or sign-in.',
    btn('tags','Print asset QR labels','',!individual.length)+(data.units.length>individual.length?btn('seals','Sealed cases'):'')+btn('import','Import field results')+btn('export','Export phone guide','primary'))+
    '<div class="op-tiles">'+card('Truck runs',data.trips.length,data.trips.reduce((n,t)=>n+t.cases.length,0)+' case assignments')+
    card('Cable lines',data.cables.length,'A and B endpoints')+card('Tasks',data.tasks.length,data.events.length+' calendar entries')+'</div>'+
    '<div class="op-split"><article class="op-card"><h3>1 · Take it offline</h3><p>Transfer the HTML to the crew device. Save it to the device and open it in a browser that runs local HTML. Test it in airplane mode before departure. File preview apps may disable controls.</p><p>Includes names, movements, line notes and eligible tagged stock for this pull. Print asset QR labels on 76 x 25 mm stock at 100%. Share only with the assigned team. No prices, contact list or booking references are included.</p></article>'+
    '<article class="op-card"><h3>2 · Bring back results</h3><p>Scan equipment or cable QR codes with the camera or a photo. Review each result before recording it. Use one guide per checkout or return pass. Enter initials on the phone and save a results file. Transfer that JSON back here and review before importing.</p><p>Results apply to this booking only. Re-export the guide after a schedule or patch change.</p></article></div>';
  work.onclick=async e=>{
    const a=e.target.closest('[data-op]')?.dataset.op;if(!a)return;
    try{
      if(a==='seals')return ctx.go('seals');
      if(a==='tags')return ctx.download('Equipment-labels.html',new Blob([tags(individual)]));
      if(a==='export'){
        const r=await ctx.call('export',{name:'Field-guide.html',offline:true,text:JSON.stringify(mobileData(db,s))});
        ctx.toast('Saved '+r.file+' in Exports');
      }else{
        const f=await ctx.pick('json');if(!f||ctx.show!==s||ctx.page!=='mobile')return;
        const file=JSON.parse(await f.text());
        if(ctx.show===s&&ctx.db===db&&ctx.page==='mobile')reviewDialog(ctx,db,s,file);
      }
    }catch(err){ctx.toast(err.message)}
  };
}
function render(ctx,work,page){
  ({ready,budget,mobile,history})[page](ctx,work);
}
const api={render,validate,localProduction,snapshot,mergeSnapshot,readiness,setDone,summary,cost,mobileData,progress,reconcile,reviewField,equipmentCode,tags,differences};
root.TSAVOperations=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
