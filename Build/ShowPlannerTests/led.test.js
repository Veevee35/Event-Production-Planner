'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const LED=require('../ShowPlanner/led.js');
const Power=require('../ShowPlanner/power.js');

function fixture(){
  const d={id:'w',name:'Center',qty:5,panelGrid:[[0,0],[1,0],[2,0],[2,1],[0,1]],tilePixels:200000,panelsPerCircuit:3};
  const aux={...d,id:'aux',name:'Side'};
  const p={model:'A',ports:2,total:1000000,limit:650000,compatible:['X']};
  const ctx={scene:{devices:[d,aux,{id:'other'},{...aux,id:'part',part:true}]},
    nova:{processors:[p,{...p,model:'B',fiberOnly:true,compatible:['Y']}],extenders:[{model:'X'},{model:'Y'}]},
    state:{power:{led:[{id:'w',size:'2'}]},cable:{runs:[]}}};
  const req=LED.request(ctx,d,LED.settings(ctx,d));
  const info={...req,units:1,ports:2,capacity:650000,panels:5,tilePixels:200000,circuits:3,loads:[
    {unit:1,port:1,first:'R1 C1',last:'R1 C3',pixels:600000},
    {unit:1,port:2,first:'R2 C3',last:'R2 C1',pixels:400000}
  ]};
  const reply={runs:[{ledWall:'w',wallPlan:info}],ports:[]};
  return {ctx,d,aux,info,req,reply};
}

test('Restore each wall independently and respect current Power overrides',()=>{
  const {ctx,d,aux,info}=fixture();
  const saved={...info,model:'B',mode:'fiber',extender:'Y',limit:500000,size:5};
  ctx.state.cable.runs=[{ledWall:'w'},{ledWall:'aux',wallPlan:{...info,mode:'multi',loomSize:12}},
    {ledWall:'w',wallPlan:saved}];
  const before=JSON.stringify(ctx);
  assert.deepEqual(LED.devices(ctx),[d,aux]);
  assert.deepEqual(LED.request(ctx,d,LED.settings(ctx,d)),
    {wall:'w',model:'B',mode:'fiber',extender:'Y',size:2,limit:500000,loomSize:8});
  assert.deepEqual(LED.request(ctx,aux,LED.settings(ctx,aux)),
    {wall:'aux',model:'A',mode:'multi',extender:'',size:3,limit:0,loomSize:12});
  assert.equal(JSON.stringify(ctx),before);
});
test('Validate transport, panel size, power grouping, and operator headroom',()=>{
  const {ctx,d}=fixture();
  const req=v=>LED.request(ctx,d,{...LED.settings(ctx,d),...v});
  assert.throws(()=>req({mode:'fiber',extender:'Y'}),/compatible/);
  assert.throws(()=>req({model:'B',mode:'stage'}),/fiber/);
  for(const loomSize of [0,'',3.5,49])assert.throws(()=>req({mode:'multi',loomSize}),/data lines/);
  assert.equal(req({mode:'multi',loomSize:48}).loomSize,48);
  for(const limit of [0,-1,650001,300000.5])assert.throws(()=>req({limit}),/pixel limit/);
  assert.throws(()=>req({limit:199999}),/single panel/);
  assert.equal(req({limit:'200000'}).limit,200000);
  ctx.state.power.led[0].size='';
  assert.throws(()=>req({}),/panels per circuit/);
});
test('Check the native port map in the physical panel order, including skipped cells',()=>{
  const {ctx,d,req,reply,info}=fixture();
  assert.equal(LED.verify(ctx,d,req,reply),info);
  assert.throws(()=>LED.verify(ctx,d,req,{error:'No active wall'}),/No active wall/);
  const invalid=(change,pattern)=>{
    const copy=structuredClone(reply);
    change(copy.runs[0].wallPlan);
    assert.throws(()=>LED.verify(ctx,d,req,copy),pattern);
  };
  invalid(x=>x.loads[1].port=1,/load/);
  invalid(x=>x.loads[1].port=3,/load/);
  invalid(x=>x.capacity=400000,/load/);
  invalid(x=>x.loads[0].pixels=510000,/load/);
  invalid(x=>x.loads[1].last='R2 C2',/order/);
  invalid(x=>x.circuits=2,/Power/);
  invalid(x=>x.units=2,/cover/);
  invalid(x=>x.mode='fiber',/changed/);
  ctx.nova.processors[0].total=900000;
  assert.throws(()=>LED.verify(ctx,d,req,reply),/load/);
  ctx.state.power.led[0].size=3;
  assert.throws(()=>LED.verify(ctx,d,req,reply),/Power/);
});

function routed(){
  const {ctx,d,info}=fixture();
  ctx.scene.devices=[d];
  Object.assign(d,{key:'panel',panelWatts:96,panelPowerFactor:.8,circuitVolts:120});
  Object.assign(ctx.state.power.led[0],{limit:3,panels:[{id:'C2 R1',watts:240}]});
  ctx.baseItems=()=>[];
  const runs=ctx.state.cable.runs,ports=ctx.state.cable.ports=[];
  runs.push({id:'feed',ledWall:d.id,wallPlan:info,cables:[{profile:'soc'}]});
  let prior;
  d.panelGrid.forEach(([x,y],i)=>{
    const dest='R'+(y+1)+' C'+(x+1),chain='Circuit '+(1+Math.floor(i/2));
    const c={profile:'true1',qty:1,fromPort:i%2?prior+' Power out':chain,toPort:dest+' Power in',maxAmps:5};
    for(const end of ['from','to']){
      const id=end+i;c[end+'PortId']=id;
      ports.push({id,deviceId:d.id,name:c[end+'Port'],direction:end==='from'?'out':'in',type:'TRUE1'});
    }
    runs.push({id:'power'+i,ledWall:d.id,chain,panel:i+1,jumper:true,from:{id:d.id},to:{id:d.id},cables:[c]});
    prior=dest;
  });
  return {ctx,runs,ports};
}
test('TRUE1 cabinet feeders follow downstream panel overrides and stop independently at each circuit',()=>{
  const {ctx,runs}=routed();
  const x=Power.analysis(ctx);
  assert.deepEqual(x.chains.map(c=>c.amps),[3.5,2.5,2,1,1]);
  assert.deepEqual(x.chains.map(c=>c.known),[2,1,2,1,1]);
  assert.equal(x.chains[0].over,true);
  assert.equal(x.chains[1].reserve,true);
  assert.equal(x.chains[1].limit,3);
  assert.ok(x.chains.every(c=>!c.result.includes('Loop')));
  assert.equal(x.va,6.5*120);
  assert.deepEqual(ctx.state.power.assignments,[]);
  runs.reverse();
  assert.deepEqual(Power.analysis(ctx).chains.map(c=>c.amps),[1,1,2,2.5,3.5]);
  ctx.state.power.led[0].pf='';
  assert.ok(Power.analysis(ctx).chains.every(c=>c.amps===null&&c.unknown));
});
test('Reject stale LED power maps, changed panel order, repatched sockets, missing and duplicate links',()=>{
  for(const edit of [
    ({ctx})=>ctx.state.power.led[0].size=3,
    ({ctx})=>ctx.scene.devices[0].panelGrid.reverse(),
    ({ports})=>ports[3].name='Moved',
    ({runs})=>runs[3].cables[0].fromPortId='from0',
    ({runs})=>runs[3].cables[0].qty=2,
    ({runs})=>runs[3].cables[0].profile='nova',
    ({runs})=>runs[2].to.id='other',
    ({runs})=>runs.pop(),
    ({runs})=>runs.splice(1),
    ({runs})=>runs.push(structuredClone(runs[3]))
  ]){
    const scene=routed();edit(scene);
    const x=Power.analysis(scene.ctx);
    assert.ok(x.errors.some(e=>e.includes('LED power mapping changed')));
    assert.ok(x.chains.every(c=>c.amps===null&&c.level==='error'));
  }
});
