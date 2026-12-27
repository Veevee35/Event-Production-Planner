// Booking paperwork. A department advances independently when its printable
// sheet is saved. Retain just the previous values of changed lines for reprints.
(function(root){
'use strict';
const Roster=root.TSAVRoster||require('./roster.js');
const Thermal=root.TSAVThermal||require('./thermal.js');
const Booking=root.TSAVBooking||require('./booking.js');
const Units=root.TSAVUnits||require('./units.js');
const esc=x=>String(x??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const clean=x=>String(x??'').trim();
const join=parts=>parts.filter(Boolean).join(' · ');
const split=x=>clean(x).split(/[,;\n]/).map(clean).filter(Boolean);
const stamp=x=>clean(x).replace('T',' ');
const key=r=>r[0]+'/'+r[1];
const index=rows=>new Map(rows.map(r=>[key(r),r]));
const kinds=['Show','Lead','Crew','Schedule','Task','Gear','Case','Cable','Dock','Transfer','Loom','Rack','Feed','Access','Return'];
function validate(db){
  for(const s of db.shows){
    if(s.sheets==null)continue;
    const check=ok=>{if(!ok)throw Error('Invalid departmental change sheet.')};
    const names=new Set();
    check(Array.isArray(s.sheets));
    for(const d of s.sheets){
      check(d&&typeof d.department==='string'&&d.id===d.department&&clean(d.department)&&!names.has(d.department));
      names.add(d.department);
      check(Number.isSafeInteger(d.revision)&&d.revision>0&&[d.at,d.by,d.ackAt].every(x=>typeof x==='string')&&
        Number.isFinite(Date.parse(d.at))&&(d.by?clean(d.by)&&d.ackRevision===d.revision&&Number.isFinite(Date.parse(d.ackAt)):
          !d.ackAt&&d.ackRevision===0));
      check(Array.isArray(d.history)&&d.history.length<=25&&d.history.every(h=>Array.isArray(h)&&h.length===4&&
        Number.isSafeInteger(h[0])&&h[0]>0&&h[0]<d.revision&&h.slice(1).every(x=>typeof x==='string')));
      for(const rows of [d.rows,d.before]){
        check(Array.isArray(rows));
        for(const r of rows)check(Array.isArray(r)&&r.length===4&&r.every(x=>typeof x==='string')&&kinds.includes(r[0])&&r[1]);
        check(index(rows).size===rows.length);
      }
      const current=index(d.rows),old=index(d.before);
      check(Array.isArray(d.added)&&new Set(d.added).size===d.added.length&&d.added.every(k=>current.has(k)&&!old.has(k)));
    }
  }
  return db;
}
function category(name){
  for(const [dept,pattern] of [
    ['Lighting',/light|dmx|laser|fixture|\bLD\b/i],['Audio',/audio|speaker|sound|amplifier|subwoofer|microphone|\bA[12]\b/i],
    ['Video',/video|\bled\b|screen|camera|projector|switcher|\bV[12]\b/i],['Rigging',/rig|truss|hoist|motor|drape|stage/i],
    ['Power',/power|distro|electric/i],['Truck',/truck|driver|warehouse/i]
  ])if(pattern.test(name))return dept;
  return 'General';
}
// Keep private travel details in personal packets. Department copies only
// include public instructions, assigned names and work times.
function collect(db,s){
  const groups=new Map(),p=s.production||{},f=s.fleet||{},zone=Roster.warehouse(db);
  const units=Units.forScene({scene:{imperial:p.imperial!==false}});
  const add=(dept,type,id,parts,signature='')=>{
    dept=clean(dept)||'General';
    if(!groups.has(dept))groups.set(dept,[]);
    groups.get(dept).push([type,String(id),join(parts),signature]);
  };
  const stock=new Map((db.stock||[]).map(i=>[i.key,i]));
  for(const i of Booking.linesFor(s).values()){
    const item=stock.get(i.key)||i;
    add(item.department||category(item.category),'Gear',i.key,[item.name||i.key,item.stockId,item.location,
      'Pull '+Booking.demandOf(i),i.ordered&&'Rent '+i.ordered,'Total '+i.qty]);
  }
  const thermal=Thermal.rows(s),caseTeams=new Map();
  for(const r of thermal){
    if(r.caseId){
      if(!caseTeams.has(r.caseId))caseTeams.set(r.caseId,new Set());
      caseTeams.get(r.caseId).add(clean(r.department)||'General');
    }
    const length=r.packed>0?units.fmt(r.packed,'length'):'';
    add(r.department,'Cable',r.id,[r.id,r.from+' → '+r.to,r.signal,r.media!==r.signal&&r.media,
      length,r.caseId,r.route,r.flag,'QR '+r.code],JSON.stringify([r.code,r.caseId,length,s.name]));
  }
  const events=new Map((s.events||[]).map(e=>[e.id,e])),rides=new Map();
  for(const load of f.loads||[]){
    const event=events.get(load.event);
    if(event?.type!=='truck')continue;
    for(const k of load.keys){
      const rule=f.rules?.find(v=>v.key===k&&v.dir===load.dir);
      if(!rides.has(k))rides.set(k,[]);
      rides.get(k).push(join([load.dir==='back'?'Return':'Outbound',event.vehicle||event.title,stamp(event.start),
        rule?.destination,rule?.wave&&'Wave '+rule.wave,rule?.floor&&'Floor only',rule?.accepts==='none'&&'Clear lid']));
    }
  }
  for(const c of [...(p.cases||[]),...(f.extras||[])]){
    const contents=(c.contents||[]).map(x=>x.qty+' × '+x.name).sort().join(', ');
    const parts=[c.id,c.name,c.description,c.destination,c.wave&&'Wave '+c.wave,c.order&&'Load '+c.order,
      c.mass&&units.fmt(c.mass,'mass'),contents,...(rides.get(c.key)||[]).sort()];
    const teams=new Set([clean(c.department)||'General','Truck',...(caseTeams.get(c.id)||[])]);
    for(const d of teams)add(d,'Case',c.key,parts);
  }
  const assigned=new Map(),tasks=new Map((p.tasks||[]).map(t=>[t.id,t]));
  function assign(name,dept){
    const k=clean(name).toLowerCase();
    if(!assigned.has(k))assigned.set(k,new Set());
    assigned.get(k).add(clean(dept)||'General');
  }
  for(const [d,lead] of Object.entries(p.leads||{})){
    if(lead.lead||lead.call||lead.contact)add(d,'Lead',d,[lead.lead||'Open',lead.call,lead.contact]);
    for(const name of split(lead.lead))assign(name,d);
  }
  const roster=s.roster||[],crew=new Map(roster.map(m=>[clean(m.name).toLowerCase(),m]));
  for(const t of tasks.values()){
    const names=new Set(split(t.who).filter(n=>!crew.get(n.toLowerCase())?.taskIds));
    for(const m of roster)if(m.taskIds?.includes(t.id))names.add(m.name);
    for(const name of names)assign(name,t.department);
    const deps=(t.requires||[]).map(k=>tasks.get(k)?.name||k).sort();
    add(t.department,'Task',t.id,[t.name,[...names].sort().join(', ')||'Unassigned',t.due,deps.length&&'After '+deps.join(', ')]);
  }
  for(const m of roster){
    const role=category(m.role);
    if(role!=='General'||!assigned.has(clean(m.name).toLowerCase()))assign(m.name,role);
    for(const d of assigned.get(clean(m.name).toLowerCase()))add(d,'Crew',m.id,[m.name,m.role,m.status==='declined'&&'Declined']);
  }
  const common=[];
  const byCable=new Map(thermal.map(r=>[r.id,r]));
  for(const loom of s.fieldbook?.looms||[]){
    for(const [i,leg] of loom.legs.entries()){
      const r=byCable.get(leg.id);
      add(r?.department||'General','Loom',JSON.stringify([loom.id,leg.id]),[loom.name,leg.id,'Trunk '+units.fmt(loom.trunk,'length'),
        'A'+(i+1)+' '+leg.plugA+' '+units.fmt(leg.a,'length'),'B'+leg.slot+' '+leg.plugB+' '+units.fmt(leg.b,'length')]);
    }
  }
  for(const rack of s.fieldbook?.racks||[]){
    for(const unit of rack.items)add('Truck','Rack',JSON.stringify([rack.id,unit.id]),[rack.name,rack.units+'U',unit.name,unit.side,
      'U'+unit.start+'-'+(unit.start+unit.size-1)],unit.device);
  }
  for(const route of s.fieldbook?.access||[])add('Truck','Access',route.id,[route.name,route.tip?'Tipping permitted':'Upright only',
    ...route.steps.map(step=>step.name+' / '+step.kind+' / '+[step.width,step.depth,step.height].map(n=>n??'?').join(' x ')+' cm')]);
  const guests=s.fieldbook?.returns||[];
  for(const guest of guests)add('Audio','Return',guest.id,[guest.name,guest.room?'Room mix':'No room mix',
    ...guest.heard.map(id=>guests.find(g=>g.id===id)?.name||'Unknown source')]);
  const branches=new Map((p.field?.panels||[]).flatMap(a=>a.branches.map(b=>[b.id,a.name+' / '+b.label])));
  for(const [i,load] of (p.field?.loads||[]).entries())add('Power','Feed',JSON.stringify([load.id,i]),[
    branches.get(load.branch)||'Unknown breaker',load.qty+' x '+load.name],String(load.branch));
  for(const e of Roster.fieldCalls(db,s)){
    const targets=new Set();
    if(e.type==='Dock')targets.add('Truck');
    else{
      const item=e.kind==='product'?stock.get(e.key):[...(p.cases||[]),...(f.extras||[])].find(x=>x.key===e.key);
      if(item)targets.add(item.department||category(item.category));
    }
    for(const name of split(e.people))for(const dept of assigned.get(name.toLowerCase())||[])targets.add(dept);
    if(!targets.size)targets.add('General');
    for(const d of targets)add(d,e.type,e.id,[e.title,stamp(e.start)+' - '+stamp(e.end),e.location,e.destination,e.vehicle,e.people,e.notes]);
  }
  for(const e of events.values()){
    if(e.type==='flight'||e.type==='hotel')continue;
    const people=new Map();
    for(const n of split(e.people)){
      for(const d of assigned.get(n.toLowerCase())||['General']){
        if(!people.has(d))people.set(d,[]);
        people.get(d).push(n);
      }
    }
    if(e.type==='truck'&&!people.has('Truck'))people.set('Truck',split(e.people));
    const parts=[e.type,e.title,stamp(e.start)+' – '+stamp(e.end),e.location,e.destination,e.vehicle];
    if(!people.size&&['call','cut','meal','show'].includes(e.type)){common.push([e.id,parts]);continue}
    if(!people.size)people.set('General',[]);
    for(const [d,names] of people)add(d,'Schedule',e.id,[...parts,names.sort().join(', ')]);
  }
  if(!groups.size)groups.set('General',[]);
  for(const [d,rows] of groups){
    add(d,'Show',s.id,[s.name,s.venue,stamp(s.start),stamp(s.end),'Times in '+zone]);
    for(const [id,parts] of common)add(d,'Schedule',id,parts);
    rows.sort((a,b)=>kinds.indexOf(a[0])-kinds.indexOf(b[0])||a[1].localeCompare(b[1]));
  }
  return {groups,thermal};
}
function delta(before,after){
  const prior=index(before),now=index(after),changes=[];
  for(const k of new Set([...now.keys(),...prior.keys()])){
    const old=prior.get(k),row=now.get(k);
    if(old&&row&&old[2]===row[2]&&old[3]===row[3])continue;
    const [kind,id]=row||old;
    const label=kind==='Cable'&&row&&old?.[3]!==row[3];
    changes.push({kind,id,action:!row?'Remove':old?'Update':'Add',old,row,label:!!label});
  }
  return changes;
}
function lastChanges(record){
  const added=new Set(record.added),before=index(record.before);
  const previous=record.rows.filter(r=>!added.has(key(r))&&!before.has(key(r))).concat(record.before);
  return delta(previous,record.rows);
}
function plan(db,s){
  const {groups,thermal}=collect(db,s),lines=new Map(thermal.map(r=>[r.id,r]));
  const issued=new Map((s.sheets||[]).map(d=>[d.department,d]));
  const departments=[];
  for(const department of new Set([...groups.keys(),...issued.keys()])){
    const record=issued.get(department),rows=groups.get(department)||[];
    const changes=delta(record?.rows||[],rows),dirty=changes.length>0;
    const revision=(record?.revision||0)+(dirty?1:0);
    const pending=!!record&&!record.ackAt;
    const print=dirty?changes:lastChanges(record);
    const labels=print.filter(c=>c.label).map(c=>lines.get(c.id));
    departments.push({department,record,revision,rows,changes,dirty,pending,print,labels});
  }
  return departments.sort((a,b)=>Number(b.dirty)-Number(a.dirty)||Number(b.pending)-Number(a.pending)||a.department.localeCompare(b.department));
}
function issue(s,d,at=new Date().toISOString()){
  if(!d.dirty)throw Error('This revision is already issued.');
  const previous=(s.sheets||[]).find(r=>r.department===d.department);
  if(previous!==d.record)throw Error('The department revision changed. Review the current sheet.');
  // Team sync merges records by ID, allowing leads on separate departments
  // to issue concurrently without replacing one another's baselines.
  const data={id:d.department,department:d.department,revision:d.revision,at,by:'',ackAt:'',ackRevision:0,rows:d.rows,
    history:previous?[...(previous.history||[]),[previous.revision,previous.at,previous.by,previous.ackAt]].slice(-25):[],
    before:d.print.filter(c=>c.old).map(c=>c.old),added:d.print.filter(c=>!c.old).map(c=>key(c.row))};
  if(previous)s.sheets[s.sheets.indexOf(previous)]=data;
  else (s.sheets??=[]).push(data);
}
function acknowledge(db,s,d,name,at=new Date().toISOString()){
  const by=clean(name);
  if(!by||by.length>100)throw Error('Enter the name of the person who confirmed receipt.');
  const fresh=plan(db,s).find(v=>v.department===d.department);
  if(!fresh?.pending||fresh.dirty||fresh.record!==d.record)throw Error('Issue the current revision before recording receipt.');
  Object.assign(d.record,{by,ackAt:at,ackRevision:d.revision});
}
function issues(db,s){
  if(!s?.sheets?.length)return [];
  return plan(db,s).filter(d=>d.dirty||d.pending).map(d=>d.department+' R'+d.revision+
    (d.dirty?' · '+d.changes.length+' changed lines to issue':' · Receipt pending'));
}
const columns=['Document','Action','Previous instructions','Current instructions','Label action'];
const output=c=>[c.kind,c.action,c.old?.[2]||'',c.row?.[2]||'',c.label?'Print A + B':c.kind==='Cable'&&!c.row?'Withdraw old pair':''];
function report(s,departments){
  return [['Show','Department','Revision',...columns],...departments.flatMap(d=>d.print.map(c=>[s.name,d.department,d.revision,...output(c)]))];
}
function table(changes){
  return '<table><thead><tr>'+columns.map(h=>'<th>'+esc(h)+'</th>').join('')+'</tr></thead><tbody>'+
    changes.map(c=>'<tr>'+output(c).map(v=>'<td>'+esc(v)+'</td>').join('')+'</tr>').join('')+'</tbody></table>';
}
function printable(db,s,d){
  return '<!doctype html><meta charset="utf-8"><title>'+esc(s.name+' · '+d.department+' R'+d.revision)+'</title>'+
    '<style>body{font:14px/1.45 Segoe UI,Arial,sans-serif;color:#16314d;overflow-wrap:anywhere}h2{color:#095f68}table{border-collapse:collapse;width:100%}tr{break-inside:avoid}th,td{text-align:left;vertical-align:top;padding:7px;border-bottom:1px solid #bdcedb}th{background:#e0edf3}td:nth-child(3){color:#55667a}td:nth-child(4){font-weight:600}@media print{body{font-size:10pt}}</style>'+
    '<h1>'+esc(s.name)+'</h1><h2>'+esc(d.department)+' · R'+d.revision+(d.revision===1?' · Full issue':' · Change sheet')+'</h2>'+
    '<p>'+esc(join([s.venue,'Times in '+Roster.warehouse(db)]))+'</p>'+
    (d.revision>1?'<p>Use the current instructions below. Withdraw removed lines and keep unlisted instructions.</p>':'')+
    table(d.print)+'<p>Received by __________________________ &nbsp; Date / time ___________________</p>';
}
const btn=(action,label,primary=false,idx='')=>'<button type="button" data-sheet="'+action+'" data-idx="'+idx+'"'+(primary?' class="primary"':'')+'>'+esc(label)+'</button>';
const slug=s=>Array.from(clean(s).replace(/[^\p{L}\p{N}]+/gu,'-')).slice(0,52).join('')||'crew';
const date=x=>x?new Date(x).toLocaleString():'';
function render(ctx,work){
  const {db,show:s}=ctx;
  if(!s){work.innerHTML='<p class="op-empty">Choose or create a show to prepare crew paperwork.</p>';return}
  const all=plan(db,s),updated=all.filter(d=>d.dirty);
  const ui=ctx.ui.sheets??={};
  if(ui.show!==s.id)Object.assign(ui,{show:s.id,department:'',offset:0,all:false});
  const d=all.find(v=>v.department===ui.department)||all[0],r=d.record;
  const crew=(s.roster||[]).map(m=>({m,p:Roster.packet(db,s,m)})).filter(({m,p})=>m.issued||p.events.length||p.tasks.length||p.handoff);
  const visible=crew.filter(({p})=>ui.all||!p.acknowledged);
  const batch=Math.floor(500/Thermal.profile(s.fleet?.printer).copies);
  const count=d.print.length,start=ui.offset<count?ui.offset:0;
  const file='Changes-'+slug(s.name)+'-'+slug(d.department)+'-R'+d.revision;
  const summary=v=>!v.record?'First issue':v.dirty?v.changes.length+' changes':v.pending?'Awaiting receipt':'Acknowledged';
  const details=r?[...(r.history||[]),[r.revision,r.at,r.by,r.ackAt]].reverse():[];
  work.innerHTML='<section class="sheet-desk"><div class="op-title"><div><h2>Change sheets</h2>'+
    '<p>Issue each department’s first copy to save its baseline. Later issues list only additions, edits and removals. Share saved files from Exports.</p></div>'+
    '<div class="row">'+(updated.length?btn('all','All changes CSV'):'')+btn('roster','Crew roster')+'</div></div>'+
    '<div class="sheet-grid"><nav aria-label="Department revisions"><h3>'+updated.length+' to issue</h3>'+
    all.map((v,i)=>'<button type="button" data-sheet="pick" data-idx="'+i+'" aria-pressed="'+(v===d)+'"><strong>'+esc(v.department)+
      ' · R'+v.revision+'</strong><small>'+summary(v)+'</small></button>').join('')+'</nav>'+
    '<div class="op-card"><div class="op-line"><h3>'+esc(d.department)+' · R'+d.revision+'</h3><span>'+summary(d)+'</span></div>'+
    '<p>'+(d.dirty?(r?'Changes since R'+r.revision+' issued '+esc(date(r.at)):'Initial copy includes all active instructions.'):'Last issued copy · '+esc(date(r.at)))+
    ' · '+count+' lines · '+d.labels.length+' label pairs</p>'+
    (d.dirty&&d.pending?'<p class="sheet-warn">Receipt for R'+r.revision+' is outstanding. Send that copy too if the lead missed it.</p>':'')+
    '<div class="row">'+btn('issue',d.dirty?'Issue & export R'+d.revision:'Reprint R'+d.revision,true)+btn('csv','Sheet CSV')+
      (!d.dirty&&d.pending?btn('receipt','Record receipt'):'')+
      Array.from({length:Math.ceil(d.labels.length/batch)},(_,i)=>btn('labels',d.labels.length<=batch?'Print changed labels':'Labels '+(i*batch+1)+'–'+Math.min(d.labels.length,(i+1)*batch),false,i)).join('')+
      '</div><div class="op-table">'+table(d.print.slice(start,start+100))+'</div>'+
    (count>100?'<div class="row">'+(start?btn('prev','Previous'):'')+(start+1)+'–'+Math.min(count,start+100)+' of '+count+(start+100<count?btn('next','Next'):'')+'</div>':'')+
    (r?'<details><summary>Recent issues'+(r.by?' · R'+r.revision+' received by '+esc(r.by):'')+'</summary>'+
      details.map(([n,at,by,ack])=>'<p>R'+n+' · '+esc(date(at))+' · '+(by?esc(by)+' confirmed '+esc(date(ack)):'No receipt recorded')+'</p>').join('')+'</details>':'')+
    '</div></div><section class="op-card"><div class="op-line"><h3>Personal packets</h3>'+btn('toggle',ui.all?'Hide current receipts':'Show all')+'</div>'+
    '<p>Each personal file replaces that person’s earlier schedule and assignments. Record receipt only after they confirm. Exports do not send email.</p>'+
    (visible.map(({m,p},i)=>'<div class="op-line sheet-person"><div><strong>'+esc(m.name)+' · R'+p.revision+'</strong><small>'+
      esc(join([m.role,p.changed?'Changes ready':!p.issued?'First issue':p.acknowledged?'Received '+date(m.ackAt):'Awaiting receipt',
        p.handoff?p.handoff.message:!p.events.length&&!p.tasks.length?'All assignments removed':p.events.length+' events / '+p.tasks.length+' tasks']))+
      '</small></div><div class="row">'+btn('person',p.issued?'Reprint':p.changed?'Reissue packet':'Issue packet',!p.issued,i)+
      (p.issued&&!p.acknowledged?btn('confirm','Record receipt',false,i):'')+'</div></div>').join('')||
      '<p>'+(crew.length?'All current personal packets have receipts.':'Assign crew to a task or schedule entry to create personal packets.')+'</p>')+
    '</section></section>';
  const panel=work.querySelector('.sheet-desk');
  const saveHTML=(name,body)=>ctx.download(name+'.html',new Blob([body],{type:'text/html'}));
  const check=()=>{
    if(ctx.db!==db||ctx.show!==s||!work.contains(panel))throw Error('The show changed. Review the current copy before issuing.');
  };
  const refresh=()=>render(ctx,work);
  panel.onclick=async event=>{
    const b=event.target.closest('[data-sheet]');if(!b||b.disabled)return;
    const i=+b.dataset.idx,action=b.dataset.sheet;
    b.disabled=true;
    try{
      check();
      if(action==='pick'){ui.department=all[i].department;ui.offset=0;return refresh()}
      if(action==='prev'||action==='next'){ui.offset=start+(action==='next'?100:-100);return refresh()}
      if(action==='toggle'){ui.all=!ui.all;return refresh()}
      if(action==='roster')return ctx.go('roster');
      if(action==='all')return ctx.csv('Changes-'+slug(s.name)+'.csv',report(s,updated));
      if(action==='csv')return ctx.csv(file+'.csv',report(s,[d]));
      if(action==='labels')return await saveHTML(file+'-labels-'+(i+1),Thermal.print(s,d.labels.slice(i*batch,(i+1)*batch),s.fleet?.printer));
      if(action==='issue'){
        if(!await saveHTML(file,printable(db,s,d))||!d.dirty)return;
        check();
        const latest=plan(db,s).find(v=>v.department===d.department);
        if(!latest||latest.record!==d.record||delta(d.rows,latest.rows).length)throw Error('Exported an older copy. Review the changes before issuing.');
        issue(s,d);ui.department=d.department;
        return ctx.save(d.department+' R'+d.revision+' saved in Exports. Share the sheet with the lead.');
      }
      if(action==='receipt')return ctx.openDialog('Record receipt for '+d.department+' R'+d.revision,
        '<label>Confirmed by<input name="by" required maxlength="100" autocomplete="off"></label>','Record receipt',values=>{
          check();acknowledge(db,s,d,values.by);document.getElementById('modal').close();ctx.save('Receipt recorded.');
        });
      const {m,p}=visible[i];
      if(action==='confirm')return ctx.confirmAction('Record receipt?',m.name+' confirmed receipt of packet R'+p.revision+'.',()=>{
        check();Roster.acknowledge(db,s,m);ctx.save('Packet receipt recorded.');
      },'Record receipt');
      if(action==='person'){
        if(!await saveHTML('Crew-'+slug(m.name)+'-R'+p.revision,'<!doctype html><meta charset="utf-8">'+Roster.printPacket(p))||p.issued)return;
        check();
        if(!s.roster.includes(m)||Roster.packet(db,s,m).snapshot!==p.snapshot)throw Error('The personal packet changed during export. Review it again.');
        Roster.issue(m,p);ctx.save('Saved R'+p.revision+' in Exports. Share the file with '+m.name+'.');
      }
    }catch(error){ctx.toast(error.message)}
    finally{b.disabled=false}
  };
}
function review(ctx,work){
  const s={id:'check',name:'Rehearsal',events:[],production:{tasks:[{id:'setup',name:'Check PA',department:'Audio',who:'Alex'}]}};
  const db={shows:[s],stock:[]},panel=document.createElement('div');
  issue(s,plan(db,s)[0]);validate(db);
  acknowledge(db,s,plan(db,s)[0],'Alex');
  s.production.tasks[0].who='Chris';
  render({...ctx,ui:{},db,show:s},panel);
  if(!panel.querySelector('[data-sheet="issue"]')||!panel.textContent.includes('Chris')||plan(db,s)[0].changes.length!==1)
    throw Error('Change sheet review failed.');
  return true;
}
const api={validate,render,issues,review,plan,issue,acknowledge,report,printable};
root.TSAVSheets=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
