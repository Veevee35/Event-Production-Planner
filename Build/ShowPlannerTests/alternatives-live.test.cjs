// Use only a fresh Development -TSAVPlannerQA -TSAVPlannerBridge test folder.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const dir=process.argv[2],url=new URL(fs.readFileSync(dir+'/PlannerLocal.txt','utf8').trim());
assert.equal(url.hostname,'127.0.0.1');
const headers={'X-TSAV':url.hash.slice(1),'Content-Type':'application/json'};
async function call(route,body){
  const r=await fetch(url.origin+'/api/'+route,{method:body?'POST':'GET',headers,body:body&&JSON.stringify(body)});
  assert.equal(r.status,200,route);
  return r.json();
}
(async()=>{
  const load=await call('load');
  assert.equal(load.scene.name,'Production check');assert.equal(load.revision,0);
  assert(load.scene.devices.some(d=>d.rightEdge&&d.upEdge&&d.key.startsWith('screen:')));
  const {session,revision}=load;
  const saved=await call('variant',{session,revision,op:'capture'});
  assert.equal(saved.ok,true,saved.error);assert.equal(saved.project,load.scene.id);
  assert(saved.objects.length>2);
  assert(saved.items.some(d=>d.key.startsWith('panel:')));
  const desk=load.scene.devices.find(d=>d.category==='FOH');
  assert(desk&&!saved.objects.some(d=>d.id===desk.id));
  const design={...saved,id:'A',name:'Original',extra:0};
  const plan={state:{engineering:{designs:[design]}},paths:[]};
  const commit=await call('save',{session,revision,plan,cableEdited:false});
  const request={session,revision:commit.revision,op:'apply',id:'A',basis:saved.basis};
  const stale=await call('variant',{...request,revision});
  assert(!stale.ok);
  const result=await call('variant',request);
  assert.equal(result.ok,true,result.error);
  const again=await call('load');
  assert.equal(again.plan.state.engineering.designs[0].name,'Original');
  assert.deepEqual(again.scene.room,load.scene.room);
  assert.deepEqual(again.scene.devices.map(d=>d.id).sort(),load.scene.devices.map(d=>d.id).sort());
  console.log('Alternative recalled through JSON, venue shared, stale revision refused.',saved.objects.length,'objects.');
})().catch(e=>{console.error(e.message);process.exitCode=1}).finally(()=>fs.writeFileSync(dir+'/StopPlanner.txt','stop'));
