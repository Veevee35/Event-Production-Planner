'use strict';
const {test}=require('node:test'),assert=require('node:assert/strict');
const Office=require('../ShowPlanner/office.js');
const Biz=require('../ShowPlanner/business.js');
const R=require('../ShowPlanner/roster.js');
const Sheets=require('../ShowPlanner/changesheets.js');
const Team=require('../ShowPlanner/team.js');
const Logistics=require('../ShowPlanner/logistics.js');
const Booking=require('../ShowPlanner/booking.js');
const Desk=require('../ShowPlanner/desk.js');
const at=t=>'2031-03-03T'+t;
const show=id=>({id,name:'Ballroom '+id,venue:'Hotel',start:at('08:00'),end:at('23:30'),items:[],events:[]});
const tech=(name,role)=>({name,id:name,role,availability:'available',status:'accepted'});
function setup(){
  const s=show('A'),client={id:'client',company:'Hotel <Main>',contact:'Dana',email:'client@example.invalid',phone:'',address:'123 Street',
    terms:'Net 30',notes:'Sensitive internal memo',kind:'client',rate:60,ot:1.5,rates:[{key:'kit',rate:123.5}],days:30};
  const vendor={...client,id:'vendor',company:'Vendor',kind:'vendor'};
  const db={stock:[{name:'Camera',key:'kit',category:'Video',owned:1}],shows:[s],contacts:[client,vendor],warehouseZone:'UTC'};
  s.clientId=client.id;
  s.proposal={...Biz.blankQuote(),company:'Producer',client:client.company,lines:[
    {id:'l',name:'Show <Main>',detail:'',tier:-1,option:'included',price:100,qty:2},
    {id:'o',name:'Not accepted',detail:'',tier:-1,option:'optional',price:350,qty:1},
    {id:'p',name:'Signature',detail:'',tier:2,option:'selected',price:50,qty:1}
  ]};
  const v={issuer:'The Studio',number:'INV-1',date:'2031-03-05',due:'2031-04-04',mode:'contract',tier:2,approval:'Private agreement'};
  return {db,s,v,client,vendor};
}
function card(name='Lee'){
  return {id:name,person:name,start:at('08:00'),end:at('16:00'),zone:'UTC',role:'Tech',rate:40,factor:1.5,threshold:8,deduct:0,breaks:[],note:''};
}
const vendorBill={id:'bill1',vendorId:'vendor',number:'V-01',orderId:'',category:'Other',amount:40,date:'2031-03-04',paid:''};
function actuals(){
  return {prepared:'PM',revenue:1200,notes:'',costs:{Equipment:0,Transportation:0,Hotel:0,'Cross-rental':0,Other:0,'Per diem':0}};
}
test('Concurrent ordinary reservations cannot silently consume the final camera twice',()=>{
  const {db}=setup();
  db.shows.push(show('B'));
  const a=structuredClone(db),b=structuredClone(db);
  Booking.setReservation(a.shows[0],'kit',1,0);Booking.setReservation(b.shows[1],'kit',1,0);
  assert.equal(Booking.conflicts(a).length+Booking.conflicts(b).length,0);
  assert.throws(()=>Team.merge(db,a,b),e=>e.status===409&&e.message.includes('Camera')&&e.message.includes('Ballroom B'));
  Booking.setReservation(b.shows[1],'kit',1,1);
  const safe=Team.merge(db,a,b);
  assert.equal(Booking.conflicts(safe).length,0);
  Booking.setReservation(b.shows[1],'kit',1,0);
  b.shows[1].start=a.shows[0].end;b.shows[1].end='2031-03-04T00:00';
  assert.equal(Booking.conflicts(Team.merge(db,a,b)).length,0);
});
test('Known shortages intended for cross-rental remain editable when unrelated departments sync',()=>{
  const {db}=setup(),a=structuredClone(db),b=structuredClone(db);
  Booking.setReservation(a.shows[0],'kit',3,0);
  b.shows[0].notes='Call the vendor';
  assert.equal(Booking.conflicts(Team.merge(db,a,b))[0].shortage,2);
  assert.equal(Team.merge(db,b,a).shows[0].notes,b.shows[0].notes);
});
test('Team write aborts before submitting an unreviewed consolidated shortage',async()=>{
  const {db}=setup();db.shows.push(show('B'));
  const a=structuredClone(db),b=structuredClone(db);
  Booking.setReservation(a.shows[0],'kit',1,0);Booking.setReservation(b.shows[1],'kit',1,0);
  const calls=[];
  await assert.rejects(Team.write(async(_,msg)=>{
    calls.push(msg.action);
    if(msg.action==='load')return {tag:'new',db:b};
    throw Object.assign(Error('Stale'),{status:409});
  },'session','old',a,db,Desk.validate),/Shared stock changed/);
  assert.deepEqual(calls,['save','load']);
});
test('Linked dock relocation invalidates only driver and affected department receipts and reaches the personal calendar',()=>{
  const {db,s}=setup();
  const driver=tech('Sam','Driver'),audio=tech('Lee','Audio');
  s.roster=[driver,audio];
  s.events=[{id:'run',type:'truck',title:'Delivery',vehicle:'Van',start:at('08:00'),end:at('11:00'),people:'Sam'},
    {id:'sound',type:'call',title:'Check',start:at('09:00'),end:at('10:00'),people:'Lee'}];
  const dock={id:'d',site:'Center',driver:'Sam',bay:'Bay 1',vehicle:'Van',trip:'run',arrival:at('09:00'),duration:45,clear:15};
  s.logistics={docks:[dock]};
  for(const m of s.roster){R.issue(m,R.packet(db,s,m));R.acknowledge(db,s,m)}
  for(const d of Sheets.plan(db,s))Sheets.issue(s,d);
  for(const d of Sheets.plan(db,s))Sheets.acknowledge(db,s,d,'PM');
  dock.bay='Bay 2';
  const p=R.packet(db,s,driver);
  assert.equal(p.acknowledged,false);assert.equal(p.revision,2);
  assert.match(R.printPacket(p),/Bay 2/);
  assert.equal(R.packet(db,s,audio).acknowledged,true);
  assert.deepEqual(Sheets.plan(db,s).filter(x=>x.dirty).map(d=>d.department),['Truck']);
  assert.match(Desk.ics(R.personalCalendar(s,driver,p),new Date(),db),/Bay 2/);
  assert.throws(()=>R.acknowledge(db,s,driver),/Issue/);
  const first=Sheets.plan(db,s)[0];Sheets.issue(s,first);Sheets.validate(db);
  assert.equal(Sheets.plan(db,s).find(d=>d.department==='Truck').pending,true);
  assert.equal(Sheets.plan(db,s).find(d=>d.department==='Truck').record.history[0][2],'PM');
  const swap=Logistics.handoff(db,s,'Sam','Lee',at('08:00'));
  assert.ok(swap.warnings.length);assert.equal(swap.next.logistics.docks[0].driver,'Lee');
});
test('A transfer-only lead gets a packet, revisions and a future handoff without assigning unrelated equipment',()=>{
  const {db,s}=setup(),lead=tech('Lee','Video'),spare=tech('Casey','Video');
  s.roster=[lead,spare];
  const transfer={id:'t',key:'kit',kind:'product',qty:1,from:'Lobby',to:'Stage',start:at('09:00'),release:at('10:00'),
    travel:10,call:at('10:15'),end:at('12:00'),releaseBy:'Lee',receiveBy:'Sam'};
  s.logistics={transfers:[transfer]};
  const p=R.packet(db,s,lead);R.issue(lead,p);R.acknowledge(db,s,lead);
  assert.match(R.printPacket(p),/Lobby/);assert.equal(R.packet(db,s,spare).events.length,0);
  transfer.travel=12;
  assert.equal(R.packet(db,s,lead).changed,true);
  const change=Logistics.handoff(db,s,'Lee','Casey',at('09:30'));
  assert.equal(change.next.logistics.transfers[0].releaseBy,'Casey');
  assert.equal(change.next.logistics.transfers[0].receiveBy,'Sam');
  assert.match(R.printPacket(R.packet(db,change.next,change.next.roster[1])),/Stage/);
});
test('Missing one budgeted worker makes gross profit provisional even when another card is complete',()=>{
  const {db,s,v}=setup();s.budget={revenue:1200,lines:['Lee','Sam'].map(name=>({id:name,category:'Labor',name,qty:1,hours:8,ot:0,factor:1.5,rate:40}))};
  s.timecards=[card()];s.actuals=actuals();
  const r=Biz.closeout(db,s);
  assert.equal(r.profit,880);assert.ok(r.provisional);assert.match(JSON.stringify(r.issues),/Sam/);
  assert.ok(r.checks.some(x=>x.type==='Invoice'));assert.match(Biz.reportHtml(s,r),/Provisional results/);
  s.timecards.push(card('Sam'));
  s.proposal.lines[0].price=600;
  const doc=Office.draft(db,s,{...v,tier:0});s.invoices=[doc];
  assert.equal(Biz.closeout(db,s).provisional,true);
  doc.payments=[{id:'p',amount:1200,ref:'TEST',date:'2031-04-02'}];
  const resolved=Biz.closeout(db,s);
  assert.equal(resolved.profit,560);assert.equal(resolved.provisional,false);
});
test('Call exceptions require a reviewer and reopen when the scheduled call changes',()=>{
  const {db,s}=setup();s.timecards=[card()];
  s.events=[{id:'call',type:'call',start:at('18:00'),end:at('20:00'),title:'Evening',people:'Lee'}];
  s.actuals={...actuals(),revenue:0};
  const row=Biz.closeout(db,s).checks.find(x=>x.type==='Labor');
  s.closeoutChecks=[{id:row.id,title:row.title,at:new Date().toISOString(),reason:'Canceled',by:'PM'}];
  Office.validate(db);assert.equal(Biz.closeout(db,s).provisional,false);
  s.events[0].start=at('19:00');
  assert.equal(Biz.closeout(db,s).provisional,true);
});
test('Client copy uses chosen selling prices and signed approved changes once without payroll or private information',()=>{
  const {db,s,v}=setup();
  s.changeOrders=[{id:'1',title:'Credit',price:-10,status:'approved'},{id:'2',title:'Speaker',price:90,status:'requested'}];
  const doc=Office.draft(db,s,v);
  s.invoices=[doc];s.proposal.lines[0].price=1200;
  assert.deepEqual(Office.totals(doc),{total:240,paid:0,balance:240});
  const html=Office.printable(doc);
  assert.match(html,/Show &lt;Main&gt;/);assert.doesNotMatch(html,/Private agreement|memo|Not accepted|Speaker|<Main>/);
  assert.throws(()=>Office.draft(db,s,v),/already been/);
  s.changeOrders[1].status='approved';
  const add=Office.draft(db,s,{...v,number:'INV-2',mode:'changes'});
  assert.equal(Office.totals(add).total,90);
  s.invoices.push(add);Office.validate(db);
  assert.throws(()=>Office.draft(db,s,{...v,number:'INV-3',mode:'changes'}),/no new invoice/);
  assert.equal(Office.billing(s,'2031-04-10').due.length,2);
});
test('Portal approval applies only to its own tier and customer, otherwise require explicit evidence',()=>{
  const {db,s,v,client}=setup();v.approval='';
  global.TSAVServer={approved:()=>({id:'approved',at:'2031',amount:250,tier:2,client:client.company}),pending:()=>false};
  try{
    assert.match(Office.draft(db,s,v).approval,/Approval approved/);
    assert.throws(()=>Office.draft(db,s,{...v,tier:0}),/approved/);
    global.TSAVServer.approved=()=>null;global.TSAVServer.pending=()=>true;
    assert.throws(()=>Office.draft(db,s,v),/pending/);
  }finally{delete global.TSAVServer}
});
test('Usage charges timecards at agreed rates plus weighted days for all equipment without reapplying change prices',()=>{
  const {db,s,v,client}=setup();
  s.timecards=[{...card(),end:at('18:00')}];s.items=[{key:'kit',qty:2,ordered:1}];
  s.changeOrders=[{id:'2',title:'Extra crew',price:500,status:'approved'}];
  s.logistics={days:[{id:'2031-03-03',type:'prep'}]};
  const doc=Office.draft(db,s,{...v,mode:'usage'});
  assert.equal(Office.totals(doc).total,123.5+8*60+2*90);
  assert.doesNotMatch(Office.printable(doc),/Extra crew|Lee|\$40/);
  s.timecards[0].end='';assert.throws(()=>Office.draft(db,s,{...v,mode:'usage'}),/Clock out/);
  s.timecards=[];client.rates=[];assert.throws(()=>Office.draft(db,s,{...v,mode:'usage'}),/day rate/);
});
test('Distinct payments settle once, reject duplicates, voided receipts, overpayment and altered totals',()=>{
  const {db,s,v}=setup(),doc=Office.draft(db,s,v);
  s.invoices=[doc];
  doc.payments=[{id:'1',amount:90,ref:'Receipt',date:v.date}];
  Office.validate(db);assert.equal(Office.totals(doc).balance,160);
  doc.payments.push({...doc.payments[0],id:'2'});assert.throws(()=>Office.validate(db),/reference/);
  doc.payments[1].ref='Payment 2';doc.payments[1].amount=200;assert.throws(()=>Office.validate(db),/overpayment/);
  doc.payments[1].amount=160;Office.validate(db);assert.equal(Office.totals(doc).balance,0);
  doc.void='Duplicate invoice';assert.throws(()=>Office.validate(db),/payment/);
  doc.void='';doc.lines[0].amount++;assert.throws(()=>Office.validate(db),/total/);
});
test('Contact history, vendor bills and PO reconciliation survive backup and do not double charge',()=>{
  const {db,s,client,vendor}=setup();
  s.orders=[{id:'order',number:'PO-01',vendor:'Vendor',unit:20,qty:2,fees:0}];
  s.actuals={...actuals(),revenue:0};
  assert.ok(Biz.closeout(db,s).checks.some(x=>x.title==='PO-01'));
  s.vendorBills=[{...vendorBill,orderId:'order',category:'Cross-rental',paid:'2031-03-06'}];
  Office.validate(JSON.parse(JSON.stringify(db)));
  assert.deepEqual(Office.history(db,vendor)[0].orders,s.orders);
  assert.equal(Office.history(db,client).length,1);
  assert.ok(Biz.closeout(db,s).checks.some(x=>x.type==='Expense'));
  s.actuals.costs['Cross-rental']=40;
  const result=Biz.closeout(db,s);assert.equal(result.cost,40);assert.equal(result.provisional,false);
  s.vendorBills.push({...vendorBill,id:'bill2'});assert.throws(()=>Office.validate(db),/Duplicate bill/);
});
