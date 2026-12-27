'use strict';
const test=require('node:test'),assert=require('node:assert/strict');
const Cable=require('../ShowPlanner/cable.js'),Truck=require('../ShowPlanner/truck.js');
const Crew=require('../ShowPlanner/crew.js'),QR=require('../ShowPlanner/crew-qr.js');
function show(){
  const route=(id,n,port,count=1)=>({id,name:'Route '+id,direct:true,via:[],slack:0,loop:0,
    from:{x:0,y:0,z:0,name:'CAM '+n},to:{x:2,y:0,z:0,name:'PATCH B'},
    cables:[{profile:'sdi3',fromPort:'SDI OUT',toPort:'IN '+port,qty:count}]});
  const ctx={uid:()=> 'c8437bc1-5ef1-43f1-a4d9-541bbd029ba3',save(){this.saved=true},
    scene:{devices:[],name:'Room 1',imperial:true},state:{cable:{runs:[route('a',8,10),route('b',2,2,2)],stock:[3.048]}}};
  ctx.items=()=>[...Cable.requirements(ctx),{key:'speaker',name:'Top',category:'Audio',qty:1,massKg:5}];
  const carton=(tag,qty,wave)=>({...Truck.newCase(),tag,id:'case'+tag,tare:2,name:'Video trunk '+tag,
    group:'Video',length:50,width:50,height:40,department:'Video',destination:'Stage',wave,contents:[{id:ctx.items()[0].key,qty}]});
  ctx.state.truck={custom:true,vehicle:{name:'Van',length:100,width:50,height:50,payload:500},
    cases:[carton(3,1,1),carton(9,2,2)]};
  return ctx;
}
const issue=(ctx,note='First issue')=>{
  const model=Crew.draft(ctx);
  const version=Crew.freeze(model,note,'2026-01-01T12:00:00.000Z');
  Crew.commit(ctx,model);
  return version;
};
const pairs=(doc)=>(doc.match(/class="label"/g)||[]).length;
test('empty and legacy shows render a preview without mutating the plan',()=>{
  const ctx=show();ctx.state={};
  const d=Crew.draft(ctx);assert.deepEqual(d.sheet.runs,[]);assert.deepEqual(ctx.state,{});
  assert.match(Crew.paperwork(d.sheet),/No entries/);
  const active=show(),before=JSON.stringify(active.state);
  Crew.draft(active);assert.equal(JSON.stringify(active.state),before);
});
test('one revision provides real case tags and physical labels on all packet sheets',()=>{
  const ctx=show();
  ctx.state.crew={leads:{Video:{lead:'Pat',call:'08:00',contact:'Channel 8'},Audio:{lead:'Sam'}},
    tasks:[{id:'m',name:'Network check',department:'Video',requires:[]}]};
  const v=issue(ctx),original=Crew.paperwork(v,'Video');
  assert.equal(v.number,1);assert.equal(v.runs.length,3);
  assert.deepEqual(v.runs.map(r=>r.id),['VID-001','VID-002','VID-003']);
  assert.deepEqual(v.runs.map(r=>r.parent),['','BND-001','BND-001']);
  const [header,first,second]=Cable.csvRows(ctx);
  assert.equal(first[header.indexOf('Cable IDs')],'VID-001');
  assert.equal(second[header.indexOf('Cable IDs')],'VID-002, VID-003');
  assert.equal(second[header.indexOf('Bundle ID')],'BND-001');
  assert.deepEqual(v.runs.map(r=>r.caseId).sort(),['C-03','C-09','C-09']);
  assert.match(original,/R01/);assert.match(original,/10 ft/);assert.match(original,/C-09/);
  assert.match(original,/CAM 8 · SDI OUT/);assert.match(original,/PATCH B · IN 10/);
  assert.match(original,/Network check/);assert.match(original,/Pat/);assert.match(original,/Channel 8/);
  assert.doesNotMatch(original,/Sam/);assert.equal(pairs(original),6);
  assert.match(original,/<svg/);assert.ok(ctx.saved);
  assert.equal(pairs(Crew.paperwork(v,'Audio','labels')),0);
  assert.equal(pairs(Crew.paperwork(v,'Truck','labels')),6);
  const packet=Crew.paperwork(v,'Video','labels',null,'VID-001');
  assert.match(packet,/<b>CAM 8 · SDI OUT<\/b>/);assert.match(packet,/<b>PATCH B · IN 10<\/b>/);
  assert.match(packet,/C-0[39]/);assert.equal(pairs(packet),2);
  ctx.scene.name='Room 2';ctx.state.crew.leads.Video.lead='Alex';ctx.state.cable.runs[0].cables[0].toPort='IN 12';
  const next=issue(ctx,'Repatch');
  assert.equal(next.number,2);assert.equal(Crew.paperwork(v,'Video'),original);
  assert.match(Crew.paperwork(next,'Video','manifest'),/PATCH B · IN 12/);
  const changed=Crew.paperwork(next,'Video','changes',v);
  assert.equal(pairs(changed),2);assert.match(changed,/Collect old pair/);
  assert.match(changed,/IN 10/);assert.match(changed,/IN 12/);
  assert.doesNotMatch(changed,/VID-002/);
});
test('IDs follow the leg through changed names, port swaps, edits to quantities and deletion',()=>{
  const ctx=show();
  ctx.state.cable.runs[1].cables.push({profile:'dmx',qty:1,fromPort:'OUT'});
  const first=issue(ctx);
  const initial=first.runs.at(-1).id;
  ctx.state=JSON.parse(JSON.stringify(ctx.state));
  ctx.state.cable.runs.reverse();ctx.state.cable.runs[0].cables.shift();
  ctx.state.cable.runs[1].name='Rerouted';ctx.state.cable.runs[1].cables[0].qty++;
  const next=issue(ctx);
  assert.equal(next.runs[0].id,initial);
  assert.equal(next.runs[1].id,'VID-001');assert.equal(next.runs[2].id,'VID-004');
  const delta=Crew.changes(first,next).filter(r=>r.type==='runs');
  assert.deepEqual(delta.filter(r=>r.status==='Removed').map(r=>r.id),['VID-002','VID-003']);
  assert.deepEqual(delta.filter(r=>r.status==='Added').map(r=>r.id),['VID-004']);
  assert.equal(Crew.changes(next,Crew.draft(ctx).sheet).length,0);
  ctx.state.crew.marks[next.runs[0].id]={drop:1};
  const orderOnly=Crew.draft(ctx).sheet;
  assert(Crew.changes(next,orderOnly).some(delta=>delta.fields.includes('drop')));
  assert.equal(pairs(Crew.paperwork(orderOnly,'','changes',next)),0);
});
test('change sheet includes newly pulled and removed gear and cases, with no orphan labels',()=>{
  const ctx=show(),v=issue(ctx);
  ctx.state.truck.cases.pop();
  ctx.items=()=>[...Cable.requirements(ctx),{category:'Rigging',key:'shackle',name:'Shackle',qty:1}];
  ctx.state.cable.runs[0].from.id='removed';
  const next=issue(ctx),rows=Crew.changes(v,next);
  assert(rows.some(x=>x.type==='cases'&&x.status==='Removed'));
  assert(rows.some(x=>x.type==='gear'&&x.status==='Added'&&x.id==='shackle'));
  assert(rows.some(x=>x.type==='gear'&&x.status==='Removed'&&x.id==='speaker'));
  const delta=Crew.paperwork(next,'','changes',v);
  assert.match(delta,/VID-001 held/);assert.match(delta,/Shackle/);assert.match(delta,/Top/);
  assert.equal(next.runs.filter(r=>r.caseId).length,1);
});
test('a single fixed case assignment preempts automatic reservation without exceeding stock',()=>{
  const ctx=show(),v=issue(ctx);
  const moved=v.runs.find(r=>r.caseId==='C-09');
  ctx.state.crew.marks[moved.id]={caseId:'C-03'};
  const next=issue(ctx);
  assert.deepEqual(next.runs.filter(r=>r.caseId==='C-03').map(r=>r.id),[moved.id]);
  assert.equal(next.runs.filter(r=>r.caseId==='C-09').length,2);
  ctx.state.truck.cases.shift();
  assert.match(Crew.draft(ctx).sheet.runs.find(r=>r.id===moved.id).flag,/Check assignment/);
});
test('rack order sorts numeric port numbers, stage order respects entered drop priorities',()=>{
  const ctx=show(),v=issue(ctx);
  v.runs[0].drop=1;v.runs[1].drop=2;
  const rack=Crew.paperwork(v,'','patch'),stage=Crew.paperwork(v,'','stage');
  assert(rack.indexOf('IN 2')<rack.indexOf('IN 10'));
  assert(stage.indexOf('IN 2')>stage.indexOf('IN 10'));
  assert.match(stage,/Initials/);assert.match(rack,/Fault/);
});
test('wave 1 gets the rear door when feasible, lid and straight-pull conflicts are reported',()=>{
  const ctx=show(),a=Truck.analyze(ctx);
  assert.equal(a.plan.blocks.length,0);assert.equal(a.plan.placed[0].wave,2);
  assert.equal(a.plan.placed[1].wave,1);
  const b=[{x:0,y:0,z:0,length:50,width:50,height:50,no:1,wave:1},
           {x:50,y:0,z:0,length:50,width:50,height:50,no:2,wave:2},
           {x:0,y:0,z:50,length:50,width:50,height:50,no:3,wave:3},
           {x:50,y:50,z:0,length:50,width:50,height:50,no:4,wave:3}];
  assert.deepEqual(Truck.obstructions(b),[{caseNo:1,blocker:2,above:false},{caseNo:1,blocker:3,above:true}]);
  const csv=Truck.manifest(a);
  assert.equal(csv[1][csv[0].indexOf('Unload wave')],2);
  assert.equal(csv[2][csv[0].indexOf('Destination')],'Stage');
  assert(csv.every(r=>r.length===csv[0].length));
  const [base,top]=ctx.state.truck.cases;
  Object.assign(base,{floor:true,top:100,accepts:'any',gross:9});
  top.gross=9;Object.assign(ctx.state.truck.vehicle,{length:50,height:80});
  const result=Truck.analyze(ctx);
  assert.equal(result.plan.rejected.length,0);assert.equal(result.plan.blocks.length,1);
  assert.match(result.warnings[0].message,/needs #09 moved first/);
  assert.match(Crew.paperwork(issue(ctx),'','cards'),/Move C-09 first/);
});
test('case scans are show scoped, checkpoint specific and replay safe across issues',()=>{
  const ctx=show(),v=issue(ctx),d=ctx.state.crew,box=v.cases[0],code=Crew.scanCode(v,box);
  assert.equal(Crew.scan(d,v,code,'Prep','Video').key,box.key);
  assert.throws(()=>Crew.scan(d,v,box.id,'Prep','Video'),/already/);
  assert.throws(()=>Crew.scan(d,v,'11223344-09','Prep','Audio'),/Unknown/);
  assert.throws(()=>Crew.scan(d,v,code,'Load','Truck'),/checkpoint/);
  const v2=issue(ctx);
  for(const phase of ['Truck load','Venue arrival','Return'])Crew.scan(ctx.state.crew,v2,code,phase,'Audio');
  assert.equal(ctx.state.crew.scans.length,4);assert.equal(ctx.state.crew.scans.at(-1).department,'Audio');
  assert.equal(ctx.state.crew.scans.at(-1).revision,2);
  assert.equal(v.scans,undefined);
  const reopened=JSON.parse(JSON.stringify(ctx.state.crew));
  assert.throws(()=>Crew.scan(reopened,reopened.versions[0],code,'Prep','Video'),/already/);
  assert.equal(Crew.scanCode(reopened.versions[1],box),code);
});
test('QR matrix has all 21 rows, dark module, separators and no embedded user markup',()=>{
  const id='A28BC437-0012',q=QR.matrix(id);
  assert(q.every(row=>row.length===21&&row.every(n=>n===0||n===1)));
  assert.equal(q[13][8],1);assert.deepEqual(q[0].slice(0,8),[1,1,1,1,1,1,1,0]);
  assert.throws(()=>QR.svg('"><script>'),/Invalid QR/);
  assert.throws(()=>QR.matrix('A'.repeat(18)),/Invalid QR/);
});
test('department prerequisites are transitive and cycles cannot be approved',()=>{
  const tasks=[{id:'a',name:'Power',requires:[],done:false},{id:'b',name:'Network',requires:['a'],done:true},
               {id:'c',name:'Route',requires:['b'],done:true}];
  const p=Crew.taskPlan(tasks);assert.equal(p.get('c').complete,false);assert.deepEqual(p.get('c').blocked,['Network']);
  tasks[0].done=true;assert.equal(Crew.taskPlan(tasks).get('c').complete,true);
  tasks[0].requires=['c'];assert.throws(()=>Crew.taskPlan(tasks),/loop/);
});
test('exported sheets escape user text and oversized commits leave the plan untouched',()=>{
  const ctx=show();ctx.state.cable.runs[0].name='<script>alert(1)</script>';ctx.scene.name='<img src=x>';
  const m=Crew.draft(ctx),v=Crew.freeze(m,'<button>');
  const html=Crew.paperwork(v);assert.doesNotMatch(html,/<script|<img|<button/);
  assert.match(html,/&lt;img/);assert.match(html,/&lt;script/);
  const expanded=show(),payload=Crew.draft(expanded);
  payload.data.notes='X'.repeat(8100000);
  Crew.commit(expanded,payload);
  assert.equal(JSON.parse(JSON.stringify(expanded.state)).crew.notes.length,8100000);
  m.data.notes='X'.repeat(39000000);
  const before=JSON.stringify(ctx.state);
  assert.throws(()=>Crew.commit(ctx,m),/40 MB/);assert.equal(JSON.stringify(ctx.state),before);
});
