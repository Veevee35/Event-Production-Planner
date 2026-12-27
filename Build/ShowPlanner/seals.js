// The booking owns the packing record. Each active unit also carries an
// exclusive lock so a single-unit scan or a concurrent pack cannot split it.
(function(root){
'use strict';
const A=root.TSAVAssets||require('./assets.js');
const B=root.TSAVBooking||require('./booking.js');
const F=root.TSAVFleet||require('./fleet.js');
const Q=root.TSAVCrewQR||require('./crew-qr.js');
const required=v=>typeof v==='string'&&v.trim()&&!/[\r\n\0]/.test(v);
const token=v=>String(v??'').trim().normalize('NFC').toUpperCase();
const need=(ok,message)=>{if(!ok)throw Error(message)};
const cases=s=>[...(s.production?.cases||[]),...(s.fleet?.extras||[])];
const live=r=>r.status==='sealed'||r.status==='out';
const labels={sealed:'Sealed',out:'Checked out',returned:'Returned',broken:'Seal broken'};
const results={return:'Returned',damaged:'Damaged',missing:'Missing'};
const newCode=()=> 'SC-'+root.crypto.randomUUID().replaceAll('-','').slice(0,14).toUpperCase();
const validCode=v=>typeof v==='string'&&/^SC-[A-Z0-9-]{1,14}$/.test(v);
const validDate=v=>required(v)&&Number.isFinite(Date.parse(v));
const indexed=list=>new Map((list||[]).map(a=>[a.id,a]));
const member=a=>({id:a.id,key:a.key,barcode:a.barcode,serial:a.serial});
const validUnit=u=>u&&[u.id,u.key,u.barcode].every(required)&&typeof u.serial==='string';
function departures(s){
  const map=new Map();
  for(const t of F.departures({...s,events:s.events||[]}))if(t.dir==='out')
    for(const k of t.keys)map.set(k,(t.event.vehicle||t.event.title)+' / '+t.event.start.replace('T',' '));
  return map;
}
function findUnit(db,tag){
  const code=token(tag);
  const a=code&&db.assets?.find(a=>[token(a.barcode),token(a.serial)].includes(code)||
    (code.startsWith('EQ-')&&root.TSAVOperations?.equipmentCode?.(a.id)===code));
  need(a,'Unknown equipment tag '+code+'. Register this unit first.');
  need(!a.sealId&&!a.showId&&a.condition==='ready',a.barcode+' is sealed, checked out or unavailable.');
  return a;
}
function plan(db,c){
  const rows=new Map(),tagged=new Set((db.assets||[]).map(a=>a.key)),stock=new Map(db.stock.map(p=>[p.key,p]));
  for(const l of c.contents){
    need(!l.missing&&stock.has(l.key)&&Number.isSafeInteger(l.qty)&&l.qty>0,'Update the case manifest. A product is missing or has an invalid quantity.');
    if(!rows.has(l.key))rows.set(l.key,{key:l.key,name:stock.get(l.key).name,qty:0,bulk:!tagged.has(l.key)});
    rows.get(l.key).qty+=l.qty;
  }
  return [...rows.values()].sort((a,b)=>a.key.localeCompare(b.key));
}
function checkManifest(rows,units){
  const counts=new Map();
  for(const u of units)counts.set(u.key,(counts.get(u.key)||0)+1);
  // Free-form truck cases have no keyed manifest. Their scans are the manifest.
  if(!rows.length)return;
  for(const l of rows){
    const n=counts.get(l.key)||0;
    need(n===(l.bulk?0:l.qty),l.name+' needs '+l.qty+' tags. Scanned '+n+'.');
    counts.delete(l.key);
  }
  need(!counts.size,'An extra product is not on the case manifest.');
}
function validate(db){
  const ids=new Set(),codes=new Set(),locks=new Map(),assets=indexed(db.assets);
  const reserve=code=>{
    need(validCode(code)&&!codes.has(code),'Invalid or duplicate case seal code.');
    codes.add(code);
  };
  for(const s of db.shows){
    if(s.seals===undefined)continue;
    need(Array.isArray(s.seals),'Invalid case ledger.');
    const keys=new Set();
    for(const r of s.seals){
      need(r&&[r.id,r.caseKey,r.caseId,r.by].every(required)&&!ids.has(r.id)&&
        typeof r.name==='string'&&typeof r.trip==='string'&&Object.hasOwn(labels,r.status)&&validDate(r.created)&&
        Array.isArray(r.units)&&r.units.length&&Array.isArray(r.manifest)&&Array.isArray(r.swaps),'Invalid sealed case record.');
      ids.add(r.id);reserve(r.code);
      need(typeof r.status==='string'&&(r.note===undefined||typeof r.note==='string')&&
        (r.status==='out'||r.status==='returned'?validDate(r.out):!r.out)&&
        (live(r)?!r.closed:validDate(r.closed)),'Check seal movement dates.');
      const unique=new Set();
      for(const row of r.manifest){
        need(required(row?.key)&&!unique.has(row.key)&&typeof row.name==='string'&&Number.isSafeInteger(row.qty)&&row.qty>0&&
          typeof row.bulk==='boolean','Invalid seal manifest.');
        unique.add(row.key);
      }
      for(const change of r.swaps){
        need(change&&validDate(change.at)&&required(change.by)&&validUnit(change.old)&&validUnit(change.next)&&
          change.old.key===change.next.key&&change.old.id!==change.next.id&&typeof change.result==='string'&&Object.hasOwn(results,change.result),'Invalid seal swap.');
        reserve(change.code);
      }
      if(live(r)){
        need(!keys.has(r.caseKey),'This case already has an active seal.');
        keys.add(r.caseKey);
      }
      const seen=new Set();
      for(const u of r.units){
        need(validUnit(u)&&!seen.has(u.id)&&(r.status==='returned'?typeof u.result==='string'&&Object.hasOwn(results,u.result):!u.result),'Check the serialized contents of this case.');
        seen.add(u.id);
        if(!live(r))continue;
        const a=assets.get(u.id);
        need(a&&!locks.has(a.id)&&a.key===u.key&&a.barcode===u.barcode&&a.serial===u.serial&&a.sealId===r.id&&
          a.condition==='ready'&&a.showId===(r.status==='out'?s.id:''),'Case and serialized inventory disagree. Reload and reconcile the case.');
        locks.set(a.id,r.id);
      }
      checkManifest(r.manifest,r.units);
    }
  }
  for(const a of assets.values()){
    need(a.sealId===locks.get(a.id),'Unmatched seal on '+a.barcode+'.');
    need(!codes.has(token(a.barcode))&&!codes.has(token(a.serial)),'A case code matches an equipment tag.');
  }
  return db;
}
// Check both the current design and every other sealed commitment. Closing a
// seal must still work if a later design refresh removes the case or its pull.
function eligible(db,s,r){
  const c=cases(s).find(c=>c.key===r.caseKey&&c.id===r.caseId);
  need(c,'Case missing or renumbered. Break the seal and verify again.');
  const signature=rows=>JSON.stringify(rows.map(l=>[l.key,l.qty,l.bulk]));
  need(signature(plan(db,c))===signature(r.manifest),'Case contents changed. Break the seal and verify again.');
  const lines=B.linesFor(s),counts=B.assetTotals(db);
  const pending=new Map(),products=new Map(db.stock.map(p=>[p.key,p]));
  for(const a of db.assets||[])if(a.showId===s.id)pending.set(a.key,(pending.get(a.key)||0)+1);
  for(const seal of s.seals||[])if(live(seal)){
    if(seal.status==='sealed')for(const u of seal.units)pending.set(u.key,(pending.get(u.key)||0)+1);
    for(const l of seal.manifest)if(l.bulk)pending.set(l.key,(pending.get(l.key)||0)+l.qty);
  }
  const requested=new Set([...r.units,...r.manifest].map(l=>l.key));
  for(const key of requested){
    const p=products.get(key),n=pending.get(key)||0;
    need(n<=B.demandOf(lines.get(key)),(p?.name||key)+' exceeds the warehouse pull. Check quantities and rentals.');
    const available=B.available({...p,...counts.get(key)});
    need(available!=null&&n<=available,(p?.name||key)+' has insufficient available stock. Review holds and repairs.');
  }
}
function issues(db,s){
  const alerts=[];
  for(const r of s?.seals||[])if(live(r)){
    try{eligible(db,s,r)}catch(err){alerts.push(r.caseId+' / '+err.message)}
    if(r.status==='sealed'&&s.start&&s.start<=B.warehouseTime(db))alerts.push(r.caseId+' / Sealed case awaiting checkout.');
  }
  return alerts;
}
// Stage only affected unit histories and the booking's case records. Publish
// together after the last scan and cross-record validation have succeeded.
function transaction(db,show,fn){
  need(db.shows.includes(show),'Choose the current booking.');
  const s={...show,seals:[...(show.seals||[])]};
  const staged={...db,shows:db.shows.map(x=>x===show?s:x),assets:[...(db.assets||[])]};
  const positions=new Map(staged.assets.map((a,i)=>[a.id,i])),changed=new Set();
  function edit(id){
    const i=positions.get(id),a=staged.assets[i];
    need(a&&!changed.has(i),'Unknown or duplicate unit in this case.');
    changed.add(i);
    return staged.assets[i]={...a,history:[...a.history]};
  }
  const record=fn(staged,s,edit);
  validate(staged);A.validate(staged);
  for(const i of changed){
    const a=db.assets[i];
    Object.assign(a,staged.assets[i]);
    if(!staged.assets[i].sealId)delete a.sealId;
  }
  show.seals=s.seals;
  return record;
}
function seal(db,show,key,tags,opts={}){
  const now=opts.now||new Date();
  return transaction(db,show,(draft,s,edit)=>{
    const c=cases(s).find(c=>c.key===key);
    need(c&&!s.seals.some(x=>x.caseKey===key&&live(x)),'Choose an unsealed case.');
    const manifest=plan(draft,c);
    need(required(opts.by),'Enter the initials of the person verifying the case.');
    need(!manifest.some(l=>l.bulk)||opts.counted===true,'Confirm the physical count for untagged products.');
    need(Array.isArray(tags)&&tags.length,'Scan at least one serialized unit.');
    const units=tags.map(code=>member(findUnit(draft,code)));
    checkManifest(manifest,units);
    const r={id:root.crypto.randomUUID(),caseKey:key,caseId:c.id,name:c.name||'',trip:departures(s).get(key)||'',
      code:token(opts.code)||newCode(),by:opts.by.trim(),created:now.toISOString(),status:'sealed',manifest,units,swaps:[]};
    s.seals.push(r);
    eligible(draft,s,r);
    for(const u of units){
      const a=edit(u.id);a.sealId=r.id;
      A.record(a,'seal',s,{now,note:r.caseId+' / '+r.code+' / '+r.by});
    }
    return r;
  });
}
function scan(db,show,code,action,opts={}){
  const now=opts.now||new Date(),when=now.toISOString();
  return transaction(db,show,(draft,s,edit)=>{
    const index=s.seals.findIndex(x=>x.code===token(code));
    need(index>=0,'Unknown seal for this booking. Check the show and the latest label.');
    const prior=s.seals[index];
    const r=s.seals[index]={...prior,units:prior.units.map(u=>({...u})),swaps:[...prior.swaps]};
    need(live(r),'This label is closed. Verify and seal again before another checkout.');
    const note=r.caseId+' / '+r.code+(opts.note?' / '+opts.note.trim():'');
    function release(u){
      const a=edit(u.id);
      need(a.sealId===r.id&&a.showId===(r.status==='out'?s.id:''),'Seal mismatch. Refresh inventory.');
      delete a.sealId;
      return a;
    }
    if(action==='swap'){
      const i=r.units.findIndex(u=>u.id===opts.id),old=r.units[i],next=findUnit(draft,opts.tag);
      need(old&&old.key===next.key,'Choose a replacement of the same product.');
      const result=opts.result||'return';
      need(required(opts.by)&&Object.hasOwn(results,result),'Enter initials and a valid disposition for the original unit.');
      const a=release(old),b=edit(next.id);
      const nextCode=newCode(),memo={now,inspectedFor:s,note:note+' / '+a.barcode+' to '+b.barcode+' / '+nextCode+' / '+opts.by};
      if(r.status==='out'||result!=='return')A.scan(draft,s,a.barcode,result,memo);
      else A.record(a,'unseal',s,memo);
      A.record(b,'seal',s,memo);
      if(r.status==='out')A.scan(draft,s,b.barcode,'checkout',memo);
      b.sealId=r.id;
      r.units[i]=member(b);
      r.swaps.push({at:when,by:opts.by.trim(),old,next:member(b),code:r.code,result});
      r.code=nextCode;
      if(r.status==='sealed')eligible(draft,s,r);
      return r;
    }
    need(action==='checkout'||action==='return'||action==='break','Use checkout, return or break seal. Reconcile exceptions in Sealed cases.');
    need(action==='return'?r.status==='out':r.status==='sealed',
      r.status==='out'?'Case already out. Reconcile the return first.':'Check this case out before returning it.');
    if(action==='checkout')eligible(draft,s,r);
    const exceptions=opts.exceptions||{};
    need(typeof exceptions==='object'&&!Array.isArray(exceptions)&&Object.entries(exceptions).every(([id,result])=>
      action==='return'&&r.units.some(u=>u.id===id)&&Object.hasOwn(results,result)),'Invalid return exception.');
    for(const u of r.units){
      const a=release(u);
      if(action==='break'){A.record(a,'unseal',s,{now,note});continue}
      const result=Object.hasOwn(exceptions,u.id)?exceptions[u.id]:action;
      A.scan(draft,s,a.barcode,result,{now,note,location:result===action?opts.location:''});
      if(action==='checkout')a.sealId=r.id;else u.result=result;
    }
    if(action==='checkout'){r.out=when;r.status='out'}
    else{r.closed=when;r.status=action==='break'?'broken':'returned';r.note=String(opts.note||'').trim()}
    return r;
  });
}

function mobile(s){
  return (s.seals||[]).filter(live).map(r=>({
    id:'seal/'+r.id,code:r.code,barcode:r.code,serial:r.units.length+' tagged units',seal:true,
    location:r.trip,name:r.caseId+' / '+r.name,out:r.status==='out',
    before:JSON.stringify([r.code,r.status,r.created,r.units.map(u=>u.id)])
  }));
}
const e=v=>String(v??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const button=(id,title,style='',disabled=false)=>'<button type="button" data-seal="'+id+'" class="'+style+'" '+(disabled?'disabled':'')+'>'+e(title)+'</button>';
const option=(id,label)=>'<option value="'+e(id)+'">'+e(label)+'</option>';
const date=v=>new Date(v).toLocaleString();
const initials='<label>Verified by<input name="by" required maxlength="48" placeholder="Name or initials"></label>';
function print(s,rows){
  return '<style>@page{size:76mm 25mm;margin:0}body{margin:0;font:9pt system-ui}article{display:flex;box-sizing:border-box;width:76mm;height:25mm;align-items:center;gap:2mm;padding:1mm;overflow:hidden}article+article{break-before:page}svg{flex:none;width:22mm;height:22mm}div{min-width:0}b,span{white-space:nowrap;display:block;overflow:hidden;text-overflow:ellipsis}strong{font: bold 11pt monospace}</style>'+
    rows.map(r=>'<article>'+Q.svg(r.code)+'<div><strong>'+e(r.code)+'</strong><b>'+e(r.caseId+' / '+r.name)+'</b><span>'+e(s.name)+'</span><span>'+r.units.length+' tagged / '+e(r.by)+'</span></div></article>').join('');
}
function render(ctx,work){
  const {db,show:s}=ctx;
  const title='<div class="op-title"><div><h2>Sealed cases</h2><p>Verify the pack once. Scan one label to check out or return every tagged item.</p></div>';
  if(!s){
    work.innerHTML=title+button('new','New show','primary')+'</div>';
    work.querySelector('button').onclick=()=>ctx.editShow();return;
  }
  const records=(s.seals||[]).slice().reverse(),active=records.filter(live),trips=departures(s);
  const used=new Set(active.map(r=>r.caseKey));
  const free=cases(s).filter(c=>!used.has(c.key));
  const product=new Map(db.stock.map(p=>[p.key,p.name]));
  const ui=ctx.ui.seals?.show===s.id?ctx.ui.seals:(ctx.ui.seals={show:s.id,action:'checkout',last:''});
  const row=(r,i)=>{
    const controls=live(r)?button('label:'+i,'QR label','small')+button('swap:'+i,'Swap unit','small')+
      (r.status==='out'?button('inspect:'+i,'Inspect return','small'):button('break:'+i,'Break seal','small')):'';
    return '<tr><td><b>'+e(r.caseId+' / '+r.name)+'</b><small>'+e(live(r)?trips.get(r.caseKey)||'Unassigned':r.trip)+'</small></td>'+
      '<td><code>'+e(r.code)+'</code><small>'+e(r.by)+' / '+e(date(r.created))+'</small></td>'+
      '<td><span class="pill '+(r.status==='out'?'':'ok')+'">'+labels[r.status]+'</span><small>'+r.units.length+' tagged'+
      (r.manifest.some(l=>l.bulk)?' + counted stock':'')+'</small></td>'+
      '<td><div class="row">'+button('log:'+i,'Contents','small')+controls+'</div></td></tr>';
  };
  const alerts=issues(db,s);
  work.innerHTML=title+'<div class="row">'+button('assets','Serialized inventory')+button('batch','Print active labels','',!active.length)+
    button('pack','Verify & seal','primary',!free.length)+'</div></div>'+
    '<section class="op-card"><form class="seal-scan"><label>Operation<select name="action">'+option('checkout','Check out')+
    option('return','Return all in good order')+'</select></label><label>Seal code<input required name="code" autocomplete="off" maxlength="17" placeholder="Scan and press Enter"></label>'+
    '<button class="primary">Apply scan</button></form><output role="status" class="ok">'+e(ui.last)+'</output>'+
    '<small>Use Inspect return if anything is damaged or missing. Check counted items by hand before scanning an intact case.</small></section>'+
    (alerts.length?'<div class="op-card warn">'+alerts.map(x=>'<div>'+e(x)+'</div>').join('')+'</div>':'')+
    '<div class="op-line"><h3>'+active.length+' active / '+free.length+' available to seal</h3><div class="row">'+
    button('kits','Equipment kits','small')+button('fleet','Truck cases','small')+button('mobile','Field guide','small')+'</div></div>'+
    (records.length?'<div class="op-table seal-list"><table><thead><tr><th>Case / departure</th><th>Seal / verified by</th><th>Status</th><th>Actions</th></tr></thead><tbody>'+
      records.map((r,i)=>({r,i})).sort((a,b)=>Number(live(b.r))-Number(live(a.r))).map(({r,i})=>row(r,i)).join('')+'</tbody></table></div>':
      '<p class="op-empty">'+(free.length?'Select Verify & seal to match a case against the warehouse pull.':'Add a packed equipment kit or a truck case, then register its units in Serialized inventory.')+'</p>');
  const form=work.querySelector('.seal-scan'),out=work.querySelector('output');
  form.elements.action.value=ui.action;
  form.elements.action.onchange=()=>{ui.action=form.elements.action.value;form.elements.code.focus()};
  form.onsubmit=event=>{
    event.preventDefault();
    try{
      ui.action=form.elements.action.value;
      const r=scan(db,s,form.elements.code.value,ui.action);
      ui.last=r.caseId+' / '+labels[r.status]+' / '+r.units.length+' tagged';
      ctx.save(ui.last);
      work.querySelector('.seal-scan [name=code]')?.focus({preventScroll:true});
    }catch(err){out.className='bad';out.textContent=err.message;form.elements.code.select()}
  };
  function dialog(name,body,caption,run){
    const f=ctx.openDialog(name,body,caption,v=>{
      need(ctx.show===s&&ctx.db===db,'Booking changed. Please reopen this case.');
      const message=run(v);
      f.closest('dialog').close();ui.last=message;ctx.save(message);
    });
    return f;
  }
  function pack(){
    const f=dialog('Verify case contents','<label>Truck case or packed kit<select name="box">'+free.map((c,i)=>
      option(i,[c.id,c.name,trips.get(c.key)].filter(Boolean).join(' / '))).join('')+'</select></label>'+
      '<div class="seal-summary" aria-live="polite"></div><label>Scan equipment tags, serial numbers or QR codes, one per line'+
      '<textarea name="tags" rows="6" required spellcheck="false" placeholder="Scan each unit, then select Verify & seal"></textarea></label>'+
      '<label class="seal-confirm"><input type="checkbox" name="counted"> I verified the quantities of all untagged products.</label>'+
      '<div class="ops-two">'+initials+'<label>Seal code (optional)<input name="code" maxlength="17" placeholder="Auto or SC-1234"></label></div>'+
      '<p>Only tagged units move in inventory. Export the QR label after sealing and print on 76 × 25 mm stock.</p>',
      'Verify & seal',v=>{
        const r=seal(db,s,free[+v.box].key,parse(v.tags),{by:v.by,code:v.code,counted:!!v.counted});
        return r.caseId+' sealed / '+r.code+' / Print its QR label.';
      });
    const parse=v=>v.split(/\r?\n/).map(x=>x.trim()).filter(Boolean);
    const {box,tags,counted}=f.elements;
    const summary=f.querySelector('.seal-summary');
    function refresh(){
      try{
        const c=free[+box.value],lines=plan(db,c),seen=new Set(),counts=new Map();
        counted.closest('label').hidden=!lines.some(l=>l.bulk);
        const list=parse(tags.value);
        for(const t of list){
          const a=findUnit(db,t);
          need(!seen.has(a.id),'Duplicate tag '+t+'.');
          seen.add(a.id);counts.set(a.key,(counts.get(a.key)||0)+1);
        }
        summary.innerHTML='<b>'+seen.size+' tagged</b>'+(!lines.length?'<p>'+e(c.description||'Free-form case. The scanned units define its contents.')+'</p>':'')+
          lines.map(l=>'<div class="op-line"><span>'+e(l.name)+'</span><b>'+ (l.bulk?'Count '+l.qty:(counts.get(l.key)||0)+' / '+l.qty)+'</b></div>').join('')+
          [...counts].filter(([k])=>!lines.some(l=>l.key===k)).map(([k,n])=>'<div>'+e(product.get(k))+' × '+n+(lines.length?' / extra product':'')+'</div>').join('');
      }catch(err){summary.innerHTML='<span class="bad">'+e(err.message)+'</span>'}
    }
    box.onchange=()=>{counted.checked=false;refresh();tags.focus()};
    tags.oninput=refresh;refresh();tags.focus();
  }
  function contents(r){
    const list=r.units.map(u=>'<div class="op-line"><b>'+e(u.barcode)+'</b><span>'+e([product.get(u.key)||u.key,u.serial,results[u.result]].filter(Boolean).join(' / '))+'</span></div>').join('');
    ctx.openDialog(r.caseId+' / '+r.code,
      '<div class="seal-summary"><b>'+e(s.name+' / '+r.name)+'</b><p>'+e(r.trip||'No departure when sealed')+'</p>'+
      '<p>Verified by '+e(r.by)+' / '+e(date(r.created))+'</p>'+list+
      r.manifest.filter(l=>l.bulk).map(l=>'<p>Counted '+l.qty+' × '+e(l.name)+'</p>').join('')+
      r.swaps.map(x=>'<p>'+e(date(x.at)+' / '+x.by+' / '+x.code+' / '+x.old.barcode+' ('+results[x.result]+') → '+x.next.barcode)+'</p>').join('')+
      (r.out?'<p>Checked out '+e(date(r.out))+'</p>':'')+(r.closed?'<p>'+labels[r.status]+' '+e(date(r.closed))+' / '+e(r.note)+'</p>':'')+'</div>','');
  }
  const dispositions=Object.entries(results).map(([k,v])=>option(k,v)).join('');
  work.onclick=ev=>{
    const op=ev.target.closest('[data-seal]')?.dataset.seal;
    if(!op)return;
    const [action,i]=op.split(':'),r=records[i];
    try{
      if(['assets','kits','fleet','mobile'].includes(action))return ctx.go(action);
      if(action==='pack')return pack();
      if(action==='log')return contents(r);
      if(action==='batch'||action==='label')return ctx.download('Case-labels.html',new Blob([print(s,r?[r]:active)]));
      if(action==='break')return dialog('Break seal '+r.code+'?','<p>Release all '+r.units.length+' units for repacking. The old label will be retired.</p>'+
        '<label>Reason<input required name="note" maxlength="200"></label>','Break seal',v=>{
          scan(db,s,r.code,'break',v);return r.caseId+' released.';
        });
      if(action==='inspect')return dialog('Inspect return / '+r.caseId,'<p>Check every item and confirm untagged counts before returning the case. Damaged and missing units leave availability.</p>'+
        r.units.map((u,j)=>'<label>'+e(u.barcode+' / '+product.get(u.key))+'<select name="u'+j+'">'+dispositions+'</select></label>').join('')+
        '<label>Inspection notes<input name="note" maxlength="350"></label>','Reconcile return',v=>{
          const exceptions=Object.fromEntries(r.units.map((u,j)=>[u.id,v['u'+j]]));
          scan(db,s,r.code,'return',{exceptions,note:v.note});return r.caseId+' reconciled.';
        });
      if(action==='swap')return dialog('Swap unit / '+r.caseId,'<p>Scan a ready replacement of the same product. Replace the physical seal and discard the old QR label.</p>'+
        '<label>Original unit<select name="id">'+r.units.map(u=>option(u.id,u.barcode+' / '+product.get(u.key))).join('')+'</select></label>'+
        '<label>Original disposition<select name="result">'+dispositions+'</select></label>'+
        '<label>Replacement barcode or serial<input name="tag" required maxlength="250"></label>'+initials,'Swap & reseal',v=>{
          const updated=scan(db,s,r.code,'swap',v);
          return r.caseId+' resealed / Print replacement '+updated.code+'.';
        });
    }catch(err){ctx.toast(err.message)}
  };
}
function review(ctx,work){
  const c={key:'rk',id:'K-0001',name:'Radio rack',contents:[{key:'rx',qty:2}]};
  const s={id:'qa',name:'Test room',events:[],items:[{key:'rx',qty:2,ordered:0}],fleet:{extras:[c]}};
  const db={shows:[s],stock:[{key:'rx',name:'Receiver',owned:3}]};
  for(const barcode of ['A','B','C'])A.register(db,{key:'rx',barcode});
  const panel=work.ownerDocument.createElement('div');
  const sample={...ctx,db,show:s,ui:{},save:()=>render(sample,panel)};
  const r=seal(db,s,c.key,['A','B'],{by:'QA'});
  sample.save();
  panel.hidden=true;work.append(panel);
  try{
    const f=panel.querySelector('.seal-scan');
    f.elements.code.value=r.code;f.requestSubmit();
  }finally{panel.remove()}
  need(db.assets[1].showId===s.id,'Seal checkout failed.');
  const x=scan(db,s,r.code,'swap',{id:db.assets[0].id,tag:'C',result:'damaged',by:'QA'});
  scan(db,s,x.code,'return',{exceptions:{[db.assets[1].id]:'missing'}});
  validate(db);
  need(db.assets.every(a=>!a.showId&&!a.sealId)&&B.assetTotals(db).get('rx').quarantined===2,'Seal reconciliation failed.');
  return true;
}
const api={render,validate,issues,seal,scan,print,mobile,review};
root.TSAVSeals=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
