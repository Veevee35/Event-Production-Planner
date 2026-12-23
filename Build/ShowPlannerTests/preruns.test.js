'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const cable=require('../ShowPlanner/cable.js');
const guide=process.env.TSAV_GENERATED_GUIDE||path.resolve(__dirname,'../../Docs/Guide');

// Reconstruct the static planner device origins for the two bundled shows.
// Motor center locations are validated against the live scene by -TSAVCableQA.
function example(name){
  const file=JSON.parse(fs.readFileSync(path.join(guide,name+'.tsav'),'utf8').replace(/^\uFEFF/,''));
  const {state}=JSON.parse(file.showPlan);
  const scene={devices:[],imperial:true};
  const ids=new Set();
  for(const obj of file.objects){
    const {location:p,rotation}=obj.transform;
    const id=obj.id.replaceAll('-','');
    const device={id,name:obj.properties.displayName,x:p.x/100,y:p.y/100,z:p.z/100,yaw:rotation.yaw};
    if(obj.class.endsWith('.TSAVEventScenery')){
      const piece=JSON.parse(obj.customState);
      if(piece.kind==='Room')scene.room={cx:device.x,cy:device.y,width:piece.width/100,depth:piece.depth/100};
      if(piece.riser?.bEnabled)device.z+=piece.riser.height/100;
    }
    ids.add(id);
    scene.devices.push(device);
  }
  for(const run of state.cable.runs)for(const e of [run.from,run.to]){
    if(!e.id||ids.has(e.id))continue;
    assert.match(e.id,/ \/ Motor \d+$/);
    assert.ok(ids.has(e.id.split(' / ')[0]));
    scene.devices.push(e);
    ids.add(e.id);
  }
  return {state,scene};
}
for(const name of ['FOH-Cable-Practice','Scene-Stack-Practice']){
  test(name+' pre-runs resolve in the cable map, pull list and schedule',()=>{
    const ctx=example(name);
    const runs=ctx.state.cable.runs;
    const paths=cable.paths(ctx);
    assert.equal(paths.length,runs.length);
    assert.equal(cable.requirements(ctx).reduce((n,item)=>n+item.qty,0),runs.length);
    assert.deepEqual(cable.issues(ctx).filter(x=>x.level==='error'||x.message.includes('outside the room')),[]);
    const profiles=new Set(paths.flatMap(p=>p.cables.map(c=>c.profile)));
    for(const p of ['dmx','xlr','sdi3','sdi3b','cat6','ac'])assert.ok(profiles.has(p),p);
    const jumpers=new Set(runs.filter(r=>r.jumper).map(r=>r.id));
    for(const route of paths){
      if(jumpers.has(route.id)){
        assert.equal(route.fromId,route.toId);
        assert.ok(route.routeM>0);
        continue;
      }
      for(let i=1;i<route.points.length;i++){
        const a=route.points[i-1],b=route.points[i];
        assert.equal(['x','y','z'].filter(k=>Math.abs(a[k]-b[k])>1e-5).length,1,route.name);
      }
    }
    if(name==='FOH-Cable-Practice'){
      const csv=cable.csvRows(ctx).map(row=>row.map(v=>'"'+String(v).replaceAll('"','""')+'"').join(',')).join('\n');
      const csvPath=path.join(guide,name+'.csv');
      if(process.env.TSAV_REFRESH_CABLE_CSV==='1')fs.writeFileSync(csvPath,'\uFEFF'+csv.replaceAll('\n','\r\n')+'\r\n');
      assert.equal(fs.readFileSync(csvPath,'utf8').trim().replaceAll('\r\n','\n'),csv);
    }
  });
}
