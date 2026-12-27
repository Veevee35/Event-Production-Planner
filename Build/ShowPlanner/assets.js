// Serialized units are part of existing Owned stock. A scan never creates a
// second reservation or changes the quantities read from a saved design.
(function(root){
'use strict';
const B=root.TSAVBooking||require('./booking.js');
const str=x=>String(x??'').trim();
const token=x=>str(x).normalize('NFC').toUpperCase();
const unique=()=>root.crypto.randomUUID();
const flags={ready:'Ready',damaged:'Damaged',missing:'Missing'};
const actions={register:'Registered',edit:'Updated',checkout:'Checked out',return:'Returned',damaged:'Damaged',missing:'Missing',repair:'Restored',seal:'Sealed',unseal:'Seal broken'};
const states={request:'Request',confirmed:'Confirmed',out:'Picked up',returned:'Returned',cancelled:'Cancelled'};
const text=x=>typeof x==='string'&&!x.includes('\0');
const required=x=>text(x)&&!!x.trim()&&!/[\r\n]/.test(x);
const date=v=>text(v)&&/^[1-9]\d{3}-\d\d-\d\dT\d\d:\d\d$/.test(v)&&
  Number.isFinite(Date.parse(v+'Z'))&&new Date(v+'Z').toISOString().slice(0,16)===v;
const currency=new Intl.NumberFormat('en-US',{style:'currency',currency:'USD'});
const money=n=>currency.format(n);
const cents=n=>Math.round(n*100);
const amount=n=>Number.isFinite(n)&&n>=0&&cents(n)<=1e11&&Math.abs(n*100-cents(n))<.0001;
const total=(r,q)=>(cents(q.unit)*r.qty+cents(q.fees))/100;
const chosen=r=>r.quotes.find(q=>q.id===r.quoteId);
const committed=r=>['confirmed','out','returned'].includes(r.status);
const productName=(db,key)=>db.stock.find(p=>p.key===key)?.name||key;
const byId=(list,id)=>list?.find(x=>x.id===id);
const check=(yes,why)=>{if(!yes)throw Error(why)};
const tagMatches=(unit,t)=>t&&(token(unit.barcode)===t||token(unit.serial)===t);
const ensureLoose=a=>check(!a?.sealId,'This unit is sealed. Use Sealed cases to check out, swap or reconcile the whole case.');
function checkSealCodes(db,tags){
  for(const s of db.shows)for(const seal of s.seals||[])
    check(!tags.has(seal.code)&&!seal.swaps?.some(change=>tags.has(change.code)),'That tag already identifies a case seal.');
}
const checkList=(arr,label)=>{
  check(Array.isArray(arr),'Missing '+label+'.');
  const seen=new Set();
  for(const v of arr){
    check(required(v?.id)&&!seen.has(v.id),'Missing or duplicate ID in '+label+'.');
    seen.add(v.id);
  }
};
function checkQuote(q,qty){
  check(required(q.vendor)&&amount(q.unit)&&amount(q.fees)&&text(q.notes)&&
    Number.isSafeInteger(cents(q.unit)*qty+cents(q.fees)),'Check vendor, unit cost, quantity and fees. Use at most two decimal places.');
}
function checkOrder(r,keys){
  check(keys.has(r.key)&&Number.isSafeInteger(r.qty)&&r.qty>0&&r.qty<=10000000,'Choose a product and a positive whole quantity.');
  check(date(r.pickup)&&date(r.due)&&r.pickup<r.due,'Enter a pickup and a later return in warehouse time.');
  check(Object.hasOwn(states,r.status)&&text(r.notes)&&text(r.quoteId),'Invalid rental request.');
  checkList(r.quotes,'rental quotes');
  for(const q of r.quotes)checkQuote(q,r.qty);
  check(committed(r)?chosen(r):!r.quoteId,'Select a vendor quote for a booked rental.');
  if(r.status==='out'||r.status==='returned')check(date(r.pickedAt),'Missing rental pickup time.');
  if(r.status==='returned')check(date(r.returnedAt)&&r.returnedAt>=r.pickedAt,'Check the actual vendor return time.');
}
function validate(db){
  const keys=new Set(db.stock.map(p=>p.key)),shows=new Set(db.shows.map(s=>s.id)),tags=new Map();
  const units=db.assets===undefined?[]:db.assets;
  checkList(units,'serialized equipment');
  for(const a of units){
    check(keys.has(a.key)&&required(a.barcode)&&[a.serial,a.location,a.home,a.showId].every(text)&&
      Object.hasOwn(flags,a.condition)&&(!a.showId||a.condition==='ready'&&shows.has(a.showId)),'Invalid asset record or checkout.');
    for(const t of [token(a.barcode),token(a.serial)])if(t){
      check(!tags.has(t)||tags.get(t)===a.id,'Duplicate barcode or serial number.');
      tags.set(t,a.id);
    }
    check(Array.isArray(a.history)&&a.history.every(h=>h&&Object.hasOwn(actions,h.action)&&
      [h.when,h.showId,h.showName,h.location,h.note].every(text)&&Number.isFinite(Date.parse(h.when))),'Invalid asset history.');
  }
  checkSealCodes(db,tags);
  const totals=B.assetTotals(db);
  for(const p of db.stock)check((totals.get(p.key)?.tagged||0)<=(p.owned??Infinity),'Asset tags exceed owned stock for '+p.name+'.');
  for(const s of db.shows)if(s.rentals!==undefined){
    checkList(s.rentals,'rental requests');
    for(const r of s.rentals)checkOrder(r,keys);
  }
  return db;
}
function record(unit,action,show,opts){
  unit.history.push({action,when:(opts.now||new Date()).toISOString(),showId:show?.id||'',showName:show?.name||'',
    location:unit.location,note:str(opts.note)});
}
function register(db,data,opts={}){
  const list=db.assets||[],old=byId(list,data.id),product=db.stock.find(p=>p.key===data.key);
  check(product,'Choose an existing warehouse product.');
  ensureLoose(old);
  check(!old||!old.showId&&old.key===data.key,'Return this asset before editing. Product links cannot be reassigned.');
  const barcode=str(data.barcode),serial=str(data.serial),home=str(data.home);
  check(required(barcode),'Scan or type the barcode.');
  checkSealCodes(db,new Set([token(barcode),token(serial)]));
  check(!list.some(a=>a!==old&&(tagMatches(a,token(barcode))||tagMatches(a,token(serial)))),'That barcode or serial number already identifies another asset.');
  check(old||product.owned==null||list.filter(a=>a.key===product.key).length<product.owned,
    'All owned units are tagged. Update the owned count in Inventory before adding another.');
  const unit=old||{id:opts.id||unique(),key:product.key,showId:'',history:[],condition:'ready'};
  check(old||!byId(list,unit.id),'Asset ID already registered.');
  const changed=old&&old.barcode!==barcode?'Previously '+old.barcode+'. ':'';
  Object.assign(unit,{barcode,serial,home,location:str(data.location)||home});
  record(unit,old?'edit':'register',null,{...opts,note:changed+str(opts.note)});
  if(!old)(db.assets??=[]).push(unit);
  return unit;
}
function scan(db,show,code,action,opts={}){
  const value=token(code),asset=db.assets?.find(a=>tagMatches(a,value));
  check(asset,'No matching barcode or serial number. Register the unit first.');
  ensureLoose(asset);
  check(['checkout','return','damaged','missing','repair'].includes(action),'Choose a scan action.');
  const location=str(opts.location),holder=byId(db.shows,asset.showId);
  let booking=holder||opts.inspectedFor;
  if(action==='checkout'){
    check(show&&byId(db.shows,show.id),'Choose a booking before checking out.');
    check(!asset.showId,'Already checked out to '+(holder?.name||'another show')+'.');
    check(asset.condition==='ready','Inspect and restore this asset before checkout.');
    const product=db.stock.find(p=>p.key===asset.key),counts=B.assetTotals(db).get(asset.key);
    // Count pre-packed units against the same pull. Whole-case scans unlock
    // only the member being moved, so they do not double-count this unit.
    const seals=new Set((show.seals||[]).filter(r=>r.status==='sealed').map(r=>r.id));
    const n=db.assets.filter(a=>a.key===asset.key&&(a.showId===show.id||seals.has(a.sealId))).length;
    check(n<B.demandOf(B.linesFor(show).get(asset.key)),'No remaining warehouse pull for this product. Adjust the show quantity first.');
    const capacity=B.available({...product,...counts});
    check(capacity!=null&&counts.checkedOut<capacity,'Check owned counts, holds and repairs. No verified units available.');
    asset.showId=show.id;booking=show;
    asset.location=location||show.venue||show.name;
  }else if(action==='repair'){
      check(opts.ticket===true||!db.tickets?.some(t=>t.assetId===asset.id&&t.status!=='closed'),'Close the repair ticket in Maintenance first.');
    check(!asset.showId&&asset.condition!=='ready','Only damaged or missing assets can be restored.');
    if(asset.condition==='damaged'&&!opts.ticket){
      const idx=asset.history.findLastIndex(h=>h.action==='damaged');
      check(!db.shows.some(s=>s.logistics?.claims?.some(c=>c.assetId===asset.id&&c.index===idx)),
        'Complete a Maintenance ticket to release a damaged unit with a claim.');
    }
    asset.condition='ready';asset.location=location||asset.home;
  }else{
    check(!asset.showId||holder&&holder.id===show?.id,'This asset belongs to '+(holder?.name||'another show')+'. Choose that booking first.');
    if(action==='return')check(asset.showId,'This unit is already checked in.');
    check(asset.condition==='ready','Asset already unavailable. Restore after inspection.');
    asset.showId='';
    asset.condition=action==='return'?'ready':action;
    asset.location=location||(action==='return'?asset.home:action==='damaged'?'Repair bench':'Unknown');
  }
  record(asset,action,booking,opts);
  return asset;
}
function request(db,show,data){
  const previous=byId(show.rentals,data.id);
  check(!previous||previous.status==='request','Only open requests can change.');
  const r={id:data.id||unique(),key:data.key,qty:data.qty,pickup:data.pickup,due:data.due,
    notes:str(data.notes),quotes:[],quoteId:'',status:'request'};
  if(previous?.quotes.length){
    check(['key','qty','pickup','due'].every(k=>previous[k]===r[k]),'Cancel this quoted request and open a new one to change dates, product or quantity.');
    r.quotes=previous.quotes;
  }
  checkOrder(r,new Set(db.stock.map(p=>p.key)));
  if(previous)Object.assign(previous,r);
  else (show.rentals??=[]).push(r);
  return previous||r;
}
function quote(r,data){
  check(r.status==='request','Only open requests can be quoted.');
  const q={id:data.id||unique(),vendor:str(data.vendor),unit:data.unit,fees:data.fees??0,notes:str(data.notes)};
  checkQuote(q,r.qty);
  const prior=byId(r.quotes,q.id);
  if(prior)Object.assign(prior,q);else r.quotes.push(q);
  return prior||q;
}
function covers(show,r){
  return show.start&&show.end&&r.pickup<=show.start&&r.due>=show.end;
}
function transition(show,r,action,quoteId='',when=new Date(),db={}){
  const stamp=typeof when==='string'?when:B.warehouseTime(db,when);
  check(date(stamp),'Enter an actual date and time.');
  if(action==='confirm'){
    check(r.status==='request'&&byId(r.quotes,quoteId),'Select a quote on an open request.');
    check(covers(show,r),'Set show dates and cover the entire gear hold from checkout through return.');
    const remaining=B.demandOf(B.linesFor(show).get(r.key));
    check(remaining>=r.qty,'Quantity exceeds the remaining pull. Check separately booked rentals in Inventory.');
    r.quoteId=quoteId;r.status='confirmed';
  }else if(action==='pickup'){
    check(r.status==='confirmed','Confirm a quote first.');
    r.status='out';r.pickedAt=stamp;
  }else if(action==='return'){
    check(r.status==='out','Record pickup before returning the gear.');
    check(stamp>=r.pickedAt,'Return cannot be earlier than pickup.');
    r.status='returned';r.returnedAt=stamp;
  }else if(action==='cancel'){
    check(!show.orders?.some(o=>o.rentalId===r.id&&o.receipts.some(row=>row.accepted>0)),'This PO has received equipment. Reconcile the rental before cancellation.');
    check(['request','confirmed'].includes(r.status),'Only open requests and uncollected rentals can be cancelled.');
    r.status='cancelled';r.quoteId='';
  }else throw Error('Unknown rental action.');
}
function canRemove(db,show){
  return !db.assets?.some(a=>a.showId===show.id)&&!show.rentals?.some(r=>['confirmed','out'].includes(r.status))&&
    !show.seals?.some(c=>c.status==='sealed'||c.status==='out');
}
// Keep a ledger of every trip, including repeat checkouts of the same unit.
// Repairing an item later does not rewrite the original return condition.
function reconciliation(db,show){
  const trips=[];
  if(!show)return trips;
  for(const unit of db.assets||[]){
    let pending=null;
    for(const h of unit.history){
      if(h.showId!==show.id)continue;
      if(h.action==='checkout'){
        pending={key:unit.key,barcode:unit.barcode,serial:unit.serial,out:h.when,back:'',result:'Outstanding',location:h.location,note:''};
        trips.push(pending);
      }else if(pending&&['missing','damaged','return'].includes(h.action)){
        Object.assign(pending,{back:h.when,result:actions[h.action],location:h.location,note:h.note});
        pending=null;
      }
    }
  }
  return trips;
}
function costs(db,show){
  return (show?.rentals||[]).filter(committed).map(r=>({
    name:chosen(r).vendor+' · '+r.qty+' × '+productName(db,r.key),amount:total(r,chosen(r))
  }));
}
// A product may appear in many overlapping intervals. Rent the largest
// deficit once, limited to this booking's remaining requirement.
function shortages(db,show){
  const summary=new Map();
  if(!show)return [];
  for(const issue of B.conflicts(db)){
    const index=issue.ids.indexOf(show.id);
    if(index<0||issue.shortage==null)continue;
    const qty=Math.min(issue.units[index],issue.shortage);
    if(qty>(summary.get(issue.key)?.qty||0))summary.set(issue.key,{key:issue.key,name:issue.name,qty,start:issue.start,end:issue.end});
  }
  const pending=new Map();
  for(const r of show.rentals||[])if(r.status==='request'&&covers(show,r))pending.set(r.key,(pending.get(r.key)||0)+r.qty);
  return [...summary.values()].map(i=>({...i,remaining:Math.max(0,i.qty-(pending.get(i.key)||0))}));
}
function issues(db,show){
  if(!show)return [];
  const alerts=[],now=B.warehouseTime(db),lines=B.linesFor(show),actual=new Map();
  for(const asset of db.assets||[]){
    if(asset.showId===show.id)actual.set(asset.key,(actual.get(asset.key)||0)+1);
    if(asset.condition!=='ready'&&asset.history.at(-1)?.showId===show.id)alerts.push(asset.barcode+' · '+flags[asset.condition]+' after this show');
  }
  for(const [key,held] of actual){
    const name=productName(db,key);
    if(!show.end||show.end<=now)alerts.push(name+' · '+held+' still checked out. Reconcile returns.');
    else if(held>B.demandOf(lines.get(key)))alerts.push(name+' · More units checked out than planned.');
  }
  for(const r of show.rentals||[]){
    const name=productName(db,r.key);
    if(r.status==='request')alerts.push(name+' · Rental request awaiting confirmation.');
    if(['confirmed','out'].includes(r.status)){
      if(!covers(show,r))alerts.push(name+' · Rental dates no longer cover the gear hold.');
      else if(!lines.has(r.key)||lines.get(r.key).ordered>lines.get(r.key).qty)alerts.push(name+' · Check excess rental quantity.');
      if(r.status==='confirmed'&&r.pickup<=now)alerts.push(name+' · Pickup due at '+chosen(r).vendor+'.');
      if(r.status==='out'&&r.due<=now)alerts.push(name+' · Return due at '+chosen(r).vendor+'.');
    }
  }
  return alerts;
}

const headings=['key','barcode','serial','home','location'];
function prepareImport(db,source){
  const inventory=root.TSAVInventory||require('./inventory.js');
  const [header,...rows]=inventory.parse(source);
  const keys=(header||[]).map(k=>str(k).toLowerCase());
  check(keys.includes('key')&&keys.includes('barcode')&&keys.every(k=>headings.includes(k))&&new Set(keys).size===keys.length,
    'Use the asset template with key and barcode. Optional columns are serial, home and location.');
  // An exported template includes every warehouse product. Skip untouched
  // rows without losing the spreadsheet row number in a validation error.
  const additions=[];
  rows.forEach((row,n)=>{
    const v=Object.fromEntries(row.map((s,i)=>[keys[i],str(s)]));
    if(row.length<=keys.length&&!v.barcode&&!v.serial&&!v.location)return;
    check(row.length<=keys.length&&required(v.key)&&required(v.barcode),'Check product key and barcode on row '+(n+2)+'.');
    const a={id:unique(),key:v.key,barcode:v.barcode,serial:v.serial||'',home:v.home||'',location:v.location||v.home||'',
      condition:'ready',showId:'',history:[]};
    record(a,'register',null,{note:'CSV import'});
    additions.push(a);
  });
  check(additions.length>0&&additions.length<=5000,'Import 1 to 5,000 new units at a time.');
  validate({...db,assets:[...(db.assets||[]),...additions]});
  return additions;
}
function table(labels,body,none){
  return body.length?'<div class="scroll"><table><thead><tr>'+labels.map(label=>'<th>'+label+'</th>').join('')+
    '</tr></thead><tbody>'+body.join('')+'</tbody></table></div>':'<div class="as-empty">'+none+'</div>';
}
function button(action,title,style='small'){
  return '<button type="button" data-as="'+action+'" class="'+style+'">'+title+'</button>';
}
function render(ctx,work,section){
  const {esc:e,db,show}=ctx;
  const products=new Map(db.stock.map(p=>[p.key,p]));
  const title=key=>e(products.get(key)?.name||key);
  const find=k=>work.querySelector('[data-as="'+k+'"]');
  const bind=(k,fn)=>{const b=find(k);if(b)b.onclick=fn};
  const opt=(key,label,selected)=>'<option value="'+e(key)+'"'+(selected?' selected':'')+'>'+e(label)+'</option>';
  const input=(key,label,value='',attr='maxlength="250"')=>'<label class="field">'+label+
    '<input name="'+key+'" '+attr+' value="'+e(value)+'"></label>';
  const registry=(picked,values)=>'<label class="field as-wide">Product<select name="key" required>'+
    '<option value="">Select a product</option>'+values.map(p=>opt(p.key,p.name+' · '+(p.stockId||p.key),p.key===picked)).join('')+'</select></label>';
  const help=t=>'<p class="muted">'+t+'</p>';
  function dialog(heading,body,submit,run){
    const dlg=document.createElement('dialog');
    dlg.className='as-dialog';
    dlg.innerHTML='<form><h2>'+e(heading)+'</h2>'+body+'<output class="bad" role="alert"></output>'+
      '<footer class="row"><button type="button" data-dismiss class="push">'+(submit?'Cancel':'Done')+'</button>'+
      (submit?'<button type="submit" class="primary">'+submit+'</button>':'')+'</footer></form>';
    work.append(dlg);
    dlg.onclose=()=>dlg.remove();
    const form=dlg.querySelector('form');
    form.querySelector('[data-dismiss]').onclick=()=>dlg.close();
    form.onsubmit=event=>{
      event.preventDefault();if(!run)return;
      try{
        const message=run(Object.fromEntries(new FormData(form)));
        dlg.close();ctx.save(message);
      }catch(err){form.querySelector('output').textContent=err.message}
    };
    dlg.showModal();return form;
  }
  if(section==='assets')assets();
  else rentals();
  function assets(){
    const list=db.assets||[],scanned=show?list.filter(a=>a.showId===show.id):[];
    const trips=reconciliation(db,show);
    const results=label=>trips.filter(t=>t.result===label).length;
    const down=list.filter(a=>a.condition!=='ready').length;
    const out=list.filter(a=>a.showId).length;
    const state=ctx.ui.assets??={};
    if(!state.mode||state.show!==show?.id)Object.assign(state,{show:show?.id,mode:'all',search:'',page:0,action:show?'checkout':'damaged',location:'',last:''});
    const modes=[['all','All tags',list.length,'Warehouse register'],['out','In use',out,'Across all shows'],
      ...(show?[['show','To return',scanned.length,'For this booking']]:[]),['down','Unavailable',down,'Repair or locate']];
    const options=show?['checkout','return','damaged','missing','repair']:['damaged','missing','repair'];
    const verbs={checkout:'Check out',return:'Return in good order',damaged:'Mark damaged',missing:'Mark missing',repair:'Restore to stock'};
    const data=()=>({checkout:'Scan each unit leaving for '+e(show?.name)+'. A scan fulfills the existing pull.',
      return:'Scan each unit back into the shop. The selected booking must match its checkout.',
      damaged:'Damaged units leave the available count immediately. Restock only after inspection.',
      missing:'Mark unaccounted units unavailable. Use To return to see unchecked tags.',
      repair:'Only restore located or repaired equipment after inspection. These units become available immediately.'}[state.action]);
    work.innerHTML='<section class="as-panel"><div class="spread"><div><h2>Serialized inventory</h2>'+
      help('Tag individual units of owned stock. Untagged units remain in the warehouse count.')+'</div><div class="row">'+
      button('manage','Inventory','')+button('seals','Sealed cases','')+button('register','+ Register unit','primary')+'</div></div>'+
      '<div class="bk-tabs">'+modes.map(([k,label,n,caption])=>button(k,label+'<strong>'+n+'</strong><small>'+caption+'</small>','')).join('')+'</div>'+
      (list.length?'<form class="as-scan"><div class="row"><label class="field">Operation<select name="action">'+
        options.map(k=>opt(k,verbs[k],state.action===k)).join('')+'</select></label>'+
        input('scan','Barcode or serial number','','required maxlength="250" autocomplete="off" placeholder="Scan and press Enter"')+
        input('location','Location override',state.location,'maxlength="250" placeholder="Use default"')+
        '<button class="primary" type="submit">Apply scan</button></div><div class="spread"><small data-help>'+data()+
        '</small><output role="status" class="ok">'+e(state.last)+'</output></div></form>':'')+
      '<section class="as-card"><div class="row"><input type="search" data-as="search" aria-label="Search tags" placeholder="Tag, serial, product, location or show" value="'+e(state.search)+'">'+
      '<span class="push"></span>'+(show?button('report','Returns CSV'):'')+button('template','CSV template')+button('import','Import tags')+button('export','Register CSV')+button('history','History CSV')+
      '</div><div data-as="rows"></div></section></section>';
    const holder=a=>byId(db.shows,a.showId)?.name||'';
    const product=a=>products.get(a.key);
    bind('manage',()=>ctx.go('inventory'));
    bind('seals',()=>ctx.go('seals'));
    bind('register',()=>db.stock.length?edit():ctx.toast('Add a product in Inventory first.'));
    bind('template',()=>ctx.csv('New-asset-tags.csv',[headings,...db.stock.map(p=>[p.key,'','',p.location||'',''])]));
    bind('report',()=>trips.length?ctx.csv('Asset-returns.csv',[['Show','Product','Barcode','Serial','Checkout UTC','Reconciled UTC','Result','Location','Note'],
      ...trips.map(t=>[show.name,productName(db,t.key),t.barcode,t.serial,t.out,t.back,t.result,t.location,t.note])]):ctx.toast('No scanned checkouts for this booking.'));
    bind('export',()=>ctx.csv('Asset-register.csv',[['Product','Key','Barcode','Serial','Condition','Home','Location','Checked out to'],
      ...list.map(a=>[product(a).name,a.key,a.barcode,a.serial,flags[a.condition],a.home,a.location,holder(a)])]));
    bind('history',()=>ctx.csv('Asset-history.csv',[['Product','Barcode','Serial','Action','Time UTC','Booking','Location','Note'],
      ...list.flatMap(a=>a.history.map(h=>[product(a).name,a.barcode,a.serial,actions[h.action],h.when,h.showName,h.location,h.note]))]));
    bind('import',async()=>{
      try{
        const before=find('import');
        const file=await ctx.pick('csv');if(!file)return;
        if(file.size>3500000)throw Error('Use an asset CSV smaller than 3.5 MB.');
        const added=prepareImport(db,await file.text());
        if(!before.isConnected||before!==find('import'))return;
        dialog('Register '+added.length+' units?',help('These must be ready units already included in Owned. Existing tags and product counts stay unchanged.')+
          table(['Product','Barcode','Serial','Location'],added.slice(0,60).map(a=>'<tr><td>'+title(a.key)+'</td><td>'+e(a.barcode)+'</td><td>'+e(a.serial)+'</td><td>'+e(a.location)+'</td></tr>'))+
          (added.length>60?help('Previewing the first 60 rows.'):''),
          'Register units',()=>{(db.assets??=[]).push(...added);switchView('all');return 'Registered '+added.length+' units.'});
      }catch(err){ctx.toast(err.message)}
    });
    const scanner=work.querySelector('.as-scan');
    if(scanner){
      const f=scanner.elements;
      f.action.onchange=()=>{
        state.action=f.action.value;state.location=f.location.value='';
        scanner.querySelector('[data-help]').innerHTML=data();f.scan.focus();f.scan.select();
      };
      scanner.onsubmit=ev=>{
        ev.preventDefault();
        const out=scanner.querySelector('output');
        try{
          state.location=f.location.value.trim();
          const a=show?.seals?.some(c=>c.code===token(f.scan.value))?
            root.TSAVSeals.scan(db,show,f.scan.value,state.action,{location:state.location}):
            scan(db,show,f.scan.value,state.action,{location:state.location});
          state.last=a.units?a.caseId+' / '+actions[state.action]+' / '+a.units.length+' tagged':
            a.barcode+' · '+actions[state.action]+' · '+(a.location||'No location');
          ctx.save();
          work.querySelector('.as-scan [name=scan]')?.focus({preventScroll:true});
        }catch(err){out.textContent=err.message;out.className='bad';f.scan.select()}
      };
    }
    function switchView(k){
      Object.assign(state,{mode:k,page:0,search:''});
      find('search').value='';
    }
    for(const [k] of modes)bind(k,()=>{switchView(k);refresh()});
    find('search').oninput=ev=>{state.search=ev.target.value;state.page=0;refresh()};
    function refresh(){
      for(const [k] of modes)find(k).setAttribute('aria-pressed',String(state.mode===k));
      const matches=list.filter(a=>(state.mode==='all'||(state.mode==='show'&&a.showId===show?.id)||
        (state.mode==='out'&&a.showId)||(state.mode==='down'&&a.condition!=='ready'))&&
        token([a.barcode,a.serial,product(a).name,product(a).stockId,a.key,a.home,a.location,holder(a)].join(' ')).includes(token(state.search)));
      const last=Math.max(0,Math.ceil(matches.length/50)-1);
      state.page=Math.min(last,state.page);
      const current=matches.slice(state.page*50,state.page*50+50);
      const none=state.search?'No matching tags.':state.mode==='show'?'No checked-out tags remain for this booking.':
        state.mode==='all'?'Start in Inventory with a product and owned count. Register individual tags or use CSV template to add ready units in bulk.':'No units in this view.';
      const panel=find('rows');
      const report=state.mode==='show'?'<div class="as-reconcile row"><strong>'+trips.length+' checkouts</strong>'+
        '<span class="ok">'+results('Returned')+' returned</span><span>'+results('Damaged')+' damaged</span><span>'+results('Missing')+' missing</span>'+
        '<span class="warn">'+scanned.length+' to reconcile</span></div>':'';
      panel.innerHTML=report+table(['Product / identifier','Barcode / serial','Status','Current location',''],current.map((a,i)=>
        '<tr><td><strong>'+title(a.key)+'</strong><small>'+e(product(a).stockId||a.key)+'</small></td><td><strong>'+e(a.barcode)+'</strong><small>'+e(a.serial||'No serial')+
        '</small></td><td><span class="pill '+(a.showId?'':a.condition==='ready'?'ok':'bad')+'">'+(a.showId?'Checked out':flags[a.condition])+'</span><small>'+e(holder(a))+
        '</small></td><td>'+e(a.location||'—')+'</td><td><div class="row">'+
        (a.sealId?button('sealed'+i,'Sealed case'):a.showId&&show?.id!==a.showId?button('holder'+i,'View booking'):a.condition!=='ready'?button('repair'+i,'Restore'):
          a.showId?button('return'+i,'Return')+button('damaged'+i,'Damaged')+button('missing'+i,'Missing'):
          (show?button('checkout'+i,'Check out'):'')+button('edit'+i,'Edit'))+
        button('log'+i,'History')+'</div></td></tr>'),none)+
        (last?'<div class="row as-pager">'+(state.page?button('prev','Previous'):'')+'Page '+(state.page+1)+' of '+(last+1)+(state.page<last?button('next','Next'):'')+'</div>':'');
      bind('prev',()=>{state.page--;refresh()});
      bind('next',()=>{state.page++;refresh()});
      current.forEach((a,i)=>{
        bind('sealed'+i,()=>{
          const owner=db.shows.find(s=>s.seals?.some(c=>c.id===a.sealId));
          if(owner&&show!==owner)ctx.select(owner.id);
          ctx.go('seals');
        });
        bind('edit'+i,()=>edit(a));
        bind('holder'+i,()=>ctx.select(a.showId));
        bind('log'+i,()=>dialog(a.barcode+' · '+product(a).name,help('Serial '+e(a.serial||'—')+' · Home '+e(a.home||'—')+' · Times shown in UTC')+
          table(['When','Status','Booking','Location','Note'],a.history.slice().reverse().map(h=>'<tr><td>'+e(h.when.slice(0,16).replace('T',' '))+'</td><td>'+
            e(actions[h.action])+'</td><td>'+e(h.showName)+'</td><td>'+e(h.location)+'</td><td>'+e(h.note)+'</td></tr>'),'No history yet.')));
        for(const k of options)bind(k+i,()=>dialog(verbs[k]+' · '+a.barcode,
          help(title(a.key)+(a.serial?' · '+e(a.serial):'')+(show&&k!=='repair'?' · '+e(show.name):''))+
          input('location','Destination',k==='checkout'?show?.venue||show?.name:k==='damaged'?'Repair bench':k==='missing'?'Unknown':a.home)+
          input('note','Inspection or handoff notes'),verbs[k],v=>{
            scan(db,show,a.barcode,k,v);state.last=a.barcode+' · '+actions[k];return state.last;
          }));
      });
    }
    function edit(asset){
      const items=[...db.stock].sort((a,b)=>a.name.localeCompare(b.name));
      const form=dialog(asset?'Edit unit':'Register unit',help('Use a unique barcode. This tag identifies one of the units already counted as owned.')+
        '<div class="bk-fields">'+(asset?'<strong class="as-wide">'+title(asset.key)+'</strong>':registry(state.lastKey,items))+
        input('barcode','Asset barcode',asset?.barcode,'required maxlength="250" autocomplete="off"')+
        input('serial','Serial number',asset?.serial)+input('home','Home bin',asset?.home)+input('location','Current location',asset?.location)+'</div>'+
        '<small data-count></small>','Save unit',v=>{
          const unit=register(db,{...v,key:asset?.key||v.key,id:asset?.id});
          state.lastKey=unit.key;state.last=unit.barcode+' · '+(asset?'Updated':'Registered');
          switchView('all');return state.last;
        });
      if(!asset){
        const field=form.elements.key;
        field.onchange=()=>{
          const p=products.get(field.value);
          const owned=p?.owned,tagged=list.filter(a=>a.key===field.value).length;
          form.elements.home.value=p?.location||'';
          form.querySelector('[data-count]').textContent=p?tagged+' tagged · '+(owned==null?'Owned count unverified':owned+' owned'):'';
        };
        field.onchange();
      }
    }
    refresh();
  }

  function rentals(){
    if(!show){
      work.innerHTML='<section class="as-card"><h2>Cross-rentals</h2>'+
        help('Create a show or link a saved design, then add its pull in Inventory. Request quotes for shortages here.')+'</section>';
      return;
    }
    const list=show.rentals||[],short=shortages(db,show),open=short.filter(x=>x.remaining),now=B.warehouseTime(db);
    const index=new Map(list.map((r,i)=>[r,i]));
    const page=ctx.ui.rentalPage??={};
    if(page.show!==show.id)Object.assign(page,{show:show.id,live:0,closed:0});
    const pull=show.items.map(i=>products.get(i.key)).filter(Boolean).sort((a,b)=>a.name.localeCompare(b.name));
    const pending=list.filter(r=>r.status==='request');
    const booked=costs(db,show).reduce((sum,c)=>sum+cents(c.amount),0)/100;
    const clean=list.filter(r=>!['returned','cancelled'].includes(r.status));
    const at=s=>e(s.replace('T',' '));
    const caption=r=>'<small>'+at(r.pickup)+' – '+at(r.due)+'</small>';
    const cost=r=>chosen(r)?money(total(r,chosen(r))):'';
    const warning=issues(db,show);
    const warehouse=e(db.warehouseZone||Intl.DateTimeFormat().resolvedOptions().timeZone||'warehouse time');
    work.innerHTML='<section class="as-panel"><div class="spread"><div><h2>Cross-rentals</h2>'+
      help('Warehouse time · '+warehouse+' &nbsp; / &nbsp; Confirmed and completed hires · <strong class="ok">'+money(booked)+'</strong>')+
      '</div><div class="row">'+button('pull','Inventory','')+button('orders','Order log CSV','')+
      button('rfq','Export requests','')+button('new','+ Request','primary')+'</div></div>'+
      (!show.start?'<div class="ops-note">Set checkout and return in Edit show before confirming a quote.</div>':'')+
      '<section class="as-card"><div class="spread"><h3>Warehouse shortages</h3>'+
      (open.length?button('all','Request remaining ('+open.length+')'):'')+'</div>'+
      help('Quantities use the peak shortage during this booking. Pending requests reduce suggestions. Only confirmed hires covering the full gear hold reduce the pull.')+
      table(['Product','Affected period','Short','Still needed',''],short.map((i,j)=>
        '<tr><td>'+title(i.key)+'</td><td>'+at(i.start)+' – '+at(i.end)+'</td><td class="bad">'+i.qty+
        '</td><td>'+i.remaining+'</td><td>'+(i.remaining?button('need'+j,'Request quote'):'<small>Request open</small>')+'</td></tr>'),
        'No confirmed shortages on this pull. Check unknown quantities in Inventory.')+'</section>'+
      '<section class="as-card"><div class="spread"><h3>Requests and bookings</h3><small>'+pending.length+' awaiting confirmation · '+
      list.filter(r=>r.status==='out').length+' picked up</small></div>'+
      (warning.length?'<details><summary>'+warning.length+' items to review</summary>'+warning.map(w=>'<p class="warn">'+e(w)+'</p>').join('')+'</details>':'')+
      '<div data-as="live"></div>'+
      (clean.length===list.length?'':'<details><summary>Returned or cancelled ('+(list.length-clean.length)+')</summary><div data-as="closed"></div></details>')+
      '</section></section>';
    bind('pull',()=>ctx.go('inventory'));
    bind('orders',()=>{
      if(!list.length)return ctx.toast('There are no requests for this booking.');
      ctx.csv('Rental-orders.csv',[['Booking','Product','Quantity','Status','Pickup','Due','Zone','Vendor','Confirmed USD','Actual pickup','Actual return','Notes'],
        ...list.map(r=>[show.name,products.get(r.key).name,r.qty,states[r.status],r.pickup,r.due,db.warehouseZone||Intl.DateTimeFormat().resolvedOptions().timeZone,
          chosen(r)?.vendor||'',chosen(r)?total(r,chosen(r)):'',r.pickedAt||'',r.returnedAt||'',r.notes])]);
    });
    function exportRFQ(rows){
      if(!rows.length)return ctx.toast('Open a request first.');
      ctx.csv('Rental-requests.csv',[['Show','Venue','Request ID','Product','Stock code','Quantity','Pickup','Return','Time zone','Supplier instructions'],
        ...rows.map(r=>[show.name,show.venue,r.id,products.get(r.key).name,products.get(r.key).stockId,r.qty,r.pickup,r.due,
          db.warehouseZone||Intl.DateTimeFormat().resolvedOptions().timeZone,r.notes])]);
    }
    bind('rfq',()=>exportRFQ(pending));
    bind('all',()=>dialog('Request remaining shortages?',help('Create '+open.length+' requests for the full gear hold. No vendor will be contacted. Use Export requests to share the CSV.'),
      'Create requests',()=>{
        const preview={...show,rentals:[...list]};
        for(const line of open)request(db,preview,{key:line.key,qty:line.remaining,pickup:show.start,due:show.end});
        show.rentals=preview.rentals;
        return 'Requests created. Collect quotes before confirming.';
      }));
    bind('new',()=>editRequest());
    work.querySelector('.as-card').onclick=event=>{
      const key=event.target.closest('[data-as]')?.dataset.as;
      if(key?.startsWith('need'))editRequest(short[+key.slice(4)]);
    };
    function editRequest(line){
      if(!pull.length)return ctx.toast('Add equipment in Inventory first.');
      const order=line?.id?line:null;
      const locked=order?.quotes?.length;
      dialog(order?'Edit request':'Request a quote',
        help('Use warehouse time. The pickup and return must cover the booking before a quote can be confirmed.')+
        (locked?help('Quoted product and dates are locked. Cancel and create a new request to change those details.'):'')+
        '<div class="bk-fields">'+(locked?'<strong class="as-wide">'+line.qty+' × '+title(line.key)+' '+caption(line)+'</strong>':
          registry(line?.key,pull)+input('qty','Quantity',order?.qty||line?.remaining||1,'type="number" required min="1" max="10000000" step="1"')+'<span></span>'+
          input('pickup','Vendor pickup',order?.pickup||show.start,'type="datetime-local" required')+
          input('due','Return by',order?.due||show.end,'type="datetime-local" required'))+
        '</div>'+input('notes','Supplier instructions',order?.notes,'maxlength="1000"'),'Save request',v=>{
          request(db,show,{...order,...v,qty:locked?order.qty:+v.qty});
          if(!order)page.live=Math.floor(clean.length/25);
          return 'Request saved. Export the request or enter vendor quotes.';
        });
    }
    function editQuote(r,q){
      dialog(q?'Edit quote':'Add vendor quote',help(r.qty+' × '+title(r.key)+' · '+caption(r))+
        input('vendor','Vendor',q?.vendor||products.get(r.key).vendor,'required maxlength="150"')+
        '<div class="bk-fields">'+input('unit','USD per unit for entire hire',q?.unit,'required type="number" min="0" step="0.01"')+
        input('fees','Total freight, fees and tax (USD)',q?.fees??0,'required type="number" min="0" step="0.01"')+'</div>'+
        input('notes','Quote number and terms',q?.notes,'maxlength="1000"'),'Save quote',v=>{
          quote(r,{...v,id:q?.id,unit:+v.unit,fees:+v.fees});return 'Quote saved.';
        });
    }
    function change(r,action,q){
      const titleText={confirm:'Confirm rental',cancel:'Cancel request or booking',pickup:'Record pickup',return:'Record vendor return'}[action];
      const info=action==='confirm'?'Recording this agreement adds to separately booked rentals in Inventory. This does not contact or pay the vendor.':
        action==='cancel'?'The record will remain in history. Any rental quantity and budget commitment will be released.':
        action==='pickup'?'Record the handoff at the warehouse clock shown below.':'Returning equipment before the end of the gear hold removes its coverage.';
      const stamp=['pickup','return'].includes(action);
      dialog(titleText,'<strong>'+r.qty+' × '+title(r.key)+'</strong>'+help(caption(r))+
        (q?'<p>'+e(q.vendor)+' · '+money(total(r,q))+'</p>':'')+help(info)+
        (stamp?input('actual','Actual time · '+warehouse,B.warehouseTime(db),'type="datetime-local" required'):''),
        titleText,v=>{transition(show,r,action,q?.id,v.actual||new Date(),db);return 'Rental updated.'});
    }
    function cards(all,target){
      const key=target.dataset.as;
      const last=Math.max(0,Math.ceil(all.length/25)-1);
      page[key]=Math.min(page[key]||0,last);
      const rows=all.slice(page[key]*25,page[key]*25+25);
      const nav=()=>last?'<div class="row as-pager">'+(page[key]?button(key+'prev','Previous'):'')+'Page '+(page[key]+1)+' of '+(last+1)+(page[key]<last?button(key+'next','Next'):'')+'</div>':'';
      if(!rows.length){target.innerHTML='<div class="as-empty">Use + Request or choose a shortage to compare quotes.</div>';return}
      target.innerHTML=nav()+rows.map(r=>{
        const n=index.get(r),supplier=chosen(r),live=r.status==='request';
        const overdue=r.status==='confirmed'&&r.pickup<=now||r.status==='out'&&r.due<=now;
        const sorted=r.quotes.slice().sort((a,b)=>total(r,a)-total(r,b));
        const one=(name,label)=>button(name+n,label);
        return '<article class="as-order"><div class="spread"><div><span class="pill '+(overdue?'warn':supplier?'ok':'')+'">'+states[r.status]+
          (overdue?' · Due':'')+'</span> <strong>'+r.qty+' × '+title(r.key)+'</strong> '+(supplier?e(supplier.vendor)+' · '+cost(r):'')+
          '<div>'+caption(r)+'</div>'+(r.notes?'<small>'+e(r.notes)+'</small>':'')+
          (r.pickedAt?'<small>Pickup logged '+at(r.pickedAt)+(r.returnedAt?' · Returned '+at(r.returnedAt):'')+'</small>':'')+'</div>'+
          '<div class="row">'+(live?one('quote','+ Quote')+one('one','Request CSV')+one('edit','Edit'):'')+
          (r.status==='confirmed'?one('pickup','Record pickup'):'')+(r.status==='out'?one('return','Record return'):'')+
          (live||r.status==='confirmed'?one('cancel','Cancel'):'')+'</div></div>'+
          (sorted.length?'<details'+(live?' open':'')+'><summary>Compare quotes ('+sorted.length+')</summary>'+
            table(['Vendor / terms','Per unit','Fees','Total','Over lowest',''],sorted.map((q,j)=>
              '<tr><td>'+e(q.vendor)+'<small>'+e(q.notes)+'</small></td><td>'+money(q.unit)+'</td><td>'+money(q.fees)+
              '</td><td><strong>'+money(total(r,q))+'</strong></td><td>'+money(total(r,q)-total(r,sorted[0]))+'</td><td>'+
              (live?'<div class="row">'+one('confirm'+j+'-','Confirm')+one('revise'+j+'-','Edit')+'</div>':q===supplier?'Selected':'')+'</td></tr>'))+
            '</details>':'')+'</article>';
      }).join('');
      const bindCard=(k,fn)=>{const b=target.querySelector('[data-as="'+k+'"]');if(b)b.onclick=fn};
      bindCard(key+'prev',()=>{page[key]--;cards(all,target)});
      bindCard(key+'next',()=>{page[key]++;cards(all,target)});
      for(const r of rows){
        const n=index.get(r);
        bindCard('quote'+n,()=>editQuote(r));
        bindCard('one'+n,()=>exportRFQ([r]));
        bindCard('edit'+n,()=>editRequest(r));
        r.quotes.slice().sort((a,b)=>total(r,a)-total(r,b)).forEach((q,j)=>{
          bindCard('revise'+j+'-'+n,()=>editQuote(r,q));
          bindCard('confirm'+j+'-'+n,()=>change(r,'confirm',q));
        });
        for(const k of ['pickup','return','cancel'])bindCard(k+n,()=>change(r,k,chosen(r)));
      }
    }
    cards(clean,find('live'));
    if(find('closed'))cards(list.filter(r=>['cancelled','returned'].includes(r.status)),find('closed'));
  }
}
// Use synthetic data even in an unattended native review.
function review(ctx,work){
  const item={key:'radio',name:'Comms radio',owned:2,category:'Comms'};
  const show={id:'s',name:'Hall',start:'2028-02-01T08:00',end:'2028-02-02T18:00',items:[{key:'radio',qty:3,ordered:0}]};
  const db={shows:[show],stock:[item]};
  let section='assets';
  const test={...ctx,show,db,ui:{},save:()=>render(test,work,section)};
  const click=k=>work.querySelector('[data-as="'+k+'"]').click();
  const submit=values=>{
    const f=work.querySelector('dialog[open] form');
    for(const [k,v] of Object.entries(values))f.elements.namedItem(k).value=v;
    f.requestSubmit();
    check(!f.closest('dialog').open,'Review dialog did not save.');
  };
  render(test,work,section);
  click('register');submit({key:'radio',barcode:'RAD-01',serial:'SN-01'});
  const f=work.querySelector('.as-scan');
  f.elements.namedItem('scan').value='SN-01';f.requestSubmit();
  check(db.assets[0].showId===show.id,'Checkout did not scan.');
  click('show');click('damaged0');submit({});
  check(shortages(db,show)[0].qty===2,'A damaged return stayed available.');
  section='rentals';render(test,work,section);
  click('need0');submit({});click('quote0');submit({vendor:'Test supplier',unit:22,fees:10});
  click('confirm0-0');submit({});
  check(!B.conflicts(db).length&&costs(db,show)[0].amount===54,'Confirmed rental did not cover the shortage.');
  validate(db);
  return true;
}
const api={render,validate,canRemove,register,scan,record,reconciliation,request,quote,transition,shortages,issues,costs,review,prepareImport,total};
root.TSAVAssets=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
