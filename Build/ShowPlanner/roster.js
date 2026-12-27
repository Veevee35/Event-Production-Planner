// Booking-specific crew confirmations, printable personal itineraries and show clocks.
(function(root){
'use strict';
const airports=root.TSAVAirports||(typeof require==='function'?require('./airports.js'):{});
const clean=s=>String(s??'').trim().replace(/\s+/g,' ');
const norm=s=>clean(s).toLowerCase();
const names=s=>String(s??'').split(/[,;\n]/).map(clean).filter(Boolean);
const includes=(s,name)=>names(s).some(p=>norm(name)===norm(p));
const txt=s=>String(s??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const stamp=s=>s?.replace('T',' ')||'';
const systemZone=new Intl.DateTimeFormat().resolvedOptions().timeZone||'UTC';
const warehouse=db=>db?.warehouseZone||systemZone;
const venue=(db,show)=>show?.venueZone||warehouse(db);
const cache=new Map();
function formatter(zone){
  if(!cache.has(zone)){
    if(!zone||typeof zone!=='string'||zone.length>80)throw Error('Choose a valid time zone.');
    try{
      cache.set(zone,new Intl.DateTimeFormat('en-CA',{timeZone:zone,hourCycle:'h23',year:'numeric',month:'2-digit',day:'2-digit',hour:'2-digit',minute:'2-digit'}));
    }catch{throw Error('Unknown time zone. Choose a city from the list.')}
  }
  return cache.get(zone);
}
const allZones=[...new Set(['UTC',systemZone,...Object.values(airports),...(Intl.supportedValuesOf?.('timeZone')||[])])].sort();
const zoneList=()=>'<datalist id="tz-choices">'+allZones.map(z=>'<option value="'+txt(z)+'"></option>').join('')+'</datalist>';
function at(t,zone){
  const parts={};
  for(const {type,value} of formatter(zone).formatToParts(t))parts[type]=value;
  return parts.year+'-'+parts.month+'-'+parts.day+'T'+parts.hour+':'+parts.minute;
}
const value=s=>Date.parse(s+'Z');
const iso=t=>new Date(t).toISOString().slice(0,16);
const wall=s=>typeof s==='string'&&/^[1-9]\d{3}-\d\d-\d\dT\d\d:\d\d$/.test(s)&&Number.isFinite(value(s))&&iso(value(s))===s;
// Look up actual offsets on each side of a transition. Skipped times have
// no solution. During a fold the earlier occurrence is used consistently.
function instant(s,zone){
  if(!wall(s))throw Error('Enter a complete date and time.');
  const t=value(s),range=36*3600000;
  const results=new Set();
  for(const probe of [t-range,t+range]){
    const candidate=t+probe-value(at(probe,zone));
    if(at(candidate,zone)===s)results.add(candidate);
  }
  if(!results.size)throw Error(stamp(s)+' does not exist in '+zone+' because the clocks change. Choose another time.');
  return Math.min(...results);
}
const utc=(db,s)=>iso(instant(s,warehouse(db)));
const convert=(s,from,to)=>at(instant(s,from),to);
function airportCode(label){
  // Prefer an explicit airport in parentheses over words in an address.
  const text=String(label||'').trim();
  const code=text.match(/\(([A-Za-z]{3})\)/)?.[1]||text.match(/^([A-Za-z]{3})$/)?.[1]||
    text.match(/^([A-Z]{3})[\s,/-]/)?.[1]||text.match(/\b([A-Z]{3})$/)?.[1];
  return code?.toUpperCase()||'';
}
function airport(db,label){
  const code=airportCode(label);
  return db?.airportZones?.[code]||airports[code]||'';
}
function clockPair(e,source,target){
  const a=convert(e.start,source,target),b=convert(e.end,source,target);
  return stamp(a)+(a===b?'':' – '+(a.slice(0,10)===b.slice(0,10)?b.slice(11):stamp(b)));
}
function clocks(db,show,e){
  if(e.allDay)return '';
  const wh=warehouse(db),site=venue(db,show),parts=[];
  try{
    if(wh!==site)parts.push('Venue · '+clockPair(e,wh,site)+' '+site);
    if(e.type==='flight'){
      for(const [key,title,time] of [['location','Depart',e.start],['destination','Arrive',e.end]]){
        const z=airport(db,e[key]),code=airportCode(e[key]);
        parts.push(title+' '+(code||'local')+' · '+(z?stamp(convert(time,wh,z))+' '+z:'Set airport zone'));
      }
    }
  }catch(err){return err.message}
  return parts.join('  /  ');
}
const statusLabels={pending:'Not invited',invited:'Invited',accepted:'Accepted',declined:'Declined'};
const availabilityLabels={unknown:'Not checked',available:'Available',unavailable:'Unavailable'};
function validatePerson(m){
  if(!m||typeof m.id!=='string'||!m.id.trim()||typeof m.name!=='string'||!clean(m.name)||/[,;\n\r]/.test(m.name))throw Error('Enter one full name without commas or semicolons.');
  for(const k of ['role','contact','from','to','notes','issued','issuedAt','ackAt','statusAt']){
    if(m[k]!=null&&typeof m[k]!=='string')throw Error('Invalid crew details.');
  }
  if(!Object.hasOwn(statusLabels,m.status)||!Object.hasOwn(availabilityLabels,m.availability))throw Error('Invalid crew confirmation.');
  if((m.from&&!wall(m.from))||(m.to&&!wall(m.to))||(m.from&&m.to&&m.from>=m.to))throw Error('Check the crew availability dates.');
  if(m.revision!=null&&(!Number.isSafeInteger(m.revision)||m.revision<0))throw Error('Invalid packet revision.');
  if(m.general!=null&&typeof m.general!=='boolean')throw Error('Invalid crew assignment.');
  if(m.taskIds!=null&&(!Array.isArray(m.taskIds)||m.taskIds.some(id=>typeof id!=='string')))throw Error('Invalid task assignment.');
  if(m.history!=null&&(!Array.isArray(m.history)||m.history.some(h=>!h||typeof h.action!=='string'||typeof h.date!=='string')))throw Error('Invalid crew history.');
}
function validate(db){
  if(db.warehouseZone!=null)formatter(db.warehouseZone);
  if(db.airportZones!=null){
    if(typeof db.airportZones!=='object'||Array.isArray(db.airportZones))throw Error('Invalid airport zones.');
    for(const [code,zone] of Object.entries(db.airportZones)){
      if(!/^[A-Z]{3}$/.test(code))throw Error('Enter a three-letter airport code.');
      formatter(zone);
    }
  }
  for(const s of db.shows){
    if(s.venueZone!=null)formatter(s.venueZone);
    if(s.roster==null)continue;
    if(!Array.isArray(s.roster))throw Error('Invalid crew list.');
    const ids=new Set(),people=new Set();
    for(const m of s.roster){
      validatePerson(m);
      if(ids.has(m.id)||people.has(norm(m.name)))throw Error('Use distinct crew names to match the calendar.');
      ids.add(m.id);people.add(norm(m.name));
    }
  }
  return db;
}
const linkedTasks=show=>Array.isArray(show.production?.tasks)?show.production.tasks:[];
const common=e=>!clean(e.people)&&['call','meal','cut','show'].includes(e.type);
function suggestions(show){
  const found=new Map(),add=(s,role='')=>{
    for(const name of names(s)){
      if(!found.get(norm(name))?.role)found.set(norm(name),{name,role});
    }
  };
  for(const e of show.events||[])add(e.people);
  for(const d of show.logistics?.docks||[])add(d.driver,'Driver');
  for(const t of show.logistics?.transfers||[]){add(t.releaseBy);add(t.receiveBy)}
  for(const [role,entry] of Object.entries(show.production?.leads||{}))add(entry.lead,role);
  for(const task of linkedTasks(show))add(task.who,task.department);
  for(const m of show.roster||[])found.delete(norm(m.name));
  return [...found.values()];
}
// Use the same printable instructions for department sheets and personal
// packets. A change only invalidates the receipts of the people affected.
function fieldCalls(db,show){
  const output=[];
  for(const d of show.logistics?.docks||[]){
    const trip=show.events?.find(e=>e.id===d.trip);
    output.push({id:'dock/'+d.id,type:'Dock',people:d.driver,vehicle:d.vehicle,location:d.site,
      title:'Dock / '+d.bay,start:d.arrival,end:iso(value(d.arrival)+(d.duration+d.clear)*60000),
      notes:[d.duration+' min work + '+d.clear+' min clearance',d.notes,
        d.trip&&(trip?trip.title+' / '+stamp(trip.start)+' to '+stamp(trip.end):'Linked run missing')].filter(Boolean).join(' / ')});
  }
  for(const t of show.logistics?.transfers||[]){
    const item=t.kind==='case'?[...(show.production?.cases||[]),...(show.fleet?.extras||[])].find(x=>x.key===t.key):
      db?.stock?.find(x=>x.key===t.key);
    output.push({id:'transfer/'+t.id,type:'Transfer',people:[t.releaseBy,t.receiveBy].join(', '),key:t.key,kind:t.kind,
      title:'Transfer / '+t.qty+' x '+(item?.name||t.key),start:t.release,end:t.call,
      location:t.from,destination:t.to,
      notes:[t.releaseBy+' to '+t.receiveBy,t.travel+' min travel','Room use '+stamp(t.start)+' to '+stamp(t.end)].join(' / ')});
  }
  return output;
}
function itinerary(db,show,m){
  const tasks=linkedTasks(show).filter(t=>m.taskIds?m.taskIds.includes(t.id):includes(t.who,m.name))
    .map(({id,name,due,department,done})=>({id,name,due,department,done:!!done}));
  const events=[...(show.events||[]),...fieldCalls(db,show)].filter(e=>includes(e.people,m.name)||(m.general!==false&&common(e)))
    .sort((a,b)=>a.start.localeCompare(b.start)||a.id.localeCompare(b.id))
    .map(e=>({id:e.id,type:e.type,title:e.title,start:e.start,end:e.end,allDay:!!e.allDay,
      location:e.location||'',destination:e.destination||'',vehicle:e.vehicle||'',reference:e.reference||'',notes:e.notes||'',clocks:clocks(db,show,e)}));
  return {name:m.name,role:m.role||'',show:show.name,venue:show.venue||'',warehouse:warehouse(db),venueZone:venue(db,show),events,tasks,...(m.handoff?{handoff:m.handoff}:{})};
}
function packet(db,show,m){
  const data=itinerary(db,show,m);
  // Only a change to this person's published instructions invalidates receipt.
  // Exclude task completion, a live progress flag, from the instruction snapshot.
  const snapshot=JSON.stringify({...data,tasks:data.tasks.map(({done,...t})=>t)});
  const changed=!!m.issued&&m.issued!==snapshot;
  return {...data,snapshot,revision:(m.revision||0)+(!m.issued||changed?1:0),changed,issued:!!m.issued&&!changed,acknowledged:!!m.ackAt&&!!m.issued&&!changed};
}
function log(m,action,date){
  (m.history??=[]).push({action,date});
}
function issue(m,p,now=new Date().toISOString()){
  if(!p.events.length&&!p.tasks.length&&!m.issued&&!p.handoff)throw Error('Assign an activity or task before issuing a packet.');
  if(!p.issued){
    Object.assign(m,{revision:p.revision,issued:p.snapshot,issuedAt:now,ackAt:''});
    log(m,'Issued packet R'+p.revision,now);
  }
}
function acknowledge(db,show,m,now=new Date().toISOString()){
  if(!packet(db,show,m).issued)throw Error('Issue this revision before recording receipt.');
  if(!m.ackAt){
    m.ackAt=now;
    log(m,'Acknowledged R'+m.revision,now);
  }
}
function problems(m,p){
  const out=[];
  if(m.status!=='accepted')out.push(m.status==='declined'?'Declined':'Acceptance pending');
  if(m.availability!=='available')out.push(m.availability==='unavailable'?'Unavailable':'Availability unknown');
  if(p.events.some(e=>(m.from&&e.start<m.from)||(m.to&&(e.end>m.to||e.start>=m.to))))out.push('Outside availability');
  if(!p.events.length&&!p.tasks.length&&!p.handoff)out.push('No assignments');
  else if(p.changed)out.push('Packet changed');
  else if(!p.issued)out.push('Packet not issued');
  else if(!p.acknowledged)out.push('Receipt pending');
  return out;
}
function issues(db,show){
  if(!show)return [];
  const results=[];
  for(const m of show.roster||[]){
    const notes=problems(m,packet(db,show,m));
    if(notes.length)results.push(m.name+' · '+notes.join(', '));
  }
  for(const p of suggestions(show))results.push(p.name+' · Missing crew confirmation record');
  for(const e of show.events||[]){
    if(e.type==='flight'&&(!airport(db,e.location)||!airport(db,e.destination)))results.push(e.title+' · Airport time zone missing');
  }
  return results;
}
function assign(show,m,old,selected){
  const list=show.roster||[];
  if(m){
    validatePerson(m);
    if(list.some(p=>p!==old&&norm(p.name)===norm(m.name)))throw Error('That name is already on this roster. Use a distinct full name.');
    if((old?.status||'pending')!==m.status){
      m.statusAt=new Date().toISOString();
      log(m,statusLabels[m.status],m.statusAt);
    }
    if((old?.availability||'unknown')!==m.availability||(m.from||'')!==(old?.from||'')||(m.to||'')!==(old?.to||'')){
      log(m,[availabilityLabels[m.availability],stamp(m.from),stamp(m.to)].filter(Boolean).join(' · '),new Date().toISOString());
    }
  }
  // Calendar names remain authoritative, so removing a member or changing
  // a name also updates conflict checks, calendar exports and the day view.
  for(const e of show.events){
    const match=old?.name||m?.name;
    const was=includes(e.people,match),now=m&&selected.has(e.id);
    if(!was&&!now)continue;
    // Typing an already-assigned name in Add crew member must not clear
    // their existing calendar assignments. Edit can explicitly remove them.
    if(!old&&was)continue;
    if(was&&now&&match===m.name)continue;
    const keep=names(e.people).filter(name=>norm(name)!==norm(match)&&norm(name)!==norm(m?.name));
    if(now)keep.push(m.name);
    e.people=keep.join(', ');
  }
  if(old&&m&&old.name!==m.name){
    const renamed=value=>names(value).map(n=>norm(n)===norm(old.name)?m.name:n).join(', ');
    for(const dock of show.logistics?.docks||[])if(includes(dock.driver,old.name))dock.driver=renamed(dock.driver);
    for(const t of show.logistics?.transfers||[])for(const k of ['releaseBy','receiveBy'])if(includes(t[k],old.name))t[k]=renamed(t[k]);
    for(const lead of Object.values(show.production?.leads||{}))if(includes(lead.lead,old.name)){
      lead.handoffFrom??=lead.lead;lead.lead=renamed(lead.lead);
    }
    for(const t of linkedTasks(show))if(includes(t.who,old.name)){
      t.handoffFrom??=t.who;t.who=renamed(t.who);
    }
  }
  if(!m)show.roster=list.filter(p=>p!==old);
  else if(old)Object.assign(old,m);
  else (show.roster??=[]).push(m);
}
function when(e){
  if(e.allDay){
    const last=iso(value(e.end)-60000).slice(0,10);
    return e.start.slice(0,10)+(e.start.slice(0,10)===last?'':' – '+last)+' · All day';
  }
  return stamp(e.start)+(e.end===e.start?'':' – '+(e.end.slice(0,10)===e.start.slice(0,10)?e.end.slice(11):stamp(e.end)));
}
function itineraryHTML(p){
  const compact=fields=>fields.filter(Boolean).map(txt).join(' · ');
  return '<div class="crew-times">Warehouse · '+txt(p.warehouse)+' &nbsp; / &nbsp; Venue · '+txt(p.venueZone)+'</div>'+
    (p.handoff?'<article><strong>Handoff</strong><div>'+compact([p.handoff.at.replace('T',' '),p.handoff.message,...p.handoff.roles])+'</div></article>':'')+
    p.events.map(e=>'<article><strong>'+txt(when(e))+'</strong><div><b>'+txt(e.title)+'</b> <small>'+txt(e.type)+'</small>'+
      '<p>'+compact([[e.location,e.destination].filter(Boolean).join(' → '),e.vehicle,e.reference])+'</p>'+
      (e.clocks?'<p class="crew-zone">'+txt(e.clocks)+'</p>':'')+
      (e.notes?'<p class="crew-notes">'+txt(e.notes)+'</p>':'')+'</div></article>').join('')+
    (p.tasks.length?'<h3>Assigned tasks</h3>'+p.tasks.map(t=>'<article><strong>'+txt(t.due||'Time to confirm')+
      '</strong><div><b>'+txt(t.name)+'</b><p>'+txt(t.department)+'</p></div></article>').join(''):'');
}
function printPacket(p){
  return '<meta name="viewport" content="width=device-width,initial-scale=1"><style>'+
    '*{box-sizing:border-box}body{max-width:900px;margin:auto;padding:24px;color:#16314d;font:15px/1.45 Segoe UI,Arial,sans-serif;overflow-wrap:anywhere}'+
    'h1,h2,h3,p{margin:0 0 4px}h3{margin-top:18px}.crew-times{padding:10px 0;border-top:3px solid #08726a;margin-top:16px}'+
    'article{padding:10px 0;display:grid;grid-template-columns:minmax(120px,30%) 1fr;gap:12px;border-top:1px solid #a3bbd4;break-inside:avoid}'+
    '.crew-zone{color:#086355}.crew-notes{white-space:pre-line}small{text-transform:uppercase;color:#465f78}'+
    '@media(max-width:580px){article{display:block}}@media print{body{padding:0;font-size:10pt}h3{break-after:avoid}}</style>'+
    '<small>Personal itinerary · Revision '+p.revision+'</small><h1>'+txt(p.name)+'</h1><p>'+txt(p.role)+'</p>'+
    '<h2>'+txt(p.show)+'</h2><p>'+txt(p.venue)+'</p>'+itineraryHTML(p)+
    (!p.events.length&&!p.tasks.length&&(!p.handoff||p.handoff.direction==='out')?'<h3>All previous assignments for this show are withdrawn.</h3>':'');
}
function personalCalendar(show,m,p){
  // A unique UID namespace avoids collisions with the master calendar.
  return {id:show.id+'-crew-'+m.id,name:show.name,venue:p.venue,
    events:p.events.map(e=>({...e,people:m.name,notes:[e.notes,e.clocks].filter(Boolean).join('\n')}))};
}
const choices=(items,current)=>Object.entries(items).map(([id,label])=>'<option value="'+txt(id)+'" '+(id===current?'selected':'')+'>'+txt(label)+'</option>').join('');
function render(ctx,work){
  const {show,db}=ctx;
  if(!show){
    work.innerHTML='<h2>Crew &amp; packets</h2><p>Create a show or link a saved room to schedule the team.</p>';
    return;
  }
  const crew=show.roster||[],ui=ctx.ui.roster??={};
  const member=crew.find(m=>m.id===ui.current)||crew[0];
  const candidates=suggestions(show);
  const button=(act,title,cls='',attrs='')=>'<button type="button" class="'+cls+'" data-crew="'+act+'" '+attrs+'>'+txt(title)+'</button>';
  const roster=crew.map(m=>({m,p:packet(db,show,m)}));
  const p=roster.find(x=>x.m===member)?.p;
  const state=p=>p.changed?'Update ready':!p.issued?'Draft':p.acknowledged?'Acknowledged':'Receipt pending';
  const history=d=>d&&Number.isFinite(Date.parse(d))?new Date(d).toLocaleString():'';
  const summary=member?problems(member,p):[];
  const issueLabel=p?.issued?'Export again':'Issue & export R'+p?.revision;
  work.innerHTML=`<section class="roster">
    <div class="row roster-top"><div><h2>Crew &amp; packets</h2>
      <p>${crew.filter(m=>m.status==='accepted').length} of ${crew.length} accepted · ${roster.filter(x=>x.p.acknowledged).length} current receipts</p></div>
      <div class="row">${button('list','Roster CSV','',crew.length?'':'disabled')}
        ${button('calendar','Calendar')}${button('new','+ Crew member','primary')}</div>
    </div>
    ${candidates.length?'<div class="roster-import row"><span>'+candidates.length+' names from linked tasks, leads and the calendar</span>'+button('import','Review names','small')+'</div>':''}
    <div class="roster-grid"><div class="roster-team">
      ${crew.length?'<input type="search" data-lookup placeholder="Find a name or role" aria-label="Search crew">':''}
      ${roster.map(({m,p},i)=>`<button data-crew="member" data-id="${i}" aria-pressed="${m===member}">
        <strong>${txt(m.name)}</strong><small>${txt(m.role||'Crew')} · ${statusLabels[m.status]}</small>
        <span class="${problems(m,p).length?'roster-warn':'roster-ok'}">${state(p)}</span></button>`).join('')}
      ${!crew.length?'<p>Add a crew member, then select their schedule entries and tasks.</p>':''}
    </div><div class="roster-card">
    ${member?`<div class="row roster-top"><div><h3>${txt(member.name)}</h3><p>${txt([member.role,member.contact].filter(Boolean).join(' · '))}</p></div>
      ${button('edit','Edit & assign')}</div>
      <div class="roster-facts">
        <div><small>Availability</small><b>${availabilityLabels[member.availability]}</b>
          <p>${txt([stamp(member.from),stamp(member.to)].filter(Boolean).join(' – '))}</p></div>
        <div><small>Invitation</small><b>${statusLabels[member.status]}</b>
          <p>${txt(history(member.statusAt))}</p></div>
        <div><small>Packet R${p.revision}</small><b>${state(p)}</b>
          <p>${p.issued?txt(history(member.ackAt||member.issuedAt)):''}</p></div>
      </div>
      ${summary.length?'<p class="roster-warn">'+txt(summary.join(' · '))+'</p>':''}
      ${member.notes?'<p class="crew-notes">Private notes · '+txt(member.notes)+'</p>':''}
      ${member.history?.length?'<details><summary>Confirmation history</summary>'+
        [...member.history].reverse().map(h=>'<p>'+txt(history(h.date))+' · '+txt(h.action)+'</p>').join('')+'</details>':''}
      <div class="row roster-actions">${button('issue',issueLabel,'primary',p.events.length||p.tasks.length||p.handoff||member.issued?'':'disabled')}
        ${ctx.ics?button('ics','Personal ICS','',p.events.length?'':'disabled'):''}
        ${button('receipt','Record acknowledgment','',p.issued&&!p.acknowledged?'':'disabled')}</div>
      <p>Issue saves a printable HTML packet in Exports. Share it separately. Record acknowledgment when the person confirms this revision.</p>
      ${itineraryHTML(p)}`:`<h3>Build a personal itinerary</h3>
      <p>Combine each person’s flights, pickups, calls, meals, assignments and cut times. Track invitations and replies here. No messages are sent.</p>
      <p>Use the same full names in Calendar and in the linked room’s crew tasks.</p>`}
    </div></div><dialog class="roster-dialog" aria-labelledby="crew-heading"></dialog></section>`;
  const panel=work.querySelector('.roster'),dialog=panel.querySelector('dialog');
  if(crew.length){
    const lookup=panel.querySelector('[data-lookup]');
    lookup.oninput=()=>{
      ui.filter=lookup.value;
      for(const b of panel.querySelectorAll('[data-crew=member]'))b.hidden=!norm(b.textContent).includes(norm(lookup.value));
    };
    lookup.value=ui.filter||'';lookup.oninput();
  }
  function open(title,content,primary,submit){
    if(dialog.open)dialog.close();
    dialog.innerHTML=`<form><h2 id="crew-heading">${txt(title)}</h2>${content}
      <output role="alert"></output>
      <footer class="row"><button type="button" data-cancel>Cancel</button><button type="submit" class="primary">${txt(primary)}</button></footer></form>`;
    dialog.querySelector('[data-cancel]').onclick=()=>dialog.close();
    const form=dialog.querySelector('form');
    form.onsubmit=event=>{
      event.preventDefault();
      try{submit(new FormData(form))}catch(error){form.querySelector('output').textContent=error.message}
    };
    dialog.showModal();dialog.scrollTop=0;
    return form;
  }
  function save(msg,id){
    if(dialog.open)dialog.close();
    if(id){ui.current=id;ui.filter=''}
    db.warehouseZone??=warehouse(db);
    ctx.save(msg);
  }
  const blanks=()=>({id:ctx.uid(),name:'',availability:'unknown',status:'pending',general:true});
  function edit(old){
    const m=old||blanks();
    const events=[...show.events].sort((a,b)=>a.start.localeCompare(b.start));
    const tasks=linkedTasks(show);
    const field=(key,label,type='text')=>`<label>${label}<input type="${type}" name="${key}" value="${txt(m[key])}" maxlength="200" ${key==='name'?'required autofocus':''}></label>`;
    const checks=(rows,key,title,has)=>rows.map((r,i)=>`<label class="roster-check">
      <input type="checkbox" name="${key}" value="${i}" ${has(r)?'checked':''}>${txt(title(r))}</label>`).join('');
    const form=open(old?'Edit crew assignment':'Add crew member',`
      <div class="roster-fields">
        ${field('name','Full name')}${field('role','Role or department')}
        ${field('contact','Phone or email')}
        <label>Invitation status<select name="status">${choices(statusLabels,m.status)}</select></label>
        <label>Availability<select name="availability">${choices(availabilityLabels,m.availability)}</select></label>
        ${field('notes','Private notes')}
        ${field('from','Available from','datetime-local')}${field('to','Available until','datetime-local')}
      </div>
      <p>Availability uses ${txt(warehouse(db))} warehouse time. Leave either boundary blank for an open window. Invitation status records your own outreach.</p>
      <h3>Schedule assignments</h3>
      <label class="roster-check"><input name="general" type="checkbox" ${m.general!==false?'checked':''}>Include unassigned calls, meals, cuts and show times</label>
      ${events.length?'<p>Check an entry to add this person by name in Calendar. Once named, it is no longer shared with everyone.</p><div class="roster-picks">'+
        checks(events,'events',e=>when(e)+' · '+e.title,e=>includes(e.people,m.name))+'</div>':'<p>Add entries from Calendar to assign work and travel.</p>'}
      <h3>Linked room tasks</h3>
      ${tasks.length?'<div class="roster-picks">'+checks(tasks,'tasks',t=>[t.name,t.due].filter(Boolean).join(' · '),
        t=>m.taskIds?m.taskIds.includes(t.id):includes(t.who,m.name))+'</div><p>Task selections affect this itinerary only. The linked room stays unchanged.</p>':
        '<p>Link a saved room with crew tasks or refresh the booking to import them.</p>'}
      ${old?button('remove','Remove crew member','danger'):''}`,'Save member',data=>{
      const value=k=>clean(data.get(k));
      const next={...m,name:value('name'),role:value('role'),contact:value('contact'),notes:value('notes'),
        status:value('status'),availability:value('availability'),from:value('from'),to:value('to'),general:data.has('general')};
      if(tasks.length){
        const selected=new Set(data.getAll('tasks').map(i=>tasks[i].id));
        const chosen=tasks.filter(t=>selected.has(t.id)||(!old&&includes(t.who,next.name))).map(t=>t.id);
        const automatic=tasks.filter(t=>includes(t.who,next.name)).map(t=>t.id);
        if(JSON.stringify(chosen)===JSON.stringify(automatic))delete next.taskIds;
        else next.taskIds=chosen;
      }
      assign(show,next,old,new Set(data.getAll('events').map(i=>events[i].id)));
      save('Crew assignment saved.',m.id);
    });
    if(old)form.querySelector('[data-crew=remove]').onclick=()=>open('Remove crew member?',
      '<p>Remove '+txt(m.name)+' and their assignments from this booking? The saved room is unchanged. Any entries left without names may become shared.</p>',
      'Remove',()=>{assign(show,null,m);save('Crew member removed.')});
  }
  panel.onclick=async event=>{
    const b=event.target.closest('[data-crew]');
    if(!b||b.closest('dialog'))return;
    switch(b.dataset.crew){
      case 'calendar':return ctx.go('calendar');
      case 'new':return edit();
      case 'edit':return edit(member);
      case 'member':ui.current=crew[b.dataset.id].id;return render(ctx,work);
      case 'import':return open('Review crew names','<p>Keep only individual crew members. Review shared contacts and department names before adding.</p>'+
        candidates.map((c,i)=>`<label class="roster-check"><input type="checkbox" name="names" value="${i}" checked>${txt(c.name)} · ${txt(c.role||'Crew')}</label>`).join(''),'Add selected',data=>{
          const rows=data.getAll('names').map(i=>({...blanks(),...candidates[i]}));
          if(!rows.length)throw Error('Choose a crew member.');
          rows.forEach(validatePerson);
          (show.roster??=[]).push(...rows);save('Crew added. Review invitations and availability.',rows[0].id);
        });
      case 'receipt':return open('Confirm acknowledgment','<p>'+txt(member.name)+' confirmed receipt of revision '+p.revision+'?</p>',
        'Record acknowledgment',()=>{acknowledge(db,show,member);save('Receipt recorded.')});
      case 'ics':case 'issue':{
        const slug=Array.from(clean(member.name).replace(/[^\p{L}\p{N}]+/gu,'-')).slice(0,58).join('')||'crew';
        b.disabled=true;
        try{
          if(b.dataset.crew==='ics'){
            const calendar=ctx.ics(personalCalendar(show,member,p),new Date(),db);
            await ctx.download('Crew-'+slug+'-R'+p.revision+'.ics',new Blob([calendar],{type:'text/calendar'}));
            return;
          }
          const file=await ctx.download('Crew-'+slug+'-R'+p.revision+'.html',new Blob([printPacket(p)],{type:'text/html'}));
          if(!file)return;
          if(ctx.show!==show||!show.roster.includes(member)||packet(db,show,member).snapshot!==p.snapshot){
            ctx.toast('Exported an older copy. Review changes and issue the current packet.');return;
          }
          issue(member,p);save('Saved '+file+' in Exports. Share it with '+member.name+'.');
        }catch(error){ctx.toast(error.message)}
        finally{b.disabled=false}
        break;
      }
      case 'list':return ctx.csv('Crew-confirmations.csv',[['Name','Role','Contact','Invitation','Status changed','Availability','From','To','Warehouse','Revision','Packet','Acknowledged','Issues'],
        ...roster.map(({m,p})=>[m.name,m.role,m.contact,statusLabels[m.status],m.statusAt,availabilityLabels[m.availability],m.from,m.to,p.warehouse,p.revision,state(p),p.acknowledged?m.ackAt:'',problems(m,p).join(', ')])]);
    }
  };
}
function review(ctx,work){
  const demo={id:'roster-test',name:'QA',events:[{id:'call',type:'call',title:'Call',start:'2027-03-21T13:00',end:'2027-03-21T13:00'}]};
  const test={...ctx,show:demo,ui:{},db:{shows:[demo],warehouseZone:'America/Chicago'},save:()=>render(test,work)};
  try{
    render(test,work);
    work.querySelector('[data-crew=new]').click();
    const form=work.querySelector('form');
    form.elements.name.value='Crew 1';form.elements.status.value='accepted';form.elements.availability.value='available';
    form.requestSubmit();
    const m=demo.roster?.[0];
    if(!m||packet(test.db,demo,m).events.length!==1)throw Error('Crew assignment failed.');
    issue(m,packet(test.db,demo,m));acknowledge(test.db,demo,m);
    demo.events[0].start=demo.events[0].end='2027-03-21T14:00';
    const next=packet(test.db,demo,m);
    if(!next.changed||next.acknowledged||next.revision!==2)throw Error('Crew revision failed.');
    return true;
  }finally{render(ctx,work)}
}
const api={warehouse,venue,instant,convert,utc,at,airportCode,airport,zoneList,clocks,formatter,validate,suggestions,fieldCalls,packet,assign,issue,acknowledge,issues,printPacket,personalCalendar,render,review};
root.TSAVRoster=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
