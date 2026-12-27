'use strict';
const test=require('node:test');
const assert=require('node:assert/strict');
const W=require('../ShowPlanner/warehouse.js');
const B=require('../ShowPlanner/booking.js');
const A=require('../ShowPlanner/assets.js');
const F=require('../ShowPlanner/fleet.js');

function example(){
  const show={id:'s',name:'Concert',venue:'Hall',start:'2027-08-03T09:00',end:'2027-08-04T09:00',
    items:[{key:'rx',qty:6,ordered:1,sourceQty:6}],events:[]};
  const stock=['rx','case','lead','antenna','mic','amp'].map((key,i)=>({key,name:key,category:'Audio',owned:8,
    location:['A2 / 10','A2 / 2','A10 / 4','A10 / 9','A10 / 11',''][i]}));
  const db={shows:[show],stock,warehouseZone:'America/Chicago'};
  const kit={id:'unit',name:'Radio rack',notes:'',lines:[
    {key:'rx',qty:2,role:'Fixture'},{key:'lead',qty:4,role:'Cable'},{key:'lead',qty:1,role:'Spare'},
    {key:'antenna',qty:1,role:'Accessory'},{key:'case',qty:1,role:'Case'}]};
  return {show,db,kit};
}
function rental(){
  const {db,show}=example();
  const r=A.request(db,show,{key:'rx',qty:3,pickup:show.start,due:show.end,notes:''});
  const q=A.quote(r,{vendor:'Smith & <Co>',unit:10.21,fees:5.11,notes:'<script>ignored</script>'});
  A.transition(show,r,'confirm',q.id);
  const spec={number:'A-001',buyer:'Road crew',terms:'Due on delivery',delivery:'Dock 7'};
  const po=W.order(db,show,r,spec);
  const drop={accepted:2,rejected:1,by:'EC',note:'One faulty',at:'2027-08-03T08:11'};
  return {db,show,r,po,spec,drop};
}

test('Reusable kit accumulates spares, preserves saved design sources and projects cross-show shortages',()=>{
  const {db,show,kit}=example();
  db.shows.push({...show,id:'s2',name:'Second',items:[{key:'lead',qty:1,ordered:0}]});
  W.upsertKit(db,kit);
  const preview=W.kitPreview(db,show,kit,2);
  assert.equal(preview.find(r=>r.key==='lead').missing,3);
  assert.equal(preview.find(r=>r.key==='rx').missing,1);
  assert.equal(show.items.length,1);
  W.applyKit(db,show,kit,2);
  const lines=B.linesFor(show);
  assert.deepEqual([lines.get('rx').qty,lines.get('rx').ordered,lines.get('rx').sourceQty],[10,1,6]);
  assert.equal(lines.get('lead').qty,10);
  assert.ok(show.items.every(i=>i.manual));
  W.upsertKit(db,{...kit,lines:kit.lines.slice(1)});
  assert.equal(lines.get('rx').qty,10);
  W.validate(db);
});
test('Invalid template and overflow fail before mutating the pull',()=>{
  const {db,show,kit}=example();
  const saved=JSON.stringify(db);
  for(const lines of [[],[...kit.lines,kit.lines[0]],[{key:'missing',qty:1,role:'Case'}],[{key:'rx',qty:1.5,role:'Fixture'}]])
    assert.throws(()=>W.upsertKit(db,{...kit,lines}));
  assert.throws(()=>W.applyKit(db,show,kit,10000000));
  assert.equal(JSON.stringify(db),saved);
});
test('Packed kit copies create independent truck cases and case-level picking stops from component totals',()=>{
  const {db,show,kit}=example();
  kit.packed={dimensions:[80,60,50],mass:35};
  W.upsertKit(db,kit);
  W.applyKit(db,show,kit,2);
  assert.deepEqual(show.fleet.extras.map(c=>c.id),['K-0001','K-0002']);
  const boxes=F.analyze(show).boxes;
  assert.equal(boxes[0].mass,35);
  assert.equal(boxes[1].contents.find(c=>c.key==='lead').qty,5);
  assert.deepEqual(W.routes(db,show).rows.filter(r=>r.key==='lead').map(r=>r.qty),[5,5]);
  kit.packed.dimensions[0]=999;
  assert.equal(show.fleet.extras[0].dimensions[0],80);
  assert.throws(()=>W.applyKit(db,show,kit,201));
  W.validate(db);F.validate(db);
});
test('Damage creates a repair opportunity, tracks parts history and returns stock only after signoff',()=>{
  const {db,show}=example();
  const unit=A.register(db,{key:'rx',barcode:'RX001',home:'A2'});
  A.scan(db,show,'RX001','checkout');A.scan(db,show,'RX001','damaged');
  assert.equal(W.inspections(db).length,1);
  const input={assetId:unit.id,title:'No signal',status:'open',parts:0,notes:'',tech:'',due:'2027-08-10'};
  const t=W.ticket(db,input,'2027-08-04T11:00');
  assert.equal(t.showId,show.id);
  assert.equal(W.inspections(db).length,0);
  assert.equal(B.assetTotals(db).get('rx').quarantined,1);
  assert.throws(()=>W.ticket(db,input));
  assert.throws(()=>A.scan(db,null,'RX001','repair'));
  assert.throws(()=>W.ticket(db,{...t,status:'closed'},'2027-08-05T08:00'));
  W.ticket(db,{...t,status:'work',tech:'HA',parts:15.26,notes:'Replaced pin'},'2027-08-05T08:00');
  assert.equal(W.issues(db,show).length,1);
  W.ticket(db,{...t,status:'closed',tech:'HA',notes:'Passed RF test',next:'2027-09-01'},'2027-08-05T09:00');
  assert.equal(W.issues(db,show).length,0);
  assert.equal(unit.condition,'ready');
  assert.equal(unit.location,'A2');
  assert.deepEqual(t.log.map(h=>h.parts),[0,15.26,15.26]);
  assert.equal(W.inspections(db)[0].due,'2027-09-01');
  assert.throws(()=>W.ticket(db,t));
  W.validate(db);A.validate(db);
});
test('Preventive service isolates a ready unit and rejects checked-out units or impossible dates',()=>{
  const {db,show}=example();
  const u=A.register(db,{key:'rx',barcode:'R2'});
  const data={assetId:u.id,title:'Tune',tech:'J',status:'open',parts:30,notes:'Bench'};
  assert.throws(()=>W.ticket(db,{...data,due:'2026-02-30'}));
  assert.equal(u.condition,'ready');
  A.scan(db,show,'R2','checkout');
  assert.throws(()=>W.ticket(db,data));
  A.scan(db,show,'R2','return');
  W.ticket(db,data);assert.equal(u.condition,'damaged');
  assert.throws(()=>A.scan(db,show,'R2','checkout'));
});
test('Order snapshots accepted quote, keeps a single cost and safely formats vendor text',()=>{
  const {db,show,r,po,spec}=rental();
  assert.equal(W.orderState(show,po),'Issued');
  assert.throws(()=>W.order(db,show,r,spec));
  const html=W.poHTML(show,po,db.warehouseZone);
  assert.match(html,/Smith &amp; &lt;Co&gt;/);
  assert.ok(!html.includes('<script>'));
  assert.ok(!html.includes('ignored'));
  assert.match(html,/\$35\.74/);
  assert.equal(A.costs(db,show).length,1);
  assert.equal(B.demandOf(B.linesFor(show).get('rx')),2);
  W.validate(db);
});
test('Partial and rejected deliveries leave a balance, final receipt records the actual pickup once',()=>{
  const {db,show,r,po,drop}=rental();
  assert.throws(()=>W.receive(show,po,{...drop,note:''}));
  W.receive(show,po,drop);
  assert.equal(W.remaining(po),1);assert.equal(W.orderState(show,po),'Partial');assert.equal(r.status,'confirmed');
  assert.throws(()=>A.transition(show,r,'cancel'));
  assert.throws(()=>W.receive(show,po,drop));
  assert.equal(W.issues(db,show).length,1);
  W.receive(show,po,{...drop,accepted:1,rejected:0,at:'2027-08-03T08:35'});
  assert.equal(W.remaining(po),0);assert.equal(W.issues(db,show).length,0);
  assert.equal(r.pickedAt,'2027-08-03T08:35');assert.equal(r.status,'out');
  assert.throws(()=>W.receive(show,po,drop));
  A.transition(show,r,'return','','2027-08-04T09:04');
  assert.equal(W.orderState(show,po),'Returned');
  W.validate(db);A.validate(db);
});
test('Cancellation retains the purchase record and rejects late receipts',()=>{
  const {db,show,r,po,drop}=rental();
  A.transition(show,r,'cancel');
  assert.equal(W.orderState(show,po),'Cancelled');assert.throws(()=>W.receive(show,po,drop));
  W.validate(db);A.validate(db);
});
test('A refused shipment does not satisfy demand or record pickup and a replacement can follow',()=>{
  const {db,show,r,po,drop}=rental();
  W.receive(show,po,{...drop,accepted:0,rejected:3});
  assert.equal(W.orderState(show,po),'Refused');
  assert.equal(r.status,'confirmed');
  assert.equal(W.remaining(po),3);
  W.receive(show,po,{...drop,accepted:3,rejected:0,at:'2027-08-03T10:00'});
  assert.equal(r.status,'out');
  assert.equal(W.orderState(show,po),'Received');
  W.validate(db);
});

test('Serpentine route sorts numerically by aisle, alternates shelf direction and keeps unknown locations last',()=>{
  const {db,show}=example();
  show.items=db.stock.map(p=>({key:p.key,qty:1,ordered:0}));
  assert.deepEqual(W.routes(db,show).rows.map(r=>r.key),['case','rx','mic','antenna','lead','amp']);
  db.stock.at(-1).aisle='A1';db.stock.at(-1).shelf='S1';
  assert.equal(W.routes(db,show).rows[0].key,'amp');
  db.stock[1].location='A12-09';
  assert.equal(W.routes(db,show).rows.find(r=>r.key==='case').shelf,'09');
});
test('Route splits warehouse quantities by outbound truck and ignores returns, confirmed vendors and missing case links',()=>{
  const {db,show}=rental();
  show.events=[3,2,1].map(n=>({id:'T'+n,vehicle:'Truck '+n,title:n===3?'Return':'Load',type:'truck',start:'2027-08-03T0'+n+':00'}));
  show.production={cases:[1,2].map(n=>({key:'C'+n,id:'Pack '+n,contents:[{key:'rx',qty:99,missing:true},{key:'rx',qty:n}],dimensions:[40,32,22]}))};
  show.fleet={loads:[{dir:'out',event:'T1',keys:['C1']},{dir:'out',event:'T2',keys:['C2']},{dir:'back',event:'T3',keys:['C2']}]};
  F.validate(db);
  let {rows}=W.routes(db,show);
  assert.deepEqual(rows.map(r=>[r.trip,r.qty,r.box]),[['T1',1,'Pack 1'],['T2',1,'Pack 2']]);
  W.pick(show,rows[0],1,'OP');
  assert.equal(W.routes(db,show).rows[0].done,1);
  db.stock[0].location='A6 / 12';
  assert.equal(W.routes(db,show).rows[0].stale,true);
  assert.equal(W.routes(db,show).rows[0].done,0);
  W.validate(db);
});
test('Loose stock respects its chosen truck, validates partial counts and falls back to staging when a leg is removed',()=>{
  const {db,show}=example();
  show.events=[{id:'e',vehicle:'Truck 1',title:'Run',type:'truck',start:'2027-08-03T06:00'}];
  show.pickDestinations=[{key:'rx',trip:'e'}];
  const r=W.routes(db,show).rows[0];
  assert.equal(r.trip,'e');assert.equal(r.qty,5);
  assert.throws(()=>W.pick(show,r,6,'Operator'));assert.throws(()=>W.pick(show,r,3,''));
  W.pick(show,r,3,'OP');
  assert.equal(W.routes(db,show).rows[0].done,3);
  assert.equal(W.issues(db,show).length,1);
  show.events=[];
  assert.equal(W.routes(db,show).rows[0].trip,'');
  assert.equal(W.routes(db,show).rows[0].done,0);
  W.validate(db);
});
test('Restore rejects malformed warehouse records and allows older schedules without the four features',()=>{
  const {db,show,po,drop}=rental();
  W.receive(show,po,drop);
  const old=example();
  W.validate(old.db);
  for(const change of [
    x=>{x.kits=null},x=>{x.tickets=[{}]},x=>{x.shows[0].orders[0].receipts[0].accepted=20},
    x=>{x.shows[0].orders[0].rentalId='404'},x=>{x.shows[0].pickDestinations=[{}]},
    x=>{x.shows[0].picks=[{id:'a',picked:1,by:'',signature:'a'}]}
  ]){
    const copy=structuredClone(db);change(copy);assert.throws(()=>W.validate(copy));
  }
});
