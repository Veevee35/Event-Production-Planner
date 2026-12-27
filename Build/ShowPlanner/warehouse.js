// Reusable kit definitions and the workshop ledger belong to the warehouse.
// Picks and vendor receipts stay on the booking that generated them.
(function(root){
'use strict';
const B=root.TSAVBooking||require('./booking.js');
const A=root.TSAVAssets||require('./assets.js');
const F=root.TSAVFleet||require('./fleet.js');
const Truck=root.TSAVTruck||require('./truck.js');
const uid=()=>root.crypto.randomUUID();
const need=(test,message)=>{if(!test)throw Error(message)};
const text=x=>typeof x==='string'&&!x.includes('\0');
const required=x=>text(x)&&x.trim()&&!/[\r\n]/.test(x);
const whole=x=>Number.isSafeInteger(x)&&x>0&&x<=10000000;
const cost=x=>Number.isFinite(x)&&x>=0&&Number.isSafeInteger(Math.round(x*100))&&Math.abs(x*100-Math.round(x*100))<0.0001;
const date=s=>text(s)&&/^[1-9]\d{3}-\d\d-\d\d(?:T\d\d:\d\d)?$/.test(s)&&Number.isFinite(Date.parse(s+(s.length===10?'T00:00':'')+'Z'))&&new Date(s+(s.length===10?'T00:00':'')+'Z').toISOString().slice(0,s.length)===s;
const day=s=>date(s)&&s.length===10;
const stamp=s=>date(s)&&s.length===16;
const today=db=>B.warehouseTime(db).slice(0,10);
const sum=(rows,key)=>rows.reduce((a,b)=>a+b[key],0);
const indexed=(rows,key='id')=>new Map(rows.map(r=>[r[key],r]));
const find=(rows,id)=>rows?.find(r=>r.id===id);
const currency=new Intl.NumberFormat('en-US',{style:'currency',currency:'USD'});
const money=v=>currency.format(v);
const roles=['Case','Fixture','Accessory','Cable','Spare','Equipment'];
const states={open:'Open',work:'In service',closed:'Closed'};
function records(rows,what,key='id'){
  need(Array.isArray(rows)&&rows.every(r=>required(r?.[key]))&&indexed(rows,key).size===rows.length,'Missing or duplicate '+what+'.');
}
function checkKit(db,k,stock=indexed(db.stock,'key')){
  need(required(k.id)&&required(k.name)&&text(k.notes)&&Array.isArray(k.lines)&&k.lines.length,'Enter a kit name and at least one item.');
  if(k.packed!=null){
    const box=k.packed;
    need(Array.isArray(box.dimensions)&&box.dimensions.length===3&&
      [...box.dimensions,box.mass].every(x=>Number.isFinite(x)&&x>0&&x<1000000),'Enter a positive length, width, height and gross weight.');
  }
  const seen=new Set();
  for(const l of k.lines){
    need(l&&stock.has(l.key)&&whole(l.qty)&&roles.includes(l.role),'Choose an existing product, purpose and whole quantity.');
    const pair=JSON.stringify([l.key,l.role]);
    need(!seen.has(pair),'Combine duplicate items with the same purpose.');seen.add(pair);
  }
}
function upsertKit(db,k){
  checkKit(db,k);
  const prior=find(db.kits,k.id);
  need(!db.kits?.some(x=>x!==prior&&x.name.trim().toLowerCase()===k.name.trim().toLowerCase()),'Choose another kit name.');
  if(prior)Object.assign(prior,k);else (db.kits??=[]).push(k);
}
// Materialize a pick once. Editing a reusable template never reprices or
// silently changes gear that was reserved for an earlier show.
function kitPreview(db,show,kit,n){
  need(show&&whole(n),'Choose a show and a positive whole number of kits.');
  checkKit(db,kit);
  need(!kit.packed||n<=200,'Add up to 200 packed kits at a time.');
  const add=new Map(),prior=indexed(show.items,'key'),{peak,products}=B.analyze(db,show);
  const lines=B.linesFor(show);
  for(const l of kit.lines)add.set(l.key,(add.get(l.key)||0)+l.qty*n);
  return [...add].map(([key,amount])=>{
    const item=prior.get(key),p=products.get(key),qty=(item?.qty||0)+amount;
    need(whole(qty),'Total per product must be 10,000,000 or less.');
    const {missing}=B.balance(p,{...lines.get(key),qty},peak.get(key)?.qty||0);
    return {key,name:p.name,qty,add:amount,ordered:item?.ordered||0,missing};
  });
}
function applyKit(db,show,kit,n){
  const rows=kitPreview(db,show,kit,n);
  const boxes=[];
  if(kit.packed){
    const taken=new Set([...(show.production?.cases||[]),...(show.fleet?.extras||[])].map(c=>c.id));
    let sequence=1;
    for(let i=0;i<n;i++){
      let tag;
      do{tag='K-'+String(sequence++).padStart(4,'0')}while(taken.has(tag));
      taken.add(tag);
      boxes.push({key:uid(),id:tag,tag,kitId:kit.id,name:kit.name,description:kit.notes,
        dimensions:kit.packed.dimensions.slice(),mass:kit.packed.mass,known:true,department:'',destination:'',
        floor:true,rotate:false,wave:0,contents:rows.map(r=>({key:r.key,name:r.name,qty:r.add/n}))});
    }
  }
  for(const r of rows)B.setReservation(show,r.key,r.qty,r.ordered);
  if(boxes.length)((show.fleet??={}).extras??=[]).push(...boxes);
  return rows;
}

function checkTicket(t){
  need(required(t.id)&&required(t.assetId)&&required(t.title)&&Object.hasOwn(states,t.status)&&[t.tech,t.notes,t.showId,t.showName].every(text)&&
    cost(t.parts)&&day(t.opened)&&(!t.due||day(t.due))&&(t.status==='closed'?day(t.closed)&&t.closed>=t.opened:t.closed==='')&&
    (!t.next||day(t.next)&&t.next>=(t.closed||t.opened)),'Check service dates, title and non-negative parts cost.');
  records(t.log,'service update');
  need(t.log.every(h=>stamp(h.at)&&text(h.note)&&text(h.tech)&&Object.hasOwn(states,h.status)&&cost(h.parts)),'Invalid service history.');
}
function ticket(db,data,at=B.warehouseTime(db)){
  const asset=find(db.assets,data.assetId),old=find(db.tickets,data.id);
  need(!asset?.sealId,'Reconcile the sealed case before opening a service ticket.');
  need(asset&&!asset.showId&&asset.condition!=='missing','Return or locate the asset first.');
  need(!old||old.assetId===asset.id&&old.status!=='closed','Closed tickets are part of service history.');
  need(!db.tickets?.some(t=>t!==old&&t.assetId===asset.id&&t.status!=='closed'),'Update the open ticket for this asset.');
  const damage=asset.condition==='damaged'?[...asset.history].reverse().find(h=>h.action==='damaged'):null;
  const t={id:old?.id||uid(),assetId:asset.id,title:data.title.trim(),status:data.status,
    showId:old?.showId??damage?.showId??'',showName:old?.showName??damage?.showName??'',
    opened:old?.opened||at.slice(0,10),due:data.due||'',next:data.next||'',tech:data.tech.trim(),notes:data.notes.trim(),
    closed:data.status==='closed'?at.slice(0,10):'',parts:data.parts,log:[...(old?.log||[])]};
  // Preserve the originating incident even when a repair is opened later or
  // the same serial returns damaged on two trips to this show.
  if(Number.isInteger(old?.damageIndex))t.damageIndex=old.damageIndex;
  else if(!old&&damage)t.damageIndex=asset.history.indexOf(damage);
  need(t.status!=='closed'||old&&t.tech&&t.notes,'To return to stock, record who verified the repair and what was tested.');
  t.log.push({id:uid(),at,tech:t.tech,note:t.notes,status:t.status,parts:t.parts});
  checkTicket(t);
  if(t.status==='closed'&&asset.condition==='damaged'){
    A.scan(db,null,asset.barcode,'repair',{ticket:true,note:t.title+' / '+t.tech+' / '+t.notes});
  }else if(t.status!=='closed'&&asset.condition==='ready'){
    A.scan(db,null,asset.barcode,'damaged',{note:'Service hold / '+t.title});
  }
  if(old)Object.assign(old,t);else (db.tickets??=[]).push(t);
  return t;
}
function inspections(db){
  const latest=new Map();
  for(const t of db.tickets||[])latest.set(t.assetId,t);
  return (db.assets||[]).flatMap(a=>{
    const t=latest.get(a.id);
    if(t?.status!=='closed')return !t&&a.condition==='damaged'?[{a,due:''}]:[];
    if(a.condition==='damaged')return [{a,due:''}];
    return t.next?[{a,due:t.next}]:[];
  }).sort((a,b)=>a.due.localeCompare(b.due));
}

const received=o=>sum(o.receipts,'accepted');
const remaining=o=>o.qty-received(o);
function checkPO(o){
  need([o.id,o.rentalId,o.number,o.buyer,o.vendor,o.product].every(required)&&[o.terms,o.delivery].every(text)&&
    whole(o.qty)&&day(o.issued)&&stamp(o.pickup)&&stamp(o.due)&&o.pickup<o.due&&cost(o.unit)&&cost(o.fees)&&cost(A.total(o,o)),
    'Check PO number, buyer, rental and quote details.');
  records(o.receipts,'receiving record');
  for(const r of o.receipts){
    need(required(r.by)&&stamp(r.at)&&text(r.note)&&[r.accepted,r.rejected].every(n=>n===0||whole(n))&&
      r.accepted+r.rejected>0&&(!r.rejected||r.note.trim()),'Enter received or rejected quantities, initials, date and a reason for rejected units.');
  }
  need(remaining(o)>=0,'Accepted quantity exceeds the open balance.');
}
function order(db,s,r,data){
  const quote=find(r?.quotes,r?.quoteId);
  need(quote&&find(s.rentals,r.id)===r&&['confirmed','out'].includes(r.status),'Choose a confirmed cross-rental.');
  need(!s.orders?.some(o=>o.rentalId===r.id),'A PO already exists for this rental.');
  const o={id:uid(),rentalId:r.id,number:data.number.trim(),buyer:data.buyer.trim(),issued:today(db),
    terms:data.terms.trim(),delivery:data.delivery.trim(),product:db.stock.find(p=>p.key===r.key).name,
    qty:r.qty,pickup:r.pickup,due:r.due,vendor:quote.vendor,unit:quote.unit,fees:quote.fees,receipts:[]};
  checkPO(o);
  need(!db.shows.some(show=>show.orders?.some(x=>x.number.toUpperCase()===o.number.toUpperCase())),'PO number already in use.');
  (s.orders??=[]).push(o);
  return o;
}
function receive(s,o,data){
  const r=find(s.rentals,o.rentalId);
  need(find(s.orders,o.id)===o&&r&&['confirmed','out'].includes(r.status),'This rental is no longer open for receiving.');
  const row={id:uid(),by:data.by.trim(),at:data.at,note:data.note.trim(),accepted:data.accepted,rejected:data.rejected};
  const next={...o,receipts:[...o.receipts,row]};
  checkPO(next);
  need(row.accepted+row.rejected<=remaining(o),'Delivery exceeds the open balance.');
  need(!o.receipts.length||row.at>=o.receipts.at(-1).at,'Record deliveries in time order.');
  // Partial or refused deliveries cannot mark the full rental as picked up.
  if(!remaining(next)&&r.status==='confirmed')A.transition(s,r,'pickup','',row.at);
  o.receipts.push(row);
}
function orderState(s,o){
  const r=find(s.rentals,o.rentalId);
  if(r?.status==='cancelled')return 'Cancelled';
  if(r?.status==='returned')return 'Returned';
  if(!remaining(o))return 'Received';
  return received(o)?'Partial':o.receipts.length?'Refused':'Issued';
}

// Identify case contents by stock key, not by names which can repeat. Split
// quantities among outbound legs and collect each remaining unit exactly once.
function routes(db,s){
  const trucks=F.departures(s).filter(t=>t.dir==='out');
  const cases=indexed([...(s.production?.cases||[]),...(s.fleet?.extras||[])],'key');
  const left=new Map([...B.linesFor(s)].map(([k,l])=>[k,B.demandOf(l)]));
  const stock=indexed(db.stock,'key'),assigned=indexed(s.pickDestinations||[],'key');
  const progress=indexed(s.picks||[]),result=[],natural=new Intl.Collator('en',{numeric:true,sensitivity:'base'});
  const groups=new Map([...trucks.map(t=>[t.id,{id:t.id,label:(t.event.vehicle||t.event.title)+' / '+t.event.start.replace('T',' '),rows:[]}]),['',{id:'',label:'Staging / unassigned',rows:[]}]]);
  function take(key,max,trip,box){
    const qty=Math.min(left.get(key)||0,max);
    if(!whole(qty))return;
    const p=stock.get(key);if(!p)return;
    left.set(key,left.get(key)-qty);
    const position=(p.location||'').trim().split(/\s*[/|,]\s*|\s+-\s+|(?<=\d)-(?=[a-z]?\d)|\s+(?=shelf\b|bin\b)/i);
    const aisle=p.aisle||position[0]||'',shelf=p.shelf||position.slice(1).join(' / ');
    const id=JSON.stringify([key,trip,box?.key||'']),group=groups.get(trip);
    const signature=JSON.stringify([qty,group.label,box?.id,aisle,shelf,p.location,p.name,p.stockId]);
    const previous=progress.get(id);
    const done=previous?.signature===signature&&previous.picked<=qty?previous.picked:0;
    group.rows.push({id,key,name:p.name,code:p.stockId||'',label:group.label,trip,box:box?.id||'',qty,aisle,shelf,
      location:p.location||'',signature,done,by:done?previous.by:'',stale:!!previous&&!done});
  }
  function pack(c,trip){
    const totals=new Map();
    for(const part of c.contents)if(!part.missing&&whole(part.qty))totals.set(part.key,(totals.get(part.key)||0)+part.qty);
    for(const [key,qty] of totals)take(key,qty,trip,c);
  }
  for(const t of trucks)for(const key of t.keys){
    const c=cases.get(key);
    if(c){pack(c,t.id);cases.delete(key)}
  }
  for(const c of cases.values())pack(c,'');
  for(const [key,qty] of left){
    const dest=assigned.get(key)?.trip;
    take(key,qty,groups.has(dest)?dest:'');
  }
  // Walk consecutive aisles in opposite directions. Unlocated products
  // stay at the end of each truck's list instead of interrupting the walk.
  for(const g of groups.values()){
    const aisles=new Map();
    for(const row of g.rows){
      if(!aisles.has(row.aisle))aisles.set(row.aisle,[]);
      aisles.get(row.aisle).push(row);
    }
    [...aisles.keys()].sort((a,b)=>(!a-!b)||natural.compare(a,b)).forEach((a,i)=>{
      const dir=i%2?-1:1;
      const sorted=aisles.get(a).sort((x,y)=>(!x.shelf-!y.shelf)||dir*natural.compare(x.shelf,y.shelf)||natural.compare(x.name,y.name));
      result.push(...sorted);
    });
  }
  result.forEach((x,i)=>{x.stop=i+1});
  return {trucks,rows:result};
}
function pick(s,line,n,by){
  need((n===0||whole(n))&&n<=line.qty&&(!n||required(by)),'Check picked quantity and picker initials.');
  s.picks=(s.picks||[]).filter(p=>p.id!==line.id);
  if(n)s.picks.push({id:line.id,signature:line.signature,picked:n,by:by.trim()});
}
function issues(db,s){
  if(!s)return [];
  const out=[];
  for(const o of s.orders||[])if(remaining(o)&&!['Cancelled','Returned'].includes(orderState(s,o)))out.push(o.number+' / '+remaining(o)+' '+o.product+' still to receive');
  for(const t of db.tickets||[])if(t.showId===s.id&&t.status!=='closed')out.push(t.title+' / Service hold');
  if(s.picks?.length){
    const {rows}=routes(db,s),left=sum(rows,'qty')-sum(rows,'done');
    if(left)out.push(left+' units still to pick');
  }
  return out;
}
function validate(db){
  for(const [key,label] of [['kits','kit'],['tickets','ticket']])if(db[key]!==undefined)records(db[key],label);
  const stock=indexed(db.stock,'key');
  for(const k of db.kits||[])checkKit(db,k,stock);
  const assets=indexed(db.assets||[]),open=new Set(),numbers=new Set();
  for(const t of db.tickets||[]){
    checkTicket(t);
    need(assets.has(t.assetId),'Missing unit on service ticket.');
    if(t.status!=='closed'){
      need(!open.has(t.assetId)&&assets.get(t.assetId).condition==='damaged','Check service hold and open tickets for this unit.');
      open.add(t.assetId);
    }
  }
  for(const p of db.stock)need([p.aisle,p.shelf].every(v=>v==null||text(v)),'Invalid warehouse address.');
  for(const s of db.shows){
    if(s.orders!==undefined)records(s.orders,'PO');
    const rentals=new Set();
    for(const o of s.orders||[]){
      checkPO(o);
      const r=find(s.rentals,o.rentalId);
      need(r&&r.qty===o.qty&&!rentals.has(r.id)&&!numbers.has(o.number.toUpperCase()),'Duplicate or missing PO assignment.');
      numbers.add(o.number.toUpperCase());rentals.add(r.id);
    }
    if(s.pickDestinations!==undefined)records(s.pickDestinations,'pick assignment','key');
    for(const p of s.pickDestinations||[])need(required(p.trip),'Invalid pick truck.');
    if(s.picks!==undefined)records(s.picks,'pick');
    for(const p of s.picks||[])need(whole(p.picked)&&required(p.by)&&required(p.signature),'Invalid pick result.');
  }
  return db;
}

const esc=v=>String(v??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const button=(op,title,style='',off=false)=>'<button type="button" class="'+style+'" data-wh="'+esc(op)+'" '+(off?'disabled':'')+'>'+esc(title)+'</button>';
const headline=(title,copy,buttons='')=>'<div class="op-title"><div><h2>'+esc(title)+'</h2><p>'+esc(copy)+'</p></div><div class="row">'+buttons+'</div></div>';
const none=s=>'<p class="op-empty">'+esc(s)+'</p>';
const badge=(s,tone='')=>'<span class="op-badge '+tone+'">'+esc(s)+'</span>';
const tile=(label,v,desc,tone='')=>'<article class="op-tile '+tone+'"><span>'+esc(label)+'</span><strong>'+esc(v)+'</strong><small>'+esc(desc)+'</small></article>';
const row=fields=>'<tr>'+fields.map(x=>'<td>'+x+'</td>').join('')+'</tr>';
const cell=(title,caption)=>'<b>'+esc(title)+'</b>'+(caption?'<small>'+esc(caption)+'</small>':'');
const table=(cols,body,empty)=>body?'<div class="op-table wh-table"><table><thead><tr>'+cols.map(x=>'<th>'+esc(x)+'</th>').join('')+'</tr></thead><tbody>'+body+'</tbody></table></div>':none(empty);
const field=(id,label,v='',attrs='')=>'<label>'+esc(label)+'<input name="'+id+'" maxlength="180" value="'+esc(v)+'" '+attrs+'></label>';
const number=(id,label,v,min=0,max=10000000)=>field(id,label,v,'required type="number" step="1" min="'+min+'" max="'+max+'"');
const select=(id,label,list,v,attrs='')=>'<label>'+esc(label)+'<select name="'+id+'" '+attrs+'>'+list.map(([key,name])=>'<option value="'+esc(key)+'" '+(v===key?'selected':'')+'>'+esc(name)+'</option>').join('')+'</select></label>';
const memo=(id,label,v='',attrs='')=>'<label>'+esc(label)+'<textarea rows="2" maxlength="1500" name="'+id+'" '+attrs+'>'+esc(v)+'</textarea></label>';
const two=(a,b)=>'<div class="ops-two">'+a+b+'</div>';
const hint=t=>'<p>'+esc(t)+'</p>';
const nameOf=(stock,key)=>stock.get(key)?.name||key;
function dialog(ctx,title,body,action,submit){
  let form;
  form=ctx.openDialog(title,body,action,v=>{
    const msg=submit(v,form);
    form.closest('dialog').close();
    ctx.save(msg);
  });
  return form;
}
function listen(ctx,work,handler){
  work.onclick=e=>{
    const op=e.target.closest('[data-wh]')?.dataset.wh;
    if(op)try{handler(...op.split(':'))}catch(err){ctx.toast(err.message)}
  };
}

function kits(ctx,work){
  const {db,show:s}=ctx,stock=indexed(db.stock,'key'),catalog=db.kits||[],pull=s?.items.filter(i=>i.qty)||[];
  const u=Truck.units(s?.production?.imperial===false?'cm':'in');
  const canEdit=stock.size>0;
  const items=k=>k.lines.map(l=>row([esc(l.role),esc(nameOf(stock,l.key)),l.qty])).join('');
  function render(){
    work.innerHTML=headline('Equipment kits','Create a shared kit once. Adding it increases this booking’s pull and leaves all other bookings as they were.',
      button('stock','Inventory')+button('csv','Kits CSV','',!catalog.length)+button('pull','From this pull','',!pull.length)+button('new','+ Kit','primary',!canEdit))+
      (!canEdit?none('Add products in Inventory before assembling a kit.'):!catalog.length?none('Try a wireless kit with a rack case, receivers, antennas, signal cables and spare batteries.'):
      '<div class="op-groups">'+catalog.map((k,i)=>'<article class="op-card"><div class="op-line"><h3>'+esc(k.name)+'</h3>'+badge(sum(k.lines,'qty')+' units')+'</div>'+
        (k.packed?hint('Truck case · '+k.packed.dimensions.map(u.size).join(' × ')+' '+u.sizeUnit+' · '+u.weigh(k.packed.mass)):'')+
        (k.notes?hint(k.notes):'')+'<details open><summary>'+k.lines.length+' component lines</summary>'+table(['Purpose','Product','Qty'],items(k))+'</details>'+
        '<div class="row">'+button('use:'+i,'Add to show','primary',!s)+button('edit:'+i,'Edit')+button('copy:'+i,'Duplicate','small')+button('del:'+i,'Delete','danger small')+'</div></article>').join('')+'</div>');
  }
  function edit(k,mode){
    const lines=mode==='pull'?pull.map(i=>({key:i.key,qty:i.qty,role:'Equipment'})):(k?.lines||[]).map(l=>({...l}));
    const choices=[...stock.values()].sort((a,b)=>a.name.localeCompare(b.name)).map(p=>[p.key,[p.name,p.stockId||p.key].join(' / ')]);
    const name=mode==='pull'?s.name+' pull':mode==='copy'?k.name+' copy':k?.name||'';
    const measure=(id,label,n,factor,units)=>field(id,label+' ('+units+')',n?+(n/factor).toFixed(4):'','type="number" min="0.0001" step="any" required');
    const size=(id,label,i)=>measure(id,label,k?.packed?.dimensions[i],u.sizeFactor,u.sizeUnit);
    const form=dialog(ctx,mode==='edit'?'Edit equipment kit':'Build equipment kit',
      field('name','Kit name',name,'required')+field('notes','Packing instructions',k?.notes)+
      '<label class="ops-check"><input type="checkbox" name="boxed" '+(k?.packed?'checked':'')+'> Send each kit to Truck runs as one packed case</label>'+
      '<fieldset class="wh-box" hidden disabled>'+hint('Use outside dimensions and loaded weight. To reserve the case itself, include a Case line below.')+
      two(size('long','Length',0),size('wide','Width',1))+two(size('high','Height',2),measure('mass','Gross weight',k?.packed?.mass,u.massFactor,u.weightUnit))+'</fieldset>'+
      '<div class="wh-inset">'+select('product','Warehouse product',choices)+
      '<div class="wh-fields">'+select('purpose','Purpose',roles.map(r=>[r,r]),'Equipment')+
        number('quantity','Units',1,1)+button('append','Add line')+'</div></div>'+
      '<div class="wh-parts"></div>','Save kit',(v,f)=>{
        need(!pending,'Click Add line to include the pending product.');
        const saved=lines.map((l,i)=>({...l,qty:+v['qty'+i],role:v['role'+i]}));
        const packed=v.boxed?{dimensions:[v.long,v.wide,v.high].map(x=>+x*u.sizeFactor),mass:+v.mass*u.massFactor}:null;
        upsertKit(db,{id:mode==='edit'?k.id:ctx.uid(),name:v.name.trim(),notes:v.notes.trim(),lines:saved,packed});
        return 'Kit saved in the shared warehouse.';
      });
    const fields=form.elements,parts=form.querySelector('.wh-parts');
    const dims=form.querySelector('.wh-box');
    fields.boxed.onchange=()=>{dims.disabled=dims.hidden=!fields.boxed.checked};
    fields.boxed.onchange();
    let pending=false;
    function display(){
      parts.innerHTML=lines.map((l,i)=>'<div class="wh-part"><span>'+cell(nameOf(stock,l.key),stock.get(l.key)?.stockId||l.key)+'</span>'+
        select('role'+i,'Purpose',roles.map(r=>[r,r]),l.role)+number('qty'+i,'Units',l.qty,1)+button('drop:'+i,'Remove','small')+'</div>').join('')||
        hint('Select a product and click Add line.');
    }
    display();
    form.oninput=e=>{if(['product','purpose','quantity'].includes(e.target.name))pending=true};
    form.onclick=e=>{
      const key=e.target.closest('[data-wh]')?.dataset.wh;
      if(!key)return;
      lines.forEach((l,i)=>{l.qty=+fields['qty'+i].value;l.role=fields['role'+i].value});
      if(key==='append'){
        const qty=+fields.quantity.value,key=fields.product.value,role=fields.purpose.value;
        if(!fields.quantity.reportValidity())return;
        const old=lines.find(l=>l.key===key&&l.role===role);
        if(old)old.qty+=qty;else lines.push({key,qty,role});
        fields.quantity.value=1;pending=false;
      }else lines.splice(+key.split(':')[1],1);
      form.querySelector('output').textContent='';display();
    };
  }
  function use(k){
    const form=dialog(ctx,'Add '+k.name+' to '+s.name+'?',
      hint('These products become manual quantities in Inventory. A design refresh preserves them. Review gear holds and sync budget quantities afterward.')+
      (k.packed?hint('Each kit also adds one case to Truck runs. Assign it before picking. Future pull edits and case edits are independent.'):'')+
      number('copies','Number of kits',1,1,k.packed?200:10000000)+'<div data-preview></div>','Add to pull',v=>{
        applyKit(db,s,k,+v.copies);return 'Added '+v.copies+' × '+k.name+' to '+s.name+'.';
      });
    function preview(){
      const panel=form.querySelector('[data-preview]');
      try{
        const next=kitPreview(db,s,k,+form.elements.copies.value);
        panel.innerHTML=table(['Product','Add','New total','Stock'],next.map(r=>row([esc(r.name),r.add,r.qty,
          r.missing==null?badge('Unverified','amber'):r.missing?badge('Short '+r.missing,'amber'):badge('Covered','green')])).join(''))+
          (s.start?'':hint('No dates set. Availability excludes competing shows until this booking has a hold.'));
      }catch(err){panel.textContent=err.message}
    }
    form.oninput=preview;preview();
  }
  render();
  listen(ctx,work,(mode,i)=>{
    const k=catalog[i];
    if(mode==='stock')ctx.go('inventory');
    if(mode==='csv')ctx.csv('Equipment-kits.csv',[['Kit','Purpose','Product','Key','Qty per kit','Instructions'],...catalog.flatMap(k=>k.lines.map(l=>[k.name,l.role,nameOf(stock,l.key),l.key,l.qty,k.notes]))]);
    if(['new','pull','copy','edit'].includes(mode))edit(k,mode);
    if(mode==='use')use(k);
    if(mode==='del')ctx.confirmAction('Delete kit?',k.name+' will leave the library. Applied quantities remain on existing shows.',()=>{
      catalog.splice(+i,1);ctx.save('Kit removed.');
    },'Delete kit');
  });
}

function maintenance(ctx,work){
  const {db}=ctx,tickets=db.tickets||[],assets=indexed(db.assets||[]),stock=indexed(db.stock,'key');
  const now=today(db),next=inspections(db),active=new Map(tickets.filter(t=>t.status!=='closed').map(t=>[t.assetId,t]));
  const eligible=(db.assets||[]).filter(a=>!a.sealId&&!a.showId&&a.condition!=='missing'&&!active.has(a.id));
  const name=a=>a.barcode+' / '+nameOf(stock,a.key)+(a.serial?' / '+a.serial:'');
  const ready=next.filter(x=>!x.due||x.due<=now);
  const overdue=[...active.values()].filter(t=>t.due&&t.due<now).length;
  const ui=ctx.ui.whService??={view:'open',query:''};
  function draw(){
    const list=tickets.map((t,i)=>({t,i,a:assets.get(t.assetId)})).reverse().filter(({t,a})=>
      (ui.view==='all'||(ui.view==='open'?t.status!=='closed':t.status==='closed'))&&[name(a),t.title,t.tech,t.showName].join(' ').toLowerCase().includes(ui.query.toLowerCase().trim()));
    work.querySelector('[data-jobs]').innerHTML=table(['Unit','Issue','Technician','Due or closed','Parts','Status','Actions'],
      list.map(({t,i,a})=>row([cell(a.barcode,nameOf(stock,a.key)),cell(t.title,t.showName||'Opened '+t.opened),esc(t.tech||'Unassigned'),
        t.closed?cell(t.closed,t.next?'Inspect '+t.next:''):t.due&&t.due<now?badge(t.due,'amber'):esc(t.due||'Not set'),money(t.parts),
        badge(states[t.status],t.closed?'green':'amber'),'<div class="row">'+(t.closed?'':button('edit:'+i,'Update','small'))+button('log:'+i,'History','small')+'</div>'])).join(''),
      'No matching service tickets.');
  }
  work.innerHTML=headline('Maintenance','A service hold removes one serialized unit from stock. Sign off the repair to restore availability.',
    button('assets','Assets & returns')+button('csv','Service CSV','',!tickets.length)+button('new','+ Ticket','primary',!eligible.length))+
    '<div class="op-tiles">'+tile('Open tickets',active.size,overdue+' past due',overdue?'amber':'')+
      tile('Needs attention',ready.length,'Unassigned damage or inspection due',ready.length?'amber':'')+
      tile('Parts spend',money(sum(tickets,'parts')),'All recorded tickets')+'</div>'+
    (!assets.size?none('Register barcodes in Assets & returns to start tracking service.'):
      next.length?'<article class="op-card"><details '+(ready.length?'open':'')+'><summary>Damage and inspection queue · '+next.length+'</summary>'+
      next.map(({a,due},i)=>'<div class="op-line">'+cell(name(a),a.showId?'Checked out':'')+badge(due?'Inspect '+due:'Damaged',!due||due<=now?'amber':'')+button('start:'+i,'Open ticket','small',!!a.showId||a.condition==='missing')+'</div>').join('')+'</details></article>':'')+
    '<div class="wh-toolbar">'+select('service','Tickets',[['open','Open'],['closed','Closed'],['all','All']],ui.view)+
    field('filter','Search unit, issue or technician',ui.query,'type="search"')+'</div><div data-jobs></div>';
  draw();
  work.oninput=e=>{
    if(e.target.name==='filter')ui.query=e.target.value;
    if(e.target.name==='service')ui.view=e.target.value;
    draw();
  };
  function edit(t,a){
    const form=dialog(ctx,t?'Update service ticket':'Open service ticket',
      (t?hint(name(a)):select('assetId','Unit',eligible.map(a=>[a.id,name(a)]),a?.id,'required'))+
      field('title','Fault or inspection',t?.title,'required')+
      two(select('status','Status',Object.entries(states).filter(([id])=>!!t||id!=='closed').map(([k,v])=>[k,k==='closed'?'Close and restore':v]),t?.status),
        field('tech','Technician',t?.tech))+
      two(field('due','Repair due',t?.due,'type="date"'),field('next','Next inspection',t?.next,'type="date"'))+
      field('parts','Parts cost to date ($)',t?.parts||0,'type="number" min="0" step="0.01" required')+
      memo('notes','Work performed and verification')+hint('Closing requires a technician and test notes. The unit returns to its home location.'),
      t?'Save update':'Place on hold',v=>{
        const result=ticket(db,{...v,id:t?.id,assetId:t?.assetId||v.assetId,parts:+v.parts});
        ui.view=result.closed?'closed':'open';ui.query='';
        return result.closed?'Service complete. Unit restored.':'Service hold active.';
      });
    form.onchange=()=>{
      form.elements.tech.required=form.elements.notes.required=form.elements.status.value==='closed';
    };
  }
  listen(ctx,work,(op,i)=>{
    const t=tickets[i];
    if(op==='assets')ctx.go('assets');
    if(op==='new')edit(null,eligible[0]);
    if(op==='start')edit(null,next[i].a);
    if(op==='edit')edit(t,assets.get(t.assetId));
    if(op==='log'){
      const a=assets.get(t.assetId);
      ctx.openDialog(name(a),tickets.filter(x=>x.assetId===a.id).reverse().map(x=>'<article class="op-card"><h3>'+esc(x.title)+'</h3>'+
        x.log.map(h=>'<div>'+cell(h.at.replace('T',' ')+' / '+states[h.status]+' / '+money(h.parts),h.tech)+'<p>'+esc(h.note)+'</p></div>').join('')+'</article>').join(''));
    }
    if(op==='csv')ctx.csv('Maintenance-history.csv',[['Ticket','Barcode','Serial','Issue','Show','Update','Status','Technician','Parts to date USD','Target','Next inspection','Work'],
      ...tickets.flatMap(t=>t.log.map(h=>[t.id,assets.get(t.assetId).barcode,assets.get(t.assetId).serial,t.title,t.showName,h.at,states[h.status],h.tech,h.parts,t.due,t.next,h.note]))]);
  });
}

function poHTML(s,o,zone){
  const state=orderState(s,o);
  const dt=t=>t.replace('T',' ');
  return '<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">'+
    '<title>'+esc(o.number)+' / '+esc(o.vendor)+'</title><style>body{font:15px/1.45 system-ui;color:#13243a;max-width:860px;margin:5% auto;padding:0 3%}'+
    'header{display:flex;align-items:center;justify-content:space-between;gap:20px;flex-wrap:wrap;border-bottom:3px solid #117a8d}h1,h2{margin:0 0 .3em}'+
    'h2{font-size:1.12rem;margin-top:1.4em}small{color:#36566e}p{white-space:pre-line}table{border-collapse:collapse;width:100%;margin:24px 0}'+
    'th,td{text-align:left;padding:10px;border-bottom:1px solid #b5c5d6}th{background:#eaf2f9}th:last-child,td:last-child{text-align:right}'+
    'strong{font-size:1.3rem}body{overflow-wrap:anywhere}@page{margin:17mm}@media print{body{margin:0;padding:0}}</style><body>'+
    '<header><div><small>RENTAL PURCHASE ORDER</small><h1>'+esc(o.number)+'</h1></div><p>'+esc(state)+'<br>Issued '+esc(o.issued)+'</p></header>'+
    '<h2>Vendor</h2><strong>'+esc(o.vendor)+'</strong><h2>Ordered by</h2><p>'+esc(o.buyer)+'</p><h2>Show</h2><p>'+esc(s.name)+'</p>'+
    '<p><b>Pickup</b> '+esc(dt(o.pickup))+' &nbsp; <b>Return</b> '+esc(dt(o.due))+'<br><small>Warehouse time / '+esc(zone||'Local')+'</small></p>'+
    '<h2>Delivery or collection instructions</h2><p>'+esc(o.delivery)+'</p>'+
    '<table><thead><tr><th>Rental</th><th>Units</th><th>Rate</th><th>Amount USD</th></tr></thead><tbody>'+
    row([esc(o.product),o.qty,money(o.unit),money(o.unit*o.qty)])+
    row(['Additional fees','','',money(o.fees)])+row(['<b>Total</b>','','','<strong>'+money(A.total(o,o))+'</strong>'])+'</tbody></table>'+
    '<h2>Terms and references</h2><p>'+esc(o.terms||'No additional terms')+'</p>'+
    '<p>Please reference '+esc(o.number)+' on the invoice.</p></body></html>';
}
function orders(ctx,work){
  const {db,show:s}=ctx;
  if(!s){work.innerHTML=headline('Purchase orders','Create orders from approved rental quotes.')+none('Select a booking first.');return}
  const issued=s.orders||[],used=new Set(issued.map(o=>o.rentalId)),stock=indexed(db.stock,'key');
  const available=(s.rentals||[]).filter(r=>!used.has(r.id)&&['confirmed','out'].includes(r.status));
  const open=o=>remaining(o)>0&&!['Cancelled','Returned'].includes(orderState(s,o));
  const logs=o=>'<details><summary>'+o.receipts.length+' deliveries</summary>'+o.receipts.map(x=>
    '<p>'+cell(x.at.replace('T',' ')+' / '+x.by,x.accepted+' accepted, '+x.rejected+' rejected')+
    (x.note?'<br>'+esc(x.note):'')+'</p>').join('')+'</details>';
  work.innerHTML=headline('Purchase orders','Issue one PO per confirmed rental. Costs remain linked to the quote and are counted once in Budget.',
      button('rentals','Cross-rentals')+button('csv','Orders CSV','',!issued.length)+button('log','Receiving CSV','',!issued.some(o=>o.receipts.length)))+
    '<div class="op-tiles">'+tile('Approved quotes',available.length,'Ready for an order')+
    tile('To receive',issued.filter(open).reduce((n,o)=>n+remaining(o),0),'Units across '+issued.filter(open).length+' open orders')+
    tile('Ordered',money(issued.filter(o=>orderState(s,o)!=='Cancelled').reduce((n,o)=>n+A.total(o,o),0)),'Includes returned rentals')+'</div>'+
    (available.length?'<h3 class="wh-title">Ready to issue</h3>'+table(['Vendor','Rental','Total','Pickup',''],available.map((r,i)=>{
      const q=find(r.quotes,r.quoteId);
      return row([esc(q.vendor),cell(nameOf(stock,r.key),r.qty+' × '+money(q.unit)),money(A.total(r,q)),esc(r.pickup.replace('T',' ')),button('issue:'+i,'Create PO','primary')]);
    }).join('')):'')+
    '<h3 class="wh-title">Order register</h3>'+table(['Number','Vendor','Rental','Total','Status','Receiving','Actions'],issued.map((o,i)=>row([
      cell(o.number,o.issued),cell(o.vendor,o.buyer),cell(o.product,o.qty+' units'),money(A.total(o,o)),badge(orderState(s,o),open(o)?'amber':''),
      received(o)+' / '+o.qty+logs(o),'<div class="row">'+button('print:'+i,'Export PO','small')+(open(o)?button('receive:'+i,'Receive','primary small'):'')+'</div>'
    ])).reverse().join(''),'Confirm a vendor quote in Cross-rentals, then create its PO here.');
  function issue(r){
    const q=find(r.quotes,r.quoteId);
    const nums=new Set(db.shows.flatMap(x=>(x.orders||[]).map(o=>o.number.toUpperCase())));
    let seq=1,no;
    do{no='PO-'+today(db).replaceAll('-','')+'-'+String(seq++).padStart(3,'0')}while(nums.has(no));
    dialog(ctx,'Create purchase order',hint(q.vendor+' / '+r.qty+' × '+nameOf(stock,r.key)+' / '+money(A.total(r,q))+' including fees')+
      hint('Pickup '+r.pickup.replace('T',' ')+' through '+r.due.replace('T',' ')+' in warehouse time.')+
      two(field('number','PO number',no,'required'),field('buyer','Buyer or organization',issued.at(-1)?.buyer,'required'))+
      memo('delivery','Collection or delivery details',s.venue)+memo('terms','Terms and references')+
      hint('This saves the order locally. Export the printable HTML after creation to share it.'),
      'Create order',v=>{order(db,s,r,v);return 'Order saved.'});
  }
  function accept(o){
    dialog(ctx,'Receive '+o.number,hint(o.vendor+' / '+remaining(o)+' '+o.product+' outstanding. Record refused units separately. Completing the receipt marks this rental as picked up.')+
      two(field('at','Warehouse date and time',B.warehouseTime(db),'type="datetime-local" required'),field('by','Receiver','','required'))+
      two(number('accepted','Accepted',remaining(o),0,remaining(o)),number('rejected','Rejected',0,0,remaining(o)))+memo('note','Delivery note or reason for refusal'),
      'Record delivery',v=>{receive(s,o,{...v,accepted:+v.accepted,rejected:+v.rejected});return remaining(o)?remaining(o)+' units still outstanding.':'All units received.'});
  }
  listen(ctx,work,(op,i)=>{
    const o=issued[i];
    if(op==='rentals')ctx.go('rentals');
    if(op==='issue')issue(available[i]);
    if(op==='receive')accept(o);
    if(op==='print')ctx.download('Purchase-order-'+o.number.replace(/[^a-zA-Z0-9-]/g,'-').slice(0,48)+'.html',
      new Blob([poHTML(s,o,db.warehouseZone||Intl.DateTimeFormat().resolvedOptions().timeZone)],{type:'text/html'}));
    if(op==='csv')ctx.csv('Purchase-orders.csv',[['PO','Issued','Vendor','Buyer','Product','Qty','Rate USD','Fees USD','Total USD','Pickup','Return','Status','Accepted','Instructions','Terms'],
      ...issued.map(x=>[x.number,x.issued,x.vendor,x.buyer,x.product,x.qty,x.unit,x.fees,A.total(x,x),x.pickup,x.due,orderState(s,x),received(x),x.delivery,x.terms])]);
    if(op==='log')ctx.csv('Receiving.csv',[['PO','Vendor','Product','Received','By','Accepted','Rejected','Note'],
      ...issued.flatMap(x=>x.receipts.map(h=>[x.number,x.vendor,x.product,h.at,h.by,h.accepted,h.rejected,h.note]))]);
  });
}

function picking(ctx,work){
  const {db,show:s}=ctx;
  if(!s){work.innerHTML=headline('Warehouse picking','Pull stock by departure, aisle and shelf.')+none('Select a booking to view its route.');return}
  const {trucks,rows}=routes(db,s),stock=indexed(db.stock,'key');
  const labels=trucks.map(t=>[t.id,(t.event.vehicle||t.event.title)+' / '+t.event.start.replace('T',' ')]);
  const ui=ctx.ui.whPick??={show:s.id,truck:'*',open:false,by:''};
  if(ui.show!==s.id||ui.truck&&ui.truck!=='*'&&!trucks.some(t=>t.id===ui.truck))Object.assign(ui,{show:s.id,truck:'*',open:false});
  const checked=new Map();
  for(const a of db.assets||[])if(a.showId===s.id)checked.set(a.key,(checked.get(a.key)||0)+1);
  function filtered(){return rows.filter(x=>(ui.truck==='*'||x.trip===ui.truck)&&(!ui.open||x.done<x.qty))}
  function draw(){
    const visible=new Set(filtered());
    let prev=null;
    work.querySelector('[data-stops]').innerHTML=table(['Stop','Aisle / shelf','Product','Case','Picked','Actions'],rows.map((x,i)=>{
      if(!visible.has(x))return '';
      const head=prev!==x.trip?'<tr class="wh-leg"><td colspan="6">'+esc(x.label)+'</td></tr>':'';
      prev=x.trip;
      return head+row([x.stop,cell(x.aisle||'Set aisle',x.shelf||'Shelf unknown'),
        cell(x.name,x.code||x.key)+(checked.has(x.key)?'<small>'+checked.get(x.key)+' checked out across all trucks</small>':''),
        esc(x.box||'Loose'),badge(x.done+' / '+x.qty,x.done===x.qty?'green':'amber')+
        (x.stale?'<small>Changed · recheck</small>':x.by?'<small>'+esc(x.by)+'</small>':''),
        '<div class="row">'+button('pick:'+i,x.done?'Update':'Pick',x.done===x.qty?'small':'primary small')+button('bin:'+i,'Location','small')+'</div>']);
    }).join(''),!rows.length?'Add warehouse gear in Inventory or Kits. Confirmed cross-rentals are received separately.':'No remaining stops for this filter.');
  }
  const count=rows.filter(x=>!x.aisle||!x.shelf).length;
  work.innerHTML=headline('Warehouse picking','Follow each outbound run in departure order, reversing shelf direction on alternating aisles. Set locations for loose stock and route it to a truck.',
    button('assets','Scan checkout')+button('fleet','Truck runs')+button('csv','Route CSV','primary',!rows.length))+
    '<div class="op-tiles">'+tile('Units picked',sum(rows,'done')+' / '+sum(rows,'qty'),'Warehouse pull excluding rentals')+
    tile('Unassigned',sum(rows.filter(x=>!x.trip),'qty'),'Units in staging')+
    tile('Location gaps',count,'Stops missing aisle or shelf',count?'amber':'')+'</div>'+
    '<div class="wh-toolbar">'+select('truck','Departure',[['*','All trucks'],...labels,['','Staging / unassigned']],ui.truck)+
    select('open','Progress',[['all','All stops'],['open','Remaining']],ui.open?'open':'all')+'</div>'+
    hint('Picking records staging only. Use Assets & returns to check out serialized gear. A changed quantity, location or departure requires a fresh count.')+
    '<div data-stops></div>';
  draw();
  work.onchange=e=>{
    if(e.target.name==='truck')ui.truck=e.target.value;
    if(e.target.name==='open')ui.open=e.target.value==='open';
    draw();
  };
  function stage(x){
    dialog(ctx,'Stage '+x.name,hint([x.label,x.box,x.aisle,x.shelf].filter(Boolean).join(' / '))+
      two(number('picked','Total staged of '+x.qty,x.done||x.qty,0,x.qty),field('by','Picker initials',ui.by||x.by))+
      hint('Enter the cumulative count. Use zero to reset this stop.'),'Save count',v=>{
        pick(s,x,+v.picked,v.by);ui.by=v.by.trim();return 'Staged count saved.';
      });
  }
  function locate(x){
    const p=stock.get(x.key);
    dialog(ctx,'Locate '+p.name,hint('Aisle and shelf apply to this product across all shows. Leave blank to use the Inventory location, for example A03 / 04.')+
      hint('Inventory location · '+(p.location||'None'))+
      two(field('aisle','Aisle',p.aisle),field('shelf','Shelf or bin',p.shelf))+
      (x.box?hint('Case '+x.box+' follows the assignment in Truck runs.'):
        select('trip','Loose units for this booking',[['','Staging / unassigned'],...labels],x.trip))+
      hint('Moving a stop invalidates its previous count.'),'Save location',v=>{
        p.aisle=v.aisle.trim();p.shelf=v.shelf.trim();
        if(!x.box){
          s.pickDestinations=(s.pickDestinations||[]).filter(r=>r.key!==x.key);
          if(v.trip)s.pickDestinations.push({key:x.key,trip:v.trip});
          ui.truck='*';
        }
        return 'Route updated.';
      });
  }
  listen(ctx,work,(op,i)=>{
    if(['fleet','assets'].includes(op))ctx.go(op);
    if(op==='pick')stage(rows[i]);
    if(op==='bin')locate(rows[i]);
    if(op==='csv')ctx.csv('Warehouse-picking.csv',[['Show','Stop','Truck','Aisle','Shelf','Inventory location','Product','Stock ID','Case','Need','Picked','Remaining','Picker'],
      ...filtered().map(x=>[s.name,x.stop,x.label,x.aisle,x.shelf,x.location,x.name,x.code,x.box,x.qty,x.done,x.qty-x.done,x.by])]);
  });
}

function render(ctx,work,page){
  ({kits,maintenance,orders,picking})[page](ctx,work);
}
function review(ctx,work){
  const panel=work.ownerDocument.createElement('div');
  // Exercise stock, case and receiving links without touching the current show.
  const show={id:'review',name:'Studio',start:'2027-08-03T08:00',end:'2027-08-04T12:00',events:[],items:[]};
  const db={shows:[show],stock:[{key:'radio',name:'Radio',category:'Audio',owned:4,location:'A1 / 2'}]};
  const kit={id:uid(),name:'Rack',notes:'',packed:{dimensions:[60,40,50],mass:28},lines:[{key:'radio',qty:4,role:'Equipment'}]};
  upsertKit(db,kit);applyKit(db,show,kit,1);
  const unit=A.register(db,{key:'radio',barcode:'RF-01'});
  ticket(db,{assetId:unit.id,title:'Service',status:'open',tech:'QA',notes:'Bench test',parts:0});
  const rental=A.request(db,show,{key:'radio',qty:1,pickup:show.start,due:show.end});
  const quote=A.quote(rental,{vendor:'Local rental',unit:12});
  A.transition(show,rental,'confirm',quote.id);
  const po=order(db,show,rental,{number:'QA001',buyer:'Studio',terms:'',delivery:'Dock'});
  receive(show,po,{by:'QA',at:show.start,accepted:1,rejected:0,note:''});
  const line=routes(db,show).rows[0];
  need(line?.qty===3&&line.box&&rental.status==='out','Kit and purchase order review failed.');
  pick(show,line,3,'QA');
  validate(db);A.validate(db);F.validate(db);
  const sample={...ctx,db,show,ui:{}};
  for(const page of ['kits','maintenance','orders','picking']){
    render(sample,panel,page);
    if(!panel.querySelector('.op-title h2')||!panel.querySelector('.wh-table tbody tr'))throw Error('Warehouse page failed to render.');
  }
  validate(ctx.db);
  return true;
}
const api={validate,render,review,issues,upsertKit,kitPreview,applyKit,ticket,inspections,order,orderState,receive,received,remaining,poHTML,routes,pick};
root.TSAVWarehouse=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
