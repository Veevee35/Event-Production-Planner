'use strict';
const test=require('node:test'),assert=require('node:assert/strict');
const Team=require('../ShowPlanner/team.js');
global.TSAVBooking=require('../ShowPlanner/booking.js');
for(const name of ['crew','calendar','assets','roster','thermal','fleet'])require('../ShowPlanner/'+name+'.js');
const Ops=require('../ShowPlanner/operations.js');
const decode=require('../ShowPlanner/jsQR.js');
const {ics}=require('../ShowPlanner/desk.js');

function sample(){
  const show={id:'s',name:'Main',venue:'Hall',start:'2027-09-01T07:00',end:'2027-09-01T23:00',
    events:[{id:'call',type:'call',title:'Rigging call',people:'Jay',start:'2027-09-01T09:00',end:'2027-09-01T11:00'},
      {id:'other',type:'flight',people:'Pat',title:'Private flight',start:'2027-09-01T07:00',end:'2027-09-01T08:00'}],
    items:[{key:'radio',qty:1,ordered:0}],roster:[{name:'Jay',contact:'jay@example.invalid',status:'pending',availability:'available',id:'person'}],
    production:Ops.localProduction()};
  show.production.cables.push({id:'L-1',from:'Processor',to:'Panel 1',signal:'Data',fingerprint:'c'});
  const db={warehouseZone:'America/Chicago',stock:[{key:'radio',name:'Radio',owned:3}],shows:[show]};
  for(const [i,barcode] of ['b1','b2'].entries())global.TSAVAssets.register(db,{key:'radio',barcode,serial:'SN'+i},{id:'tag'+i});
  return {db,show,ics};
}
test('Two operators add distinct stock, calendar rows and change different fields without losing data',()=>{
  const {db}=sample(),a=structuredClone(db),b=structuredClone(db);
  a.shows[0].events[0].title='FOH';b.shows[0].events[0].people='Sam';
  a.shows[0].events.push({id:'new'});b.shows[0].events.splice(1,1);
  b.stock[0].owned=10;a.stock.push({key:'staging'});
  const next=Team.merge(db,a,b);
  assert.deepEqual(next.shows[0].events.map(x=>x.id),['call','new']);
  assert.equal(next.shows[0].events[0].people,'Sam');
  assert.equal(next.shows[0].events[0].title,'FOH');
  assert.equal(next.stock[0].owned,10);assert.equal(next.stock.length,2);
});
test('Same-field, edit-delete and competing unit moves require explicit reconciliation',()=>{
  const {db}=sample(),a=structuredClone(db),b=structuredClone(db);
  a.shows[0].name='Change';b.shows[0].name='Changed';
  assert.throws(()=>Team.merge(db,a,b),/Both operators/);
  b.shows=[];assert.throws(()=>Team.merge(db,a,b),/Both operators/);
  const left=structuredClone(db),right=structuredClone(db);
  left.assets[0].condition='damaged';right.assets[0].showId='other';
  assert.throws(()=>Team.merge(db,left,right),/Both operators/);
});
test('Stale concurrent write rereads latest tag and retries with both changes',async()=>{
  const {db}=sample(),mine=structuredClone(db),theirs=structuredClone(db);
  mine.shows[0].venue='B';theirs.stock[0].owned=4;
  const calls=[];
  const result=await Team.write(async(path,r)=>{
    calls.push(r.action);
    if(r.action==='load')return {tag:'v2',db:theirs};
    if(r.tag==='v1')throw Object.assign(Error('stale'),{status:409});
    assert.equal(r.tag,'v2');return {tag:'v3'};
  },'team','v1',mine,db,x=>x);
  assert.deepEqual(calls,['save','load','save']);assert.equal(result.tag,'v3');
  assert.equal(result.db.stock[0].owned,4);assert.equal(result.db.shows[0].venue,'B');
  assert.equal(db.stock[0].owned,3);
});
test('Private invitation, updated assignments and current receipt requests use separate messages',()=>{
  const ctx=sample(),s=ctx.show,m=s.roster[0],at='2027-08-29T08:30:00Z';
  assert.equal(Team.suggested(ctx,s,m),'Invitation');
  let msg=Team.compose(ctx,s,m,'Invitation');
  assert.match(msg.text,/Rigging call/);assert.match(msg.calendar,/Rigging call/);
  assert.doesNotMatch(msg.text+msg.calendar,/Private flight|SN1|b1@example|Pat/);
  Team.record(m,global.TSAVRoster.packet(ctx.db,s,m),msg,at);
  assert.equal(m.status,'invited');assert.equal(m.revision,1);
  assert.equal(Team.suggested(ctx,s,m),'Receipt');
  global.TSAVRoster.acknowledge(ctx.db,s,m);
  assert.equal(Team.suggested(ctx,s,m),'');
  s.events[0].title='Later rigging call';
  assert.equal(Team.suggested(ctx,s,m),'Schedule');
  assert.throws(()=>Team.compose(ctx,s,m,'Receipt'));
  msg=Team.compose(ctx,s,m,'Schedule');Team.record(m,global.TSAVRoster.packet(ctx.db,s,m),msg,at);
  assert.equal(m.revision,2);assert.equal(m.ackAt,'');
  m.status='declined';assert.throws(()=>Team.compose(ctx,s,m,'Invitation'));
  m.status='pending';m.contact='jay@example.invalid,lee@example.invalid';assert.throws(()=>Team.compose(ctx,s,m,'Invitation'));
});
function scan(ctx,n=0,action='checkout'){
  const unit=Ops.mobileData(ctx.db,ctx.show).units[n];
  return {id:unit.id,before:unit.before,action,code:unit.code};
}
test('Offline checkout and damaged return preserve trace, enforce limits and reject duplicate scans',()=>{
  const ctx=sample(),s=ctx.show;
  const file={format:'planner-field-1',id:s.id,initials:'JT',tasks:[],lines:[],units:[scan(ctx),scan(ctx,1)]};
  assert.throws(()=>Ops.reconcile(ctx.db,s,file),/No remaining/);
  assert.ok(ctx.db.assets.every(a=>!a.showId));
  file.units.pop();
  ctx.db.assets=Ops.reconcile(ctx.db,s,file).assets;
  assert.equal(ctx.db.assets[0].showId,'s');assert.throws(()=>Ops.reconcile(ctx.db,s,file),/changed/);
  file.units=[scan(ctx,0,'damaged')];ctx.db.assets=Ops.reconcile(ctx.db,s,file).assets;
  assert.equal(ctx.db.assets[0].condition,'damaged');
  assert.match(ctx.db.assets[0].history.at(-1).note,/JT/);
  assert.equal(Ops.mobileData(ctx.db,s).units.length,1);
});
test('The shipped offline camera decoder reads equipment QR and both printed cable ends',()=>{
  const {db,show}=sample(),guide=Ops.mobileData(db,show);
  for(const code of [guide.units[0].code,guide.cables[0].qrA,guide.cables[0].qrB]){
    const grid=global.TSAVCrewQR.matrix(code),scale=7,size=(grid.length+8)*scale;
    const pixels=new Uint8ClampedArray(size*size*4).fill(255);
    for(let y=0;y<size;y++)for(let x=0;x<size;x++){
      if(grid[Math.floor(y/scale)-4]?.[Math.floor(x/scale)-4])pixels.fill(0,4*(y*size+x),4*(y*size+x)+3);
    }
    assert.equal(decode(pixels,size,size).data,code);
  }
});
test('Automatic deliveries respect named approvals, edits, quiet time and receipt rules',()=>{
  const ctx=sample(),s=ctx.show,m=s.roster[0],t=Date.parse('2027-08-30T19:00:00Z');
  const rule=Team.policy(s),run=dt=>Team.due(ctx,s,rule,t+dt);
  assert.deepEqual(run(0),[]);assert.deepEqual(run(59000),[]);
  const [msg]=run(60000);assert.equal(msg.kind,'Invitation');
  m.contact='changed@example.invalid';assert.deepEqual(run(65000),[]);
  m.contact=msg.to;Team.record(m,global.TSAVRoster.packet(ctx.db,s,m),msg,new Date(t+60000).toISOString());
  assert.deepEqual(run(86400000),[]);assert.deepEqual(run(86460000),[]);
  assert.equal(run(86520000)[0].kind,'Receipt');
  s.outbox=[{member:m.id,kind:'Receipt',state:'sent',at:new Date(t+86520000).toISOString()}];
  assert.deepEqual(run(86590000),[]);
  s.events[0].title='New call';assert.deepEqual(run(86600000),[]);
  s.events[0].title='Final call';assert.deepEqual(run(86655000),[]);
  assert.deepEqual(run(86670000),[]);
  assert.equal(run(86715000)[0].kind,'Schedule');
  s.outbox[0].state='uncertain';assert.deepEqual(run(86800000),[]);
});
test('Two senders cannot reserve a delivery to the same member concurrently',()=>{
  const {db}=sample(),a=structuredClone(db),b=structuredClone(db);
  a.shows[0].outbox=[{id:'one',member:'Jay'}];b.shows[0].outbox=[{id:'two',member:'Jay'}];
  assert.throws(()=>Team.merge(db,a,b),/Both operators/);
});
test('Cannot release damaged equipment early or cancel a partially received PO',()=>{
  const {db,show}=sample(),A=global.TSAVAssets;
  A.scan(db,show,'b1','damaged');db.tickets=[{assetId:'tag0',status:'open'}];
  assert.throws(()=>A.scan(db,show,'b1','repair'),/ticket/);
  show.orders=[{rentalId:'r1',receipts:[{accepted:1}]}];
  assert.throws(()=>A.transition(show,{id:'r1',status:'confirmed'},'cancel','','2027-01-02T08:00'),/received equipment/);
});
