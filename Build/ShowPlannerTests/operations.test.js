'use strict';
const test=require('node:test');
const assert=require('node:assert/strict');
global.TSAVBooking=require('../ShowPlanner/booking.js');
for(const moduleName of ['crew','calendar','assets','roster','thermal','fleet'])require('../ShowPlanner/'+moduleName+'.js');
const Ops=require('../ShowPlanner/operations.js');

function fixture(){
  const p=Ops.localProduction();
  p.tasks=['Patch','Test','Strike'].map((name,i,names)=>({
    id:name,name,who:'Alex',department:'Video',due:'Prep',requires:i?[names[i-1]]:[],done:false
  }));
  p.cables=['1','2'].map(n=>({id:'VID-00'+n,from:'Camera '+n,to:'Mixer',toPort:n,fingerprint:'leg-'+n,signal:'SDI'}));
  p.checks={patch:[],media:[],verify:[]};
  const show={id:'studio',name:'Studio',venue:'Stage',project:'room',stamp:'v1',events:[],items:[],
    start:'2027-01-05T12:00',end:'2027-01-06T15:00',production:Ops.mergeSnapshot(null,p)};
  const db={shows:[show],stock:[],warehouseZone:'America/Chicago'};
  return {show,db,p:show.production};
}

const labor={name:'Technicians',category:'Labor',qty:2,rate:20,hours:8,ot:2,factor:1.5};
test('Budget applies OT to each technician and validates money and hour inputs',()=>{
  assert.equal(Ops.cost(labor),440);
  assert.equal(Ops.cost({...labor,hours:0,factor:2}),160);
  assert.equal(Ops.cost({...labor,category:'Hotel',qty:3,rate:100.01}),300.03);
  for(const bad of [{rate:-1},{rate:NaN},{qty:0},{hours:0,ot:0},{ot:-1},{factor:0.9},{category:'Unknown'}])
    assert.throws(()=>Ops.cost({...labor,...bad}));
});
test('Totals include committed vendor costs once, fixed fees, expenses, loss and zero-revenue margin',()=>{
  const {show,db}=fixture();
  const rental={key:'camera',qty:2,quoteId:'q',quotes:[{id:'q',vendor:'Shop',unit:20,fees:10}]};
  show.rentals=['requested','confirmed'].map(status=>({...rental,status}));
  show.budget={revenue:1000,lines:[{...labor,id:'labor'},...['Equipment','Transportation','Hotel','Per diem','Other','Other']
    .map((category,i)=>({id:String(i),name:category,category,qty:1,rate:10}))]};
  Ops.validate(db);
  const sum=Ops.summary(db,show);
  assert.equal(sum.totals.get('Other'),20);
  assert.equal(sum.totals.get('Cross-rental'),50);
  assert.equal(sum.cost,550);
  assert.equal(sum.profit,450);
  assert.equal(sum.margin,45);
  show.budget.revenue=0;
  assert.equal(Ops.summary(db,show).margin,null);
  assert.equal(Ops.summary(db,show).profit,-550);
  show.budget.lines[1].id='labor';
  assert.throws(()=>Ops.validate(db));
});

test('Prerequisites gate completion and reopening cascades through dependent tasks',()=>{
  const {show,p}=fixture();
  assert.throws(()=>Ops.setDone(show,'Test',true),/prerequisites/);
  assert.throws(()=>Ops.setDone(show,'missing',true),/no longer exists/);
  for(const t of p.tasks)Ops.setDone(show,t.id,true);
  assert.ok(p.tasks.every(t=>t.done&&t.localDone));
  Ops.setDone(show,'Patch',false);
  assert.ok(p.tasks.every(t=>!t.done&&!t.localDone));
});
test('Refresh preserves local work until a source assignment, dependency or completion changes',()=>{
  const {show,p}=fixture();
  const fresh=fixture().p;
  for(const t of p.tasks)Ops.setDone(show,t.id,true);
  p.tasks.push({id:'local',name:'Shop cleanup',local:true,done:true,requires:[]});
  const merged=Ops.mergeSnapshot(p,fresh);
  assert.deepEqual(merged.tasks.map(t=>t.done),[true,true,true,true]);
  for(const changed of [{who:'Beth'},{requires:[]},{due:'Return'}]){
    const incoming=fixture().p;
    Object.assign(incoming.tasks[1],changed);
    assert.deepEqual(Ops.mergeSnapshot(merged,incoming).tasks.map(t=>t.done),[true,false,false,true]);
  }
  fresh.tasks[0].done=true;
  const revised=Ops.mergeSnapshot(merged,fresh);
  assert.equal(revised.tasks[0].sourceDone,true);
  assert.equal(revised.tasks[0].localDone,undefined);
  assert.deepEqual(Ops.mergeSnapshot(revised,fixture().p).tasks.map(t=>t.done),[false,false,false,true]);
});
test('Readiness distinguishes pending design checks, stale designs, gear, patch, media and unresolved tasks',()=>{
  const {db,show,p}=fixture();
  const groups=(stamp,checks)=>Object.fromEntries(Ops.readiness(db,show,[{name:'room',stamp}],checks).map(g=>[g.title,g.items]));
  const stale=groups('v0');
  assert.match(stale.Design.join(),/changed/);
  assert.match(stale['Media & inputs'].join(),/pending/);
  p.routes=['Missing data'];p.power=['Overloaded'];
  p.cables[0].flag='No port';
  const current=groups('v1',{patch:['Duplicate address'],media:['Missing clip'],verify:['Input offline']});
  assert.deepEqual(current.Design,[]);
  assert.match(current.Equipment.join(),/No gear/);
  assert.match(current.Schedule.join(),/No schedule/);
  assert.deepEqual(current['Media & inputs'],['Missing clip','Input offline']);
  for(const issue of ['Duplicate address','Missing data','Overloaded','No port'])
    assert.ok(current['Patch & power'].some(item=>item.includes(issue)));
  assert.equal(current['Outstanding work'].length,3);
  Ops.setDone(show,'Patch',true);
  assert.equal(groups('v1')['Outstanding work'].length,2);
});
test('Readiness includes other bookings in gear and vehicle conflicts and clears both after a reschedule',()=>{
  const {db,show}=fixture();
  db.stock.push({key:'cam',name:'Camera',owned:1});
  show.items.push({key:'cam',qty:1,ordered:0});
  show.events.push({id:'e1',title:'Delivery',type:'truck',vehicle:'Van 2',start:show.start,end:show.end});
  const other={...show,id:'second',name:'Second'};
  db.shows.push(other);
  const issues=()=>Object.fromEntries(Ops.readiness(db,show,[]).map(g=>[g.title,g.items.join()]));
  assert.match(issues().Equipment,/Camera.*short 1/);
  assert.match(issues().Schedule,/Van 2.*overlaps/i);
  other.start=show.end;
  other.end='2027-01-07T15:00';
  other.events=[{...show.events[0],start:other.start,end:other.end}];
  assert.equal(issues().Equipment,'');
  assert.equal(issues().Schedule,'');
});
test('Revision history keys objects by ID, skips unchanged objects, detects edits and section changes',()=>{
  const item={id:1,kind:'camera',name:'Cam',move:'A',settings:'Wide'};
  const before={title:'Before',objects:[item,{...item,id:2},{...item,id:3}],sections:{timeline:'rev1',rig:'r'},cues:1};
  const after={title:'After',objects:[before.objects[2],{...item,move:'B',settings:'Tight'},{...item,id:4}],
    sections:{timeline:'rev2',rig:'r'},cues:4};
  assert.deepEqual(Ops.differences(before,before),[]);
  const rows=Ops.differences(before,after);
  assert.deepEqual(rows.map(r=>r[0]),['Moved or resized + Properties','Added','Removed','Renamed','Section changed']);
  assert.match(rows.at(-1)[2],/1.*4 cues/);
});

function progressFile({db,show}){
  const guide=Ops.mobileData(db,show,'2027-01-04T08:00:00Z');
  return {format:'planner-field-1',id:guide.id,initials:'TP',tasks:guide.tasks.map(({id,key})=>({id,key})).reverse(),
    lines:guide.cables.map((c,i)=>({before:c.at,code:c.code,end:i?c.qrA:c.qrB,status:i?'Fault':'Pass',notes:i?'Bad':'Good'}))};
}
test('Field guide round trip accepts reversed prerequisites, signs both cable ends and preserves source',()=>{
  const ctx=fixture(),{db,show}=ctx;
  show.production.tasks.reverse();
  show.budget={revenue:800,lines:[]};
  const file=progressFile(ctx);
  file.tasks.reverse();
  const updated=Ops.progress(show,file);
  assert.ok(show.production.tasks.every(t=>!t.done));
  assert.equal(show.fleet,undefined);
  assert.ok(updated.production.tasks.every(t=>t.done&&t.localDone));
  const next=Ops.mobileData(db,updated);
  assert.equal(next.warehouse,db.warehouseZone);
  assert.equal(next.budget,undefined);
  assert.deepEqual(next.cables.map(c=>[c.end,c.status,c.initials,c.notes]),[['B','Pass','TP','Good'],['A','Fault','TP','Bad']]);
  assert.throws(()=>Ops.progress(updated,file),/already completed/);
});
test('Reject stale task or cable revisions, prior checks and malformed field updates atomically',()=>{
  for(const change of [
    (s,f)=>{f.id='wrong'},(s,f)=>{f.format='unknown'},(s,f)=>{f.initials=' '},
    (s,f)=>{f.tasks.push(f.tasks[0])},(s,f)=>{f.lines.push(f.lines[0])},
    (s,f)=>{f.lines[1].end=f.lines[0].end},
    (s,f)=>{f.tasks.pop()},(s,f)=>{f.lines[1].status='unknown'},(s,f)=>{f.lines[1].notes='x'.repeat(401)},
    s=>{s.production.tasks[1].who='Someone else'},s=>{s.production.cables[1].toPort='4'},
    s=>{global.TSAVFleet.recordTest(s,'VID-002','Pass','MJ','Retested')}
  ]){
    const ctx=fixture(),file=progressFile(ctx);
    change(ctx.show,file);
    const before=JSON.stringify(ctx.show);
    assert.throws(()=>Ops.progress(ctx.show,file),String(change));
    assert.equal(JSON.stringify(ctx.show),before);
  }
});
