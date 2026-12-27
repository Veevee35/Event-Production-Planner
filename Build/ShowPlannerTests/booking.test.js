'use strict';
// Synthetic show reservations. No event files or warehouse records are read.
const test=require('node:test'),assert=require('node:assert/strict');
const B=require('../ShowPlanner/booking.js');

const time=h=>'2027-03-01T'+String(h).padStart(2,'0')+':00';
const show=(id,start,end,qty,ordered=0)=>({id,name:id,start:time(start),end:time(end),items:[{key:'camera',qty,ordered}]});
const warehouse=(owned,...shows)=>({shows,stock:[{key:'camera',name:'Camera',owned}]});

test('Checkouts at the exact return time reuse units without a shortage',()=>{
  const a=show('A',8,10,4),b=show('B',10,12,4);
  const db=warehouse(4,b,a);
  assert.deepEqual(B.conflicts(db),[]);
  assert.equal(B.analyze(db,a).peak.has('camera'),false);
  b.start='2027-03-01T09:59';
  const [issue]=B.conflicts(db);
  assert.deepEqual(issue.ids,['A','B']);
  assert.equal(issue.shortage,4);
  assert.equal(issue.start,b.start);
  assert.equal(issue.end,a.end);
});

test('A long rental consumes the true concurrent peak of other shows',()=>{
  const lead=show('Long',8,18,3),morning=show('AM',6,12,4),evening=show('PM',12,20,5);
  const db=warehouse(8,lead,morning,evening);
  const {peak,issues}=B.analyze(db,lead);
  assert.deepEqual(issues,[]);
  assert.deepEqual(peak.get('camera'),{qty:5,at:time(12),ids:['PM']});
  const overlap=show('B',11,13,2);
  db.shows.push(overlap);
  const report=B.analyze(db,lead);
  assert.deepEqual(report.issues.map(i=>[i.start,i.end,i.shortage,i.ids]),[
    [time(11),time(12),1,['AM','Long','B']],[time(12),time(13),2,['Long','B','PM']]
  ]);
  assert.deepEqual(B.balance(db.stock[0],lead.items[0],report.peak.get('camera').qty),{free:1,missing:2});
});

test('Repairs and outside holds are deducted once, excess cross-rent stays with its show',()=>{
  const a=show('A',10,14,9,2),b=show('B',10,14,2,6);
  const db=warehouse(12,a,b);
  Object.assign(db.stock[0],{service:4,reserved:3});
  const [issue]=B.conflicts(db);
  assert.equal(issue.available,5);
  assert.equal(issue.demand,7);
  assert.deepEqual(issue.ids,['A']);
  assert.equal(issue.shortage,2);
  a.items[0].ordered+=2;
  assert.deepEqual(B.conflicts(db),[]);
});

test('No demand for undated, empty, reversed or fully rented bookings. Missing counts differ from zero.',()=>{
  const active=show('A',7,17,1);
  const db=warehouse(null,active,{...show('B',8,12,10),start:''},show('C',8,8,10),show('D',11,10,1),show('E',9,12,5,5));
  db.shows.push({...show('F',7,8,10),start:'2027-02-30T00:00'});
  active.items.push({key:'lenses',qty:9},{key:'cases',qty:2});
  db.stock.push({key:'cases',owned:0});
  assert.deepEqual(B.conflicts(db).map(i=>[i.key,i.shortage,i.ids]),[
    ['camera',null,['A']],['cases',2,['A']],['lenses',null,['A']]
  ]);
  assert.deepEqual(B.balance({},active.items[0],0),{free:null,missing:null});
  assert.deepEqual(B.balance({},db.shows[4].items[0],0),{free:null,missing:0});
});

test('Partial overlap over midnight and multi-day returns share only the same product key',()=>{
  const a=show('A',17,23,2),b=show('B',12,23,2);
  a.end='2027-03-04T11:00';
  b.start='2027-03-04T09:00';b.end='2027-03-04T14:00';
  b.items.push({key:'other',qty:2});
  const db=warehouse(3,a,b);
  db.stock.push({key:'other',name:'Camera',owned:2});
  const before=structuredClone(db);
  assert.deepEqual(B.conflicts(db),[{key:'camera',name:'Camera',start:b.start,end:a.end,
    available:3,demand:4,shortage:1,ids:['A','B'],units:[2,2]}]);
  assert.deepEqual(db,before);
});

test('Manual overrides survive reducing a linked pull to zero, restore the source without affecting stock',()=>{
  const a=show('Practice',8,17,4,1);
  a.project='Example.tsav';
  Object.assign(a.items[0],{sourceQty:4,sourceOrdered:1});
  const db=warehouse(2,a);
  B.setReservation(a,'camera',4,1);
  assert.ok(!a.items[0].manual);
  B.setReservation(a,'camera',0,0);
  assert.equal(a.items[0].manual,true);
  assert.deepEqual(B.conflicts(db),[]);
  B.followSource(a.items[0]);
  assert.equal(B.conflicts(db)[0].shortage,1);
  assert.ok(!a.items[0].manual);
  B.setReservation(a,'extra',3,0);
  assert.equal(a.items.length,2);
  B.setReservation(a,'extra',0,0);
  assert.equal(a.items.length,1);
  assert.equal(db.stock[0].owned,2);
});

test('Clearing an extra after refresh does not suppress a later saved requirement',()=>{
  const {mergeGear}=require('../ShowPlanner/desk.js');
  const a=show('Setup',8,17,0),db=warehouse(2,a);
  a.project='Room.tsav';
  a.items=[];
  B.setReservation(a,'camera',1,0);
  mergeGear(db,a,{products:[]},a.project);
  B.setReservation(a,'camera',0,0);
  assert.deepEqual(a.items,[]);
  mergeGear(db,a,{products:[{key:'camera',qty:6,ordered:1}]},a.project);
  assert.equal(B.conflicts(db)[0].shortage,3);
  B.setReservation(a,'camera',0,0);
  mergeGear(db,a,{products:[{key:'camera',qty:7,ordered:0}]},a.project);
  assert.equal(a.items[0].manual,true);
  assert.deepEqual(B.conflicts(db),[]);
});

test('Stock CSV preview is atomic, preserves assignments and rejects invalid counts',()=>{
  const db=warehouse(5,show('A',8,10,4,1));
  const before=structuredClone(db);
  const upload='key,name,owned,reserved,service,extra,ordered,location\ncamera,Camera,6,1,2,3,8,"Bay 1, shelf 3"\nbox,Case,3,1,0';
  const rows=B.readStock(db,upload);
  assert.deepEqual(db,before);
  assert.equal(rows.length,2);
  assert.equal(rows[0].location,'Bay 1, shelf 3');
  assert.equal(rows[0].ordered,undefined);
  B.mergeStock(db,rows);
  assert.deepEqual(db.shows,before.shows);
  assert.equal(db.stock[0].owned,6);
  assert.equal(db.stock.length,2);
  assert.deepEqual(B.conflicts(db),[]);
  assert.throws(()=>B.readStock(db,'key,name,owned,reserved,service\ncamera,Camera,2,2,1'),/repair/);
  assert.throws(()=>B.readStock(db,'key,owned\ncamera,2.5'),/invalid/);
  assert.throws(()=>B.readStock(db,'key,owned\ncamera,2\ncamera,3'),/Duplicate/);
});

test('Warehouse stock CSV accepts uncounted products and distinguishes blank from zero',()=>{
  const db=warehouse(5,show('A',8,10,4));
  const csv='key,name,category,owned,service,reserved,stockId,location,vendor\r\n'+
    'camera,Camera,Video,,1,0,,,"Lens, Inc."\r\n'+
    'lens,Lens,Video,,1,1,,,\r\n'+
    'case,Case,Video,0,0,0,,,';
  const rows=B.readStock(db,csv);
  assert.deepEqual(rows.map(p=>p.owned),[5,null,0]);
  assert.equal(rows[0].vendor,'Lens, Inc.');
  B.mergeStock(db,rows);
  db.shows[0].items.push({key:'lens',qty:1,ordered:0},{key:'case',qty:1,ordered:0});
  assert.deepEqual(B.conflicts(db).map(i=>[i.key,i.shortage]),[['case',1],['lens',null]]);
  B.mergeStock(db,B.readStock(db,'key,owned,service\ncamera,0,0\nlens,3,1'));
  assert.deepEqual(B.conflicts(db).map(i=>[i.key,i.shortage]),[['camera',4],['case',1]]);
});

test('Pull quantities never override Owned, ambiguous counts and shifted cells are rejected',()=>{
  const inventory=require('../ShowPlanner/inventory.js');
  const db=warehouse(5,show('A',8,10,4));
  let csv;
  const ctx={scene:{},state:{},items:()=>[{key:'camera',name:'Camera',owned:1,required:4,qty:7,extra:3,massKg:1}],
    csv:(_,rows)=>csv=rows.map(row=>row.join(',')).join('\r\n')};
  inventory.exportItems(ctx);
  assert.equal(B.readStock(db,csv)[0].owned,1);
  assert.equal(inventory.importRows(ctx,csv)[0].owned,1);
  assert.throws(()=>inventory.importRows(ctx,'key,owned\ncamera,'),/quantity/);
  assert.equal(B.readStock(db,'key,qty\ncamera,2')[0].owned,2);
  assert.throws(()=>B.readStock(db,'key,owned,owned\ncamera,2,7'),/column/i);
  assert.throws(()=>B.readStock(db,'key,qty,stock\ncamera,2,7'),/column/i);
  assert.throws(()=>B.readStock(db,'key,owned,service,Out for repair\ncamera,2,1,0'),/column/i);
  assert.throws(()=>B.readStock(db,'key,owned\ncamera,2,000'),/column/i);
  assert.throws(()=>B.readStock(db,'key,owned\ncamera'),/quantity|column/i);
});

test('Same-name stock requires exact keys on ambiguous imports and special keys stay distinct',()=>{
  const db=warehouse(1,show('A',8,10,1));
  db.stock.push({key:'__proto__',name:'Camera',owned:3});
  db.shows[0].items.push({key:'__proto__',qty:4});
  assert.throws(()=>B.readStock(db,'name,owned\nCamera,2'),/Multiple/);
  assert.equal(B.conflicts(db)[0].key,'__proto__');
  B.mergeStock(db,B.readStock(db,'key,owned\n__proto__,4'));
  assert.equal(db.stock[0].owned,1);
  assert.deepEqual(B.conflicts(db),[]);
});

test('Stock codes distinguish same-name products and generated keys cannot replace renamed gear',()=>{
  const db=warehouse(5,show('A',8,10,4));
  db.stock[0].stockId='Cam-A';
  const upload='name,stockId,owned\nCamera,Cam-B,1';
  B.mergeStock(db,B.readStock(db,upload));
  assert.deepEqual(db.stock.map(p=>[p.stockId,p.owned]),[['Cam-A',5],['Cam-B',1]]);
  assert.deepEqual(B.conflicts(db),[]);
  assert.equal(B.readStock(db,upload)[0].key,db.stock[1].key);
  assert.throws(()=>B.readStock(db,'name,owned\nCamera,3'),/Multiple/);
  assert.throws(()=>B.readStock(db,'name,owned\nCam B,2'),/product key/i);
  const [red,blue]=B.readStock(db,'name,owned\n\u7ea2,1\n\u84dd,2');
  assert.notEqual(red.key,blue.key);
});
