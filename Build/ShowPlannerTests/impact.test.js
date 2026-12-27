'use strict';
const {test}=require('node:test'),assert=require('node:assert/strict');
const dir='../ShowPlanner/';
for(const name of ['units','inventory','pa','coverage','power','cable','truck','rigging','crew','booking','calendar','assets','roster','thermal','fleet','operations','warehouse','changesheets','seals','network','trace','logistics','fieldtools','analysis','engineering','floor']){
  const mod=require(dir+name+'.js');
  global['TSAV'+(name==='pa'?'PA':name[0].toUpperCase()+name.slice(1))]=mod;
}
const Model=require(dir+'impact.js'),Ops=global.TSAVOperations;
function setup(){
  const s={id:'1',name:'Demo',project:'A',stamp:'v1',items:[{key:'case',qty:1,ordered:0}],events:[],production:Ops.localProduction(),start:'2030-02-01T10:00',end:'2030-02-01T18:00'};
  const db={shows:[s],stock:[{key:'case',name:'Kit',owned:1}],warehouseZone:'America/Chicago'};
  return {s,db};
}
test('adding a wall traces the full downstream path and does not issue an approval or invoice',()=>{
  const {s,db}=setup();
  const ctx={scene:{devices:[]},state:{}};
  s.production.model=Model.room(ctx);
  Model.prime(db);
  ctx.scene.devices.push({category:'Video',key:'panel:500',qty:48,id:'wall'});
  s.production.model=Model.room(ctx);
  Model.track(db);
  const before=JSON.stringify(db),r=Model.review(db,s);
  assert.deepEqual(r.roots.map(x=>x.key),['video']);
  for(const key of ['rig','power','cable','network','labels','timeline','pull','rentals','budget','packing','trucks','sheets','proposal','invoice','actuals','dispatch'])assert.ok(r.affected.has(key),key);
  assert.equal(before,JSON.stringify(db));
  assert.throws(()=>Model.approve(db,s,r.now,'','done'),/reviewer/);
  s.venue='New room';
  assert.throws(()=>Model.approve(db,s,r.now,'Lead','Reviewed'),/changed/);
  Model.approve(db,s,Model.review(db,s).now,'Lead','Reissue');
  const restored=JSON.parse(JSON.stringify(db));Model.validate(restored);
  assert.equal(Model.review(restored,restored.shows[0]).roots.length,0);
  assert.equal(restored.shows[0].impact.history[0].note,'Reissue');
  assert.ok(!s.invoices&&!s.proposal);
});
test('competing bookings and warehouse changes invalidate affected reviews across bookings',()=>{
  const {s,db}=setup();
  Model.prime(db);
  db.shows.push({...s,id:'2',name:'Other'});
  Model.track(db);
  assert.ok(Model.review(db,s).affected.has('rentals'));
  Model.approve(db,s,Model.review(db,s).now,'Ben','Order another kit');
  db.stock[0].owned++;
  assert.ok(Model.review(db,s).affected.has('packing'));
});
test('budget preview updates linked quantities only, keeping manual costs and rates',()=>{
  const {s,db}=setup();
  s.items[0].qty=3;
  const model={name:'Kit',category:'Equipment',qty:1,rate:50};
  s.budget={revenue:200,lines:[{...model,id:'kit',ref:'case',origin:'gear'},{...model,name:'Manual',id:'m',rate:10}]};
  const next=Model.costs(db,s,()=>{throw Error('Unexpected new line')});
  assert.equal(next.old,60);assert.equal(next.estimate,160);
  assert.equal(s.budget.lines[0].qty,1);assert.equal(next.budget.lines.find(l=>l.id==='m').rate,10);
});
test('actual rig overload reaches the linked design and survives saving a review',()=>{
  const {s,db}=setup();
  const truss={id:'run1',name:'Main',key:'main',qty:0,category:'Truss',x:0,y:0,z:5,rig:{
    parts:[{sku:'SQ',massKg:10,qty:3}],length:10,arcDeg:0,bodyKg:20,chainKg:8,extraKg:10,motor:'D8+',motorWLL:250,
    knownKg:96,picks:[{station:1},{station:9}],start:{x:0,y:-5,z:5},end:{x:0,y:5,z:5}}};
  let n=0;
  const ctx={scene:{planningVersion:2,devices:[truss]},state:{rigging:{links:[],points:[{rigId:'run1',index:0,limit:10},{rigId:'run1',index:1,limit:100}]}},uid:()=>'id'+(++n)};
  ctx.baseItems=()=>TSAVInventory.collect(ctx,false);ctx.items=()=>TSAVInventory.collect(ctx,true);
  s.production=Ops.snapshot(ctx,{scene:ctx.scene,checks:{patch:[],media:[],verify:[]}});
  Model.approve(db,s,Model.review(db,s).now,'Reviewer','Request different points.');
  const api=Ops.readiness(db,s,[{name:'A',stamp:'v1'}]);
  assert.match(api.find(a=>a.title==='Design').items.join(),/Main .*P1 exceeds its venue point limit/);
  assert.ok(!api.some(a=>a.items.some(t=>t.includes('Could not verify'))));
});
test('phone retries isolate stale rows, independent work survives, dependencies still apply',()=>{
  const {s,db}=setup();
  s.production.tasks=['Load','Walk','Run','Close'].map((name,i)=>({id:String(i),name,who:'Lead',department:'Video',due:'Prep',requires:i===3?['2']:[],done:false}));
  const file={format:'planner-field-1',id:s.id,initials:'TP',tasks:Ops.mobileData(db,s).tasks.map(({id,key})=>({id,key})),lines:[],units:[]};
  Ops.setDone(s,'0',true);s.production.tasks[2].who='Other';
  const batch=Ops.reviewField(db,s,file);
  assert.deepEqual(batch.changes.map(r=>r.status),['Duplicate','Ready','Conflict','Conflict']);
  assert.equal(batch.ok.tasks[0].id,'1');
  const {next}=Ops.reconcile(db,s,batch.ok);
  assert.deepEqual(next.production.tasks.map(t=>t.done),[true,true,false,false]);
  assert.equal(Ops.reviewField(db,next,file).ok.tasks.length,0);
  assert.throws(()=>Ops.reviewField(db,s,{...file,id:'2'}),/booking/);
});
test('invalid cable reading and duplicate changes cannot block unrelated task import',()=>{
  const {s,db}=setup();
  s.production.tasks=[{id:'task',name:'Walk',who:'Lead',requires:[],done:false}];
  const t=Ops.mobileData(db,s).tasks[0];
  const valid={format:'planner-field-1',id:s.id,initials:'A',tasks:[t,t],lines:[{code:'GONE',status:'Pass',notes:''}]};
  const batch=Ops.reviewField(db,s,valid);
  assert.equal(batch.ok.tasks.length,1);
  assert.equal(batch.ok.lines.length,0);
  assert.equal(batch.changes[1].status,'Conflict');
});
