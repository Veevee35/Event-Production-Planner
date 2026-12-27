'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const L=require('../ShowPlanner/logistics.js');
require('../ShowPlanner/crew.js');
const B=globalThis.TSAVBooking=require('../ShowPlanner/booking.js');
const A=require('../ShowPlanner/assets.js');
const W=require('../ShowPlanner/warehouse.js');
const Biz=require('../ShowPlanner/business.js');
const R=require('../ShowPlanner/roster.js');
const O=require('../ShowPlanner/operations.js');
const Desk=require('../ShowPlanner/desk.js');
const at=t=>'2029-01-05T'+t;
const NOW='2028-10-01T10:00';
function show(id='s1',qty=1){
  return {id,name:'Ballroom '+id,start:at('08:00'),end:at('18:00'),venue:'Hall',
    items:[{key:'kit',qty,ordered:0}],events:[],production:O.localProduction()};
}
function setup(qty=1){
  const s=show('s1',qty);
  return {s,db:{warehouseZone:'America/Chicago',shows:[s],stock:[{key:'kit',category:'Gear',name:'Camera',owned:qty,location:'A3'}]}};
}
function actuals(s){
  s.actuals={costs:{Equipment:0,Transportation:0,Hotel:0,'Per diem':0,'Cross-rental':0,Other:0},prepared:'QA',revenue:1000,notes:''};
}
const tag=(db,n)=>A.register(db,{key:'kit',barcode:'A'+n,serial:'N'+n,home:'A3'});
test('One pull can serve two rooms with a timed handoff, overlapping windows expose double use',()=>{
  const {s,db}=setup();
  const t={id:'1',kind:'product',key:'kit',from:'Room A',to:'Room B',start:at('08:00'),release:at('10:00'),
    call:at('10:15'),end:at('12:00'),releaseBy:'A',receiveBy:'B',qty:1,travel:20};
  s.logistics={transfers:[t]};
  assert.match(L.transferNotes(s,t)[0],/10:20/);
  t.call=at('10:20');
  assert.deepEqual(L.transferNotes(s,t),[]);
  assert.equal(B.demandOf(B.linesFor(s).get('kit')),1);
  assert.equal(B.analyze(db,s).issues.length,0);
  assert.match(L.transferNotes(s,{...t,id:'2'})[0],/Peak room use 2/);
  L.validate(db);
});
test('Dock windows include clearance, offer another bay and use non-overlapping time boundaries',()=>{
  const {s,db}=setup(),other=show('s2');
  db.shows.push(other);
  const a={id:'1',site:'Center',driver:'Driver',bay:'Bay 1',vehicle:'Truck',arrival:at('08:00'),duration:45,clear:15};
  other.logistics={docks:[a,{...a,id:'2',bay:'Bay 2',arrival:at('12:00')}]};
  const b={...a,id:'3',site:'CENTER',arrival:at('08:50')};
  const found=L.appointments(db,s,b);
  assert.equal(found.clashes.length,1);
  assert.equal(found.next,at('09:00'));
  assert.deepEqual(found.alternatives,['Bay 2']);
  assert.deepEqual(L.dockNotes(db,s,{...b,arrival:found.next}),[]);
  assert.deepEqual(L.dockNotes(db,s,{...b,site:'Other site'}),[]);
  assert.deepEqual(L.dockNotes(db,s,{...b,bay:'Bay 2'}),[]);
  assert.throws(()=>L.appointments(db,s,{...b,duration:-1}));
});
test('Handoff previews conflicting alternates and updates only relevant packet instructions and open tasks',()=>{
  const {s,db}=setup(),other=show('s2');
  db.shows.push(other);
  s.roster=['Alex','Jordan','Taylor'].map(name=>({id:name,name,role:'Video',availability:'available',status:'accepted'}));
  const call={id:'Call',title:'Set',type:'call',start:at('11:00'),end:at('11:30'),people:'Alex'};
  s.events=[call,{...call,id:'Flight',type:'flight',title:'Flight',start:at('13:00'),end:at('14:00'),location:'MSP',destination:'ORD'}];
  other.events=[{...call,id:'Other',people:'Jordan'}];
  s.production.tasks=[{id:'t',name:'Patch',who:'Alex',department:'Video'},{id:'done',name:'Run',who:'Alex',done:true}];
  s.production.leads={Video:{lead:'Alex'}};
  const [a]=s.roster;
  R.issue(a,R.packet(db,s,a));R.acknowledge(db,s,a);
  const history=structuredClone(a.history);
  assert.equal(L.handoff(db,s,'Alex','Jordan',at('09:00')).warnings.length,1);
  const {next,warnings}=L.handoff(db,s,'Alex','Taylor',at('09:00'));
  assert.deepEqual(warnings,[]);
  assert.equal(s.events[0].people,'Alex');
  assert.equal(next.events[0].people,'Taylor');
  assert.equal(next.events[1].people,'Alex');
  assert.equal(next.production.tasks[0].who,'Taylor');
  assert.equal(next.production.tasks[1].who,'Alex');
  assert.equal(next.production.leads.Video.lead,'Taylor');
  assert.deepEqual(next.roster[0].history.slice(0,history.length),history);
  assert.equal(R.packet(db,next,next.roster[0]).changed,true);
  assert.match(R.printPacket(R.packet(db,next,next.roster[2])),/Taking over from Alex/);
  assert.equal(O.mergeSnapshot(next.production,s.production).leads.Video.lead,'Taylor');
  L.validate({...db,shows:[next,other]});
});
test('Queued shows become eligible after an overlapping request expires without double allocation',()=>{
  const {s,db}=setup(4),b=show('s2',4);
  const input={owner:'House',expires:'2028-10-01T11:00'};
  assert.equal(L.hold(db,s,'kit','request',input,NOW).status,'Held');
  db.shows.push(b);
  assert.equal(L.hold(db,b,'kit','request',{...input,expires:'2028-10-01T15:00'},NOW).status,'Queued');
  assert.equal(B.analyze(db,b,NOW).issues.length,0);
  assert.equal(L.allocation(db,b,'kit',NOW).free,0);
  assert.throws(()=>L.hold(db,b,'kit','confirm',{},NOW));
  tag(db,1);
  assert.throws(()=>A.scan(db,s,'A1','checkout'));
  const ready='2028-10-01T11:00';
  assert.equal(L.allocation(db,b,'kit',ready).free,4);
  assert.equal(L.hold(db,b,'kit','confirm',{},ready).status,'Confirmed');
  assert.equal(B.analyze(db,b,ready).issues.length,0);
  assert.equal(B.demandOf(B.linesFor(b).get('kit')),4);
  assert.throws(()=>L.hold(db,s,'kit','confirm',{},ready));
  L.validate(db);
});
test('Cycle count reconciles actual movement and duplicate aliases cannot inflate a count',()=>{
  const {s,db}=setup(10);
  for(let j=0;j<10;j++)tag(db,j);
  const c=L.countStart(db,'kit','A');
  L.countScan(db,c,'A0');
  A.scan(db,s,'N0','checkout');
  for(let j=1;j<10;j++)L.countScan(db,c,'A'+j);
  assert.throws(()=>L.countScan(db,c,'N1'),/already/);
  const review=L.reconcileCount(db,c,0);
  assert.equal(review.variance,0);
  assert.equal(review.movement,-1);
  assert.equal(review.observed,9);
  L.approveCount(db,c,0,'Supervisor',review);
  assert.equal(db.stock[0].owned,10);
  assert.throws(()=>L.approveCount(db,c,0,'Supervisor',review));
  L.validate(db);
});
test('Cycle count handles loose corrections, movement after review and unresolved missing tags',()=>{
  const {s,db}=setup(10);tag(db,1);
  const c=L.countStart(db,'kit','A'),r=L.reconcileCount(db,c,8);
  assert.throws(()=>L.approveCount(db,c,8,'Supervisor',r),/missing tags/);
  A.scan(db,s,'N1','checkout');
  assert.throws(()=>L.approveCount(db,c,8,'Supervisor',r),/moved/);
  L.approveCount(db,c,8,'Supervisor',L.reconcileCount(db,c,8));
  assert.equal(db.stock[0].owned,9);
});
test('Unused consumables restore on-hand units at the original lot price and feed job actuals',()=>{
  const {s,db}=setup();
  const p={id:'bat',name:'Batteries',opening:24,reorder:8,unit:1};
  db.supplies=[p];
  const issue=L.supply(db,s,p.id,24,'Alex');
  p.unit=2;
  L.supply(db,s,p.id,8,'Taylor',issue.id);
  assert.equal(L.onHand(db,p),8);
  assert.equal(L.actuals(db,s).supplies,16);
  assert.throws(()=>L.supply(db,s,p.id,17,'Bad',issue.id));
  assert.throws(()=>L.supply(db,s,p.id,9,'Bad'));
  assert.equal(A.reconciliation(db,s).length,0);
  actuals(s);assert.equal(Biz.closeout(db,s).cost,16);
  L.validate(db);
});
test('Rate calendar handles free travel, half prep and a midnight boundary without double-counting synced gear',()=>{
  const {s,db}=setup();
  s.end='2029-01-09T00:00';
  s.budget={revenue:400,lines:[{id:'x',category:'Equipment',name:'Camera',origin:'gear',ref:'kit',qty:1,rate:10}]};
  L.setRate(db,s,'kit',100,true);
  s.logistics.days=[{id:'2029-01-05',type:'prep'},{id:'2029-01-06',type:'travel'}];
  assert.equal(L.rateRows(db,s)[0].amount,250);
  assert.equal(O.summary(db,s).cost,250);
  assert.equal(Biz.estimate(db,s).costs.Equipment,250);
  assert.equal(db.rateCards[0].rate,100);
  const b=show('s2');
  b.start='2029-01-06T09:00';b.end='2029-01-06T10:00';db.shows.push(b);
  assert.equal(B.analyze(db,b).issues[0].shortage,1);
  L.validate(db);
});
test('Damage recovery credits its original service ticket once and enforces a workshop release',()=>{
  const {s,db}=setup();const a=tag(db,1);
  A.scan(db,s,'A1','checkout');A.scan(db,s,'A1','damaged');
  const c={id:'c',assetId:a.id,index:a.history.length-1,evidence:'photo 1',cost:600,billed:600,paid:400,ticket:''};
  s.logistics={claims:[c]};actuals(s);
  assert.equal(Biz.closeout(db,s).cost,200);
  assert.throws(()=>A.scan(db,s,'A1','repair'),/Maintenance/);
  const t=W.ticket(db,{assetId:a.id,title:'Repair',status:'open',tech:'A',notes:'Check',parts:600},at('10:00'));
  assert.equal(Biz.closeout(db,s).cost,200);
  assert.equal(L.actuals(db,s).claims[0].ticket,t.id);
  c.ticket=t.id;
  assert.equal(Biz.closeout(db,s).cost,200);
  assert.equal(Biz.closeout(db,s).ledger.balance,200);
  assert.equal(a.condition,'damaged');
  W.ticket(db,{...t,status:'closed',notes:'Bench test ok'},at('11:00'));
  assert.equal(a.condition,'ready');
  assert.equal(Biz.closeout(db,s).cost,200);
  L.validate(db);
  s.logistics.claims.push({...c,id:'duplicate'});
  assert.throws(()=>L.validate(db),/already/);
});
test('Legacy backups remain readable and invalid records are rejected before sync',()=>{
  const {db,s}=setup();
  assert.equal(Desk.validate(db),db);
  s.logistics={factors:{show:-1}};
  assert.throws(()=>L.validate(db));
  s.logistics={docks:[null]};
  assert.throws(()=>L.validate(db));
  s.logistics={holds:[{id:'s',key:'kit',expires:'yesterday'}]};
  assert.throws(()=>L.validate(db));
});

test('A concurrent issue cannot overdraw shared consumables and a seal protects bulk gear too',()=>{
  const {s,db}=setup();
  db.supplies=[{id:'t',name:'Tape',opening:12,reorder:1,unit:1}];
  const other=show('s2');
  L.supply(db,s,'t',10,'Lead');
  L.supply({...db,shows:[other]},other,'t',8,'Another crew');
  assert.throws(()=>L.validate({...db,shows:[s,other]}),/negative supply/);
  s.seals=[{status:'sealed',manifest:[{key:'kit',qty:1,bulk:true}]}];
  assert.throws(()=>L.hold(db,s,'kit','request',{owner:'A',expires:'2028-11-01T08:00'},NOW),/sealed/);
});
test('Readiness links to the exact page and avoids unverified stale rates',()=>{
  const {s,db}=setup();
  L.setRate(db,s,'kit',40,true);
  s.end='2045-01-01T16:00';
  assert.equal(L.issues(db,s,'rates').length,1);
  assert.equal(L.issues(db,s,'holds').length,0);
  assert.equal(L.days(s).length,0);
});

test('Clearing a request ends its hold for both manual lines and zero-quantity overrides',()=>{
  for(const linked of [true,false]){
    const {s,db}=setup(4);
    if(linked){s.project='Room';s.items[0].sourceQty=4}
    L.hold(db,s,'kit','request',{owner:'Lead',expires:'2030-01-01T10:00'},NOW);
    B.setReservation(s,'kit',3,0);
    assert.equal(B.demandOf(B.linesFor(s).get('kit')),0);
    L.hold(db,s,'kit','release',{},NOW);
    B.setReservation(s,'kit',0,0);
    assert.equal(s.logistics.holds.length,0);
    B.setReservation(s,'kit',4,0);
    assert.equal(B.demandOf(B.linesFor(s).get('kit')),4);
  }
});
test('Concurrent renewals cannot silently reserve the same units in different bookings',()=>{
  const T=require('../ShowPlanner/team.js');
  const {s,db}=setup(4);
  const details={owner:'Lead',expires:'2099-01-01T08:00'};
  db.shows.push(show('s2',4));
  for(const x of db.shows){
    L.hold(db,x,'kit','request',details,NOW);
    L.hold(db,x,'kit','release',{},NOW);
  }
  const a=structuredClone(db),b=structuredClone(db);
  assert.equal(L.hold(a,a.shows[0],'kit','request',details,NOW).status,'Held');
  assert.equal(L.hold(b,b.shows[1],'kit','request',details,NOW).status,'Held');
  assert.throws(()=>T.merge(db,a,b),e=>e.status===409&&/Shared stock/.test(e.message));
  assert.equal(b.shows[0].logistics.holds[0].status,'Released');
  a.stock[0].owned=8;
  const ok=T.merge(db,a,b);
  assert.equal(B.conflicts(ok).length,0);
  assert.deepEqual(ok.shows.map(x=>x.logistics.holds[0].status),['Held','Held']);
  ok.stock[0].owned=4;
  const local=structuredClone(ok),remote=structuredClone(ok);
  local.shows[0].name='A';remote.shows[1].name='B';
  assert.deepEqual(T.merge(ok,local,remote).shows.map(x=>x.name),['A','B']);
});
