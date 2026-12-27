'use strict';
const test=require('node:test'),assert=require('node:assert/strict');
const Desk=require('../ShowPlanner/desk.js');
const Inventory=require('../ShowPlanner/inventory.js');
const Booking=require('../ShowPlanner/booking.js');
global.TSAVCable=require('../ShowPlanner/cable.js');
global.TSAVPower=require('../ShowPlanner/power.js');

const booking=id=>({id,name:'Show '+id,start:'2027-03-25T08:00',end:'2027-03-26T12:00',project:'',items:[],events:[]});
function design(qty,owned,extra=0,ordered=0){
  return Desk.readGear({project:{id:'room',name:'Sample'},stamp:'v1',
    scene:{devices:[{id:'a',key:'camera',name:'Broadcast',category:'Video',qty}]},
    state:{inventory:{list:[{key:'camera',extra,ordered,owned}]}}},Inventory);
}
test('One shared count survives imports, including new bookings made from the same saved room',()=>{
  const a=booking('a'),b=booking('b'),db={shows:[a,b],stock:[]};
  Desk.mergeGear(db,a,design(3,6,1),'A.tsav');
  Desk.mergeGear(db,b,design(3,300),'A.tsav');
  assert.equal(db.stock.length,1);assert.equal(db.stock[0].owned,6);
  assert.equal(Booking.conflicts(db)[0].shortage,1);
  Desk.mergeGear(db,b,design(3,300,0,1),'A.tsav');
  assert.equal(Booking.conflicts(db).length,0);
  assert.deepEqual(Desk.validate(JSON.parse(JSON.stringify(db))),db);
});
test('Refresh follows updated counts, retains intentional zero and extras, then restores the saved line',()=>{
  const a=booking('a'),db={shows:[a],stock:[]};
  Desk.mergeGear(db,a,design(3),'Hall.tsav');
  assert.equal(Booking.conflicts(db)[0].shortage,null);
  Booking.setReservation(a,'camera',0,0);
  db.stock.push({name:'Radio',key:'radio',category:'Comms',owned:2});
  Booking.setReservation(a,'radio',2,0);
  Desk.mergeGear(db,a,design(6,5),'Hall.tsav');
  assert.deepEqual(a.items.map(i=>i.qty),[0,2]);
  Booking.followSource(a.items[0]);
  assert.equal(a.items[0].qty,6);
  Desk.mergeGear(db,a,{products:[]},'Hall.tsav');
  assert.deepEqual(a.items.map(i=>i.key),['radio']);
});
test('Older saves recover identifiable equipment without fabricating missing cable paths',()=>{
  const data=Desk.readGear({project:{id:'legacy'},legacy:[
    {kind:'TSAVCameraActor',data:{type:3}},{kind:'TSAVCameraActor',data:{type:0}},
    {kind:'TSAVEventScenery',data:{kind:'Rounds',count:24}},
    {kind:'TSAVDMXFixture',data:{properties:{FixtureDefinitionId:'Spot'}}},
    {kind:'TSAVAudioActor',data:{modelId:'Fill',count:4}}
  ]},Inventory);
  assert.equal(data.legacy,true);
  const items=Object.fromEntries(data.products.map(p=>[p.key,p.qty]));
  assert.deepEqual(items,{camera:1,'ptz-camera':1,round:3,seat:24,'light:Spot':1,'pa:Fill':4});
});
test('Schedule exports preserve overnight flights, all-day rentals and single-time calls, without injected fields',()=>{
  const s=booking('a');s.name='Main, floor';s.events=[
    {id:'z',title:'Overnight',start:'2027-03-26T22:00',end:'2027-03-27T01:00',notes:'å'.repeat(112)+'\r\nATTACH:untrusted'},
    {id:'b',title:'Van',start:'2027-03-25T00:00',end:'2027-03-27T00:00',allDay:true},
    {id:'a',title:'Call',start:'2027-03-25T15:00',end:'2027-03-25T15:00'}];
  const data=Desk.ics(s,new Date(0));
  for(const line of data.split('\r\n'))assert.ok(Buffer.byteLength(line)<=75);
  assert.equal((data.match(/DTEND/g)||[]).length,2);
  assert.match(data,/DTEND;VALUE=DATE:20270327/);
  assert.match(data,/DTEND:20270327T010000/);
  assert.match(data,/Main\\, floor/);
  assert.doesNotMatch(data,/\nATTACH:/);
  assert.match(data.replace(/\r\n /g,''),/å{112}\\nATTACH:/);
});
test('Reject broken schedules, missing products, reversed windows and duplicate reservation IDs',()=>{
  const a=booking('a'),db={shows:[a],stock:[]};
  Desk.validate(db);
  assert.throws(()=>Desk.validate({...db,shows:[a,a]}));
  a.start='';assert.throws(()=>Desk.validate(db));a.end='';Desk.validate(db);
  a.start='2027-03-26T14:00';a.end='2027-03-26T13:00';assert.throws(()=>Desk.validate(db));
  a.start='2027-03-26T12:00';a.items=[{key:'missing',qty:2,ordered:0}];assert.throws(()=>Desk.validate(db));
});
test('Reject malformed backup fields before replacing a usable schedule',()=>{
  const stock=[{key:'a',name:'Camera',category:'Video',owned:2}];
  const item={key:'a',qty:2,ordered:0,sourceQty:2,manual:false};
  const event={id:'1',title:'Van',type:'rental',start:'2027-03-25T00:00',end:'2027-03-27T00:00',allDay:true};
  const show={...booking('a'),events:[event],items:[item]};
  const check=patch=>Desk.validate({stock,shows:[{...show,...patch}]});
  check({});
  for(const patch of [{start:0,end:0},{id:'a\nb'},{notes:{}},{legacy:'false'},
    {items:[{...item,manual:'false'}]},{items:[{...item,sourceQty:-1}]},
    {events:[{...event,allDay:'false'}]},{events:[{...event,end:event.start}]},
    {events:[{...event,start:show.start}]}])assert.throws(()=>check(patch));
  stock[0].stockId={};assert.throws(()=>check({}));
});
