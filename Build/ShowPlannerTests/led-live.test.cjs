// Run against an isolated Development window started with -TSAVPlannerQA -TSAVPlannerBridge.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const C=global.TSAVCable=require('../ShowPlanner/cable.js');
const LED=require('../ShowPlanner/led.js');
const base=new URL(fs.readFileSync(process.argv[2]+'/PlannerLocal.txt','utf8').trim());
assert.equal(base.hostname,'127.0.0.1');
const headers={'X-TSAV':base.hash.slice(1),'Content-Type':'application/json'};
async function call(path,body){
  const res=await fetch(base.origin+'/api/'+path,{method:body?'POST':'GET',headers,body:JSON.stringify(body)});
  assert.equal(res.status,200);return res.json();
}
(async()=>{
  const {session,scene,nova,revision}=await call('load');
  const ctx={scene,nova,state:{cable:{runs:[],ports:[]}}};
  const wall=LED.devices(ctx)[0];
  assert(wall&&nova.processors.length>=80&&nova.extenders.length>=12);
  const config={wall:wall.id,mode:'stage',model:'VX1000 Pro',size:6,limit:wall.tilePixels*2,loomSize:8,extender:''};
  ctx.state.power={led:[{id:wall.id,size:6}]};
  const bad=await call('wall',{session,...config,limit:wall.tilePixels-1});
  assert(bad.error&&!bad.runs);
  const plans=[config,{...config,mode:'multi',loomSize:4},{...config,mode:'fiber',extender:'CVT10-S'}];
  for(const p of nova.processors){
    plans.push({...config,model:p.model,limit:0,mode:p.fiberOnly?'fiber':'stage',extender:p.fiberOnly?p.compatible[0]:''});
  }
  for(const e of nova.extenders){
    const p=nova.processors.find(a=>a.compatible.includes(e.model));
    assert(p,e.model);
    plans.push({...config,model:p.model,mode:'fiber',extender:e.model});
  }
  for(const req of plans){
    const reply=await call('wall',{session,...req});
    const plan=LED.verify(ctx,wall,req,reply);
    const rows=reply.runs.filter(r=>r.jumper);
    assert.equal(rows.length,wall.qty*2);
    for(const type of ['Power','Data']){
      const ports=reply.ports.filter(p=>p.name.endsWith(type+' in')||p.name.endsWith(type+' out'));
      assert.equal(ports.length,wall.qty*2);
      assert.equal(ports.filter(p=>p.spare).length,type==='Power'?plan.circuits:plan.ports);
    }
    const trunks=reply.runs.filter(r=>['opt','loom'].includes(r.cables[0].profile));
    assert.equal(trunks.length,plan.bundles);
    if(req===plans[0]||req===plans[1]||req===plans[2]){
      assert.equal(plan.units,2);assert.equal(plan.ports,20);
      assert.equal(plan.bundles,req.mode==='fiber'?2:req.mode==='multi'?6:0);
    }
    C.replaceWall(ctx.state.cable,wall.id,reply);
    const errors=C.issues(ctx).filter(x=>x.level==='error');
    assert.deepEqual(errors.slice(0,2),[],req.model+' '+req.extender+' '+JSON.stringify(errors.slice(0,2)));
    assert.equal(C.paths(ctx).length,reply.runs.length);
  }
  const saved={state:ctx.state,paths:C.paths(ctx)};
  await call('save',{session,revision,plan:saved});
  assert.deepEqual((await call('load')).plan,saved);
  console.log('LED_LIVE_PASS',plans.length,'configurations,',wall.qty,'panels,',nova.processors.length,'controllers,',nova.extenders.length,'converters');
})().catch(err=>{console.error(err.message.slice(0,600),err.stack.split('\n').slice(-3));process.exitCode=1});
