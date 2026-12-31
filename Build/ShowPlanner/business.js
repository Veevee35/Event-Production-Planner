// Commercial records are booking snapshots. A client document is built from
// selected selling prices, never by filtering an internal budget export.
(function(root){
'use strict';
const R=root.TSAVRoster||require('./roster.js');
const A=root.TSAVAssets||require('./assets.js');
const B=root.TSAVBooking||require('./booking.js');
const O=root.TSAVOperations||require('./operations.js');
const T=root.TSAVThermal||require('./thermal.js');
const esc=v=>String(v??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const norm=s=>String(s||'').trim().replace(/\s+/g,' ').toLowerCase();
const usd=new Intl.NumberFormat('en-US',{style:'currency',currency:'USD'});
const money=n=>usd.format(n);
const times=s=>(s||'').replace('T',' ');
const amount=n=>Math.round(n*100)/100;
// Match ShowServer.publish. Two-decimal quantities and prices give an exact
// integer product for every valid line. Round half up once, at the line.
const hundredths=n=>Math.round(n*100);
const extension=(qty,price)=>Math.floor((hundredths(qty)*hundredths(price)+50)/100)/100;
const sum=arr=>amount(arr.reduce((n,v)=>n+v,0));
const delta=v=>(v>0?'+':'')+money(v);
const hrs=h=>Number(h.toFixed(2))+' h';
const pct=(gross,price)=>price>0?(gross*100/price).toFixed(1)+'% margin':'No selling price';
const txt=v=>typeof v==='string'&&!v.includes('\0');
const nonempty=v=>txt(v)&&!!v.trim();
const currency=(n,signed=false)=>Number.isFinite(n)&&Math.abs(n)<=1e8&&(signed||n>=0)&&Math.abs(n-amount(n))<.000001;
const by=(list,id)=>(list||[]).find(x=>x.id===id);
const update=(list,item)=>by(list,item.id)?list.map(x=>x.id===item.id?item:x):[...(list||[]),item];
const required=(ok,message='Check the commercial records for this show.')=>{if(!ok)throw Error(message)};
const fields=(r,names)=>names.every(k=>txt(r[k]));
function distinct(rows){
  required(Array.isArray(rows));
  const seen=new Set();
  for(const row of rows){
    required(nonempty(row?.id)&&!seen.has(row.id),'Missing or duplicate record ID.');
    seen.add(row.id);
  }
}
const categories=['Equipment','Labor','Transportation','Hotel','Per diem','Cross-rental','Other'];
const tiers=['Standard','Plus','Signature'];
const blankQuote=()=>({company:'',client:'',contact:'',ref:'',terms:'',accent:'#17638f',expires:'',tiers:[...tiers],lines:[]});
function checkQuote(q){
  required(q&&fields(q,['company','client','contact','ref','terms','accent','expires'])&&/^#[a-f0-9]{6}$/i.test(q.accent),'Check the proposal header and color.');
  if(q.expires)R.instant(q.expires+'T00:00','UTC');
  required(Array.isArray(q.tiers)&&q.tiers.length===3&&q.tiers.every(nonempty)&&new Set(q.tiers.map(norm)).size===3,'Name three distinct pricing tiers.');
  distinct(q.lines);
  for(const l of q.lines){
    required(nonempty(l.name)&&txt(l.detail)&&[-1,0,1,2].includes(l.tier)&&['included','optional','selected'].includes(l.option),'Check package name, tier and option.');
    required(currency(l.qty)&&hundredths(l.qty)>0&&currency(l.price)&&currency(extension(l.qty,l.price)),'Check package quantity and unit price.');
  }
  for(const t of prices(q))required(currency(t.total),'Tier total is too large.');
}
function prices(q){
  return q.tiers.map((name,index)=>{
    const lines=q.lines.filter(l=>l.tier===-1||l.tier===index).map(l=>({...l,total:extension(l.qty,l.price)}));
    const sub=kind=>lines.reduce((n,l)=>n+(l.option===kind?hundredths(l.total):0),0)/100;
    const base=sub('included'),extras=sub('selected');
    return {name,lines,base,extras,total:amount(base+extras),optional:sub('optional')};
  });
}
function adopt(s,index){
  checkQuote(s.proposal);
  const chosen=prices(s.proposal)[index];
  required(chosen?.lines.some(l=>l.option!=='optional'),'Include a package in this tier first.');
  required(!s.originalEstimate,'The base estimate is locked. Use a change order to adjust pricing.');
  return {...s.budget,lines:s.budget?.lines||[],revenue:chosen.total};
}

// A clock keeps the zone in force at entry, even if the venue later changes.
// Split shifts can use separate overtime thresholds. Breaks are unpaid.
function worked(c){
  required(nonempty(c.person)&&fields(c,['role','zone','start','end','note']),'Enter a crew member and shift times.');
  required(currency(c.rate)&&currency(c.threshold)&&c.threshold<=168&&currency(c.factor)&&c.factor>=1&&c.factor<=100,'Check hourly rate, regular hours and overtime multiplier.');
  required(Number.isSafeInteger(c.deduct)&&c.deduct>=0&&c.deduct<10080,'Enter whole unpaid minutes.');
  distinct(c.breaks);
  const instant=t=>R.instant(t,c.zone);
  const start=instant(c.start),end=c.end?instant(c.end):Infinity;
  required(end>start&&(!c.end||end-start<=604800000),'Enter a later clock-out within seven days. Include the date for overnight work.');
  let last=start,unpaid=c.deduct;
  for(const b of c.breaks){
    required(txt(b.end));
    const a=instant(b.start),z=b.end?instant(b.end):Infinity;
    required(a>=last&&z>=a&&z<=end,'Check break times against the shift and each other.');
    if(b.end)unpaid+=(z-a)/60000;
    last=z;
  }
  const minutes=c.end?(end-start)/60000-unpaid:0;
  required(!c.end||minutes>0,'Breaks must be shorter than the shift.');
  const regular=Math.min(minutes/60,c.threshold),ot=minutes/60-regular;
  const cost=amount((regular+ot*c.factor)*c.rate);
  required(currency(cost),'Shift cost is too large.');
  return {start,end,regular,ot,unpaid,cost,paused:last===Infinity};
}
function clock(c,action,now=Date.now(),id=root.crypto.randomUUID()){
  const prev=worked(c),when=R.at(now,c.zone);
  required(!c.end&&['pause','resume','stop'].includes(action),'This shift has ended.');
  const breaks=c.breaks.slice();
  if(action==='pause'){
    required(!prev.paused,'This shift is already on break.');
    breaks.push({id,start:when,end:''});
  }else if(prev.paused)breaks[breaks.length-1]={...breaks.at(-1),end:when};
  else required(action==='stop','Start a break first.');
  const next={...c,breaks,end:action==='stop'?when:''};
  worked(next);return next;
}
function labor(s){
  const list=(s.timecards||[]).map(c=>({...c,...worked(c),clockIn:c.start,clockOut:c.end})).sort((a,b)=>b.start-a.start);
  const total=key=>list.reduce((n,c)=>n+c[key],0);
  return {list,regular:total('regular'),ot:total('ot'),cost:amount(total('cost')),open:list.filter(c=>!c.clockOut).length};
}
function baseline(db,s){
  const budget=O.summary(db,s);
  const costs=Object.fromEntries(categories.map(k=>[k,budget.totals.get(k)||0]));
  const workers=budget.all.filter(l=>l.category==='Labor').map(l=>({name:l.name,hours:l.qty*(l.hours+l.ot),cost:l.amount}));
  const hours=sum(workers.map(w=>w.hours));
  return {costs,hours,workers,revenue:budget.revenue};
}
function impact(c){
  return {Equipment:amount(c.qty*c.unit),Labor:amount(c.hours*c.rate),Other:c.other};
}
function estimate(db,s){
  const base=s.originalEstimate||baseline(db,s);
  const costs={...base.costs},approved=(s.changeOrders||[]).filter(c=>c.status==='approved');
  for(const c of approved)for(const [k,v] of Object.entries(impact(c)))costs[k]=amount(costs[k]+v);
  const hours=sum([base.hours,...approved.map(c=>c.hours)]),cost=sum(Object.values(costs));
  const revenue=sum([base.revenue,...approved.map(c=>c.price)]);
  return {base,costs,hours,revenue,cost,profit:amount(revenue-cost),approved};
}
function checkChange(c){
  required(nonempty(c.title)&&nonempty(c.client)&&fields(c,['request','key','equipment','person','event','schedule','from','to','date','decision','by']),'Enter a description and requester.');
  required(['requested','approved','declined'].includes(c.status)&&Number.isFinite(Date.parse(c.date)),'Check change order status and request date.');
  if(c.status!=='requested')required(nonempty(c.by)&&Number.isFinite(Date.parse(c.decision)),'Record who decided this change.');
  required(Number.isInteger(c.qty)&&Math.abs(c.qty)<=1e6&&(!c.qty||c.key)&&currency(c.unit)&&(!c.unit||c.qty),'Select equipment and enter a signed whole quantity.');
  required(currency(c.hours,true)&&Math.abs(c.hours)<=1e5&&currency(c.rate)&&(!c.rate||c.hours)&&currency(c.other,true)&&currency(c.price,true),'Check labor, other costs and selling price.');
  required(Object.values(impact(c)).every(n=>currency(n,true)),'Change order amount is too large.');
  if(c.event)required(c.from&&c.to&&c.to>=c.from,'Enter the revised start and end.');
  else required(!c.from&&!c.to,'Choose the appointment to reschedule.');
}
// Return a candidate. A failed gear or schedule edit must never partially
// commit, and later changes to the working budget cannot rewrite the baseline.
function decide(db,s,id,status,person,now=new Date()){
  const c=by(s.changeOrders,id);
  required(c?.status==='requested'&&['approved','declined'].includes(status),'Only pending orders can be decided.');
  const order={...c,status,by:person.trim(),decision:now.toISOString()};
  checkChange(order);
  const next={...s,changeOrders:update(s.changeOrders,order)};
  if(status==='declined')return next;
  next.originalEstimate=s.originalEstimate||baseline(db,s);
  if(c.qty){
    required(db.stock.some(p=>p.key===c.key),'The equipment no longer exists. Edit the request.');
    const old=s.items.find(i=>i.key===c.key)||{key:c.key,qty:0,ordered:0,sourceQty:0,sourceOrdered:0};
    const qty=old.qty+c.qty;
    const units=(db.assets||[]).filter(a=>a.showId===s.id&&a.key===c.key).length;
    const ordered=B.linesFor(s).get(c.key)?.ordered||0;
    required(qty>=ordered+units&&Number.isSafeInteger(qty),'Quantity cannot fall below booked rentals or units already out.');
    next.items=s.items.filter(i=>i.key!==c.key).concat({...old,qty,manual:true});
  }
  if(c.event){
    const event=by(s.events,c.event);
    required(event&&!event.allDay&&event.start===c.beforeStart&&event.end===c.beforeEnd,'The original appointment changed. Edit the request before approval.');
    R.instant(c.from,R.warehouse(db));R.instant(c.to,R.warehouse(db));
    required(c.to>c.from||!['flight','truck','rental'].includes(event.type),'A trip requires an end after the start.');
    next.events=update(s.events,{...event,start:c.from,end:c.to});
  }
  const est=estimate(db,next);
  required(est.revenue>=0&&est.hours>=0&&Object.values(est.costs).every(n=>n>=0),'This change would make the price, hours or a cost category negative.');
  return next;
}
function validate(db){
  const workers=new Map();
  for(const s of db.shows){
    if(s.proposal!==undefined)checkQuote(s.proposal);
    for(const key of ['timecards','changeOrders','incidents'])if(s[key]!==undefined)distinct(s[key]);
    for(const c of s.timecards||[]){
      const times=worked(c),name=norm(c.person);
      if(!workers.has(name))workers.set(name,[]);
      workers.get(name).push(times);
    }
    for(const c of s.changeOrders||[]){
      checkChange(c);
      if(c.event){
        R.instant(c.from,'UTC');R.instant(c.to,'UTC');
        required(fields(c,['beforeStart','beforeEnd']));
      }
      if(c.status==='approved')required(s.originalEstimate,'Approved changes require an original estimate.');
    }
    if(s.originalEstimate){
      const v=s.originalEstimate;
      required([v.hours,v.revenue,...categories.map(k=>v.costs?.[k])].every(n=>Number.isFinite(n)&&n>=0));
      required(Array.isArray(v.workers)&&v.workers.every(w=>nonempty(w?.name)&&Number.isFinite(w.hours)&&Number.isFinite(w.cost)));
    }
    if(s.actuals!==undefined)required(nonempty(s.actuals?.prepared)&&txt(s.actuals.notes)&&currency(s.actuals.revenue)&&
      categories.filter(k=>k!=='Labor').every(k=>currency(s.actuals.costs?.[k])),'Enter actual revenue, expense totals and reviewer.');
    for(const i of s.incidents||[])required(nonempty(i.title)&&fields(i,['owner','notes'])&&['Open','Resolved'].includes(i.status)&&Number.isFinite(Date.parse(i.when)),'Check issue details.');
  }
  for(const shifts of workers.values()){
    shifts.sort((a,b)=>a.start-b.start);
    for(let i=1;i<shifts.length;i++)required(shifts[i-1].end<=shifts[i].start,'This person has an overlapping timecard. End or correct the other shift first.');
  }
  return db;
}
function workerRows(planned,pay){
  const workers=new Map();
  function get(name){
    const key=norm(name)||'unassigned';
    if(!workers.has(key))workers.set(key,{name:name||'Unassigned',hours:0,actual:0,ot:0,estimate:0,cost:0});
    return workers.get(key);
  }
  for(const w of planned.base.workers){
    const item=get(w.name);item.hours+=w.hours;item.estimate+=w.cost;
  }
  for(const c of planned.approved)if(c.hours){
    const item=get(c.person);item.hours+=c.hours;item.estimate+=impact(c).Labor;
  }
  for(const c of pay.list){
    const item=get(c.person);item.actual+=c.regular+c.ot;item.ot+=c.ot;item.cost+=c.cost;
  }
  return [...workers.values()].map(w=>[w.name,amount(w.hours),amount(w.actual),amount(w.ot),amount(w.estimate),amount(w.cost),amount(w.cost-w.estimate)]);
}
const office=()=>root.TSAVOffice||(typeof require==='function'?require('./office.js'):null);
function closeout(db,s){
  const planned=estimate(db,s),pay=labor(s);
  const tickets=(db.tickets||[]).filter(t=>t.showId===s.id);
  const repairs=sum(tickets.map(t=>Number.isFinite(t.parts)?t.parts:0));
  const recorded=s.actuals;
  const costs={...recorded?.costs,Labor:pay.cost};
  // Linked repair parts are already in repairs. Include only the remaining
  // incident cost and credit payments actually received.
  const ledger=(root.TSAVLogistics||require('./logistics.js')).actuals(db,s);
  if(recorded)costs.Other=amount(costs.Other+repairs+ledger.adjustment+ledger.supplies);
  const cost=recorded?sum(categories.map(k=>costs[k])):null;
  const profit=recorded?amount(recorded.revenue-cost):null;
  const trips=A.reconciliation(db,s);
  const issues=[
    ...ledger.claims.map(c=>['Claim',c.label,money(c.loss)+' loss / '+money(c.paid)+' recovered / '+money(c.balance)+' outstanding']),
    ...trips.filter(t=>t.result!=='Returned').map(t=>[t.result,t.barcode,t.note]),
    ...tickets.map(t=>['Service',t.title,t.status+' / '+money(t.parts||0)]),
    ...T.rows(s).filter(t=>t.status==='Fault').map(t=>['Line fault',t.id,t.notes]),
    ...(s.production?.tasks||[]).filter(t=>!t.done).map(t=>['Unfinished task',t.name,t.who||'']),
    ...(s.incidents||[]).map(t=>[t.status,t.title,[t.owner,t.notes].filter(Boolean).join(' / ')])
  ];
  if(pay.open)issues.push(['Labor',pay.open+' open shifts','Only completed shifts contribute to actuals.']);
  for(const c of pay.list)if(!c.rate)issues.push(['Labor',c.person,'Zero rate on '+times(c.clockIn)+'. Verify labor cost.']);
  const checks=office()?.reconcile(db,s,planned,pay)||[];
  const pending=checks.filter(c=>!c.ack);
  if(planned.hours&&!pay.list.length&&(!office()||pending.some(c=>c.type==='Labor')))
    issues.push(['Labor','No timecards','Enter actual hours before relying on margin.']);
  if(planned.hours&&pay.list.length&&amount(pay.regular+pay.ot)<planned.hours&&pending.some(c=>c.type==='Labor'))
    issues.push(['Labor','Missing hours',pending.filter(c=>c.type==='Labor').map(c=>c.title).join(', ')+' / Match the planned shifts to completed timecards.']);
  const provisional=!recorded||pending.length>0||issues.some(row=>row[0]==='Labor');
  return {planned,pay,costs,cost,profit,repairs,ledger,issues,trips,recorded,workers:workerRows(planned,pay),checks,provisional};
}

const cell=(tag,s)=>'<'+tag+'>'+esc(s)+'</'+tag+'>';
function table(head,values,actions=null){
  return '<div class="op-table"><table><thead><tr>'+head.map(v=>cell('th',v)).join('')+
    (actions?'<th>Actions</th>':'')+'</tr></thead><tbody>'+values.map((row,i)=>'<tr>'+row.map(v=>cell('td',v)).join('')+
    (actions?'<td><div class="row">'+actions(i)+'</div></td>':'')+'</tr>').join('')+'</tbody></table></div>';
}
const button=(act,title,cls='',disabled=false)=>'<button type="button" data-biz="'+act+'" class="'+cls+'" '+(disabled?'disabled':'')+'>'+esc(title)+'</button>';
const small=(act,title)=>button(act,title,'small');
const title=(text,body,buttons='')=>'<div class="op-title"><div><h2>'+esc(text)+'</h2><p>'+esc(body)+'</p></div><div class="row">'+buttons+'</div></div>';
const tile=(label,value,note='',warn=false)=>'<article class="op-tile '+(warn?'amber':'')+'"><span>'+esc(label)+'</span><strong>'+esc(value)+'</strong><small>'+esc(note)+'</small></article>';
const tiles=(...items)=>'<div class="op-tiles">'+items.join('')+'</div>';
const panel=(name,body,buttons='')=>'<div class="op-card"><div class="op-line"><h3>'+esc(name)+'</h3><div class="row">'+buttons+'</div></div>'+body+'</div>';
const none=x=>'<p class="op-empty">'+esc(x)+'</p>';
const notice=x=>'<div class="ops-note">'+esc(x)+'</div>';
const field=(name,label,value='',attrs='')=>'<label>'+esc(label)+'<input name="'+name+'" value="'+esc(value)+'" '+attrs+'></label>';
const text=(k,l,v='',needed=false,attrs='')=>field(k,l,v,'maxlength="170" '+(needed?'required ':'')+attrs);
const area=(k,l,v='',max=1200)=>'<label>'+esc(l)+'<textarea name="'+k+'" rows="3" maxlength="'+max+'">'+esc(v)+'</textarea></label>';
const num=(k,l,v=0,min=0,step=.01,max=1e8)=>field(k,l,v,'type="number" required min="'+min+'" max="'+max+'" step="'+step+'"');
const select=(k,label,v,options)=>'<label>'+esc(label)+'<select name="'+k+'">'+options.map(([value,name])=>'<option value="'+esc(value)+'" '+(String(value)===String(v)?'selected':'')+'>'+esc(name)+'</option>').join('')+'</select></label>';
const two=(a,b)=>'<div class="ops-two">'+a+b+'</div>';
const stamp=(k,l,v='',needed=false)=>field(k,l,v,'type="datetime-local"'+(needed?' required':''));
const modalClose=()=>document.getElementById('modal').close();
const saveHtml=(ctx,file,doc)=>ctx.download(file+'.html',new Blob([doc],{type:'text/html'}));
function commit(ctx,target,patch,message){
  required(ctx.show===target&&ctx.db.shows.includes(target),'Booking changed. Reopen the editor.');
  const next={...target,...patch};
  const db={...ctx.db,shows:update(ctx.db.shows,next)};
  validate(db);
  Object.assign(target,patch);modalClose();ctx.save(message);
}
function actions(work,ctx,handler){
  work.onclick=e=>{
    const action=e.target.closest('[data-biz]')?.dataset.biz;
    if(!action)return;
    const [key,n]=action.split('-');
    try{handler(key,Number(n))}catch(ex){ctx.toast(ex.message)}
  };
}
function removable(ctx,form,item,remove){
  if(!item)return;
  form.querySelector('[data-biz=remove]').onclick=()=>ctx.confirmAction('Remove this entry?','This removes the selected record from this booking.',remove,'Remove');
}
const trash=item=>item?button('remove','Remove','ops-left danger'):'';
function paper(name,body,accent='#125a7a'){
  required(/^#[0-9a-f]{6}$/i.test(accent));
  return '<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">'+
    '<meta http-equiv="Content-Security-Policy" content="default-src &apos;none&apos;; style-src &apos;unsafe-inline&apos;"><title>'+esc(name)+'</title>'+
    '<style>*{box-sizing:border-box}body{font:15px/1.48 system-ui,sans-serif;color:#14283c;margin:3vw auto;padding:16px;max-width:1000px;overflow-wrap:anywhere}'+
    '.mast{display:flex;justify-content:space-between;gap:10px;flex-wrap:wrap;padding:16px 0 22px;border-top:7px solid '+accent+';border-bottom:1px solid #b6c6d4}.mast b{font-size:21px}.mast small{display:block}'+
    'h1{font-size:32px;margin:28px 0 0}h2,h3{break-after:avoid;margin:24px 0 9px}p{white-space:pre-wrap}table{border-collapse:collapse;width:100%;font-size:14px}tr{break-inside:avoid}th,td{padding:9px 6px;border-bottom:1px solid #d5e0e7;text-align:left;vertical-align:top;white-space:pre-line}th{color:#39526b}td:last-child,th:last-child{text-align:right}'+
    '.op-table{overflow:auto}section{break-inside:avoid}.total{border-top:2px solid '+accent+';text-align:right;font-size:17px;padding-top:8px}'+
    '@page{margin:15mm}@media print{body{padding:0;margin:0;font-size:11pt}.op-table{overflow:visible}td,th{font-size:9pt}thead{display:table-header-group}}</style></head><body>'+body+'</body></html>';
}
function clientHeader(s,q,label){
  return '<div class="mast"><div><b>'+esc(q.company||'Event production')+'</b><small>'+esc(q.contact)+'</small></div><div>'+esc(label)+'<small>'+esc(q.ref)+'</small></div></div>'+
    '<h1>'+esc(s.name)+'</h1><p>'+[q.client,s.venue].filter(Boolean).map(esc).join(' / ')+'</p>';
}
function proposalHtml(s){
  const q=s.proposal;
  checkQuote(q);
  required(nonempty(q.company)&&nonempty(q.client)&&q.lines.length,'Add a company, a client and at least one package.');
  let out=clientHeader(s,q,'Production estimate')+'<p>Prices in USD before tax.'+(q.expires?' Valid through '+esc(q.expires)+'.':'')+'</p>';
  for(const t of prices(q).filter(t=>t.lines.length)){
    out+='<section><h2>'+esc(t.name)+'</h2>'+table(['Package','Selection','Qty','Unit price','Total'],t.lines.map(l=>[
      [l.name,l.detail].filter(Boolean).join('\n'),l.option==='included'?'Included':l.option==='optional'?'Optional':'Selected upgrade',l.qty,money(l.price),money(l.total)]))+
      '<p class="total"><strong>'+esc(t.name)+' total &nbsp; '+money(t.total)+'</strong></p></section>';
  }
  out+='<p>Choose one tier. Optional upgrades are excluded from totals until selected.</p>';
  if(q.terms)out+='<h2>Terms</h2><p>'+esc(q.terms)+'</p>';
  return paper(s.name+' estimate',out,q.accent);
}
function proposals(ctx,work){
  const {show:s,db}=ctx,q=s.proposal||blankQuote();
  const plans=prices(q),store=next=>commit(ctx,s,{proposal:next},'Proposal saved.');
  const products=new Map(db.stock.map(x=>[x.key,x]));
  const templates=[...(db.kits||[]).map(k=>({name:k.name,qty:1,title:'Kit / '+k.name,detail:k.lines.map(i=>i.qty+' × '+(products.get(i.key)?.name||i.key)).join('\n')})),
    ...s.items.filter(i=>i.qty>0).map(i=>({name:products.get(i.key)?.name||i.key,title:'Pull / '+(products.get(i.key)?.name||i.key),qty:i.qty,detail:''}))];
  const optionLabel={included:'Included',selected:'Selected upgrade',optional:'Optional upgrade'};
  work.innerHTML=title('Client proposals','Client prices in USD. Internal rates and margin stay private.',
    button('brand','Brand & terms')+button('print','Export proposal','',!q.lines.length)+button('add','+ Package','primary'))+
    '<div class="op-card biz-brand" style="border-left-color:'+q.accent+'"><div><strong>'+esc(q.company||'Set your company name')+'</strong><p>'+
    esc([q.client,q.contact,q.ref,q.expires&&'Valid through '+q.expires].filter(Boolean).join(' / ')||'Choose Brand & terms to customize the printable document.')+'</p></div>'+
    '<span class="op-badge">Budget price '+money(s.budget?.revenue||0)+'</span></div>'+
    '<div class="op-tiles">'+plans.map((t,i)=>'<article class="op-tile"><span>'+esc(t.name)+'</span><strong>'+money(t.total)+'</strong><small>'+
    money(t.base)+' base + '+money(t.extras)+' upgrades</small><small>'+money(t.optional)+' optional</small>'+
    button('adopt-'+i,'Use for budget','small',!!s.originalEstimate||!t.lines.some(l=>l.option!=='optional'))+'</article>').join('')+'</div>'+
    (q.lines.length?table(['Package','Tier','Selection','Qty','Unit price','Total'],q.lines.map(l=>[l.name,q.tiers[l.tier]||'All tiers',optionLabel[l.option],l.qty,money(l.price),money(extension(l.qty,l.price))]),i=>
      small('edit-'+i,'Edit')+(q.lines[i].option==='included'?'':small('toggle-'+i,q.lines[i].option==='selected'?'Exclude':'Include'))):
      none('Start with a shared base, add tier-specific packages and choose which upgrades to include.'))+
    '<p class="op-message">Export creates a printable HTML estimate. Pricing a package leaves stock reservations unchanged.'+
    (s.originalEstimate?' The original estimate is locked. Use a change order to revise the selling price.':'')+'</p>';
  actions(work,ctx,(k,i)=>{
    if(k==='brand')ctx.openDialog('Brand & terms',
      two(text('company','Company',q.company,true),text('client','Prepared for',q.client,true))+
      two(text('contact','Client-facing contact',q.contact),text('ref','Estimate number',q.ref))+
      two(field('accent','Brand color',q.accent,'type="color" class="biz-color"'),field('expires','Valid through',q.expires,'type="date"'))+
      '<div class="biz-thirds">'+q.tiers.map((t,n)=>text('tier'+n,'Tier '+(n+1),t,true)).join('')+'</div>'+area('terms','Scope and terms',q.terms,4000),'Save',v=>{
        const {company,client,ref,contact,accent,expires,terms}=v;
        store({...q,company,client,ref,contact,accent,expires,terms,tiers:q.tiers.map((_,j)=>v['tier'+j].trim())});
      });
    if(k==='print')saveHtml(ctx,'Client-estimate',proposalHtml(s));
    if(k==='adopt'){
      const budget=adopt(s,i);
      ctx.confirmAction('Use '+q.tiers[i]+' as the selling price?','Change budget revenue from '+money(s.budget?.revenue||0)+' to '+money(budget.revenue)+'. Cost lines stay intact.',()=>commit(ctx,s,{budget},'Budget revenue set.'),'Use price');
    }
    const l=q.lines[i];
    const put=row=>store({...q,lines:update(q.lines,row)});
    if(k==='toggle')put({...l,option:l.option==='selected'?'optional':'selected'});
    if(k==='add'||k==='edit'){
      const form=ctx.openDialog(l?'Edit package':'Add package',
        (templates.length?select('template','Fill from a kit or pull list','',[['','Custom package'],...templates.map((x,n)=>[n,x.title])]):'')+
        text('label','Package',l?.name,true)+area('detail','Client-facing contents',l?.detail,25000)+
        two(select('tier','Applies to',l?.tier??-1,[[-1,'All tiers'],...q.tiers.map((t,i)=>[i,t])]),
          select('option','Selection',l?.option||'included',Object.entries(optionLabel)))+
        two(num('qty','Quantity',l?.qty??1,.01),num('price','Unit selling price ($)',l?.price??0)),
        'Save package',v=>put({id:l?.id||ctx.uid(),name:v.label.trim(),detail:v.detail,tier:+v.tier,option:v.option,qty:+v.qty,price:+v.price}),trash(l));
      const f=form.elements;
      if(f.template)f.template.onchange=()=>{
        if(!f.template.value)return;
        const t=templates[+f.template.value];f.label.value=t.name;f.detail.value=t.detail;f.qty.value=t.qty;
      };
      removable(ctx,form,l,()=>store({...q,lines:q.lines.filter(r=>r!==l)}));
    }
  });
}

function timecards(ctx,work){
  const {db,show:s}=ctx,pay=labor(s),planned=estimate(db,s),zone=R.venue(db,s);
  const store=next=>commit(ctx,s,{timecards:next},'Timecards updated.');
  const put=c=>store(update(s.timecards,c));
  const columns=['Crew','Role','Zone','Clock in','Clock out','Break min','Regular h','OT h','Rate USD','OT factor','Cost USD','Notes'];
  const rows=pay.list.map(c=>[c.person,c.role,c.zone,c.clockIn,c.clockOut,c.unpaid,amount(c.regular),amount(c.ot),c.rate,c.factor,c.clockOut?c.cost:'',c.note]);
  work.innerHTML=title('Crew timecards','Shifts use venue time. Configure regular hours and overtime per shift.',
    button('csv','Export CSV','',!pay.list.length)+button('manual','Enter shift')+button('start','Clock in','primary'))+
    tiles(tile('Completed shifts',hrs(pay.regular+pay.ot),hrs(pay.regular)+' regular / '+hrs(pay.ot)+' overtime'),
      tile('Actual labor',money(pay.cost),delta(amount(pay.cost-planned.costs.Labor))+' vs '+money(planned.costs.Labor)+' planned',pay.cost>planned.costs.Labor),
      tile('Still clocked in',pay.open,zone,pay.open>0))+
    (pay.list.length?table(['Crew','In','Out','Breaks','Regular','Overtime','Cost'],pay.list.map(c=>[
      c.person,times(c.clockIn)+' / '+c.zone,c.clockOut?times(c.clockOut):c.paused?'On break':'Working',c.unpaid+' min',
      c.clockOut?hrs(c.regular):'—',c.clockOut?hrs(c.ot):'—',c.clockOut?money(c.cost):'—']),i=>{
        const c=pay.list[i];return (!c.clockOut?(c.paused?small('resume-'+i,'Resume'):small('pause-'+i,'Break'))+small('stop-'+i,'Clock out'):'')+small('edit-'+i,'Edit');
      }):none('Choose Clock in to start a shift or Enter shift to record completed work.'))+
    '<p class="op-message">Costs use completed shifts only. For split calls, adjust regular hours on the second shift to reflect hours already worked. Clock times are recorded to the minute.</p>';
  actions(work,ctx,(k,i)=>{
    if(k==='csv')return ctx.csv('Crew-timecards.csv',[columns,...rows]);
    const c=by(s.timecards,pay.list[i]?.id);
    if(['pause','resume','stop'].includes(k))return put(clock(c,k,Date.now(),ctx.uid()));
    if(!['start','manual','edit'].includes(k))return;
    const roster=s.roster||[],crew=roster.map(m=>{
      const line=s.budget?.lines.find(l=>l.category==='Labor'&&(l.ref===m.id||norm(l.name)===norm(m.name)));
      return {...m,line};
    });
    const now=R.at(Date.now(),zone),b=c?.breaks||[];
    const form=ctx.openDialog(c?'Edit shift':k==='manual'?'Enter completed shift':'Clock in',
      '<p>'+esc(c?.zone||zone)+' / Enter a later date for overnight work. Check the rate before saving.</p>'+
      (crew.length?select('member','Fill from crew and budget','',[['','Enter crew manually'],...crew.map((m,n)=>[n,m.name+' / '+(m.role||'Crew')])]):'')+
      two(text('person','Crew member',c?.person,true),text('role','Role',c?.role))+
      two(stamp('start','Clock in',c?.start||now,true),stamp('end','Clock out',c?.end||'',k==='manual'))+
      two(num('rate','Hourly cost ($)',c?.rate??0),num('deduct','Additional unpaid minutes',c?.deduct??0,0,1,10079))+
      two(num('threshold','Regular hours before OT',c?.threshold??8,0,.01,168),num('factor','OT multiplier',c?.factor??1.5,1,.01,100))+
      b.map((p,n)=>two(stamp('b'+n,'Break '+(n+1)+' start',p.start,true),stamp('e'+n,'Resume',p.end))).join('')+
      area('note','Shift notes',c?.note)+'<p class="biz-preview"></p>',
      k==='start'?'Clock in':'Save shift',()=>put(read()),trash(c));
    const f=form.elements;
    if(f.member)f.member.onchange=()=>{
      if(!f.member.value)return;
      const m=crew[+f.member.value];f.person.value=m.name;f.role.value=m.role||'';
      f.rate.value=m.line?.rate??0;f.factor.value=m.line?.factor??1.5;f.threshold.value=m.line?.hours??8;preview();
    };
    function read(){
      return {id:c?.id||ctx.uid(),zone:c?.zone||zone,person:f.person.value.trim(),role:f.role.value.trim(),note:f.note.value,
        start:f.start.value,end:f.end.value,rate:+f.rate.value,deduct:+f.deduct.value,threshold:+f.threshold.value,factor:+f.factor.value,
        breaks:b.map((p,n)=>({id:p.id,start:f['b'+n].value,end:f['e'+n].value}))};
    }
    function preview(){
      const output=form.querySelector('.biz-preview');
      try{
        const shift=read(),w=worked(shift);
        output.textContent=(w.end===Infinity?'Open shift':hrs(w.regular)+' regular + '+hrs(w.ot)+' OT / '+money(w.cost))+
          (!shift.rate?' / Zero rate. Check your labor cost.':'');
      }catch(err){output.textContent=err.message}
    }
    form.oninput=preview;preview();
    removable(ctx,form,c,()=>store(s.timecards.filter(v=>v!==c)));
  });
}
const scheduleLabel=c=>c.event?c.schedule+' / '+times(c.from)+' – '+times(c.to):'';
const equipmentLabel=c=>c.qty?(c.qty>0?'+':'')+c.qty+' × '+c.equipment:'';
function changeHtml(s,c,index){
  const q=s.proposal||blankQuote(),costName='Change '+(index+1);
  const content=clientHeader(s,q,costName)+'<h2>'+esc(c.title)+'</h2><p>Requested by '+esc(c.client)+' on '+esc(c.date.slice(0,10))+'</p>'+
    '<p>'+esc(c.request)+'</p>'+table(['Scope','Revision'],[
      ['Equipment',equipmentLabel(c)||'Unchanged'],['Labor',[c.person,hrs(c.hours)].filter(Boolean).join(' / ')],
      ['Schedule (warehouse time)',scheduleLabel(c)||'Unchanged'],['Selling price adjustment',delta(c.price)]])+
    '<p class="total">'+esc(c.status==='requested'?'Awaiting decision':c.status+' / '+c.by+' / '+c.decision.slice(0,10))+'</p>';
  return paper(s.name+' '+costName,content,q.accent);
}
function changes(ctx,work){
  const {db,show:s}=ctx,list=s.changeOrders||[],plan=estimate(db,s);
  const pending=list.filter(c=>c.status==='requested');
  const rows=list.map((c,i)=>[i+1,c.title,c.client,c.status,c.by,c.date,c.decision,c.request,equipmentLabel(c),c.person,c.hours,scheduleLabel(c),
    ...Object.values(impact(c)),c.price]);
  work.innerHTML=title('Production change orders','Track client requests. Approval updates the pull list, revised estimate and selected appointment.',
    button('csv','Export CSV','',!list.length)+button('add','+ Request','primary'))+
    tiles(tile('Pending',pending.length,delta(sum(pending.map(c=>c.price)))+' requested',pending.length>0),
      tile('Revised price',money(plan.revenue),money(plan.base.revenue)+' original'),
      tile('Revised cost',money(plan.cost),hrs(plan.hours)+' labor'),
      tile('Revised gross profit',money(plan.profit),pct(plan.profit,plan.revenue),plan.profit<0))+
    (s.originalEstimate?notice('The original estimate is locked. Later Budget edits stay separate. Record additional scope or credits here.'):'')+
    (list.length?table(['Request','Status','Equipment','Labor','Schedule','Cost','Price'],list.map((c,i)=>[
      '#'+(i+1)+' / '+c.title+' / '+c.client,c.status+(c.by?' / '+c.by:''),equipmentLabel(c)||'—',
      [c.person,hrs(c.hours)].filter(Boolean).join(' / '),scheduleLabel(c)||'—',delta(sum(Object.values(impact(c)))),delta(c.price)]),i=>
        (list[i].status==='requested'?small('decide-'+i,'Review')+small('edit-'+i,'Edit'):'')+small('print-'+i,'Client copy')):
      none('Enter a client request to see its impact before approval. Negative amounts represent credits.'))+
    '<p class="op-message">Approval records labor requirements without creating shifts. Review reservations, vehicle overlaps and revised crew packets after changing the schedule. Make room design changes separately.</p>';
  actions(work,ctx,(k,i)=>{
    const c=list[i];
    if(k==='csv')return ctx.csv('Change-orders.csv',[['Number','Title','Client','Status','Decided by','Requested','Decision','Scope','Equipment','Labor','Hours','Schedule','Gear cost','Labor cost','Other cost','Selling price'],...rows]);
    if(k==='print')return saveHtml(ctx,'Change-'+(i+1),changeHtml(s,c,i));
    if(k==='decide'){
      const add=impact(c),adjust=sum(Object.values(add));
      return ctx.openDialog('Review change '+(i+1),
        '<h3>'+esc(c.title)+'</h3><p>'+esc(c.request)+'</p>'+
        table(['Change','Impact'],[['Equipment',equipmentLabel(c)],['Labor',c.person+' / '+hrs(c.hours)],['Schedule',scheduleLabel(c)],
          ['Cost',delta(adjust)],['Client price',delta(c.price)],['Profit',delta(amount(c.price-adjust))]])+
        '<p>Approval commits these changes. Approved records stay locked. Use another request for revisions.</p>'+
        select('decision','Client decision','',[['','Choose a decision'],['approved','Approve and apply'],['declined','Decline']])+
        text('by','Decision recorded for',c.client,true),'Record decision',v=>{
          required(v.decision,'Choose a decision.');
          const next=decide(db,s,c.id,v.decision,v.by);
          commit(ctx,s,next,'Change '+v.decision+'.');
        });
    }
    if(!['edit','add'].includes(k))return;
    const events=s.events.filter(e=>!e.allDay);
    const form=ctx.openDialog(c?'Edit request':'Client change request',
      two(text('label','Change title',c?.title,true),text('client','Requested by',c?.client||s.proposal?.client,true))+
      area('request','Scope and client notes',c?.request)+
      '<h3>Equipment and crew</h3>'+
      select('product','Update warehouse pull',c?.key||'',[['','No quantity change'],...db.stock.map(p=>[p.key,p.name+' / '+(p.stockId||p.key)])])+
      two(num('qty','Quantity change (+/−)',c?.qty??0,-1000000,1,1000000),num('unit','Cost per item ($)',c?.unit??0))+
      text('person','Crew member or role',c?.person)+
      two(num('hours','Hours change (+/−)',c?.hours??0,-100000),num('rate','Blended hourly cost ($)',c?.rate??0))+
      '<h3>Schedule and price</h3>'+
      select('appointment','Move appointment in warehouse time',c?.event||'',[['','No appointment change'],...events.map(e=>[e.id,e.title+' / '+times(e.start)])])+
      '<div class="biz-when">'+two(stamp('from','Revised start',c?.from),stamp('to','Revised end',c?.to))+'</div>'+
      two(num('other','Other cost change ($)',c?.other??0,-1e8),num('price','Client price change ($)',c?.price??0,-1e8))+
      '<p class="biz-preview"></p>','Save request',()=>{
        const order=read();commit(ctx,s,{changeOrders:update(list,order)},'Request saved.');
      });
    const f=form.elements;
    function read(){
      const e=by(events,f.appointment.value),p=db.stock.find(p=>p.key===f.product.value);
      return {id:c?.id||ctx.uid(),title:f.label.value.trim(),client:f.client.value.trim(),request:f.request.value,
        qty:+f.qty.value,unit:+f.unit.value,key:p?.key||'',equipment:p?.name||'',person:f.person.value.trim(),hours:+f.hours.value,rate:+f.rate.value,
        event:e?.id||'',schedule:e?.title||'',beforeStart:e?.start||'',beforeEnd:e?.end||'',from:e?f.from.value:'',to:e?f.to.value:'',
        other:+f.other.value,price:+f.price.value,status:'requested',date:c?.date||new Date().toISOString(),decision:'',by:''};
    }
    function preview(){
      const change=read(),cost=sum(Object.values(impact(change)));
      form.querySelector('.biz-when').hidden=!change.event;
      form.querySelector('.biz-preview').textContent='Cost '+delta(cost)+' / Gross profit '+delta(amount(change.price-cost));
    }
    f.appointment.onchange=()=>{
      const e=by(events,f.appointment.value);
      f.from.value=e?.start||'';f.to.value=e?.end||'';preview();
    };
    form.oninput=preview;preview();
  });
}

function reportRows(r){
  const {planned:p,pay,costs,cost,profit,recorded:a}=r;
  const baseCost=sum(Object.values(p.base.costs));
  const comp=(name,old,estimate,actual)=>[name,old,estimate,actual??'',actual==null?'':amount(actual-estimate)];
  return [
    ...categories.map(k=>comp(k,p.base.costs[k],p.costs[k],costs[k])),
    comp('Total cost',baseCost,p.cost,cost),
    comp('Revenue',p.base.revenue,p.revenue,a?.revenue),
    comp('Gross profit',amount(p.base.revenue-baseCost),p.profit,profit),
    comp('Paid hours',p.base.hours,p.hours,amount(pay.regular+pay.ot))
  ];
}
const reportHead=['USD / hours','Original','Approved plan','Actual','Actual − plan'];
const issueHead=['Record','Item','Details'];
const checkHead=['Check','Source','Difference','Review'];
const checkRows=r=>r.checks.map(x=>[x.type,x.title,x.details,x.ack?x.ack.by+' / '+x.ack.reason+' / '+x.ack.at:'Pending']);
const workerHead=['Crew / role','Planned h','Paid h','OT h','Plan USD','Actual USD','Variance USD'];
function workerTable(r){
  return table(workerHead,r.workers.map(([name,h,a,ot,plan,actual,variance])=>[name,h,a,ot,money(plan),money(actual),delta(variance)]));
}
function reportTable(r){
  const formatted=reportRows(r).map(([title,...values])=>[title,...values.map(v=>v===''?'Pending':title==='Paid hours'?hrs(v):money(v))]);
  return table(reportHead,formatted);
}
function reportNote(r){
  const incomplete=r.provisional;
  return [incomplete?'Provisional results.':'',r.recorded?'Reviewed by '+r.recorded.prepared+'.':'Enter revenue and nonlabor costs to calculate actual profit.',
    'Labor includes completed shifts. Other includes '+money(r.repairs)+' in service parts, '+money(r.ledger.supplies)+' in supplies and '+money(r.ledger.adjustment)+' in net claim adjustments. Outstanding claims '+money(r.ledger.balance)+'.',
    r.recorded?payout(r):'',r.recorded?.notes].filter(Boolean).join(' ');
}
function payout(r){
  return 'Planned '+pct(r.planned.profit,r.planned.revenue)+'. Actual '+pct(r.profit,r.recorded.revenue)+'.';
}
function reportHtml(s,r){
  const h='Post-show report';
  return paper(s.name+' / '+h,clientHeader(s,s.proposal||blankQuote(),h+' / Internal')+
    '<p>'+esc(reportNote(r))+'</p>'+reportTable(r)+(r.checks.length?'<h2>Closeout review</h2>'+table(checkHead,checkRows(r)):'')+
    (r.workers.length?'<h2>Labor</h2>'+workerTable(r):'')+'<h2>Operations</h2><p>'+r.trips.length+' serialized checkouts. '+
    hrs(r.pay.ot)+' overtime.</p>'+(r.issues.length?table(issueHead,r.issues):'<p>No recorded issues.</p>'));
}
function report(ctx,work){
  const {db,show:s}=ctx,r=closeout(db,s),{recorded:a,planned:p,pay}=r,incidents=s.incidents||[];
  const payDelta=amount(pay.cost-p.costs.Labor),profitDelta=a?amount(r.profit-p.profit):null;
  const damaged=r.trips.filter(t=>t.result==='Damaged').length;
  work.innerHTML=title('Post-show report','Compare the original estimate, approved scope and recorded actuals.',
    button('csv','Export CSV')+button('print','Printable report')+button('actuals',a?'Edit actuals':'Enter actuals','primary'))+
    tiles(tile(r.provisional?'Provisional gross profit':'Recorded gross profit',a?money(r.profit):'Pending',a?delta(profitDelta)+' vs plan / '+pct(r.profit,a.revenue):'Enter actuals to compare',profitDelta<0||r.provisional),
      tile('Labor vs plan',delta(payDelta),hrs(pay.ot)+' overtime / '+pay.open+' open shifts',payDelta>0||pay.open>0),
      tile('Damaged returns',damaged,r.trips.length+' serialized checkouts / '+money(r.repairs)+' parts',damaged>0))+
    panel('Closeout review',r.checks.length?table(checkHead,checkRows(r),i=>{
      const row=r.checks[i];
      return (row.type==='Labor'?small('cards','Timecards'):small('invoices','Invoices'))+(row.hard?'':row.ack?small('reopen-'+i,'Reopen'):small('resolve-'+i,'Explain'));
    })+'<p>Correct missing entries first. Record an explanation for a cancellation, an external settlement or a verified variance. Changed amounts require fresh review.</p>':
      '<p>'+(a?'No unmatched charges or planned shifts.':'Enter actuals to compare bills and invoices.')+'</p>',small('invoices','Invoices & bills'))+
    panel('Financial results',reportTable(r)+'<p>'+esc(reportNote(r))+'</p>',small('cards','Timecards')+small('budget','Budget'))+
    (r.workers.length?panel('Labor by crew member or role',workerTable(r)+'<p>Names match budget descriptions and change orders. Unmatched roles and crew appear separately.</p>'):'')+
    panel('Operations log',r.issues.length?table(issueHead,r.issues):'<p>No recorded issues.</p>',small('add','+ Issue'))+
    (incidents.length?panel('Issue follow-up',incidents.map((v,i)=>'<div class="op-line"><span>'+esc(v.title)+' / '+esc(v.owner)+'</span><div class="row"><span class="op-badge '+(v.status==='Resolved'?'green':'amber')+'">'+esc(v.status)+'</span>'+small('edit-'+i,'Edit')+'</div></div>').join('')):'');
  actions(work,ctx,(k,i)=>{
    if(k==='cards'||k==='budget'||k==='invoices')return ctx.go(k==='cards'?'timecards':k);
    if(k==='resolve'||k==='reopen'){
      const row=r.checks[i];
      if(!row||row.hard)return;
      const rest=(s.closeoutChecks||[]).filter(c=>c.id!==row.id);
      if(k==='reopen')return commit(ctx,s,{closeoutChecks:rest},'Reopened for review.');
      ctx.openDialog('Explain variance',notice(row.title+' / '+row.details)+text('by','Reviewed by','',true)+area('reason','Evidence or reason',''),
        'Accept variance',v=>{
          required(nonempty(v.by)&&nonempty(v.reason),'Record who reviewed it and why.');
          const review={id:row.id,title:row.title,at:new Date().toISOString(),by:v.by.trim(),reason:v.reason.trim()};
          commit(ctx,s,{closeoutChecks:[...rest,review]},'Variance reviewed.');
        });return;
    }
    if(k==='csv')return ctx.csv('Post-show-report.csv',[[s.name,'Internal report'],[reportNote(r)],reportHead,...reportRows(r),
      ['Overtime hours',amount(pay.ot)],['Damaged returns',damaged],['Service parts',r.repairs],[],checkHead,...checkRows(r),[],workerHead,...r.workers,[],issueHead,...r.issues]);
    if(k==='print')return saveHtml(ctx,'Post-show-report',reportHtml(s,r));
    if(k==='actuals'){
      const keys=categories.filter(k=>k!=='Labor');
      const rentals=sum(A.costs(db,s).map(v=>v.amount));
      const bills=office()?.billTotals(s)||{},invoices=office()?.billing(s,''),invoiceValue=invoices?.active.length?invoices.total:'';
      const inputs=keys.map((name,n)=>num('expense'+n,name+' ($)',a?.costs[name]??(bills[name]||(name==='Cross-rental'?rentals:''))));
      const form=ctx.openDialog('Record actual costs',
        '<p>Use final costs in USD. Enter 0 for unused categories. Check the initial suggestions from issued invoices, vendor bills and confirmed rentals against your records.</p>'+
        (s.originalEstimate?'':notice('Saving actuals locks a copy of the current budget as the original estimate for this report.'))+
        two(text('prepared','Reviewed by',a?.prepared,true),num('revenue','Actual revenue ($)',a?.revenue??invoiceValue))+
        two(inputs[0],inputs[1])+two(inputs[2],inputs[3])+two(inputs[4],inputs[5])+
        '<p>Exclude labor, ticket parts, claims, recoveries and supplies. Planner counts these automatically.</p>'+
        area('notes','Lessons learned and follow-up',a?.notes),
        'Save actuals',v=>commit(ctx,s,{originalEstimate:p.base,actuals:{prepared:v.prepared.trim(),revenue:+v.revenue,notes:v.notes,
          costs:Object.fromEntries(keys.map((k,n)=>[k,+v['expense'+n]]))}},'Actuals saved.'));
      return form;
    }
    if(k==='add'||k==='edit'){
      const item=incidents[i];
      ctx.openDialog(item?'Update issue':'Operational issue',
        text('label','What happened?',item?.title,true)+two(text('owner','Owner',item?.owner),select('status','Follow-up',item?.status||'Open',[['Open','Open'],['Resolved','Resolved']]))+
        area('notes','Impact and resolution',item?.notes),'Save issue',v=>{
          const issue={id:item?.id||ctx.uid(),when:item?.when||new Date().toISOString(),title:v.label.trim(),owner:v.owner,notes:v.notes,status:v.status};
          commit(ctx,s,{incidents:update(incidents,issue)},'Issue saved.');
        });
    }
  });
}
const pages={proposals,timecards,changes,report};
function render(ctx,work,page){
  if(!ctx.show){
    work.innerHTML=none('Create a booking or link a saved design to use this tool.');
    return;
  }
  pages[page](ctx,work);
}
// Run in the packaged browser without modifying either the linked booking
// or the case currently open in any other tab.
function review(ctx,work){
  const test={...ctx,show:{...ctx.show}},target=work.ownerDocument.createElement('div');
  const s=test.show;
  for(const key of ['originalEstimate','changeOrders','actuals','incidents'])delete s[key];
  test.db={...ctx.db,shows:[s]};
  s.proposal={...blankQuote(),company:'Production',client:'QA',lines:[{id:'base',name:'Projection',tier:-1,qty:2,price:400,option:'included',detail:''}]};
  s.timecards=[{id:'shift',person:'Tech',role:'',zone:'UTC',start:'2027-01-01T08:00',end:'2027-01-01T18:30',breaks:[],deduct:30,threshold:8,factor:1.5,rate:40,note:''}];
  s.budget=adopt(s,0);
  validate(test.db);
  required(s.budget.revenue===800&&proposalHtml(s).includes('Projection')&&labor(s).cost===440,'Commercial totals failed.');
  for(const key of Object.keys(pages)){
    render(test,target,key);
    required(target.querySelector('h2')&&target.querySelector('[data-biz]'),'Missing commercial panel.');
  }
  return true;
}
const api={render,validate,review,prices,blankQuote,proposalHtml,adopt,worked,clock,labor,estimate,impact,decide,changeHtml,closeout,reportRows,reportHtml};
root.TSAVBusiness=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
