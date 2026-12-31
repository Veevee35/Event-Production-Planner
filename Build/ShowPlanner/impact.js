// One projection of room and booking facts, with one-way dependencies.
// Only revision signatures, totals and decisions persist. Prices, approvals,
// original device states and guest names remain in their owning records.
(function(root){
'use strict';
const e=s=>String(s??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const arr=x=>Array.isArray(x)?x:[];
const clone=x=>JSON.parse(JSON.stringify(x));
const usd=n=>n.toLocaleString('en-US',{style:'currency',currency:'USD'});
const defs={
  site:['Venue & layout','floor','history','Confirm boundaries, access, dimensions and the set-out origin.','seating stage sound video lights cable access'],
  stage:['Stage & scenery','analysis','history','Verify positions, stairs, working clearances and sightlines.','rig sound video lights cable seating pull'],
  seating:['Seating','floor','history','Check guest exceptions, exits, sightlines and the count.','pull sheets'],
  video:['Video & LED','cable','network','Review processor mapping, data capacity and display crops.','power rig cable network pull timeline'],
  lights:['Lighting','power','history','Check fixture modes, venue channel reservations and aim.','power rig cable network pull timeline'],
  sound:['Audio','coverage','returns','Check coverage, mix-minus and speaker delays.','pa power cable network pull timeline'],
  pa:['PA loads','pa','history','Verify cabinet weights, picks and amplifier requirements.','rig power pull'],
  rig:['Rigging','rigging','history','Recheck point limits, motor loads and suspension information.','cable engineering pull'],
  cable:['Cable paths','cable','labels','Check lengths, ports, branches and end labels.','engineering pull labels network'],
  power:['Power','power','outage','Review branch loads, feeds and the devices that lose power.','cable engineering pull'],
  engineering:['Engineering','engineering','ready','Review measured inputs, calculation flags and verification notes.','sheets'],
  timeline:['Show control','analysis','history','Check media, fixed starts, lighting cues and recorded moves.','checks sheets'],
  network:['Signal routing','cable','network','Check port loads, comms, guest returns and redundancy.','labels checks'],
  labels:['Labels & racks','crew','labels','Recheck terminations and reprint only changed labels.','checks sheets'],
  access:['Venue access','truck','access','Confirm doors, turn space and the dock route for the largest case.','trucks'],
  pull:['Equipment','inventory','inventory','Match saved quantities, overrides and across-show stock.','rentals packing budget'],
  rentals:['Outside gear','','rentals','Resolve shortages, vendor commitments and pickup windows.','orders packing budget'],
  orders:['Orders','','orders','Confirm receiving, returns and outstanding vendor costs.','actuals'],
  packing:['Packing','truck','picking','Verify tags, kit contents, case assignments and pick order.','trucks sheets'],
  trucks:['Trucks & docks','truck','fleet','Review truck loads, axle distribution, bay times and driver slips.','crew budget sheets'],
  dates:['Schedule','','calendar','Verify dates, time zones, flights and vehicle availability.','crew trucks pull budget'],
  crew:['Crew','','roster','Review assignments, travel, confirmations and call times.','budget sheets labor'],
  tasks:['Tasks','crew','ready','Check responsibility and prerequisites for each task.','sheets'],
  checks:['Line checks','crew','trace','Retest affected paths before dispatch.','dispatch'],
  sheets:['Crew paperwork','crew','sheets','Reissue affected packets and collect new receipts.','dispatch'],
  budget:['Budget','','budget','Compare linked quantities, labor, rates and rental totals.','proposal actuals'],
  client:['Customer & vendors','','contacts','Confirm account, terms and vendor contact information.','proposal orders'],
  proposal:['Proposal','','proposals','Review tiers, options and approved scope before sending.','approval'],
  approval:['Client review','','server','Verify the latest client response against the design and price.','changes invoice'],
  changes:['Change orders','','changes','Reprice changed scope. Keep approved changes separate.','invoice actuals sheets'],
  labor:['Timecards','','timecards','Match every technician to actual hours or a documented exception.','invoice actuals'],
  invoice:['Invoices','','invoices','Confirm charges, receipts, due dates and outstanding balance.','actuals'],
  dispatch:['Departure','','ready','Clear outstanding readiness checks and brief the leads.',''],
  actuals:['Closeout','','report','Reconcile receipts, labor, service and actual profit.','']
};
// A deterministic change detector, never an authentication or approval token.
function digest(value){
  let a=2166136261,b=5381;
  const data=JSON.stringify(value,(_,v)=>{
    if(!v||typeof v!=='object'||Array.isArray(v))return v;
    const sorted=Object.create(null);
    for(const k of Object.keys(v).sort())sorted[k]=v[k];
    return sorted;
  })||'';
  for(let i=0;i<data.length;i++){const c=data.charCodeAt(i);a=Math.imul(a^c,16777619);b=Math.imul(b,33)^c}
  return data.length+'-'+(a>>>0).toString(36)+'-'+(b>>>0).toString(36);
}
const fact=(data,detail='')=>({rev:digest(data),detail:String(detail).slice(0,200)});
function category(d){
  const kind=[d.category,d.key].join(' ').toLowerCase();
  if(d.rig||/truss|rigging|motor/.test(kind))return 'rig';
  if(/video|led wall|panel:|screen|camera|switcher|projection/.test(kind))return 'video';
  if(/lighting|fixture|laser|light:/.test(kind))return 'lights';
  if(/audio|speaker|pa:|amplifier/.test(kind))return 'sound';
  if(/furniture|audience|seat/.test(kind))return 'seating';
  if(/venue|building/.test(kind))return 'site';
  if(/power|distro/.test(kind))return 'power';
  if(/cable|signal/.test(kind))return 'cable';
  return 'stage';
}
function room(ctx,payload={}){
  const s=ctx.state||{},r=payload.revisions||{},by={},devices=ctx.scene?.devices||[];
  for(const d of devices)(by[category(d)]??=[]).push(d);
  for(const rows of Object.values(by))rows.sort((a,b)=>String(a.id).localeCompare(String(b.id)));
  const facts={};
  function group(k,data,label){
    const list=by[k]||[],count=list.reduce((n,x)=>n+Number(x.qty??1),0);
    facts[k]=fact([list,data],label||count+' units / '+list.length+' records');
  }
  group('site',[ctx.scene?.room,r.settings]);
  group('stage',[s.analysis,s.designChecks,r.builder]);
  group('sound',[s.coverage,s.engineering?.speakers,s.engineering?.zones,s.engineering?.listening]);
  group('pa',s.pa);
  group('lights',[r.lighting,r.houseLights]);
  group('video',[s.led,s.nova,payload.checks?.inputs]);
  group('rig',[s.rigging,s.engineering?.rigs]);
  group('seating',s.floor,arr(s.floor?.places).filter(x=>x.guest).length+' assignments');
  group('power',[s.power,s.engineering?.circuits],arr(s.power?.services).length+' services');
  group('cable',[s.cable,s.engineering?.routes],arr(s.cable?.runs).length+' runs');
  group('engineering',s.engineering);
  group('timeline',[r.timeline,payload.checks?.media]);
  group('pull',s.inventory);
  group('packing',s.truck,arr(s.truck?.cases).length+' cases');
  group('tasks',[s.crew?.tasks,s.crew?.leads],arr(s.crew?.tasks).length+' tasks');
  return facts;
}
function projection(db,s){
  const p=s.production||{},facts={...p.model},l=s.logistics||{},f=s.fieldbook||{};
  const lines=arr(s.items),keys=new Set(lines.map(x=>x.key));
  const members=arr(s.roster);
  const ids=new Set([s.clientId,...arr(s.vendorIds)]);
  const set=(key,values,label)=>{facts[key]=fact([facts[key]?.rev,values],label||facts[key]?.detail||'')};
  set('site',[s.project,s.identity,s.venue],s.venue);
  set('dates',[s.start,s.end,s.events,db.warehouseZone,s.zone,s.venueZone],arr(s.events).length+' entries');
  set('crew',[members,p.leads,s.crew],members.length+' people');
  set('tasks',p.tasks,arr(p.tasks).filter(t=>!t.done).length+' open tasks');
  set('client',[s.name,s.clientId,s.vendorIds,arr(db.contacts).filter(c=>ids.has(c.id))]);
  set('access',f.access);
  set('trucks',[s.fleet?.loads,s.fleet?.trucks,s.fleet?.vehicles,s.fleet?.legs,s.fleet?.extras,s.fleet?.order,l.docks,l.transfers,
    arr(s.events).filter(x=>x.type==='truck')],arr(l.docks).length+' bay appointments');
  set('packing',[p.cases,s.seals,s.kits,s.fleet?.cases,s.picks,s.pickDestinations,arr(db.assets).filter(x=>x.showId===s.id),l.usage]);
  set('labels',[p.cables,f.looms,f.racks,s.thermal,s.labels,db.tapeProfiles],arr(p.cables).length+' cables');
  set('network',[s.network,f.returns,f.stations,f.comms,f.dependencies,f.outage,f.lipsync]);
  set('power',[p.power,p.field?.loads,p.field?.panels]);
  set('checks',[s.trace,s.fleet?.lines,s.fleet?.tests,p.checks,p.audit,p.routes]);
  set('rentals',[s.rentals,s.crossRentals]);
  set('orders',[s.orders,s.vendorBills,arr(db.orders).filter(o=>o.showId===s.id)]);
  set('pull',[lines,l.holds,arr(db.stock).filter(x=>keys.has(x.key)),arr(db.assets).filter(x=>keys.has(x.key)).map(x=>[x.id,x.condition,x.showId]),
    arr(db.shows).filter(x=>x.id!==s.id&&s.start&&x.start&&x.end>s.start&&x.start<s.end).map(x=>[x,arr(x.items).filter(i=>keys.has(i.key))])
    .filter(([,items])=>items.length).map(([x,items])=>[x.id,x.start,x.end,items,x.logistics?.holds,x.rentals])],
    lines.reduce((n,x)=>n+x.qty,0)+' units / '+lines.length+' lines');
  // Preserve pre-upgrade signatures for bookings using the default day factors.
  set('budget',[s.budget,l.rates,l.days,db.rates,...(l.factors?[l.factors]:[])],arr(s.budget?.lines).length+' cost lines');
  set('proposal',s.proposal);
  set('approval',[s.portal?.quote,s.portal?.reviews],s.portal?.quote?.stage);
  set('labor',s.timecards,arr(s.timecards).length+' shifts');
  set('invoice',s.invoices,arr(s.invoices).length+' invoices');
  set('changes',[s.changes,s.changeOrders]);
  set('actuals',[s.actuals,s.closeoutChecks,s.incidents,l.claims,arr(db.tickets).filter(t=>t.showId===s.id)]);
  // Catch newly introduced fields even when an older projection does not
  // understand their department yet. Ignore the review log itself.
  const {impact,production,stamp,...owned}=s;
  const known=new Set('id name venue start end venueZone project identity items events roster logistics production tasks clientId vendorIds orders rentals proposal changeOrders originalEstimate budget actuals timecards closeoutChecks invoices portal vendorBills fieldbook network sheets seals fleet picks pickDestinations incidents trace labels thermal'.split(' '));
  set('dispatch',[Object.fromEntries(Object.entries(owned).filter(([k])=>!known.has(k))),production?.truck,stamp,s.sheets]);
  return facts;
}
function compare(before,after){
  const roots=[],affected=new Map();
  const source=before||{};
  for(const key of Object.keys(defs)){
    const prior=source[key],next=after[key];
    if(prior?.rev===next?.rev)continue;
    roots.push({key,from:prior?.detail||'',to:next?.detail||''});
    const queue=[[key]],seen=new Set([key]);
    while(queue.length){
      const path=queue.shift();
      for(const child of defs[path.at(-1)][4].split(' ').filter(Boolean)){
        if(seen.has(child))continue;
        seen.add(child);
        const route=[...path,child];queue.push(route);
        if(!affected.has(child))affected.set(child,[]);
        affected.get(child).push(route);
      }
    }
  }
  return {roots,affected};
}
const title=k=>defs[k]?.[0]||'Review';
const description=k=>defs[k]?.[3]||'';
const remembered=new WeakMap();
function prime(db){
  const initial=new Map();
  for(const s of db.shows)if(!s.impact)initial.set(s.id,projection(db,s));
  remembered.set(db,initial);
}
function track(db){
  const refs=remembered.get(db);
  for(const s of db.shows){
    if(s.impact)continue;
    const previous=refs?.get(s.id),current=projection(db,s);
    if(previous&&!compare(previous,current).roots.length)continue;
    s.impact={version:1,reference:previous||current,history:[]};
  }
}
function verifyFacts(facts){
  if(!facts||typeof facts!=='object'||Array.isArray(facts)||Object.entries(facts).some(([key,v])=>
    !Object.hasOwn(defs,key)||typeof v?.rev!=='string'||v.rev.length>80||typeof v.detail!=='string'||v.detail.length>200))
    throw Error('Invalid project revision. Restore a complete backup.');
}
function validate(db){
  for(const s of db.shows){
    if(s.production?.model)verifyFacts(s.production.model);
    if(!s.impact)continue;
    const x=s.impact;
    verifyFacts(x.reference);
    if(x.version!==1||!Array.isArray(x.history)||x.history.length>50||x.history.some(h=>
      !h||typeof h.at!=='string'||typeof h.by!=='string'||typeof h.note!=='string'||!Array.isArray(h.areas)||
      h.areas.some(k=>!Object.hasOwn(defs,k))))throw Error('Check the project decision history.');
  }
}
function review(db,s){
  const now=projection(db,s),base=s.impact?.reference||remembered.get(db)?.get(s.id)||now;
  return {...compare(base,now),now};
}
function approve(db,s,current,by,note,at=new Date().toISOString()){
  if(!by?.trim()||!note?.trim())throw Error('Enter the reviewer and decision.');
  if(digest(current)!==digest(projection(db,s)))throw Error('The project changed during review. Reopen Change impact.');
  const areas=review(db,s).roots.map(x=>x.key);
  s.impact={version:1,reference:current,history:[{at,by:by.trim().slice(0,100),note:note.trim().slice(0,800),areas},...arr(s.impact?.history)].slice(0,50)};
}
function issues(db,s){
  const result=[],r=review(db,s);
  if(r.roots.length)result.push(r.roots.map(v=>title(v.key)).join(', ')+' changed. Review '+r.affected.size+' downstream areas.');
  if(s.portal?.quote?.stage==='Changes requested')result.push('The client requested a change. Review the server inbox.');
  if(s.portal?.quote?.stage==='Approved'&&root.TSAVServer?.approved&&!root.TSAVServer.approved(s))result.push('Client approval needs review after a change.');
  return result;
}
function costs(db,s,uid){
  const old=arr(s.budget?.lines),names=new Map(db.stock.map(p=>[p.key,p.name]));
  const previous=new Map(old.filter(l=>l.origin).map(l=>[l.origin+'/'+l.ref,l]));
  const remain=old.filter(l=>l.origin!=='gear'&&l.origin!=='people');
  const input=(origin,ref,name,qty,category)=>{
    const prior=previous.get(origin+'/'+ref);
    return {id:prior?.id||uid(),rate:0,hours:8,ot:0,factor:1.5,...prior,origin,ref,name,qty,category};
  };
  const items=Array.from(root.TSAVBooking.linesFor(s).values()).filter(i=>i.qty>i.ordered&&names.has(i.key));
  const incoming=[...items.map(i=>input('gear',i.key,names.get(i.key),i.qty-i.ordered,'Equipment')),
    ...arr(s.roster).map(m=>input('people',m.id,m.name,1,'Labor'))];
  const budget={...s.budget,revenue:s.budget?.revenue||0,lines:[...remain,...incoming]};
  const a=root.TSAVOperations.summary(db,s),b=root.TSAVOperations.summary(db,{...s,budget});
  const changed=digest(old)!==digest(budget.lines);
  return {budget,changed,old:a.cost,estimate:b.cost,unpriced:b.all.filter(x=>x.amount===0&&x.qty).map(x=>x.name),
    removed:old.filter(x=>['gear','people'].includes(x.origin)&&!incoming.some(y=>y.origin===x.origin&&x.ref===y.ref)).map(x=>x.name)};
}
function describe(r){
  const rows=[];
  for(const change of r.roots){
    const {key,from,to}=change;
    rows.push([title(key),from&&to&&from!==to?from+' → '+to:to||'Details changed','Direct',description(key)]);
  }
  for(const [key,paths] of r.affected)rows.push([title(key),paths.map(p=>p.map(title).join(' → ')).join(' / '),'Downstream',description(key)]);
  return rows;
}
function summary(r){
  return '<div class="im-roots">'+r.roots.map(x=>'<span>'+e(title(x.key))+(x.from&&x.to&&x.from!==x.to?' · '+e(x.from)+' → '+e(x.to):'')+'</span>').join('')+'</div>';
}
function pathList(r,roomOnly=false){
  if(!r.roots.length)return '<p class="muted">No changes since the reference. Unresolved findings remain in Readiness.</p>';
  const all=new Set([...r.roots.map(x=>x.key),...r.affected.keys()]);
  return summary(r)+'<div class="im-cards">'+[...all].map(key=>{
    const paths=r.affected.get(key)||[],page=defs[key][roomOnly?1:2];
    return '<article><div class="row"><strong>'+e(title(key))+'</strong>'+(page?'<button class="small" data-im-go="'+page+'">Open</button>':'<small>Operations</small>')+'</div>'+
      '<div>'+e(description(key))+'</div>'+(paths.length?'<details><summary>'+paths.length+' incoming changes</summary>'+
        paths.map(p=>'<p>'+p.map(title).map(e).join(' → ')+'</p>').join('')+'</details>':'<small>Direct change</small>')+'</article>';
  }).join('')+'</div>';
}
function costNote(p){
  return '<p>Estimated cost '+usd(p.old)+' → <b>'+usd(p.estimate)+'</b> after quantity sync. Existing rates, hours and manual lines remain. New rates start at zero. Review duplicates against manual costs.</p>'+
    (p.removed.length?'<p>Removes imported lines for '+e(p.removed.join(', '))+'.</p>':'')+
    (p.unpriced.length?'<p class="im-alert">Review zero costs for '+e(p.unpriced.join(', '))+'.</p>':'');
}
function preview(db,before,after){
  const result=compare(projection(db,before),projection(db,after));
  const calc=costs(db,after,()=>''),warnings=Object.entries(after.production?.audit||{}).flatMap(([k,v])=>v.map(x=>k+' / '+x));
  return '<section class="im-preview"><h3>Review changes before linking</h3>'+summary(result)+
    '<details><summary>'+result.affected.size+' downstream areas · '+warnings.length+' design findings</summary>'+
    [...result.affected].map(([key])=>'<p><b>'+e(title(key))+'</b> · '+e(description(key))+'</p>').join('')+
    warnings.map(x=>'<p class="im-alert">'+e(x)+'</p>').join('')+'</details>'+costNote(calc)+
    (calc.changed?'<label class="ops-check"><input type="checkbox" name="syncLinked"> Update equipment and labor costs with this link</label>':'')+
    '<p>Review affected documents in Change impact. This does not send, reissue or approve anything.</p></section>';
}
function render(ctx,work){
  const {db,show:s}=ctx;
  if(!s){work.innerHTML='<h2>Change impact</h2><p>Create or link a booking first.</p>';return}
  const r=review(db,s),calc=costs(db,s,ctx.uid);
  const current=ctx.projects?.find(x=>x.name===s.project);
  const stale=s.project&&(!current||s.stamp!==current.stamp);
  const issues=root.TSAVOperations.readiness(db,s,ctx.projects).filter(g=>g.items.length&&g.page!=='impact');
  const history=arr(s.impact?.history);
  work.innerHTML='<div class="im"><div class="op-title"><div><h2>Change impact</h2><p>'+e(s.name)+' · '+r.roots.length+' changes · '+r.affected.size+' affected areas</p></div><div class="row">'+
    '<button data-im="csv">Export review</button><button data-im-go="ready">Readiness</button><button class="primary" data-im="accept" '+(stale?'disabled':'')+'>Record review</button></div></div>'+
    (stale?'<p class="im-alert">This booking is using the previous room snapshot. Open the original workstation and <button data-im="refresh">Refresh gear</button> to compare the latest saved design.</p>':'')+
    '<div class="im-pair"><article class="op-card"><h3>Cost of current equipment and crew</h3>'+costNote(calc)+
    '<button data-im="price" '+(!calc.changed||stale?'disabled':'')+'>Review cost update</button></article>'+
    '<article class="op-card"><h3>Open findings</h3><p>Recording a review leaves these checks open. Open the department to resolve them.</p><div class="row">'+
    (issues.map(g=>'<button class="small" data-im-go="'+e(g.page)+'">'+e(g.title)+' · '+g.items.length+'</button>').join('')||'No open findings.')+'</div></article></div>'+
    '<h3>From the last reviewed project</h3>'+pathList(r)+
    '<details class="im-history"><summary>Decision history · '+history.length+'</summary>'+
      history.map(x=>'<article><strong>'+e(x.by)+'</strong> · '+e(x.at)+'<p>'+e(x.note)+'</p><small>'+e(x.areas.map(title).join(', '))+'</small></article>').join('')+'</details></div>';
  work.onclick=ev=>{
    const b=ev.target.closest('button');if(!b)return;
    if(b.dataset.imGo)return ctx.go(b.dataset.imGo);
    if(b.dataset.im==='refresh')return ctx.refresh();
    if(b.dataset.im==='csv')return ctx.csv('Change-impact.csv',[['Area','Change or dependency','Origin','Next check'],...describe(r),
      ...issues.flatMap(g=>g.items.map(item=>[g.title,item,'Open','Review before departure']))]);
    if(b.dataset.im==='price')return ctx.confirmAction('Refresh imported costs?',usd(calc.old)+' to '+usd(calc.estimate)+'. Replace imported equipment and labor quantities using the current booking. Review all zero rates.',()=>{
      if(ctx.show!==s||digest(projection(db,s))!==digest(r.now))return ctx.toast('Review the newer booking before applying costs.');
      s.budget=calc.budget;ctx.save('Budget updated. Review pricing before issuing a proposal.');
    },'Update costs');
    if(b.dataset.im==='accept')ctx.openDialog('Record project review','<p>Start a new reference for this booking. This leaves open findings, issued paperwork, approval requests and invoices unchanged.</p>'+
      '<label>Reviewer<input name="by" required maxlength="100"></label><label>Decision and outstanding actions<textarea name="note" required maxlength="800"></textarea></label>','Record review',v=>{
        if(s!==ctx.show)throw Error('Reopen the current booking.');
        approve(db,s,r.now,v.by,v.note);document.getElementById('modal').close();ctx.save('Review recorded.');
      });
  };
}
const planner={
  render(el,ctx){
    const now=room(ctx),ref=ctx.state.impact?.reference;
    const r=compare(ref,now);
    el.innerHTML='<div class="im"><div class="spread"><div><h1>Change impact</h1><p class="muted">'+
      (ref?'Compared with '+e(ctx.state.impact.at):'Initial review of the room. Set a reference before editing.')+'</p></div>'+
      '<div class="row"><button data-im="export">Review CSV</button><button data-im="ops">Open Operations</button><button data-im="ref" class="primary">Set room reference</button></div></div>'+
      '<p>Save the room, then use <b>Refresh gear</b> on the linked booking to review the equipment and cost changes. This local reference tracks the room independently from the booking.</p>'+
      pathList(r,true)+'</div>';
    el.onclick=ev=>{
      const b=ev.target.closest('button');if(!b)return;
      if(b.dataset.imGo)return ctx.go(b.dataset.imGo);
      if(b.dataset.im==='ops')return ctx.field('impact');
      if(b.dataset.im==='export')return ctx.csv('Room-impact.csv',[['Area','Change or dependency','Origin','Next check'],...describe(r)]);
      if(b.dataset.im==='ref'){
        ctx.state.impact={at:new Date().toISOString(),reference:now};
        ctx.save();ctx.go('impact');ctx.toast('Room reference updated. Save the room to keep it.');
      }
    };
    return ()=>{el.onclick=null};
  },
  review(el){
    const r=compare({}, {video:fact(1)});
    if(!el.querySelector('[data-im="ref"]')||!['power','rig','packing','rentals','invoice','sheets'].every(k=>r.affected.has(k)))throw Error('Project dependencies failed.');
    console.log('TSAV_IMPACT_PASS linked departments');
  }
};
const api={room,projection,prime,track,review,issues,compare,approve,validate,preview,costs,describe,planner,render};
root.TSAVImpact=api;
if(typeof module!=='undefined')module.exports=api;
})(typeof window==='undefined'?globalThis:window);
