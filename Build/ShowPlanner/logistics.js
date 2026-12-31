// Show Operations. All schedule stamps in these ledgers are warehouse wall times.
// Use the same booking stock, crew, checkout history and post-show actuals throughout.
(function(root){
'use strict';
const B=root.TSAVBooking||require('./booking.js');
const R=root.TSAVRoster||require('./roster.js');
const C=root.TSAVCalendar||require('./calendar.js');
const need=(v,m)=>{if(!v)throw Error(m)};
const uid=()=>root.crypto.randomUUID();
const rows=v=>Array.isArray(v)?v:[];
const get=(list,id)=>rows(list).find(x=>x.id===id);
const trim=v=>String(v??'').trim();
const norm=v=>trim(v).replace(/\s+/g,' ').toLowerCase();
const named=v=>typeof v==='string'&&!!trim(v)&&v.length<=500&&!v.includes('\0');
const pos=v=>Number.isSafeInteger(v)&&v>0&&v<=1e7;
const whole=v=>v===0||pos(v);
const currency=v=>Number.isFinite(v)&&v>=0&&v<=1e9;
const round=v=>Math.round(v*100)/100;
const sum=values=>round(values.reduce((a,b)=>a+b,0));
const money=n=>new Intl.NumberFormat('en-US',{style:'currency',currency:'USD'}).format(n);
const stamp=t=>typeof t==='string'&&/^[1-9]\d{3}-\d\d-\d\dT\d\d:\d\d$/.test(t)&&Number.isFinite(Date.parse(t+'Z'))&&new Date(t+'Z').toISOString().slice(0,16)===t;
const shift=(t,n)=>new Date(Date.parse(t+'Z')+n*60000).toISOString().slice(0,16);
const date=t=>t.slice(0,10);
const time=t=>String(t||'').replace('T',' ');
const overlaps=(a,b)=>a.start<b.end&&b.start<a.end;
const stock=(db,key)=>db.stock.find(p=>p.key===key);
const byKey=(list,key)=>rows(list).find(p=>p.key===key);
const upsert=(list,key,row)=>[...rows(list).filter(x=>x[key]!==row[key]),row];
const reports=s=>s?.logistics||{};
const ledger=s=>s.logistics??={};
const types={show:100,prep:50,travel:0,dark:0};
const parts=(x)=>trim(x).split(/[,;\n]/).map(trim).filter(Boolean);
const includes=(list,name)=>parts(list).some(n=>norm(n)===norm(name));
const replaceName=(list,old,next)=>{
  const found=new Map();
  for(const n of parts(list)){
    const v=norm(n)===norm(old)?next:n;
    found.set(norm(v),v);
  }
  return [...found.values()].join(', ');
};
const cases=s=>[...rows(s.production?.cases),...rows(s.fleet?.extras)];
const choiceName=(db,s,t)=>t.kind==='case'?cases(s).find(c=>c.key===t.key)?.name:stock(db,t.key)?.name;
const availableFor=(s,t)=>t.kind==='case'?(cases(s).some(c=>c.key===t.key)?1:0):B.demandOf(B.linesFor(s).get(t.key));
function transferCheck(t){
  need(['case','product'].includes(t.kind)&&[t.key,t.from,t.to,t.releaseBy,t.receiveBy].every(named)&&norm(t.from)!==norm(t.to),
    'Choose equipment, two different rooms and both leads.');
  need(pos(t.qty)&&whole(t.travel)&&t.travel<=1440&&[t.start,t.release,t.call,t.end].every(stamp)&&
    t.start<t.release&&t.release<=t.call&&t.call<t.end,'Check room windows, travel and quantity.');
}
function transferNotes(s,t){
  transferCheck(t);
  const warnings=[],eta=shift(t.release,t.travel);
  if(eta>t.call)warnings.push('Earliest arrival '+time(eta)+' misses the '+t.to+' call at '+time(t.call)+'.');
  if(!s.start||t.start<s.start||t.end>s.end)warnings.push('Room use falls outside the gear hold.');
  const points=[];
  for(const row of [...rows(reports(s).transfers).filter(x=>x.id!==t.id),t]){
    if(row.key===t.key&&row.kind===t.kind&&overlaps(t,row))points.push([row.start,row.qty],[row.end,-row.qty]);
  }
  let peak=0,n=0;
  for(const [,q] of points.sort((a,b)=>a[0].localeCompare(b[0])||a[1]-b[1]))peak=Math.max(peak,n+=q);
  const pull=availableFor(s,t);
  if(peak>pull)warnings.push('Peak room use '+peak+' exceeds the confirmed pull of '+pull+'.');
  return warnings;
}

function dockCheck(d){
  need([d.site,d.bay,d.driver,d.vehicle].every(named)&&stamp(d.arrival)&&pos(d.duration)&&d.duration<=1440&&whole(d.clear)&&d.clear<=1440,
    'Enter a site, bay, vehicle, driver, arrival, working minutes and clearance.');
}
const dockWindow=d=>({start:d.arrival,end:shift(d.arrival,d.duration+d.clear)});
function appointments(db,s,d){
  dockCheck(d);
  const same=[],bays=new Map();
  for(const other of db.shows)for(const r of rows(reports(other).docks)){
    if(other.id===s.id&&r.id===d.id||norm(r.site)!==norm(d.site))continue;
    const bay=norm(r.bay),v={...dockWindow(r),show:other.name,vehicle:r.vehicle};
    if(!bays.has(bay))bays.set(bay,{bay:r.bay,slots:[]});
    bays.get(bay).slots.push(v);
    if(bay===norm(d.bay))same.push(v);
  }
  const window=dockWindow(d),clashes=same.filter(v=>overlaps(v,window));
  let next=d.arrival;
  for(const slot of same.sort((a,b)=>a.start.localeCompare(b.start))){
    if(overlaps(slot,dockWindow({...d,arrival:next})))next=slot.end;
  }
  const alternatives=[...bays.values()].filter(v=>norm(v.bay)!==norm(d.bay)&&!v.slots.some(t=>overlaps(t,window))).map(v=>v.bay);
  return {clashes,next,alternatives};
}
function dockNotes(db,s,d){
  const {clashes,next,alternatives}=appointments(db,s,d),trip=get(s.events,d.trip);
  const out=clashes.length?['Conflicts with '+clashes.map(v=>v.show+' / '+v.vehicle).join(', ')+'. Next opening '+time(next)+
    (alternatives.length?' or use '+alternatives.join(', '):'')+'.']:[];
  if(d.trip&&(!trip||trip.type!=='truck'||trip.vehicle&&trip.vehicle!==d.vehicle))out.push('Verify the linked truck run.');
  if(trip?.people&&!includes(trip.people,d.driver))out.push('Verify the dock driver against the linked crew assignment.');
  return out;
}

// Handoffs operate on a candidate so a rejected alternate never changes crew
// history or a personal itinerary. A saved room refresh can keep local overrides.
function handoff(db,s,from,to,when){
  const a=get(s.roster,from),b=get(s.roster,to);
  need(a&&b&&a!==b&&stamp(when),'Select two different roster members and a change time.');
  const next=structuredClone(s),old=get(next.roster,from),sub=get(next.roster,to);
  const events=[],tasks=[],roles=[],warnings=[];
  const beforeA=R.packet(db,s,a),beforeB=R.packet(db,s,b);
  if(b.status==='declined'||b.availability==='unavailable')warnings.push(b.name+' declined or is unavailable.');
  for(const event of next.events){
    if(event.start<when||['flight','rental'].includes(event.type)||!includes(event.people,a.name))continue;
    event.people=replaceName(event.people,a.name,b.name);
    events.push(event);
    if(b.from&&event.start<b.from||b.to&&(event.start>=b.to||event.end>b.to))warnings.push(event.title+' falls outside availability.');
  }
  const prior=new Set(beforeA.tasks.map(t=>t.id)),future=new Set(beforeB.tasks.map(t=>t.id));
  for(const t of rows(next.production?.tasks)){
    if(t.done||!prior.has(t.id)&&!includes(t.who,a.name))continue;
    if(includes(t.who,a.name)){
      t.handoffFrom??=t.who;
      t.who=replaceName(t.who,a.name,b.name);
    }
    tasks.push(t);prior.delete(t.id);future.add(t.id);
  }
  if(old.taskIds)old.taskIds=[...prior];
  if(sub.taskIds||tasks.some(t=>!includes(t.who,b.name)))sub.taskIds=[...future];
  for(const [role,l] of Object.entries(next.production?.leads||{}))if(includes(l.lead,a.name)){
    l.handoffFrom??=l.lead;
    l.lead=replaceName(l.lead,a.name,b.name);roles.push(role);
  }
  const moves=[];
  for(const dock of rows(next.logistics?.docks)){
    if(dock.arrival>=when&&includes(dock.driver,a.name)){
      dock.driver=replaceName(dock.driver,a.name,b.name);moves.push('dock/'+dock.id);
    }
  }
  for(const t of rows(next.logistics?.transfers)){
    let changed=false;
    for(const [tag,at] of [['releaseBy',t.release],['receiveBy',t.call]]){
      if(at<when||!includes(t[tag],a.name))continue;
      t[tag]=replaceName(t[tag],a.name,b.name);changed=true;
    }
    if(changed)moves.push('transfer/'+t.id);
  }
  for(const e of R.fieldCalls(db,next).filter(e=>moves.includes(e.id))){
    events.push(e);
    if(b.from&&e.start<b.from||b.to&&(e.start>=b.to||e.end>b.to))warnings.push(e.title+' falls outside availability.');
    for(const booking of db.shows)for(const other of booking===s?next.events:booking.events)
      if(includes(other.people,b.name)&&overlaps(other,e)&&!(booking===s&&next.logistics.docks?.some(d=>'dock/'+d.id===e.id&&d.trip===other.id)))
        warnings.push(e.title+' overlaps '+other.title+'.');
  }
  const ids=new Set(events.map(e=>e.id));
  for(const conflict of C.conflicts({...db,shows:upsert(db.shows,'id',next)})){
    if(conflict.resource==='crew'&&norm(conflict.name)===norm(b.name)&&conflict.rows.some(r=>r.show===next&&ids.has(r.event.id)))
      warnings.push(time(conflict.start)+' / '+conflict.rows.map(r=>r.show.name+' — '+r.event.title).join(' overlaps '));
  }
  need(events.length+tasks.length+roles.length,'No named calls, pending tasks or departments to transfer.');
  const detail={id:uid(),from,to,when,before:a.name,after:b.name,events:events.map(e=>time(e.start)+' / '+e.title),
    tasks:tasks.map(t=>t.name),roles};
  const info='Handoff '+a.name+' → '+b.name+' / '+[...roles,...detail.tasks,...detail.events].join(', ');
  for(const m of [old,sub]){
    (m.history??=[]).push({action:info,date:new Date().toISOString()});
    m.handoff={at:when,direction:m===old?'out':'in',message:m===old?'Released to '+sub.name:'Taking over from '+old.name,roles};
  }
  (ledger(next).handoffs??=[]).push(detail);
  return {next,warnings,detail};
}

// The normal inventory sweep owns every allocation. A pending line remains
// visible in Inventory but draws stock only while its active hold is current.
const stateAt=(h,now)=>['Confirmed','Released'].includes(h.status)?h.status:h.expires<=now?'Expired':h.status;
function holds(db,key,now=B.warehouseTime(db)){
  const out=[];
  for(const s of db.shows){
    const h=byKey(reports(s).holds,key),line=byKey(s.items,key);
    if(h&&line?.qty)out.push({h,s,line,state:stateAt(h,now)});
  }
  return out.sort((a,b)=>a.h.requested.localeCompare(b.h.requested)||a.h.id.localeCompare(b.h.id));
}
function allocation(db,s,key,now=B.warehouseTime(db)){
  const line=B.linesFor(s).get(key);
  need(line?.qty&&line.qty>line.ordered&&s.start&&s.end,'Set hold dates and add an owned quantity in Inventory first.');
  const {peak,products}=B.analyze(db,s,now),p=products.get(key);
  const {free,missing}=B.balance(p,{qty:line.qty,ordered:line.ordered},peak.get(key)?.qty||0);
  return {free,missing,need:line.qty-line.ordered};
}
function hold(db,s,key,action,details={},now=B.warehouseTime(db)){
  const current=byKey(reports(s).holds,key);
  need(!db.assets?.some(a=>a.showId===s.id&&a.key===key)&&
    !s.seals?.some(r=>['sealed','out'].includes(r.status)&&r.manifest?.some(u=>u.key===key)),'Reconcile checked out or sealed equipment first.');
  const {missing,free}=allocation(db,s,key,now);
  let next;
  if(action==='request'){
    need(named(details.owner)&&stamp(details.expires)&&details.expires>now,'Enter a hold owner and future expiry in warehouse time.');
    const busy=holds(db,key,now).some(r=>r.s!==s&&r.state==='Queued'&&overlaps(s,r.s));
    next={id:current?.id||uid(),key,owner:trim(details.owner),expires:details.expires,requested:new Date().toISOString(),
      status:missing===0&&(!busy||current&&stateAt(current,now)==='Held')?'Held':'Queued'};
  }else{
    need(current,'Select a pending hold.');
    if(action==='confirm'){
      need(['Queued','Held'].includes(stateAt(current,now)),'Renew this hold first.');
      if(current.status==='Queued')need(holds(db,key,now).find(r=>r.state==='Queued'&&overlaps(s,r.s))?.s===s,'An earlier overlapping request is still queued.');
      need(missing===0,free==null?'Verify stock counts first.':'Insufficient stock for this hold.');
      next={...current,status:'Confirmed'};
    }else{
      need(action==='release'&&current.status!=='Confirmed','Only tentative requests can be released.');
      next={...current,status:'Released'};
    }
  }
  ledger(s).holds=upsert(reports(s).holds,'key',next);
  return next;
}

// A count never rewrites the serialized register. Subtract checked-out,
// unavailable or locked units and compare only scanned tags still on the floor.
const onShelf=a=>!a.showId&&!a.sealId&&a.condition==='ready';
function countStart(db,key,by){
  const p=stock(db,key);
  need(named(by)&&p&&whole(p.owned),'Choose a counted product and enter the counter.');
  need(!db.cycleCounts?.some(c=>c.key===key&&c.status==='Open'),'This product has an open count.');
  const tags=rows(db.assets).filter(a=>a.key===key);
  const c={id:uid(),key,by,at:B.warehouseTime(db),owned:p.owned,initial:tags.filter(onShelf).map(a=>a.id),tagCount:tags.length,
    scans:[],bulk:0,status:'Open',location:p.location||''};
  (db.cycleCounts??=[]).push(c);
  return c;
}
function countScan(db,c,raw){
  const code=norm(raw);
  need(c.status==='Open'&&code,'Enter a barcode or serial number.');
  const a=db.assets?.find(a=>norm(a.barcode)===code||norm(a.serial)===code);
  need(a&&a.key===c.key,'Wrong product or unregistered code.');
  need(onShelf(a),'This unit is away from the shelf or locked.');
  need(!c.scans.includes(a.id),'This unit is already counted.');
  c.scans.push(a.id);
}
function reconcileCount(db,c,bulk=c.bulk){
  if(c.status==='Approved')return c.result;
  need(c.status==='Open'&&whole(bulk),'Enter the loose quantity counted.');
  const p=stock(db,c.key),tags=rows(db.assets).filter(a=>a.key===c.key);
  const live=new Set(tags.filter(onShelf).map(a=>a.id)),scans=new Set(c.scans);
  const missing=tags.filter(a=>live.has(a.id)&&!scans.has(a.id)).map(a=>a.barcode);
  const initial=c.owned-c.tagCount+c.initial.length;
  const expected=p.owned-tags.length+live.size;
  const observed=bulk+live.size-missing.length;
  return {initial,expected,observed,movement:expected-initial,variance:observed-expected,missing,
    review:p.owned!==c.owned||tags.length!==c.tagCount||p.location!==undefined&&p.location!==c.location,
    adjusted:tags.length+bulk};
}
function approveCount(db,c,bulk,reviewer,reviewed){
  need(c.status==='Open'&&named(reviewer),'Enter the reviewer for an open count.');
  const r=reconcileCount(db,c,bulk),p=stock(db,c.key);
  need(!reviewed||JSON.stringify(r)===JSON.stringify(reviewed),'Stock moved. Review the count again.');
  need(!r.review,'The stock record changed. Cancel this count and start another.');
  need(!r.missing.length,'Reconcile missing tags in Assets & returns or scan them before approving.');
  need(whole(r.adjusted)&&r.adjusted>=(p.reserved||0)+(p.service||0),'Owned cannot fall below service or outside commitments.');
  Object.assign(c,{result:r,reviewer,bulk,status:'Approved',approvedAt:B.warehouseTime(db)});
  p.owned=r.adjusted;
}

// Consumables have no returnable inventory key. Keep the original unit cost
// with each issue and reverse that cost for unused returns against that lot.
function usage(s,id){
  const history=rows(reports(s).usage),record=get(history,id);
  return (record?.qty||0)+sum(history.filter(x=>x.parent===id).map(x=>x.qty));
}
function onHand(db,p){
  let n=p.opening;
  for(const s of db.shows)for(const x of rows(reports(s).usage))if(x.sku===p.id)n-=x.qty;
  return n;
}
function supply(db,s,sku,qty,by,parent=''){
  const p=get(db.supplies,sku);
  need(p&&s&&named(by)&&pos(qty),'Choose a booking and supply. Enter a positive quantity and handler.');
  const lot=parent&&get(reports(s).usage,parent);
  if(parent)need(lot?.sku===sku&&!lot.parent&&usage(s,parent)>=qty,'Cannot return more than remains from this issue.');
  else need(onHand(db,p)>=qty,'Insufficient stock. Receive more or adjust the quantity.');
  const entry={id:uid(),sku,name:p.name,qty:parent?-qty:qty,unit:parent?lot.unit:p.unit,by,parent,at:B.warehouseTime(db)};
  (ledger(s).usage??=[]).push(entry);
  return entry;
}
function days(s){
  if(!s.start||!s.end||Date.parse(s.end+'Z')-Date.parse(date(s.start)+'T00:00Z')>3660*86400000)return [];
  const out=[],rule=new Map(rows(reports(s).days).map(d=>[d.id,d.type]));
  for(let t=date(s.start)+'T00:00';t<s.end&&out.length<3660;t=shift(t,1440)){
    const id=date(t),type=rule.get(id)||'show';
    out.push({id,type,factor:(reports(s).factors||types)[type]/100});
  }
  return out;
}
function rateRows(db,s){
  // Day percentages have two decimal places. Accumulate integer basis
  // points and round once, half up, after extending the full line in cents.
  const dates=days(s),points=dates.reduce((n,d)=>n+Math.round(d.factor*10000),0),bill=points/10000;
  const stockMap=new Map(db.stock.map(p=>[p.key,p]));
  const lines=B.linesFor(s);
  return rows(reports(s).rates).map(r=>{
    const l=lines.get(r.key),qty= Math.max(0,(l?.qty||0)-(l?.ordered||0));
    const cents=BigInt(Math.round(r.rate*100))*BigInt(qty)*BigInt(points);
    return {...r,qty,bill,amount:Number((cents+5000n)/10000n)/100,name:stockMap.get(r.key)?.name||r.key,
      category:'Equipment',schedule:qty+' × '+money(r.rate)+' × '+bill+' billable days'};
  });
}
function applyRates(db,s,lines){
  if(!reports(s).rates?.length)return;
  for(const row of rateRows(db,s)){
    const i=lines.findIndex(l=>l.origin==='gear'&&l.ref===row.key);
    if(i>=0)lines[i]=row;
    else if(row.qty)lines.push(row);
  }
}
function setRate(db,s,key,rate,company){
  need(currency(rate)&&stock(db,key)&&byKey(s.items,key)?.qty,'Enter the daily rate for equipment in this booking.');
  need(s.start&&s.end&&shift(date(s.start)+'T00:00',3660*1440)>=s.end,'Set gear dates within a ten-year window.');
  const record={id:byKey(reports(s).rates,key)?.id||uid(),key,rate};
  ledger(s).rates=upsert(reports(s).rates,'key',record);
  if(company)db.rateCards=upsert(db.rateCards,'key',{...record,id:byKey(db.rateCards,key)?.id||uid()});
}
function incident(db,s,c){
  const a=get(db.assets,c.assetId),h=a?.history[c.index];
  need(h&&h.showId===s.id&&['damaged','missing'].includes(h.action),'Select a recorded loss or damage event for this booking.');
  const auto=rows(db.tickets).find(t=>t.assetId===a.id&&t.showId===s.id&&t.damageIndex===c.index);
  const ticket=c.ticket?get(db.tickets,c.ticket):auto;
  if(c.ticket)need(ticket?.assetId===a.id&&ticket.showId===s.id&&(ticket.damageIndex===undefined||ticket.damageIndex===c.index),
    'Choose a matching service ticket.');
  need(named(c.evidence)&&currency(c.cost)&&currency(c.paid)&&currency(c.billed)&&c.paid<=c.billed,
    'Enter evidence and nonnegative charges. Reimbursement cannot exceed the billed claim.');
  const parts=ticket?.parts||0,loss=Math.max(parts,c.cost);
  return {...c,ticket:ticket?.id||'',parts,loss,label:a.barcode+' / '+(a.serial||'No serial')+' / '+h.action,at:h.when,
    balance:round(c.billed-c.paid),net:round(loss-c.paid),adjustment:round(loss-parts-c.paid)};
}
function actuals(db,s){
  const claims=rows(reports(s).claims).map(c=>incident(db,s,c));
  return {claims,supplies:sum(rows(reports(s).usage).map(r=>r.unit*r.qty)),adjustment:sum(claims.map(c=>c.adjustment)),
    balance:sum(claims.map(c=>c.balance)),net:sum(claims.map(c=>c.net))};
}

function validate(db){
  const validList=(list,key='id')=>{
    if(list===undefined)return [];
    need(Array.isArray(list)&&list.length<=50000&&list.every(v=>v&&named(v.id)&&named(v[key]))&&
      new Set(list.map(v=>v[key])).size===list.length&&new Set(list.map(v=>v.id)).size===list.length,'Duplicate or malformed logistics records.');
    return list;
  };
  const open=new Set();
  for(const c of validList(db.cycleCounts)){
    need(stock(db,c.key)&&named(c.by)&&stamp(c.at)&&whole(c.owned)&&whole(c.tagCount)&&whole(c.bulk)&&
      ['Approved','Open','Cancelled'].includes(c.status)&&[c.initial,c.scans].every(ids=>Array.isArray(ids)&&ids.every(named)&&new Set(ids).size===ids.length),'Invalid cycle count.');
    if(c.status==='Open'){
      need(!open.has(c.key),'Reconcile simultaneous counts of the same product.');open.add(c.key);
    }
    if(c.status==='Approved')need(stamp(c.approvedAt)&&named(c.reviewer)&&whole(c.result?.observed)&&whole(c.result?.expected)&&
      Number.isInteger(c.result?.variance)&&Number.isInteger(c.result?.movement),'Invalid count approval.');
  }
  for(const r of validList(db.rateCards,'key'))need(stock(db,r.key)&&currency(r.rate),'Invalid company rate.');
  const supplies=validList(db.supplies);
  for(const p of supplies)need(named(p.name)&&whole(p.opening)&&currency(p.unit)&&whole(p.reorder)&&onHand(db,p)>=0,'Invalid or negative supply stock. Review simultaneous issues.');
  for(const s of db.shows){
    for(const m of rows(s.roster))if(m.handoff)need(stamp(m.handoff.at)&&named(m.handoff.message)&&Array.isArray(m.handoff.roles)&&m.handoff.roles.every(named),'Invalid packet handoff.');
    if(s.logistics===undefined)continue;
    const l=reports(s);
    need(s.logistics&&typeof l==='object'&&!Array.isArray(l),'Invalid booking logistics.');
    for(const t of validList(l.transfers))transferCheck(t);
    for(const d of validList(l.docks))dockCheck(d);
    for(const h of validList(l.handoffs))need(stamp(h.when)&&named(h.before)&&named(h.after)&&
      [h.roles,h.tasks,h.events].every(a=>Array.isArray(a)&&a.every(v=>typeof v==='string')),'Invalid crew handoff.');
    for(const h of validList(l.holds,'key'))need(named(h.owner)&&stamp(h.expires)&&named(h.requested)&&
      ['Held','Queued','Confirmed','Released'].includes(h.status),'Invalid tentative hold.');
    for(const r of validList(l.rates,'key'))need(currency(r.rate),'Invalid booking rate.');
    if(l.factors)need(Object.keys(types).every(k=>currency(l.factors[k])&&l.factors[k]<=1000),'Enter percentages from 0 to 1000.');
    for(const d of validList(l.days))need(stamp(d.id+'T00:00')&&Object.hasOwn(types,d.type),'Invalid rate day.');
    const lots=new Map();
    for(const r of validList(l.usage)){
      need(get(db.supplies,r.sku)&&named(r.name)&&stamp(r.at)&&named(r.by)&&currency(r.unit)&&pos(Math.abs(r.qty)),'Invalid job usage.');
      if(!r.parent){need(r.qty>0,'Invalid issue quantity.');lots.set(r.id,{...r})}
      else{
        const lot=lots.get(r.parent);
        need(lot&&lot.sku===r.sku&&lot.unit===r.unit&&r.qty<0&&(lot.qty+=r.qty)>=0,'Invalid or excessive supply return.');
      }
    }
    const refs=new Set(),tickets=new Set();
    for(const c of validList(l.claims)){
      const {ticket}=incident(db,s,c);
      const ref=JSON.stringify([c.assetId,c.index]);
      need(!refs.has(ref)&&(!ticket||!tickets.has(ticket)),'A claim already covers this incident or repair.');
      refs.add(ref);if(ticket)tickets.add(ticket);
    }
  }
}
function issues(db,s,page){
  const l=reports(s),out=[];
  if(!page||page==='docks')for(const d of rows(l.docks))out.push(...dockNotes(db,s,d).map(t=>d.site+' / '+d.bay+' · '+t));
  if(!page||page==='transfers')for(const t of rows(l.transfers))out.push(...transferNotes(s,t).map(v=>t.from+' → '+t.to+' · '+v));
  const now=(!page||page==='holds')&&l.holds?.length?B.warehouseTime(db):'';
  if(!page||page==='holds')for(const h of rows(l.holds))if(h.status!=='Confirmed'&&byKey(s.items,h.key)?.qty)out.push((stock(db,h.key)?.name||h.key)+' · '+stateAt(h,now)+' / confirm in Holds.');
  if(!page||page==='supplies')for(const p of rows(db.supplies))if(onHand(db,p)<=p.reorder&&l.usage?.some(v=>v.sku===p.id))out.push(p.name+' · re-order supplies.');
  if((!page||page==='rates')&&l.rates?.length&&!days(s).length)out.push('Set a booking window within ten years to calculate day rates.');
  return out;
}

// All pages use the Operations dialog and save queue. Validate a complete
// candidate before swapping data, especially when an edit touches two ledgers.
const esc=v=>String(v??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const button=(key,title,cls='small',disabled=false)=>'<button type="button" data-lg="'+esc(key)+'" class="'+cls+'" '+(disabled?'disabled':'')+'>'+esc(title)+'</button>';
const text=(k,label,v='',attrs='required')=>'<label>'+esc(label)+'<input name="'+esc(k)+'" value="'+esc(v)+'" maxlength="240" '+attrs+'></label>';
const num=(k,label,v=0,min=0,step=1)=>text(k,label,v,'type="number" min="'+min+'" step="'+step+'" required');
const dt=(k,label,v)=>text(k,label,v,'type="datetime-local" required');
const select=(k,label,v,opts,required=true)=>'<label>'+esc(label)+'<select name="'+k+'" '+(required?'required':'')+'>'+
  opts.map(([key,value])=>'<option value="'+esc(key)+'" '+(String(key)===String(v)?'selected':'')+'>'+esc(value)+'</option>').join('')+'</select></label>';
const pair=(...fields)=>'<div class="ops-two">'+fields.join('')+'</div>';
const notice=m=>'<p class="ops-note">'+esc(m)+'</p>';
const panel=(label,body,buttons='')=>'<section class="op-card"><div class="op-line"><h3>'+esc(label)+'</h3><div class="row">'+buttons+'</div></div>'+body+'</section>';
function table(head,values,actions){
  if(!values.length)return '<p class="op-empty">No entries yet.</p>';
  return '<div class="op-table"><table><thead><tr>'+head.map(c=>'<th>'+esc(c)+'</th>').join('')+(actions?'<th>Actions</th>':'')+
    '</tr></thead><tbody>'+values.map((row,i)=>'<tr>'+row.map(v=>'<td>'+esc(v)+'</td>').join('')+
      (actions?'<td><div class="row">'+actions(i)+'</div></td>':'')+'</tr>').join('')+'</tbody></table></div>';
}
function pageTools(ctx,work){
  const {db,show:s}=ctx;
  function mutate(message,change){
    need(ctx.db===db&&ctx.show===s,'The booking changed. Reopen the editor.');
    const copy=structuredClone(db),show=get(copy.shows,s?.id)||null;
    change(copy,show);
    validate(copy);
    ctx.db=copy;ctx.show=show;
    document.getElementById('modal')?.close();
    ctx.save(message);
  }
  function dialog(title,body,label,apply){
    return ctx.openDialog(title,body,label,v=>mutate(title+' saved.',(data,show)=>apply(v,data,show)));
  }
  function confirm(title,body,label,apply){
    return dialog(title,'<p>'+esc(body)+'</p>',label,(_v,data,show)=>apply(data,show));
  }
  function page(title,description,buttons,body,listener){
    work.innerHTML='<div class="lg-page"><div class="op-title"><div><h2>'+esc(title)+'</h2><p>'+esc(description)+'</p></div><div class="row">'+buttons+'</div></div>'+body+'</div>';
    work.onclick=e=>{
      const k=e.target.closest('[data-lg]')?.dataset.lg;
      if(!k)return;
      const [key,i]=k.split(':');
      try{if(key==='go')ctx.go(i);else listener(key,Number(i))}catch(err){ctx.toast(err.message)}
    };
  }
  function print(file,title,fields){
    const content='<style>body{font:15px/1.45 system-ui;color:#162c46;margin:32px}h1{border-bottom:4px solid #15857f}h2{margin-bottom:0}table{border-collapse:collapse;width:100%}th,td{padding:10px;border-bottom:1px solid #b5c5d7;text-align:left;overflow-wrap:anywhere}th{width:30%}tr{break-inside:avoid}</style>'+
      '<h1>'+esc(title)+'</h1><h2>'+esc(s.name)+'</h2><p>Warehouse time · '+esc(R.warehouse(db))+' · '+esc(time(B.warehouseTime(db)))+'</p><table>'+
      fields.map(([key,value])=>'<tr><th>'+esc(key)+'</th><td>'+esc(value)+'</td></tr>').join('')+'</table>';
    return ctx.download(file+'.html',new Blob([content],{type:'text/html'}));
  }
  return {page,dialog,confirm,mutate,print};
}
function preview(form,format){
  const draw=()=>{
    const el=form.querySelector('[data-lg-preview]');
    try{el.textContent=format(Object.fromEntries(new FormData(form)))}catch(e){el.textContent=e.message}
  };
  form.oninput=draw;draw();
}
const editing=i=>button('edit:'+i,'Edit')+button('print:'+i,'Print')+button('remove:'+i,'Remove');
function transfers(ctx,work,{page,dialog,confirm,print}){
  const {db,show:s}=ctx,all=rows(reports(s).transfers);
  const choices=[...s.items.filter(i=>i.qty).map(i=>['product',i.key,stock(db,i.key)?.name||i.key]),
    ...cases(s).map(c=>['case',c.key,c.id+' / '+c.name])];
  const head=['Equipment','Qty','From','Release','Lead','To','Call','Receive','Check'];
  const data=all.map(t=>[choiceName(db,s,t)||'Missing',t.qty,t.from,time(t.release),t.releaseBy,t.to,time(t.call),t.receiveBy,transferNotes(s,t).join(' ')||'Ready']);
  page('Room transfers','Reserve a verified case or pull quantity across two room windows. The warehouse pull stays unchanged.',
    button('go:inventory','Inventory')+button('csv','Transfer CSV')+button('add','New transfer','primary',!choices.length),
    (!choices.length?notice('Add gear or a packed kit before assigning transfers.'):'')+panel('Handoff schedule',table(head,data,editing)),(k,i)=>{
      const t=all[i];
      if(k==='csv')return ctx.csv('Room-transfers.csv',[head,...data]);
      if(k==='remove')return confirm('Remove transfer?',t.from+' → '+t.to,'Remove',(_db,show)=>show.logistics.transfers.splice(i,1));
      if(k==='print')return print('Room-handoff','Equipment handoff',[
        ['Equipment',t.qty+' × '+choiceName(db,s,t)],['From',t.from+' / '+t.releaseBy],['In use',time(t.start)+' – '+time(t.release)],
        ['Travel',t.travel+' min / ETA '+time(shift(t.release,t.travel))],['To',t.to+' / '+t.receiveBy],
        ['Destination use',time(t.call)+' – '+time(t.end)],['Review',data[i].at(-1)],['Released by',''],['Received by','']]);
      const start=t?.start||s.start||B.warehouseTime(db);
      const read=v=>{
        const [kind,key]=choices[+v.what];
        return {...v,id:t?.id||'new',kind,key,travel:+v.travel,qty:+v.qty};
      };
      const form=dialog('Room transfer',select('what','Equipment or case',choices.findIndex(c=>t?.key===c[1]&&t.kind===c[0]),choices.map((c,j)=>[j,c[2]]))+
        pair(num('qty','Units',t?.qty??1,1),num('travel','Travel minutes',t?.travel??20))+
        pair(text('from','Release room',t?.from),text('releaseBy','Release lead',t?.releaseBy))+
        pair(dt('start','Start of use',start),dt('release','Release',t?.release||shift(start,60)))+
        pair(text('to','Receiving room',t?.to),text('receiveBy','Receiver',t?.receiveBy))+
        pair(dt('call','Needed at',t?.call||shift(start,80)),dt('end','End of use',t?.end||shift(start,140)))+
        '<p data-lg-preview></p>','Save transfer',(v,_db,show)=>{
          const row=read(v);delete row.what;
          if(!t)row.id=uid();
          ledger(show).transfers=upsert(reports(show).transfers,'id',row);
        });
      preview(form,v=>transferNotes(s,read(v)).join(' ')||'The room windows fit the available pull.');
    });
}
function docks(ctx,work,{page,dialog,confirm,print}){
  const {db,show:s}=ctx,all=rows(reports(s).docks),runs=s.events.filter(e=>e.type==='truck');
  const labels=['Site','Bay','Driver','Vehicle','Arrival','Finish','Bay clear','Check'];
  const values=all.map(d=>[d.site,d.bay,d.driver,d.vehicle,time(d.arrival),time(shift(d.arrival,d.duration)),time(dockWindow(d).end),dockNotes(db,s,d).join(' ')||'Clear']);
  const peers=db.shows.filter(r=>r!==s).flatMap(show=>rows(reports(show).docks).map(d=>[d.site,d.bay,show.name,d.vehicle,time(d.arrival),time(dockWindow(d).end)]));
  page('Dock appointments','Warehouse time. Identical site and bay names share capacity across all bookings. Include time to clear the bay.',
    button('go:calendar','Calendar')+button('csv','Schedule CSV')+button('add','Book bay','primary'),
    panel(s.name,table(labels,values,editing))+(peers.length?panel('Other bookings',table(['Site','Bay','Show','Vehicle','Arrival','Bay clear'],peers)):''),(k,i)=>{
      const d=all[i];
      if(k==='csv')return ctx.csv('Dock-schedule.csv',[labels,...values]);
      if(k==='remove')return confirm('Cancel appointment?',d.site+' / '+d.bay,'Cancel bay',(_db,show)=>show.logistics.docks.splice(i,1));
      if(k==='print')return print('Driver-dock','Driver arrival window',labels.map((label,j)=>[label,values[i][j]]).concat([['Notes',d.notes]]));
      const read=v=>({...v,id:d?.id||'new',duration:+v.duration,clear:+v.clear});
      const form=dialog('Dock appointment',select('trip','Truck run',d?.trip,[['','Independent appointment'],...runs.map(e=>[e.id,(e.vehicle||e.title)+' / '+time(e.start)])],false)+
        pair(text('site','Site',d?.site??s.venue),text('bay','Bay',d?.bay??'Bay 1'))+
        pair(text('vehicle','Vehicle',d?.vehicle),text('driver','Driver',d?.driver))+
        dt('arrival','Arrival',d?.arrival||s.start||B.warehouseTime(db))+
        pair(num('duration','Work minutes',d?.duration??45,1),num('clear','Clearance minutes',d?.clear??15))+
        text('notes','Driver instructions',d?.notes,'')+'<p data-lg-preview></p><div class="row" data-lg-slots></div>',
        'Save appointment',(v,data,show)=>{
          const row=read(v),slot=appointments(data,show,row);
          need(!slot.clashes.length,'Bay occupied. Select an open bay or the next opening.');
          if(!d)row.id=uid();
          ledger(show).docks=upsert(reports(show).docks,'id',row);
        });
      form.elements.trip.onchange=()=>{
        const e=get(runs,form.elements.trip.value);if(!e)return;
        for(const [field,value] of Object.entries({vehicle:e.vehicle||e.title,driver:e.people,arrival:e.start,site:e.location}))if(value)form.elements[field].value=value;
        form.oninput();
      };
      preview(form,v=>{
        const node=form.querySelector('[data-lg-slots]');node.replaceChildren();
        const row=read(v),{clashes,next,alternatives}=appointments(db,s,row);
        if(clashes.length)for(const [key,target] of [['arrival',next],...alternatives.map(b=>['bay',b])]){
          const a=document.createElement('button');a.type='button';a.textContent='Use '+time(target);
          a.onclick=()=>{form.elements[key].value=target;form.oninput()};node.append(a);
        }
        return dockNotes(db,s,row).join(' ')||'Bay is clear again at '+time(dockWindow(row).end)+'.';
      });
    });
}
function crew(ctx,work,{page,dialog,print}){
  const {db,show:s}=ctx,list=rows(s.roster).map(m=>[m.id,m.name+(m.role?' / '+m.role:'')]),all=rows(reports(s).handoffs);
  const head=['Effective','Releasing','Taking over','Calls','Tasks','Departments'];
  const data=all.map(h=>[time(h.when),h.before,h.after,h.events.join(', '),h.tasks.join(', '),h.roles.join(', ')]);
  page('Crew handoff','Move named calls, pending tasks and department leads. Personal flights and vehicle rentals stay with the original traveler. Review both updated packets before sending.',
    button('go:roster','Crew')+button('go:sheets','Revision packets')+button('add','Review replacement','primary',list.length<2),
    (list.length<2?notice('Add at least two people in Crew to review a handoff.'):'')+
    panel('Handoff history',table(head,data,i=>button('print:'+i,'Print record'))),(k,i)=>{
      if(k==='print')return print('Crew-handoff','Crew handoff',head.map((h,j)=>[h,data[i][j]]));
      const form=dialog('Crew replacement',select('from','Departing technician',list[0][0],list)+select('to','Alternate',list[1][0],list)+
        dt('when','Calls starting on or after',s.start||B.warehouseTime(db))+
        '<p>Open tasks and all matching lead roles transfer immediately. Completed tasks and prior responses stay in history.</p><p data-lg-preview></p>',
        'Apply handoff',(v,data,show)=>{
          const {next,warnings}=handoff(data,show,v.from,v.to,v.when);
          need(!warnings.length,warnings.join(' '));
          Object.assign(show,next);
        });
      preview(form,v=>{
        const {detail:d,warnings}=handoff(db,s,v.from,v.to,v.when);
        return [warnings.length?'Conflict. '+warnings.join(' '):'No known conflicts. Verify availability and acceptance.',
          'Calls · '+(d.events.join(', ')||'None'),'Tasks · '+(d.tasks.join(', ')||'None'),'Lead · '+(d.roles.join(', ')||'None')].join('\n');
      });
    });
}

let holdTimer;
function monitorExpiry(ctx,work){
  // Recompute the queue at minute boundaries even if this page stays open.
  // Never interrupt an active request form or take focus from another tab.
  const panel=work.firstElementChild,started=B.warehouseTime(ctx.db);
  if(!panel?.isConnected||ctx.page!=='holds')return;
  clearTimeout(holdTimer);
  function tick(){
    if(ctx.page!=='holds'||!panel.isConnected)return;
    if(!document.querySelector('dialog[open]')&&(!ctx.idle||ctx.idle())&&B.warehouseTime(ctx.db)!==started){
      ctx.go('holds');return;
    }
    holdTimer=setTimeout(tick,1500);
  }
  holdTimer=setTimeout(tick,1500);
}
function pending(ctx,work,{page,dialog,confirm}){
  const {db,show:s}=ctx,now=B.warehouseTime(db);
  const lines=B.linesFor(s),all=s.items.filter(i=>i.qty>i.ordered&&lines.get(i.key)?.ordered<i.qty);
  const header=['Product','Owned draw','Available to this show','State','Owner','Expires','Competing shows'];
  const {products,peak}=B.analyze(db,s,now);
  const data=all.map(i=>{
    const r=byKey(reports(s).holds,i.key),v=s.start&&s.end?B.balance(products.get(i.key),lines.get(i.key),peak.get(i.key)?.qty||0):null;
    const peers=holds(db,i.key,now).filter(x=>x.s!==s&&overlaps(x.s,s)&&['Queued','Held'].includes(x.state));
    return [stock(db,i.key)?.name||i.key,i.qty-lines.get(i.key).ordered,v?.free??'Unverified',r?stateAt(r,now):'Confirmed',r?.owner||'',time(r?.expires),
      peers.map(x=>x.s.name+' · '+x.state+' · '+x.h.owner).join(', ')];
  });
  page('Equipment holds','A normal pull is confirmed. A tentative hold reserves capacity until expiry. Queued, expired and released requests keep their line without reserving it. Only confirmed equipment can be picked.',
    button('go:inventory','Inventory')+button('refresh','Refresh')+button('csv','Queue CSV'),
    (!s.start||!all.length?notice('Set checkout and return times and add a required quantity in Inventory.'):'')+
    panel('Warehouse time · '+time(now),table(header,data,i=>{
      const status=data[i][3];
      return button('request:'+i,status==='Confirmed'?'Make tentative':'Renew','small',!s.start)+
        (['Held','Queued'].includes(status)?button('confirm:'+i,'Confirm')+button('release:'+i,'Release'):'');
    })),(k,i)=>{
      if(k==='refresh')return ctx.go('holds');
      if(k==='csv')return ctx.csv('Hold-queue.csv',[header,...data]);
      const line=all[i],prior=byKey(reports(s).holds,line.key);
      if(k==='request')return dialog('Tentative hold',notice(data[i][0]+' · '+data[i][1]+' units. If capacity is unavailable this request joins the queue.')+
        text('owner','Owner',prior?.owner)+dt('expires','Expires in warehouse time',shift(now,1440)),
        'Request hold',(v,data,show)=>hold(data,show,line.key,k,v));
      confirm(k==='confirm'?'Confirm reservation?':'Release hold?',data[i][0]+' / '+prior.owner,k==='confirm'?'Confirm':'Release',(data,show)=>hold(data,show,line.key,k));
    });
  monitorExpiry(ctx,work);
}
function counts(ctx,work,{page,dialog,confirm}){
  const {db}=ctx,all=rows(db.cycleCounts),products=db.stock.filter(p=>whole(p.owned));
  const labels=['Shelf','Product','Started','Counter','Status','Reconciliation'];
  const data=all.map(c=>[c.location,stock(db,c.key)?.name,time(c.at),c.by,c.status,c.status==='Approved'?
    c.result.observed+' counted / '+c.result.variance+' variance / '+c.reviewer:c.status==='Open'?c.scans.length+' tags counted':'']);
  page('Blind cycle counts','Count all shelf stock for one product. Scan tagged units and physically count untagged units. Exclude checked out, sealed and damaged tags. Expected totals stay hidden until review.',
    button('go:inventory','Inventory')+button('csv','Audit CSV')+button('add','Start count','primary',!products.length),
    (!products.length?notice('Enter an owned count for a product in Inventory first.'):'')+
    panel('Warehouse counts',table(labels,data,i=>all[i].status==='Open'?button('scan:'+i,'Scan')+button('review:'+i,'Reconcile')+button('cancel:'+i,'Cancel'):'')+
      '<p class="lg-status" role="status"></p>'),(k,i)=>{
      const c=all[i];
      if(k==='csv')return ctx.csv('Cycle-counts.csv',[labels,...data]);
      if(k==='add')return dialog('Blind count',select('key','Shelf / product','',products.map(p=>[p.key,[p.location,p.name].filter(Boolean).join(' / ')]))+
        text('by','Counter'),'Start',(v,data)=>countStart(data,v.key,trim(v.by)));
      if(k==='cancel')return confirm('Cancel count?','Discard this result without changing stock.','Cancel count',data=>data.cycleCounts[i].status='Cancelled');
      if(k==='scan'){
        const open=()=>{
          const current=get(ctx.db.cycleCounts,c.id);
          const form=ctx.openDialog('Scan shelf',notice(current.scans.length+' distinct tags scanned. Scan a unit or enter its serial number.')+
            text('code','Barcode or serial','','required autocomplete="off"')+
            '<p>Each scan saves immediately. Choose Cancel to close, then Reconcile for loose units.</p>','Save scan',v=>{
              const state=ctx.db,showId=ctx.show?.id;
              need(get(state.cycleCounts,c.id)===current,'Count changed. Reopen the scanner.');
              const next=structuredClone(state);countScan(next,get(next.cycleCounts,c.id),v.code);
              validate(next);ctx.db=next;ctx.show=get(next.shows,showId)||null;
              form.closest('dialog').close();ctx.save('Tag counted.');
              if(!ctx.session)open();
            });
          form.elements.code.focus();
        };
        return open();
      }
      ctx.openDialog('Finish counting',num('bulk','Untagged units counted',c.bulk),'Review variance',v=>{
        const bulk=+v.bulk,r=reconcileCount(db,c,bulk);
        dialog('Reconcile count',table(['Check','Units'],[['At opening',r.initial],['Net shelf movement',r.movement],['Expected now',r.expected],
          ['Observed now',r.observed],['Variance',r.variance],['Proposed owned',r.adjusted]])+
          (r.review?notice('Stock records changed. Cancel this count and restart.'):'')+
          (r.missing.length?notice('Reconcile missing tags first. '+r.missing.join(', ')):'')+text('reviewer','Approved by'),'Approve adjustment',
          (input,data)=>approveCount(data,data.cycleCounts[i],bulk,trim(input.reviewer),r));
      });
    });
}
function supplies(ctx,work,{page,dialog}){
  const {db,show:s}=ctx,all=rows(db.supplies),entries=rows(reports(s).usage);
  const header=['Consumable','Available','Current unit cost','Reorder at','Stock'];
  const data=all.map(p=>[p.name,onHand(db,p),money(p.unit),p.reorder,onHand(db,p)<=p.reorder?'Reorder':'In stock']);
  const detail=['Time','Supply','Issued / returned','Unit cost','Actual cost','Handler'];
  const use=entries.map(x=>[time(x.at),x.name,x.qty,money(x.unit),money(x.unit*x.qty),x.by]);
  page('Consumables','Track tape, batteries and expendables separately from returnable assets. Returns reverse the original issue cost. Job usage flows into post-show Other costs.',
    button('go:report','Post-show')+button('csv','Usage CSV')+button('add','Add supply','primary'),
    panel('Warehouse',table(header,data,i=>button('edit:'+i,'Receive / edit')+button('issue:'+i,'Issue','small',!s||!data[i][1])))+
    (s?panel(s.name+' · '+money(actuals(db,s).supplies),table(detail,use,i=>!entries[i].parent&&usage(s,entries[i].id)>0?button('return:'+i,'Return unused'):'')):notice('Choose a booking to issue supplies.')),(k,i)=>{
      if(k==='csv')return ctx.csv('Consumables.csv',[header,...data,[],[s?.name||'No booking'],detail,...use]);
      if(k==='add'||k==='edit'){
        const p=all[i];
        return dialog(p?'Receive supplies':'New supply',text('name','Supply',p?.name)+num('qty',p?'Units received':'Starting units',0)+
          pair(num('cost','Cost per unit in USD',p?.unit||0,0,.01),num('reorder','Reorder threshold',p?.reorder||0)),
          'Save supply',(v,copy)=>{
            need(!copy.supplies?.some(r=>r.id!==p?.id&&norm(r.name)===norm(v.name)),'Choose a distinct supply name.');
            copy.supplies=upsert(copy.supplies,'id',{id:p?.id||uid(),name:trim(v.name),opening:(p?.opening||0)+ +v.qty,unit:+v.cost,reorder:+v.reorder});
          });
      }
      const lot=k==='return'?entries[i]:null,p=lot?get(all,lot.sku):all[i];
      dialog(lot?'Return unused':'Issue supplies',notice([p.name,money(lot?.unit??p.unit)+' each',lot?usage(s,lot.id)+' on job':onHand(db,p)+' on hand'].join(' · '))+
        num('qty','Quantity',1,1)+text('by','Handled by'),lot?'Return':'Issue',(v,copy,show)=>supply(copy,show,p.id,+v.qty,trim(v.by),lot?.id));
    });
}
function rates(ctx,work,{page,dialog,confirm}){
  const {db,show:s}=ctx,plan=reports(s),dates=days(s),lines=rateRows(db,s);
  const products=s.items.filter(i=>i.qty>i.ordered);
  const header=['Equipment','Units','Daily USD','Billable days','Estimate USD'];
  const data=lines.map(r=>[r.name,r.qty,r.rate,r.bill,r.amount]),daysData=dates.map(d=>[d.id,d.type,d.factor*100+'%']);
  const dayHead=['Warehouse date','Type','Rate'];
  page('Equipment rates','The default is a show day. Set partial or free days without changing inventory dates. Rate rows replace matching imported equipment estimates. Company defaults apply on selection and never reprice prior bookings.',
    button('go:budget','Budget')+button('csv','Pricing CSV')+button('add','Apply daily rate','primary',!products.length||!dates.length),
    (!dates.length||!products.length?notice('Set checkout and return dates and add gear in Inventory.'):'')+
    panel('Estimated gear · '+money(sum(lines.map(r=>r.amount))),table(header,data,i=>button('edit:'+i,'Rate')+button('remove:'+i,'Remove')))+
    panel('Day calendar',table(dayHead,daysData),button('factors','Day percentages')+button('days','Set date range','small',!dates.length)),(k,i)=>{
      if(k==='csv')return ctx.csv('Equipment-rates.csv',[header,...data,[],dayHead,...daysData]);
      if(k==='remove')return confirm('Remove daily rate?',lines[i].name+'. A prior synced budget line will become active again.','Remove',(_data,show)=>show.logistics.rates.splice(i,1));
      if(k==='factors')return dialog('Billing percentages',Object.keys(types).map(t=>num(t,t+' %',(plan.factors||types)[t],0,.01)).join(''),'Save percentages',
        (v,_data,show)=>ledger(show).factors=Object.fromEntries(Object.keys(types).map(t=>[t,+v[t]])));
      if(k==='days')return dialog('Day type',pair(text('start','First day',dates[0].id,'type="date" required'),text('end','Last day',dates[0].id,'type="date" required'))+
        select('type','Billing category','show',Object.keys(types).map(t=>[t,t])),'Apply days',(v,_data,show)=>{
          need(v.start>=dates[0].id&&v.end<=dates.at(-1).id&&v.start<=v.end,'Choose a range inside the current hold.');
          const saved=new Map(rows(plan.days).map(d=>[d.id,d]));
          for(const d of dates)if(d.id>=v.start&&d.id<=v.end)saved.set(d.id,{id:d.id,type:v.type});
          ledger(show).days=[...saved.values()];
        });
      const row=lines[i],key=row?.key||products[0]?.key;
      need(products.some(p=>p.key===key),'Remove this rate or restore its equipment in Inventory.');
      const price=key=>byKey(plan.rates,key)?.rate??byKey(db.rateCards,key)?.rate??0;
      const form=dialog('Daily equipment rate',select('key','Equipment',key,products.map(p=>[p.key,stock(db,p.key)?.name||p.key]))+
        num('rate','Internal daily cost per unit in USD',price(key),0,.01)+
        '<label><input name="company" type="checkbox"> Save as the company default for this item</label>',
        'Apply to budget',(v,data,show)=>setRate(data,show,v.key,+v.rate,!!v.company));
      form.elements.key.onchange=()=>{form.elements.rate.value=price(form.elements.key.value)};
    });
}

function claims(ctx,work,{page,dialog,confirm,print}){
  const {db,show:s}=ctx,ledgerView=actuals(db,s),all=ledgerView.claims,events=[];
  for(const a of rows(db.assets))for(const [index,h] of a.history.entries())if(h.showId===s.id&&['damaged','missing'].includes(h.action))
    events.push({a,h,index,label:[a.barcode,a.serial,h.action,h.when?.slice(0,10)].filter(Boolean).join(' / ')});
  const header=['Asset','Loss','Ticket parts included','Billed','Received','Outstanding','Net cost'];
  const data=all.map(c=>[c.label,...[c.loss,c.parts,c.billed,c.paid,c.balance,c.net].map(money)]);
  const remaining=events.filter(e=>!all.some(c=>c.assetId===e.a.id&&c.index===e.index));
  page('Loss & damage claims','Use a damaged or missing asset movement from this booking. Link its repair ticket so parts are included once. Reimbursement reduces job cost without restoring the equipment.',
    button('go:assets','Assets')+button('go:maintenance','Maintenance')+button('go:report','Post-show')+button('csv','Claims CSV')+
    button('new','Add claim','primary',!remaining.length),
    (!events.length?notice('Record a damaged or missing serialized return for this show first.'):'')+
    panel('Outstanding '+money(ledgerView.balance)+' · Net cost '+money(ledgerView.net),table(header,data,editing)),(k,i)=>{
      const c=all[i];
      if(k==='csv')return ctx.csv('Damage-claims.csv',[[...header,'When','Evidence'],...data.map((r,j)=>[...r,all[j].at,all[j].evidence])]);
      if(k==='print')return print('Loss-claim','Loss and damage record',header.map((h,j)=>[h,data[i][j]]).concat([['When',c.at],['Evidence',c.evidence]]));
      if(k==='remove')return confirm('Remove claim?',c.label+'. Keep the original movement and repair record.','Remove',(_data,show)=>show.logistics.claims.splice(i,1));
      const selected=c?events.filter(e=>e.a.id===c.assetId&&e.index===c.index):remaining;
      const form=dialog('Loss or damage',select('unit','Incident',0,selected.map((r,j)=>[j,r.label]))+
        select('ticket','Included service ticket','',[['','No ticket']],false)+
        text('evidence','Evidence or document reference',c?.evidence||selected[0].h.note)+
        num('cost','Total loss including parts in USD',c?.cost||0,0,.01)+
        pair(num('billed','Billed in USD',c?.billed||0,0,.01),num('paid','Received in USD',c?.paid||0,0,.01))+
        '<small>Loss cannot fall below linked ticket parts. Revisit the claim after repairs.</small>',
        'Save claim',(v,_db,show)=>{
          const event=selected[+v.unit];
          const row={id:c?.id||uid(),assetId:event.a.id,index:event.index,ticket:v.ticket,evidence:trim(v.evidence),cost:+v.cost,billed:+v.billed,paid:+v.paid};
          ledger(show).claims=upsert(reports(show).claims,'id',row);
        });
      const match=()=>{
        const event=selected[+form.elements.unit.value];
        const related=rows(db.tickets).filter(t=>t.assetId===event.a.id&&t.showId===s.id&&(t.damageIndex===undefined||t.damageIndex===event.index)&&!all.some(r=>r.id!==c?.id&&r.ticket===t.id));
        const chosen=c?.ticket||related.find(t=>t.damageIndex===event.index)?.id||(related.length===1?related[0].id:'');
        form.elements.ticket.replaceChildren(new Option('Match recorded incident automatically',''),...related.map(t=>new Option(t.title+' / '+money(t.parts),t.id)));
        form.elements.ticket.value=chosen;
        if(!c)form.elements.evidence.value=event.h.note||'';
      };
      form.elements.unit.onchange=match;match();
    });
}

const views={transfers,docks,handoff:crew,holds:pending,counts,supplies,rates,claims};
function render(ctx,work,page){
  if(!ctx.show&&!['counts','supplies'].includes(page)){
    work.innerHTML='<p class="op-empty">Choose a booking or create a show first.</p>';return;
  }
  views[page](ctx,work,pageTools(ctx,work));
}
function review(ctx,work){
  const s={id:'s',name:'Meeting',start:'2030-06-01T08:00',end:'2030-06-05T00:00',events:[],items:[{key:'camera',qty:1,ordered:0}]};
  const db={shows:[s],stock:[{key:'camera',name:'Camera',owned:1}],supplies:[{id:'aa',name:'Batteries',opening:24,unit:1,reorder:4}]};
  const issue=supply(db,s,'aa',24,'Team');
  supply(db,s,'aa',8,'Team',issue.id);
  setRate(db,s,'camera',100,true);
  s.logistics.days=[{id:'2030-06-01',type:'prep'},{id:'2030-06-02',type:'travel'}];
  validate(db);
  need(actuals(db,s).supplies===16&&rateRows(db,s)[0].amount===250,'Job costing check failed.');
  for(const page of Object.keys(views)){
    render({...ctx,db,show:s,ui:{}},work,page);
    need(work.querySelector('.lg-page h2'),'Missing logistics page.');
  }
  return true;
}
const api={validate,render,review,issues,transferNotes,appointments,dockNotes,handoff,holds,stateAt,allocation,hold,
  countStart,countScan,reconcileCount,approveCount,supply,onHand,days,rateRows,setRate,applyRates,incident,actuals};
if(typeof module!=='undefined')module.exports=api;
root.TSAVLogistics=api;
})(globalThis);
