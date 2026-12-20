const test=require('node:test');
const assert=require('node:assert/strict');
const R=require('../ShowPlanner/rigging.js');
const I=require('../ShowPlanner/inventory.js');
function scene(mode='flown'){
  const wall={id:'w',key:'panel:1',qty:8,category:'Video',name:'Side',model:'Panel',massKg:10,flown:mode==='flown',
    supportMode:mode,supportColumns:4,supportPoints:[{x:0,y:-1,z:4},{x:0,y:1,z:4}]};
  const part=(key,qty,massKg,carried=true)=>({id:'w / '+key,parentId:'w',key,qty,massKg,part:true,model:key,carried,category:'Rigging'});
  const parts=[part('bar',4,2),part('shackle',4,.6),part('gac',4,.8),part('SQ-4112',1,13.17)];
  if(mode==='towers')parts.push(part('tower',2,272,false));
  const rig={id:'r',key:'r',qty:0,name:'Truss',category:'Truss',rig:{length:5,parts:[{qty:1,massKg:12}],picks:[{station:0},{station:5}]}};
  const ctx={scene:{devices:[rig,wall,...parts]},state:{rigging:{links:[{id:'w',rigId:'r',station:2.5}],points:[]}}};
  ctx.baseItems=()=>I.collect(ctx,false);
  return ctx;
}
test('Flown LED includes cabinet, header, bar, steel core sling and shackle masses once',()=>{
  const ctx=scene(),x=R.analyze(ctx);
  assert.equal(x.gear.length,1);
  assert.equal(x.rigs[0].items.length,1);
  assert.equal(x.assemblies.length,1);
  assert.ok(Math.abs(x.rigs[0].items[0].mass-106.77)<1e-7);
  assert.ok(Math.abs(x.rigs[0].load-118.77)<1e-7);
  assert.equal(R.exportRows(x).filter(r=>r[1]==='Hardware detail').length,4);
  assert.equal(R.exportRows(x).filter(r=>r[1]==='Reference only').length,2);
  ctx.state.inventory.list=[{key:'bar',massKg:0}];
  assert.ok(R.issues(ctx).some(i=>i.message.includes('bar weight')));
  ctx.state.inventory.list=[{key:'bar',massKg:4}];
  assert.ok(Math.abs(R.analyze(ctx).rigs[0].load-126.77)<1e-7);
});
test('Tower bases stay on the truck and supported walls cannot be assigned to truss motors',()=>{
  const ctx=scene('towers'),x=R.analyze(ctx);
  assert.equal(x.gear.length,0);
  assert.ok(Math.abs(x.assemblies[0].total-106.77)<1e-7);
  assert.equal(ctx.baseItems().find(d=>d.key==='tower').qty,2);
  assert.equal(x.orphans.length,1);
  assert.equal(R.analyze(scene('ground')).assemblies.length,0);
});
test('An LED backdrop carries its own cabinets, slings and motors once, including an off-center opening',()=>{
  const ctx=scene();
  const [,wall]=ctx.scene.devices;
  ctx.scene.devices.pop(); // Integrated F34 replaces the generic preview header.
  Object.assign(wall,{name:'LED backdrop',cabinetStationM:3,hardwareStationM:2.5,
    rig:{length:5,parts:[{qty:2,massKg:12}],bodyKg:23,chainKg:8,motorWLL:500,
      picks:[{station:0},{station:5}]}});
  ctx.scene.devices.push(
    {id:'w / F34',key:'section',rigId:'w',category:'Truss Section',part:true,qty:2,massKg:12},
    {id:'w / Motor 1',key:'motor',rigId:'w',category:'Hoist',part:true,qty:1,massKg:31},
    {id:'w / Motor 2',key:'motor',rigId:'w',category:'Hoist',part:true,qty:1,massKg:31});
  ctx.state.rigging.links[0].extra=2;
  const x=R.analyze(ctx),rig=x.rigs[1];
  assert.equal(x.rigs[0].items.length,0);
  assert.equal(x.unassigned.length,0);
  assert.equal(x.assemblies[0].parts.length,3);
  assert.equal(rig.items[0].link.integrated,true);
  assert.ok(Math.abs(rig.total-181.6)<1e-7);
  assert.ok(Math.abs(rig.picks[0].support-82.8)<1e-7);
  assert.ok(Math.abs(rig.picks[1].support-98.8)<1e-7);
  ctx.state.rigging.links=[];
  wall.rig.picks.splice(1,0,{station:2.5});
  const updated=R.analyze(ctx).rigs[1];
  assert.equal(updated.solved,false);
  assert.equal(updated.picks.length,3);
  assert.ok(Math.abs(updated.total-210.6)<1e-7);
});
test('Flown drape has a zero-quantity endpoint and uses the hardware pull list as one suspended assembly',()=>{
  const ctx=scene();
  Object.assign(ctx.scene.devices[1],{drape:true,category:'Drape',qty:0,supportMode:null});
  const x=R.analyze(ctx);
  assert.equal(x.gear[0].qty,1);
  assert.equal(x.gear[0].body,0);
  assert.ok(Math.abs(x.rigs[0].items[0].mass-26.77)<1e-7);
  ctx.scene.devices[1].flown=false;
  assert.equal(R.analyze(ctx).gear.length,0);
});
test('Two walls share stock without borrowing hardware from each other',()=>{
  const ctx=scene();
  const [,wall,...parts]=ctx.scene.devices;
  ctx.scene.devices.push({...wall,id:'second',qty:4,name:'Main',supportColumns:2},
    ...parts.map(p=>({...p,id:'second / '+p.key,parentId:'second',qty:p.qty===1?1:p.qty/2})));
  const x=R.analyze(ctx);
  assert.equal(ctx.baseItems().find(d=>d.key==='bar').qty,6);
  assert.equal(x.assemblies.length,2);
  assert.equal(x.unassigned.length,1);
  assert.ok(Math.abs(x.assemblies[1].total-59.97)<1e-7);
  assert.ok(Math.abs(x.rigs[0].load-118.77)<1e-7);
  const point=R.exportRows(x).find(r=>r[1]==='Reference only');
  assert.deepEqual(point.slice(14),['w',0,-1,4]);
});
test('Integrated drape carries its own assembly once, including after a legacy manual assignment',()=>{
  const ctx=scene();
  const [other,drape]=ctx.scene.devices;
  Object.assign(drape,{category:'Drape',name:'Rear drape',drape:true,supportMode:null,qty:0,
    rig:{length:8,parts:[{qty:2,massKg:14}],bodyKg:23,chainKg:8,motorWLL:500,
      picks:[{station:.8},{station:7.2}]}});
  ctx.scene.devices.splice(2);
  ctx.scene.devices.push(
    {id:'w/cloth',key:'velour',model:'Cloth',part:true,parentId:'w',qty:3,massKg:12},
    {id:'w/rail',key:'bar',model:'Bar',part:true,parentId:'w',qty:3,massKg:2},
    {id:'w/ties',key:'ties',model:'Ties',part:true,parentId:'w',qty:4,massKg:.5},
    {id:'w / F34',key:'section',rigId:'w',category:'Truss Section',part:true,qty:2,massKg:14},
    {id:'w / Motor 1',key:'motor',rigId:'w',category:'Hoist',part:true,qty:1,massKg:31},
    {id:'w / Motor 2',key:'motor',rigId:'w',category:'Hoist',part:true,qty:1,massKg:31});
  const old=ctx.state.rigging.links[0];
  old.extra=3;
  const x=R.analyze(ctx);
  assert.equal(x.rigs[0].d,other);
  assert.equal(x.rigs[0].items.length,0);
  assert.equal(x.unassigned.length,0);
  assert.equal(x.assemblies[0].total,44);
  assert.equal(x.rigs[1].total,137);
  assert.equal(x.rigs[1].items[0].link.station,4);
  assert.equal(old.rigId,other.id);
  ctx.state.rigging.links=[];
  const y=R.analyze(ctx);
  assert.equal(y.rigs[1].total,134);
  assert.equal(y.rigs[1].picks[0].support,67);
  assert.equal(y.rigs[1].picks[1].support,67);
  assert.equal(R.exportRows(y).filter(row=>row[1]==='Drape').length,1);
  ctx.state.inventory.list=[{key:'velour',massKg:0}];
  assert.ok(R.issues(ctx).some(i=>i.message.includes('Cloth weight')));
});
