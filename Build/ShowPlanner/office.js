// Client and vendor records belong to Operations. Issued documents keep a
// snapshot of their selling prices and wording, independent of later price
// changes. No budget, payroll or vendor rates are copied into client HTML.
(function(root){
'use strict';
const Biz=root.TSAVBusiness||require('./business.js');
const B=root.TSAVBooking||require('./booking.js');
const L=root.TSAVLogistics||require('./logistics.js');
const R=root.TSAVRoster||require('./roster.js');
const expenses=['Equipment','Transportation','Hotel','Per diem','Cross-rental','Other'];
const rows=x=>x===undefined?[]:x;
const by=(a,id)=>rows(a).find(x=>x.id===id);
const text=t=>typeof t==='string'&&t.length<=2500&&!t.includes('\0');
const named=t=>text(t)&&t.trim();
const clean=t=>String(t??'').trim().toLowerCase().replace(/\s+/g,' ');
const check=(ok,note)=>{if(!ok)throw Error(note)};
const day=t=>typeof t==='string'&&/^[1-9]\d{3}-\d\d-\d\d$/.test(t)&&Number.isFinite(Date.parse(t))&&new Date(t).toISOString().slice(0,10)===t;
const plusDays=(d,n)=>new Date(Date.parse(d)+86400000*n).toISOString().slice(0,10);
const today=db=>B.warehouseTime(db).slice(0,10);
const amount=n=>Math.round(n*100)/100;
const sum=values=>amount(values.reduce((n,x)=>n+x,0));
const money=n=>Number.isFinite(n)&&n>=0&&n<=1e9&&amount(n)===n;
const usd=new Intl.NumberFormat('en-US',{style:'currency',currency:'USD'});
const cash=n=>usd.format(n);
const unique=(list,label,key='id')=>{
  const ids=new Set();
  check(Array.isArray(list),'Invalid '+label+' list.');
  for(const v of list){
    check(named(v?.[key])&&!ids.has(v[key]),'Missing or duplicate '+label+'.');
    ids.add(v[key]);
  }
  return ids;
};
function directory(db){
  const contacts=rows(db.contacts);
  unique(contacts,'contact');
  const names=new Set();
  for(const c of contacts){
    check(named(c.company)&&['client','vendor','both'].includes(c.kind)&&[c.contact,c.email,c.phone,c.address,c.terms,c.notes].every(text),
      'Enter the organization and check the contact details.');
    check(!names.has(clean(c.company)),'This organization already exists. Use Both to share one account.');
    names.add(clean(c.company));
    check(Number.isInteger(c.days)&&c.days>=0&&c.days<=730&&money(c.rate)&&money(c.ot)&&c.ot>=1&&c.ot<=100,'Check payment days, hourly rate and overtime multiplier.');
    unique(c.rates,'agreement','key');
    for(const r of c.rates)check(money(r.rate),'Check the agreed day rate.');
  }
  return new Map(contacts.map(c=>[c.id,c]));
}
const totals=doc=>{
  const total=sum(doc.lines.map(l=>l.amount));
  const paid=sum(doc.payments.map(p=>p.amount));
  return {total,paid,balance:amount(total-paid)};
};
function validate(db){
  const people=directory(db),numbers=new Set(),bills=new Set();
  for(const s of db.shows){
    if(s.clientId)check(people.has(s.clientId)&&people.get(s.clientId).kind!=='vendor','This client is linked to '+s.name+'. Keep it as Client or Both.');
    const vendors=rows(s.vendorIds);
    check(Array.isArray(vendors)&&new Set(vendors).size===vendors.length&&vendors.every(id=>people.has(id)&&people.get(id).kind!=='client'),
      'Check vendor assignments for '+s.name+'.');
    unique(rows(s.vendorBills),'vendor bill');
    const orders=new Set();
    for(const v of rows(s.vendorBills)){
      check(people.has(v.vendorId)&&people.get(v.vendorId).kind!=='client'&&named(v.number)&&text(v.orderId)&&expenses.includes(v.category)&&
        money(v.amount)&&day(v.date)&&(!v.paid||day(v.paid)&&v.paid>=v.date),'Check vendor, bill reference, category, date and total.');
      const key=JSON.stringify([v.vendorId,clean(v.number)]);
      check(!bills.has(key),'Duplicate bill number for this vendor.');bills.add(key);
      if(v.orderId){
        check(!orders.has(v.orderId)&&v.category==='Cross-rental','Use one consolidated cross-rental bill per PO.');
        orders.add(v.orderId);
      }
    }
    unique(rows(s.invoices),'invoice');
    const billed=new Set();
    let base;
    for(const d of rows(s.invoices)){
      check(named(d.number)&&/^[a-zA-Z0-9_-]{1,64}$/.test(d.number)&&!numbers.has(clean(d.number)),'Use a unique invoice number with letters, numbers, - or _.');
      numbers.add(clean(d.number));
      check(named(d.issuer)&&named(d.customer)&&named(d.show)&&people.has(d.clientId)&&[d.address,d.terms,d.approval,d.void].every(text)&&
        day(d.date)&&day(d.due)&&d.due>=d.date&&['contract','usage','changes'].includes(d.mode),'Check invoice dates, business and billing details.');
      unique(d.lines,'billing line','ref');
      check(d.lines.length,'The invoice is empty.');
      if(!d.void){
        if(d.mode==='changes')check(base?.mode==='contract'&&base.clientId===d.clientId,'An adjustment needs its original contract invoice.');
        else{check(!base,'This booking already has an active base invoice.');base=d}
      }
      for(const l of d.lines){
        check(named(l.name)&&money(l.qty)&&l.qty>0&&money(Math.abs(l.rate))&&money(Math.abs(l.amount))&&amount(l.qty*l.rate)===l.amount,
          'Invalid invoice line or total.');
        if(d.void)continue;
        check(!billed.has(l.ref),'One of the selected charges was already billed.');billed.add(l.ref);
      }
      unique(d.payments,'payment');
      const refs=new Set();
      for(const p of d.payments){
        check(!d.void&&named(p.ref)&&!refs.has(clean(p.ref))&&money(p.amount)&&p.amount>0&&day(p.date),'Check payment amount, date and unique reference.');
        refs.add(clean(p.ref));
      }
      const {total,balance}=totals(d);
      check(money(total)&&money(balance),'Negative balances or overpayments need review.');
    }
    unique(rows(s.closeoutChecks),'review');
    for(const x of rows(s.closeoutChecks))check(named(x.reason)&&named(x.by)&&named(x.title)&&Number.isFinite(Date.parse(x.at)),'Every exception needs a named reviewer and reason.');
  }
  return db;
}
function history(db,c){
  const matches=[];
  for(const s of db.shows){
    const orders=rows(s.orders).filter(o=>clean(o.vendor)===clean(c.company));
    const rentals=rows(s.rentals).filter(r=>rows(r.quotes).some(q=>clean(q.vendor)===clean(c.company)));
    const invoices=rows(s.invoices).filter(i=>i.clientId===c.id&&!i.void);
    const bills=rows(s.vendorBills).filter(v=>v.vendorId===c.id);
    if(s.clientId!==c.id&&!s.vendorIds?.includes(c.id)&&!orders.length&&!rentals.length&&!invoices.length&&!bills.length)continue;
    matches.push({show:s,orders,rentals,invoices,bills});
  }
  return matches;
}
function billing(s,asOf){
  const active=rows(s.invoices).filter(d=>!d.void);
  const docs=active.map(d=>({...d,...totals(d)}));
  const due=docs.filter(d=>d.balance>0&&d.due<asOf);
  const total=sum(docs.map(d=>d.total)),paid=sum(docs.map(d=>d.paid));
  return {active,docs,due,total,paid,balance:amount(total-paid)};
}
function draft(db,s,v){
  const c=by(db.contacts,s.clientId),{active}=billing(s,v.date);
  check(c,'Link a client under Contacts first.');
  check(named(v.issuer)&&named(v.number)&&day(v.date)&&day(v.due)&&v.date<=v.due,'Enter company name, invoice number, date and due date.');
  const lines=[];
  function add(ref,name,qty,rate){
    check(Number.isFinite(rate)&&qty>0,'Missing charge for '+name+'.');
    lines.push({ref,name,qty,rate,amount:amount(qty*rate)});
  }
  const mode=v.mode;
  const approval=root.TSAVServer?.approved?.(s);
  let proof=(v.approval||'').trim();
  if(mode==='changes'){
    check(active[0]?.mode==='contract'&&active[0].clientId===c.id,'Choose the original contract client.');
    if(!+v.adjustment)proof='Additional charges on '+active[0].number;
  }else{
    check(!active.length,'The base has already been invoiced.');
    if(mode==='contract'){
      const tier=s.proposal&&Biz.prices(s.proposal)[+v.tier];
      check(tier,'Select a proposal tier.');
      if(!+v.adjustment&&approval&&approval.tier===+v.tier&&approval.amount===tier.total&&clean(approval.client)===clean(c.company)&&clean(s.proposal.client)===clean(c.company))
        proof='Approval '+approval.id+' / '+approval.at;
      for(const l of tier.lines)if(l.option!=='optional')add('proposal/'+l.id,l.name,l.qty,l.price);
      check(lines.length,'The selected tier has no contracted packages.');
    }else{
      check(mode==='usage','Choose a billing basis.');
      const dates=L.days(s),days=sum(dates.map(d=>d.factor)),pay=Biz.labor(s);
      check(!pay.open,'Clock out every shift before invoicing.');
      const rates=new Map(c.rates.map(r=>[r.key,r.rate]));
      const stock=new Map(db.stock.map(p=>[p.key,p.name]));
      for(const l of B.linesFor(s).values()){
        if(!l.qty)continue;
        check(!l.tentative,'Resolve tentative pulls before billing.');
        check(dates.length,'Set booking dates before billing equipment.');
        if(!days)continue;
        const name=stock.get(l.key)||l.key;
        check(rates.has(l.key),'Set the client day rate for '+name+' in Contacts. Use 0 for included gear.');
        if(rates.get(l.key))add('gear/'+l.key,name+' / '+l.qty+' units x '+days+' days',amount(l.qty*days),rates.get(l.key));
      }
      if(pay.list.length){
        check(c.rate>0,'Enter a labor selling rate in Contacts.');
        const regular=amount(pay.regular),ot=amount(pay.ot);
        if(regular)add('regular','Production labor / regular hours',regular,c.rate);
        if(ot)add('ot','Production labor / overtime hours',ot,amount(c.rate*c.ot));
      }
    }
    check(proof,root.TSAVServer?.pending?.(s)?'Portal review is pending or stale. Record separate approval evidence or request approval again.':
      'Record who approved these rates or packages, with a reference.');
  }
  // Actual usage already includes changes to units and recorded hours. Only
  // add fixed change-order prices on a contracted package invoice.
  if(mode!=='usage'){
    const seen=new Set(active.flatMap(d=>d.lines.map(l=>l.ref)));
    for(const x of rows(s.changeOrders))if(x.status==='approved'&&!seen.has('change/'+x.id))
      add('change/'+x.id,'Approved change / '+x.title,1,x.price);
  }
  if(+v.adjustment){
    check(named(v.description),'Describe the extra charge or credit.');
    check(proof,'Include a reference for the approved adjustment.');
    add('adjustment/'+v.number,v.description.trim(),1,+v.adjustment);
  }
  check(lines.length,'There are no new invoice lines.');
  const doc={id:root.crypto.randomUUID(),number:v.number.trim(),issuer:v.issuer.trim(),mode,
    date:v.date,due:v.due,clientId:c.id,customer:c.company,address:[c.contact,c.email,c.address].filter(Boolean).join('\n'),
    show:s.name,terms:v.terms||'',approval:proof,void:'',lines,payments:[]};
  checkCandidate(db,s,{invoices:[...rows(s.invoices),doc]});
  return doc;
}
function checkCandidate(db,s,patch){
  check(db.shows.includes(s),'Booking changed. Reopen it to continue.');
  validate({...db,shows:db.shows.map(x=>x===s?{...s,...patch}:x)});
}
function billTotals(s){
  return Object.fromEntries(expenses.map(k=>[k,sum(rows(s.vendorBills).filter(b=>b.category===k).map(x=>x.amount))]));
}
function reconcile(db,s,planned,pay){
  const review=[],recorded=s.actuals;
  const add=(type,title,details,basis,hard=false)=>{
    const id=JSON.stringify([type,title,details,...basis]),ack=by(s.closeoutChecks,id);
    review.push({id,type,title,details,hard,ack:!hard&&ack});
  };
  const people=new Map();
  function plan(person,hours){
    const k=clean(person),row=people.get(k)||{person,h:0};row.h+=hours;people.set(k,row);
  }
  for(const w of planned.base.workers)plan(w.name,w.hours);
  for(const c of planned.approved)if(c.hours)plan(c.person||'Unassigned',c.hours);
  for(const [k,row] of people){
    const cards=pay.list.filter(c=>c.clockOut&&(clean(c.person)===k||clean(c.role)===k));
    const h=sum(cards.map(c=>c.regular+c.ot));
    if(h+.001<row.h)add('Labor',row.person,amount(row.h)+' h planned / '+h+' h matched. Confirm a shorter shift, cancellation or role match.',[k,row.h,h]);
  }
  const total=amount(pay.regular+pay.ot);
  if(total+.001<planned.hours&&!review.length)add('Labor','Total hours',planned.hours+' planned / '+total+' recorded.',[total]);
  for(const e of rows(s.events))if(e.type==='call'&&e.people){
    for(const person of e.people.split(/[,;\n]/).map(a=>a.trim()).filter(Boolean)){
      let hit=false;
      try{
        const t=R.instant(e.start,R.warehouse(db)),end=R.instant(e.end,R.warehouse(db));
        hit=pay.list.some(c=>clean(c.person)===clean(person)&&c.clockOut&&
          (end>t?c.end>t&&c.start<end:c.end>t&&c.start<=t+1800000));
      }catch{/* Invalid times need explicit review. */}
      if(!hit)add('Labor',person,'No completed card for '+e.title+' / '+e.start.replace('T',' '),[e.id,e.start,e.end]);
    }
  }
  if(!recorded)return review;
  const bills=rows(s.vendorBills),expected=billTotals(s);
  for(const po of rows(s.orders)){
    if(by(s.rentals,po.rentalId)?.status==='cancelled')continue;
    if(!bills.some(v=>v.orderId===po.id))add('Bill',po.number,'Vendor bill missing for '+po.vendor,[po.id,po.qty,po.unit,po.fees]);
  }
  for(const v of bills){
    if(!v.paid)add('Bill',v.number,'Payment pending / '+cash(v.amount),[v.id,v.date]);
    const po=by(s.orders,v.orderId);
    if(v.orderId&&(!po||clean(po.vendor)!==clean(by(db.contacts,v.vendorId)?.company)||amount(po.unit*po.qty+po.fees)!==v.amount))
      add('Bill',v.number,'Verify vendor and amount against purchase order.',[v.id,v.orderId,v.amount,po?.unit,po?.fees]);
  }
  for(const k of expenses){
    const actual=recorded.costs[k];
    if(expected[k]>actual)add('Expense',k,cash(expected[k])+' billed / '+cash(actual)+' recorded.',[k]);
    else if(planned.costs[k]>0&&!actual)add('Expense',k,'Zero actual cost against '+cash(planned.costs[k])+' planned.',[k]);
  }
  const b=billing(s,today(db));
  if(!b.active.length&&(planned.revenue||recorded.revenue))add('Invoice','No client invoice','Issue an invoice or identify the external settlement.',[planned.revenue,recorded.revenue]);
  if(b.active.length){
    if(b.total!==recorded.revenue)add('Invoice','Revenue mismatch',cash(b.total)+' billed / '+cash(recorded.revenue)+' recorded.',[]);
    if(b.balance)add('Invoice','Outstanding balance',cash(b.balance)+' still due.',[b.total,b.paid],true);
    const seen=new Set(b.active.flatMap(i=>i.lines.map(l=>l.ref)));
    if(b.active[0].mode==='contract')for(const x of planned.approved)
      if(!seen.has('change/'+x.id))add('Invoice',x.title,'Approved change not invoiced.',[x.id,x.price]);
  }
  return review;
}
function issues(db,s){
  const out=billing(s,today(db)).due.map(d=>'Invoice '+d.number+' overdue / '+cash(d.balance)+' outstanding');
  if(s.actuals){
    const review=reconcile(db,s,Biz.estimate(db,s),Biz.labor(s));
    for(const r of review)if(!r.ack)out.push(r.type+' / '+r.title+' / '+r.details);
  }
  return out;
}

const esc=x=>String(x??'').replace(/[&<>"']/g,c=>({'&':'&amp;','>':'&gt;','<':'&lt;',"'":'&#39;','"':'&quot;'}[c]));
const table=(headers,data,actions)=>'<div class="op-table"><table><thead><tr>'+headers.map(s=>'<th>'+esc(s)+'</th>').join('')+
  (actions?'<th>Actions</th>':'')+'</tr></thead><tbody>'+data.map((row,i)=>'<tr>'+row.map(s=>'<td>'+esc(s)+'</td>').join('')+
    (actions?'<td><div class="row">'+actions(i)+'</div></td>':'')+'</tr>').join('')+'</tbody></table></div>';
const linesTable=doc=>table(['Description','Qty','USD each','Total'],doc.lines.map(l=>[l.name,l.qty,cash(l.rate),cash(l.amount)]));
function printable(doc){
  const {total,paid,balance}=totals(doc);
  return '<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">'+
    '<meta http-equiv="Content-Security-Policy" content="default-src \'none\';style-src \'unsafe-inline\'"><title>Invoice '+esc(doc.number)+'</title>'+
    '<style>body{font:14px/1.55 Segoe UI,system-ui,sans-serif;color:#193247;max-width:900px;margin:4vw auto;padding:2vw;overflow-wrap:anywhere}'+
    'header{border-top:5px solid #186386;display:flex;flex-wrap:wrap;gap:1rem;justify-content:space-between}h1{letter-spacing:-.02em}h2{color:#10516d}'+
    '.rhs,th,td{text-align:right}th:first-child,td:first-child{text-align:left}table{border-collapse:collapse;width:100%}th{color:#10516d}th,td{border-bottom:1px solid #d0dde4;padding:9px 6px}'+
    'tr,aside{break-inside:avoid}p{white-space:pre-wrap}aside{text-align:right;padding-top:14px}aside b{font-size:20px;color:#10516d}'+
    '@media print{@page{margin:16mm}body{margin:0;padding:0}}</style><body><header><div><h1>'+esc(doc.issuer)+'</h1><h2>'+esc(doc.show)+'</h2></div>'+
    '<div class="rhs"><h1>'+(doc.void?'VOID / ':'')+'Invoice '+esc(doc.number)+'</h1>Issued '+esc(doc.date)+'<br>Due '+esc(doc.due)+'</div></header>'+
    '<p>Bill to<br><b>'+esc(doc.customer)+'</b><br>'+esc(doc.address)+'</p>'+linesTable(doc)+
    '<aside>Invoice total '+cash(total)+'<br>Received '+cash(paid)+'<br><b>'+(doc.void?'Void':balance?'Balance due '+cash(balance):'Paid in full')+'</b></aside>'+
    (doc.payments.length?'<h2>Payments</h2>'+table(['Date','Amount'],doc.payments.map(p=>[p.date,cash(p.amount)])):'')+
    (doc.terms?'<h2>Terms</h2><p>'+esc(doc.terms)+'</p>':'')+'<p>All amounts in USD.</p></body></html>';
}
const button=(key,name,tone='small')=>'<button type="button" class="'+tone+'" data-office="'+key+'">'+esc(name)+'</button>';
const panel=(title,body,actions='')=>'<article class="op-card"><div class="op-line"><h3>'+esc(title)+'</h3><div class="row">'+actions+'</div></div>'+body+'</article>';
const title=(name,note,actions)=>'<div class="op-title"><div><h2>'+esc(name)+'</h2><p>'+esc(note)+'</p></div><div class="row">'+actions+'</div></div>';
const pair=(a,b)=>'<div class="ops-two">'+a+b+'</div>';
const p=label=>'<p>'+esc(label)+'</p>';
const field=(key,label,value='',attrs='')=>'<label>'+esc(label)+'<input name="'+key+'" value="'+esc(value)+'" '+attrs+'></label>';
const str=(k,l,v,required=false)=>field(k,l,v,'maxlength="180" '+(required?'required':''));
const num=(k,l,v,min=0,step=.01,max=1e9)=>field(k,l,v,'type="number" min="'+min+'" step="'+step+'" max="'+max+'" required');
const date=(k,l,v,required=true)=>field(k,l,v,'type="date" '+(required?'required':''));
const notes=(k,l,v)=>'<label>'+esc(l)+'<textarea maxlength="1000" rows="2" name="'+k+'">'+esc(v)+'</textarea></label>';
const select=(k,l,items,v)=>'<label>'+esc(l)+'<select name="'+k+'">'+items.map(([key,t])=>'<option value="'+esc(key)+'"'+(String(key)===String(v)?' selected':'')+'>'+esc(t)+'</option>').join('')+'</select></label>';
const edit=(list,item)=>[...rows(list).filter(x=>x.id!==item.id),item];
const currency=(rate)=>rate?cash(rate):'Included';
function controls(ctx,work){
  const {db,show:s}=ctx;
  function save(patch,msg,top=false){
    check(ctx.db===db&&ctx.show===s,'The booking changed. Reopen this form.');
    if(top)validate({...db,...patch});
    else checkCandidate(db,s,patch);
    Object.assign(top?db:s,patch);
    document.getElementById('modal').close();
    ctx.save(msg);
  }
  function actions(fn){
    work.onclick=e=>{
      const id=e.target.closest('[data-office]')?.dataset.office;
      if(!id)return;
      const [key,i]=id.split('/');
      try{
        if(key==='go')return ctx.go(i);
        const promise=fn(key,+i);
        if(promise?.catch)promise.catch(error=>ctx.toast(error.message));
      }catch(error){ctx.toast(error.message)}
    };
  }
  return {save,actions};
}
function contacts(ctx,work){
  const {db,show:s}=ctx,{save,actions}=controls(ctx,work);
  const list=rows(db.contacts),selected=by(list,ctx.ui.contactId)||by(list,s?.clientId)||list[0];
  const active=selected&&history(db,selected),vendors=rows(s?.vendorIds);
  const accounts=list.map((c,i)=>'<button type="button" aria-pressed="'+(c===selected)+'" data-office="select/'+i+'"><b>'+esc(c.company)+'</b><small>'+
    esc([c.kind==='both'?'Client + vendor':c.kind==='vendor'?'Vendor':'Client',c.contact].filter(Boolean).join(' / '))+'</small></button>').join('');
  const fromStock=new Map(db.stock.map(x=>[x.key,x.name]));
  const linked=selected&&s&&(selected.id===s.clientId||vendors.includes(selected.id));
  function details(c){
    const rates=c.rates.map(r=>[fromStock.get(r.key)||r.key,currency(r.rate)]);
    const statements=active.flatMap(h=>h.invoices);
    const balance=sum(statements.map(i=>totals(i).balance));
    const open=sum(active.flatMap(h=>h.bills.filter(b=>!b.paid).map(b=>b.amount)));
    const rentals=s?rows(s.rentals).filter(r=>r.status==='request'&&c.rates.some(rate=>rate.key===r.key)):[];
    const actions=s?(c.kind!=='vendor'?button('linkClient',s.clientId===c.id?'Unlink client':'Set as client'):'')+
      (c.kind!=='client'?button('linkVendor',vendors.includes(c.id)?'Unlink vendor':'Link vendor'):'')+
      (s.clientId===c.id?button('apply','Copy to proposal'):'')+
      (rentals.length&&c.kind!=='client'?button('quote','Quote rental'):''):'';
    return panel(c.company,p([c.contact,c.email,c.phone,c.address].filter(Boolean).join(' / '))+
      p('Net '+c.days+' days'+(c.terms?' / '+c.terms:''))+(c.notes?'<p class="of-notes">Internal notes / '+esc(c.notes)+'</p>':'')+
      (s?'<div class="of-rel"><span>'+esc([s.name,linked?'Linked':'Available'].join(' / '))+'</span><div class="row">'+actions+'</div></div>':''),
      button('edit','Edit'))+
      panel('Price agreement',p(cash(c.rate)+' per hour / '+c.ot+'x overtime. Per-day gear rates in USD.')+
        (rates.length?table(['Equipment','Per day'],rates,i=>button('rate/'+i,'Edit')+button('removeRate/'+i,'Remove')):p('Add the products covered by this agreement.')),
        db.stock.length?button('rate','+ Rate'):button('go/inventory','Add stock'))+
      panel('Show and order history',p('Receivable '+cash(balance)+' / Payable '+cash(open))+
        (active.length?table(['Booking','Gear out','Invoices','POs / requests','Bills'],active.map(h=>[h.show.name,h.show.start?.slice(0,10),
          h.invoices.map(d=>d.number+' / '+cash(totals(d).total)).join(', '),[...h.orders.map(o=>o.number+' / '+o.product),...h.rentals.map(r=>r.status+' / '+(fromStock.get(r.key)||r.key))].join(', '),
          h.bills.map(v=>v.number+' / '+cash(v.amount)).join(', ')]),i=>button('open/'+i,'Open')):p('Link a booking or use this name on a rental request to start its history.')));
  }
  work.innerHTML=title('Clients & vendors','Shared contacts, terms and price agreements. Issued invoices keep the original details.',
    button('go/invoices','Invoices','')+button('add','+ Organization','primary'))+
    '<div class="of-directory"><article class="op-card">'+field('searchOrg','Find an organization','','type="search" placeholder="Company, contact or email"')+
    '<div class="of-list">'+accounts+'</div>'+(list.length?'':p('Create your first organization.'))+'</article><section>'+
    (selected?details(selected):panel('Getting started',p('Add an organization, enter terms and rates, then choose a booking to link.')) )+'</section></div>';
  work.querySelector('[name=searchOrg]').oninput=e=>{
    const q=clean(e.target.value);
    work.querySelectorAll('.of-list button').forEach((b,i)=>{b.hidden=!clean([list[i].company,list[i].contact,list[i].email,list[i].phone].join(' ')).includes(q)});
  };
  function store(c){
    const patch={contacts:edit(list,c)};
    validate({...db,...patch});
    ctx.ui.contactId=c.id;
    save(patch,'Contact saved.',true);
  }
  actions((key,i)=>{
    const c=selected;
    if(key==='select'){ctx.ui.contactId=list[i].id;contacts(ctx,work);return}
    if(key==='open'){ctx.select(active[i].show.id);return ctx.go('invoices')}
    if(key==='add'||key==='edit'){
      const old=key==='edit'?c:null;
      ctx.openDialog(old?'Edit organization':'New organization',
        pair(str('company','Organization',old?.company,true),select('kind','Relationship',[['client','Client'],['vendor','Vendor'],['both','Both']],old?.kind))+
        pair(str('contact','Primary contact',old?.contact),field('email','Email',old?.email,'type="email" maxlength="180"'))+
        pair(str('phone','Phone',old?.phone),num('days','Payment days',old?.days??30,0,1,730))+
        notes('address','Billing address',old?.address)+pair(num('rate','Labor rate ($/hour)',old?.rate??0),num('ot','OT multiplier',old?.ot??1.5,1,.01,100))+
        notes('terms','Client-facing terms',old?.terms)+notes('notes','Internal notes',old?.notes),
        'Save organization',v=>store({...v,id:old?.id||ctx.uid(),rates:old?.rates||[],company:v.company.trim(),days:+v.days,rate:+v.rate,ot:+v.ot}));return;
    }
    if(key==='rate'){
      const rate=c.rates[i];
      const items=db.stock.filter(p=>rate?.key===p.key||!c.rates.some(r=>r.key===p.key));
      if(!items.length)throw Error('All stock has rates. Edit an existing price.');
      ctx.openDialog('Equipment agreement',select('key','Equipment',items.map(p=>[p.key,p.name+' / '+(p.stockId||p.key)]),rate?.key)+
        num('rate','Rate per billable day in USD',rate?.rate??0)+p('Enter 0 when the product is included at no additional charge.'),
        'Save rate',v=>store({...c,rates:[...c.rates.filter(r=>r!==rate),{key:v.key,rate:+v.rate}]}));return;
    }
    if(key==='removeRate')return ctx.confirmAction('Remove agreement?','Future billing will require a new price for this product.',
      ()=>store({...c,rates:c.rates.filter((_,n)=>n!==i)}),'Remove');
    if(key==='linkClient'){
      const clientId=s.clientId===c.id?'':c.id;
      return ctx.confirmAction('Change billing client?',s.name+' / '+(clientId?c.company:'No client')+'. Existing documents keep their billing information.',
        ()=>save({clientId},'Billing client updated.'),'Confirm');
    }
    if(key==='linkVendor')return save({vendorIds:vendors.includes(c.id)?vendors.filter(v=>v!==c.id):[...vendors,c.id]},'Vendor links updated.');
    if(key==='apply')return ctx.confirmAction('Copy client to proposal?','Replace the client name, contact and terms. Review the proposal before issuing it.',
      ()=>save({proposal:{...(s.proposal||Biz.blankQuote()),client:c.company,contact:[c.contact,c.email].filter(Boolean).join(' / '),terms:c.terms}},'Proposal header updated.'),'Update');
    if(key==='quote'){
      const rentals=rows(s.rentals).filter(r=>r.status==='request'&&c.rates.some(rate=>rate.key===r.key));
      const rate=r=>c.rates.find(a=>a.key===r.key).rate;
      const form=ctx.openDialog('Quote from agreement',select('rental','Request',rentals.map((r,n)=>[n,(fromStock.get(r.key)||r.key)+' / '+r.qty+' units / '+cash(rate(r))+' per day']))+
        pair(num('days','Chargeable days',1),num('fees','Other fees ($)',0))+p('Confirm the vendor agreement before saving. This creates a quote for review without confirming a rental.')+'<div class="of-preview"></div>',
        'Add quote',v=>{
          const next=structuredClone(s.rentals),r=rentals[+v.rental];
          root.TSAVAssets.quote(by(next,r.id),{vendor:c.company,unit:amount(rate(r)*+v.days),fees:+v.fees,notes:v.days+' chargeable days / '+c.terms});
          save({rentals:next,vendorIds:[...new Set([...vendors,c.id])]},'Quote recorded in Cross-rentals.');
        });
      form.oninput=()=>{
        const r=rentals[+form.elements.rental.value];
        form.querySelector('.of-preview').textContent='Rental total '+cash(amount(rate(r)*+form.elements.days.value)*r.qty+ +form.elements.fees.value);
      };form.oninput();
    }
  });
}

function invoiceForm(ctx,s,save){
  const {db}=ctx,client=by(db.contacts,s.clientId),bill=billing(s,today(db));
  check(client,'Link a customer on the Contacts page first.');
  const change=bill.active.length>0,proposals=s.proposal?Biz.prices(s.proposal):[];
  const approval=root.TSAVServer?.approved?.(s),pending=root.TSAVServer?.pending?.(s);
  const dateIn=today(db),prefix='INV-'+dateIn.slice(0,4)+'-';
  const taken=new Set(db.shows.flatMap(show=>rows(show.invoices).map(i=>clean(i.number))));
  let n=1;
  while(taken.has(clean(prefix+String(n).padStart(4,'0'))))n++;
  const number=prefix+String(n).padStart(4,'0');
  const modes=change?[['changes','New approved changes only']]:
    [...(proposals.length?[['contract','Proposal + approved changes']]:[]),['usage','Equipment and completed timecards']];
  const form=ctx.openDialog(change?'Additional invoice':'New invoice',
    p(client.company+' / '+s.name+' / USD')+
    pair(str('issuer','Your company',s.proposal?.company||bill.active[0]?.issuer,true),str('number','Invoice number',number,true))+
    pair(date('date','Issue date',dateIn),date('due','Due date',plusDays(dateIn,client.days)))+
    pair(select('mode','Billing basis',modes),select('tier','Proposal tier',proposals.map((t,i)=>[i,t.name+' / '+cash(t.total)]),approval?.tier??0))+
    '<p class="of-scope"></p>'+
    str('approval','Approval name and reference (internal)')+
    pair(num('adjustment','Extra charge or credit ($)',0,-1e9),str('description','Adjustment description'))+
    notes('terms','Invoice terms',client.terms||s.proposal?.terms)+
    '<section aria-live="polite" class="of-preview"></section>'+p('Review all lines before issuing. Record payments separately. Exporting a document does not send it.'),
    'Issue invoice',v=>{
      const d=draft(db,s,v);
      save({invoices:[...rows(s.invoices),d]},'Invoice '+d.number+' saved. Use Print to export it.');
    });
  form.elements.date.onchange=()=>{
    if(day(form.elements.date.value))form.elements.due.value=plusDays(form.elements.date.value,client.days);
    form.oninput();
  };
  form.oninput=()=>{
    const v=Object.fromEntries(new FormData(form)),dynamic=v.mode==='usage',contract=v.mode==='contract';
    form.elements.tier.closest('label').hidden=!contract;
    const valid=!+v.adjustment&&(change||contract&&approval?.tier===+v.tier&&approval.amount===proposals[+v.tier]?.total&&
      clean(approval.client)===clean(client.company)&&clean(s.proposal.client)===clean(client.company));
    const el=form.elements.approval;
    el.required=!valid;el.closest('label').hidden=!!valid;
    form.querySelector('.of-scope').textContent=dynamic?
      'Apply client rates to reserved quantities, weighted days and paid hours. Current gear and labor already include approved changes. Check extra charges separately.':
      change?'Include only approved changes not already billed.':
      valid?'Uses portal approval from '+approval.at+'. Package prices and approved changes only.':
      (pending?'Portal approval pending or outdated. ':'')+'Confirm external approval for this tier and any credits. Excludes payroll and optional upgrades.';
    const preview=form.querySelector('.of-preview');
    try{
      const d=draft(db,s,{...v,approval:v.approval?.trim()||'For review only'});
      preview.innerHTML=linesTable(d)+'<b>Total '+cash(totals(d).total)+'</b>';
    }catch(error){preview.textContent=error.message}
  };
  form.oninput();
}
function expenseForm(ctx,s,save,old){
  const vendors=rows(ctx.db.contacts).filter(c=>c.kind!=='client');
  check(vendors.length,'Add a vendor under Contacts first.');
  const orders=rows(s.orders).filter(o=>!rows(s.vendorBills).some(v=>v!==old&&v.orderId===o.id)&&by(s.rentals,o.rentalId)?.status!=='cancelled');
  const form=ctx.openDialog(old?'Update vendor bill':'Record vendor bill',
    select('orderId','Purchase order',[['','Independent expense'],...orders.map(o=>[o.id,o.number+' / '+o.vendor+' / '+o.product])],old?.orderId)+
    pair(select('vendorId','Vendor',vendors.map(v=>[v.id,v.company]),old?.vendorId||s.vendorIds?.[0]),str('number','Vendor reference',old?.number,true))+
    pair(select('category','Cost category',expenses.map(k=>[k,k]),old?.category),num('amount','Bill amount ($)',old?.amount??''))+
    pair(date('date','Invoice date',old?.date??today(ctx.db)),date('paid','Payment date, if paid',old?.paid,false))+
    p('Use one consolidated bill for a purchase order. Expense totals are suggested when you enter actuals, and compared again at closeout.'),
    'Save bill',v=>{
      if(v.orderId)check(clean(by(orders,v.orderId)?.vendor)===clean(by(vendors,v.vendorId)?.company),'Link the vendor named on this PO or record an independent expense.');
      const bill={...v,id:old?.id||ctx.uid(),amount:+v.amount};
      save({vendorBills:edit(s.vendorBills,bill),vendorIds:[...new Set([...rows(s.vendorIds),v.vendorId])]},'Bill recorded. Review expenses in Post-show.');
    });
  form.elements.orderId.onchange=()=>{
    const o=by(orders,form.elements.orderId.value);
    if(!o)return;
    form.elements.vendorId.value=vendors.find(c=>clean(c.company)===clean(o.vendor))?.id||'';
    form.elements.category.value='Cross-rental';
    form.elements.amount.value=amount(o.qty*o.unit+o.fees);
    form.querySelector('output').textContent=form.elements.vendorId.value?'':'Add '+o.vendor+' under Contacts before linking this PO.';
  };
}
function invoices(ctx,work){
  const {db,show:s}=ctx;
  if(!s){work.innerHTML=title('Invoices','Select or create a booking to manage invoices.',button('go/contacts','Contacts'));return}
  const {save,actions}=controls(ctx,work),list=rows(s.invoices),bills=rows(s.vendorBills),asOf=today(db);
  const bill=billing(s,asOf),client=by(db.contacts,s.clientId);
  const unpaid=sum(bills.filter(b=>!b.paid).map(b=>b.amount));
  const tile=(label,value)=>'<article class="op-tile"><span>'+label+'</span><strong>'+cash(value)+'</strong></article>';
  const add=bill.active.length?bill.active[0].mode==='contract'?button('create','Bill changes','primary'):'':button('create','New invoice','primary');
  work.innerHTML=title('Invoices & bills',s.name+' / '+(client?.company||'Link a client first')+' / USD',
    button('go/contacts','Contacts','')+button('go/report','Post-show','')+(client?add:button('go/contacts','Link client','primary')))+
    '<div class="op-tiles">'+tile('Invoiced',bill.total)+tile('Receivable',bill.balance)+tile('Payable',unpaid)+'</div>'+
    panel('Client invoices',list.length?table(['Invoice','Bill to','Due','Total','Paid','Balance','Status'],list.map(d=>{
      const {total,paid,balance}=totals(d);
      return [d.number,d.customer,d.due,cash(total),cash(paid),cash(d.void?0:balance),d.void?'Void':!balance?'Paid':d.due<asOf?'Overdue':'Open'];
    }),i=>{
      const d=list[i],{balance,paid}=totals(d);
      return button('print/'+i,'Print')+button('view/'+i,'Review')+(!d.void&&balance?button('pay/'+i,'Payment'):'')+
        (!d.void&&!paid?button('void/'+i,'Void'):'');
    }):p('Create a package invoice from a proposal and approved changes, or apply agreed rates to the pull and completed shifts.'),
    button('go/proposals','Proposals')+button('go/changes','Changes')+button('go/timecards','Timecards'))+
    panel('Vendor bills',bills.length?table(['Vendor','Reference','PO','Expense','Date','Amount','Paid'],bills.map(v=>[
      by(db.contacts,v.vendorId)?.company,v.number,by(s.orders,v.orderId)?.number||'',v.category,v.date,cash(v.amount),v.paid||'Open'
    ]),i=>button('expense/'+i,'Edit')):p('Record purchase orders and other expenses here. Review actual totals in the Post-show report.'),
    button('go/orders','Purchase orders')+button('expense','+ Bill'))+
    panel('Payments',list.some(d=>d.payments.length)?table(['Invoice','Received','Reference','Amount'],
      list.flatMap(d=>d.payments.map(p=>[d.number,p.date,p.ref,cash(p.amount)]))):p('Record receipts after payment. No money is transferred here.'),button('csv','Export CSV'));
  actions((key,i)=>{
    if(key==='create')return invoiceForm(ctx,s,save);
    if(key==='expense')return expenseForm(ctx,s,save,bills[i]);
    if(key==='csv')return ctx.csv('Billing.csv',[
      ['Booking','Type','Reference','Organization','Date','Amount USD','Status / reference'],
      ...list.flatMap(d=>[[s.name,'Invoice',d.number,d.customer,d.date,totals(d).total,d.void?'Void':'Due '+d.due],
        ...d.payments.map(p=>[s.name,'Payment',d.number,d.customer,p.date,p.amount,p.ref])]),
      ...bills.map(v=>[s.name,'Vendor bill',v.number,by(db.contacts,v.vendorId)?.company,v.date,v.amount,v.paid||'Unpaid'])]);
    const d=list[i],{balance}=totals(d);
    const update=(patch,msg)=>save({invoices:list.map(x=>x===d?{...x,...patch}:x)},msg);
    if(key==='view')return ctx.openDialog(d.number+' / '+d.customer,
      p('Approval / '+d.approval)+linesTable(d)+p(d.void?'Voided / '+d.void:'Balance due '+cash(balance))+p(d.terms));
    if(key==='print')return ctx.download('Invoice-'+d.number+'.html',new Blob([printable(d)],{type:'text/html'}));
    if(key==='pay')return ctx.openDialog('Record payment / '+d.number,
      p('Current balance '+cash(balance)+'. Record a transfer reference only, without bank or card details.')+
      pair(date('date','Payment date',asOf),num('amount','Received ($)',balance,.01,.01,balance))+str('ref','Payment reference',undefined,true),
      'Record payment',v=>update({payments:[...d.payments,{id:ctx.uid(),date:v.date,amount:+v.amount,ref:v.ref.trim()}]},'Payment recorded.'));
    if(key==='void')return ctx.openDialog('Void invoice '+d.number+'?',
      p('The invoice number and original record will remain in the ledger. Void any supplementary invoices first.')+
      str('reason','Reason and reviewer',undefined,true),'Void invoice',v=>{
        check(named(v.reason),'Enter a reason.');
        update({void:v.reason.trim()},'Invoice voided.');
      });
  });
}
function render(ctx,work,page){
  if(page==='contacts')contacts(ctx,work);
  else invoices(ctx,work);
}
function review(ctx,work){
  const c={id:'client',company:'Test client',kind:'client',days:30,rate:70,ot:1.5,notes:'Private memo',contact:'',email:'',phone:'',terms:'',address:'',rates:[]};
  const show={id:'test',name:'Test room',items:[],events:[],clientId:c.id,proposal:{...Biz.blankQuote(),client:c.company,lines:[
    {id:'pkg',name:'Production',qty:2,price:120,option:'included',tier:-1,detail:''}
  ]}};
  const db={contacts:[c],shows:[show],stock:[]};
  const doc=draft(db,show,{number:'TEST-1',issuer:'Production',date:'2027-01-10',due:'2027-02-09',mode:'contract',tier:0,approval:'QA'});
  show.invoices=[doc];validate(db);
  check(totals(doc).balance===240&&!printable(doc).includes(c.notes),'Billing check failed.');
  const target=work.ownerDocument.createElement('section');
  for(const page of ['contacts','invoices']){
    render({...ctx,db,show,ui:{}},target,page);
    check(target.querySelector('h2')&&target.querySelector('[data-office]'),'Missing office panel.');
  }
  console.log('TSAV_OFFICE_PASS client, quote, invoice and payments');
  return true;
}
const api={render,validate,review,issues,reconcile,history,billTotals,billing,totals,draft,printable};
root.TSAVOffice=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
