"use strict";
const test=require("node:test");
const assert=require("node:assert/strict");
const P=require("../ShowPlanner/power.js");
const R=require("../ShowPlanner/rigging.js");
const I=require("../ShowPlanner/inventory.js");
global.TSAVPA=require("../ShowPlanner/pa.js");
global.TSAVCable={paths:ctx=>ctx.paths||[]};
function scene(devices){
  let serial=0;
  const ctx={scene:{devices},state:{},uid:()=>"id"+(++serial)};
  ctx.baseItems=()=>I.collect(ctx,false);
  return ctx;
}
function wall(id,opts={}){
  return {id,key:"panel:500",name:"Wall "+id,category:"Video",qty:5,rows:2,columns:3,
    panelWatts:200,panelPowerFactor:.8,circuitVolts:120,panelsPerCircuit:2,panelPowerConfirmed:false,
    panelGrid:[[0,0],[1,0],[2,0],[2,1],[0,1]],...opts};
}
function panel(ctx){
  const data=P.state(ctx,true),src=data.services[0];src.cap=100;
  const p=P.addPanel(data,ctx.uid,src,"PLR-SKB13");p.feed=60;p.checked=true;
  return {data,p};
}
function rig(over={}){
  return {id:"run1",name:"Main",key:"main",qty:0,category:"Truss",rig:{
    parts:[{sku:"SQ",massKg:10,qty:3}],length:10,arcDeg:0,bodyKg:20,chainKg:8,extraKg:10,
    motor:"D8+",motorWLL:250,knownKg:96,picks:[{station:1},{station:9}],
    start:{x:0,y:-5,z:5},end:{x:0,y:5,z:5},...over}};
}
const light={id:"lx",name:"=Spot",key:"spot",qty:4,massKg:10,category:"Lighting",x:1,y:-2,z:4};
const link={id:light.id,rigId:"run1",station:3};
test("Static moments handle inset points, offsets, stock edits and chain/body mass once",()=>{
  const ctx=scene([rig(),light]);
  ctx.state.rigging={links:[{...link,extra:4}],points:[{rigId:"run1",index:0,limit:80}]};
  const t=R.analyze(ctx).rigs[0];
  assert.equal(t.tare,40);assert.equal(t.load,84);assert.equal(t.total,140);
  assert.deepEqual(t.picks.map(p=>p.reaction),[53,31]);
  assert.deepEqual(t.picks.map(p=>p.support),[81,59]);
  assert.equal(t.picks[0].pointOver,true);
  assert.equal(R.suggestStation(t.r,light),3);
  assert.ok(R.exportRows(R.analyze(ctx)).some(row=>row.includes("'=Spot")));
  ctx.state.inventory.list=[{key:"spot",massKg:20}];
  assert.equal(R.analyze(ctx).rigs[0].total,180);
});
test("Arc and three-point runs demand independent reaction data and flag imbalances",()=>{
  for(const config of [{arcDeg:90},{picks:[{station:1},{station:5},{station:9}],knownKg:124}]){
    const ctx=scene([rig(config),light]);
    ctx.state.rigging={links:[link],points:[]};
    const run=()=>R.analyze(ctx).rigs[0];
    assert.equal(run().solved,false);
    assert.equal(run().picks[0].support,null);
    assert.ok(R.issues(ctx).some(f=>f.message.includes("rigger-provided")));
    ctx.state.rigging.points=run().picks.map((p,index)=>({rigId:"run1",index,reaction:10,limit:100}));
    assert.ok(R.issues(ctx).some(f=>f.level==="error"&&f.message.includes("sum")));
    ctx.state.rigging.points[0].reaction=80-10*(run().picks.length-1);
    assert.equal(R.issues(ctx).filter(f=>f.level==="error").length,0);
    assert.equal(run().picks.reduce((m,p)=>m+p.support,0),run().total);
  }
});
test("Uneven section weights use the actual mass center and scaled arrangements suppress automatic reactions",()=>{
  const ctx=scene([rig({centerM:3})]);
  const run=()=>R.analyze(ctx).rigs[0];
  assert.deepEqual(run().picks.map(p=>p.reaction),[27.5,12.5]);
  ctx.scene.devices[0].rig.scaled=true;
  assert.equal(run().solved,false);
  assert.equal(run().picks[0].reaction,null);
  assert.ok(R.issues(ctx).some(f=>f.message.includes("Scaled")));
});
test("Edited load locations invalidate old manual reactions and a moved pickup loses its venue rating",()=>{
  const ctx=scene([rig({arcDeg:90}),light]);
  ctx.state.rigging={links:[{...link}],points:[]};
  const run=()=>R.analyze(ctx).rigs[0];
  ctx.state.rigging.points.push({rigId:"run1",index:0,limit:100,reaction:40,position:run().picks[0].position,basis:run().basis});
  assert.equal(run().picks[0].support,68);
  ctx.state.rigging.links[0].station=6;
  assert.equal(run().picks[0].support,null);
  assert.equal(run().picks[0].limit,100);
  ctx.scene.devices[0].rig.picks[0].x=5;
  assert.equal(run().picks[0].limit,0);
});
test("Uplift, unknown mass, orphan assignments and moved load stations remain explicit",()=>{
  const ctx=scene([rig({picks:[{station:4},{station:6}],motorWLL:50}),light]);
  ctx.state.rigging={links:[{...link,station:0}],points:[]};
  assert.ok(R.issues(ctx).some(f=>f.message.includes("uplift")));
  assert.ok(R.issues(ctx).some(f=>f.message.includes("WLL")));
  ctx.state.rigging.links[0].station=20;
  assert.equal(R.analyze(ctx).rigs[0].picks[0].reaction,null);
  ctx.state.inventory.list=[{key:"spot",massKg:0}];
  assert.ok(R.issues(ctx).some(f=>f.message.includes("unit weight")));
  ctx.scene.devices.pop();
  assert.equal(R.analyze(ctx).orphans.length,1);
  assert.equal(R.analyze(ctx).rigs[0].items.length,0);
});
test("PA cabinet, hardware and cable shares combine with independent routes; ground stacks excluded",()=>{
  const pa={id:"hang",name:"PA",speaker:true,flown:true,key:"pa",qty:2,category:"Audio",massKg:25};
  const ctx=scene([rig(),pa,{...pa,id:"ground",flown:false},{...light,id:"part",part:true}]);
  ctx.paths=[{id:"p",name:"Signal",toId:"hang",requiredM:10,cables:[{qty:2,kgPerM:.5}]}];
  ctx.state.pa=[{id:"hang",hardware:10,shares:{p:40},density:.2,jump:0}];
  ctx.state.rigging={links:[{...link,id:"hang"},{...link,id:"route:p",share:60}],points:[]};
  const result=R.analyze(ctx);
  assert.equal(result.gear.length,2);assert.equal(result.rigs[0].total,166);
  assert.deepEqual(result.rigs[0].items.map(i=>i.cable),[4,6]);
  ctx.state.rigging.links[1].share=61;
  assert.ok(R.issues(ctx).some(f=>f.level==="error"&&f.message.includes("100%")));
});
test("Two same-model walls and a standalone panel retain independent voltage, PF, panel order and extra stock",()=>{
  const ctx=scene([wall("a"),wall("b",{panelPowerFactor:1,circuitVolts:208}),wall("c",{qty:1})]);
  ctx.state.inventory={list:[{key:"panel:500",extra:2}]};
  const {data}=panel(ctx);
  data.led.push({id:"a",limit:10,panels:[{id:"C3 R2",watts:400}]});
  const x=P.analysis(ctx);
  assert.equal(x.walls.length,3);
  assert.equal(x.loads.filter(u=>u.item.led).length,7);
  assert.equal(x.loads.find(u=>u.key==="panel:500").qty,2);
  assert.equal(x.va,1200/.8+1000+200/.8);
  assert.equal(x.walls[0].panels[3].w,400);
  assert.equal(x.walls[0].panels[4].id,"C1 R2");
  assert.ok(!x.walls[0].panels.some(t=>t.id==="C2 R2"));
  assert.equal(P.ledRows(x).length,12);
  assert.equal(ctx.baseItems()[0].qty,13);
});
test("Group auto-patch assigns one whole group per breaker, all current reaches service and CSV",()=>{
  const ctx=scene([wall("a",{name:"=Wall",panelPowerConfirmed:true})]);
  const {data,p}=panel(ctx);
  data.led.push({id:"a",limit:20});
  const result=P.balance(data,P.showLoads(ctx),ctx.uid,"","a");
  assert.equal(result.added,3);
  assert.equal(new Set(data.assignments.map(a=>a.branch)).size,3);
  let x=P.analysis(ctx);
  assert.equal(x.unassigned,0);assert.equal(x.errors.length,0);
  assert.ok(Math.abs(Object.values(x.services[0].legs).reduce((m,v)=>m+v.amps,0)-1250/120)<1e-8);
  const csv=P.ledRows(x);
  assert.equal(csv[1][0],"'=Wall");assert.equal(csv[1][15],p.name);
  assert.equal(csv[1][21],"Within target");
  data.assignments[1].branch=data.assignments[0].branch;
  assert.equal(P.ledRows(P.analysis(ctx))[1][21],"Shared circuit");
  p.branches[0].limit=2;
  assert.ok(P.analysis(ctx).over.length);
  assert.ok(P.ledRows(P.analysis(ctx)).some(r=>r.includes("Over breaker or feed")));
  assert.equal(P.exportRows(P.analysis(ctx)).every(row=>row.length===17),true);
});
test("Missing PF, estimates, lower-than-stock draw, stale grid and through-current limits are visible",()=>{
  const ctx=scene([wall("a",{panelPowerFactor:0})]);
  const {data}=panel(ctx);
  assert.equal(P.analysis(ctx).missing,3);
  assert.equal(P.analysis(ctx).va,0);
  data.led.push({id:"a",pf:.8,limit:3,panels:[{id:"C2 R2",watts:200}]});
  assert.ok(P.issues(ctx).some(f=>f.level==="error"&&f.message.includes("link limit")));
  assert.equal(P.analysis(ctx).over.length,2);
  assert.ok(P.issues(ctx).some(f=>f.message.includes("layout")));
  ctx.state.inventory.list=[{key:"panel:500",watts:350}];
  assert.equal(P.analysis(ctx).walls[0].watts,350);
  data.led[0].watts=300;
  assert.ok(P.issues(ctx).some(f=>f.level==="error"&&f.message.includes("inventory")));
  data.led[0].watts=0;assert.equal(P.analysis(ctx).missing,3);
});
test("Unpowered section rows stay out of power while powered hoists still need electrical ratings",()=>{
  const ctx=scene([{...light,part:true,powered:false},{...light,key:"hoist",part:true,powered:true}]);
  const x=P.analysis(ctx);
  assert.deepEqual(x.loads.map(u=>u.key),["hoist"]);assert.equal(x.missing,4);
});
test("LED controls update live assignments and credits, rigging actions and CSV work in a classic-script host",()=>{
  const ctx=scene([rig(),wall("w",{name:'<img src="bad">'})]);
  const {data}=panel(ctx),events={};
  let rows,saved=0;
  Object.assign(ctx,{esc:v=>String(v??"").replaceAll("<","&lt;"),save:()=>saved++,csv:(name,r)=>rows=r,toast:()=>{}});
  const root={querySelectorAll:()=>[],querySelector:()=>null,
    addEventListener:(k,f)=>events[k]=f,removeEventListener:k=>delete events[k]};
  const click=dataset=>events.click({target:{closest:()=>({dataset})}});
  const edit=(pw,value)=>events.change({target:{value:String(value),max:"10000",dataset:{pw,key:"w"}}});
  const clean=P.render(root,ctx);
  click({act:"view",key:"led"});
  assert.match(root.innerHTML,/LED panel circuits/);
  assert.doesNotMatch(root.innerHTML,/<img/);
  edit("led-limit",20);edit("led-tile",3);edit("led-tileW",350);
  click({act:"ledAuto",key:"w"});
  assert.equal(data.assignments.length,3);
  click({act:"ledCSV"});
  assert.equal(rows[3][4],350);
  edit("led-size",4);
  assert.equal(data.assignments.length,2);
  click({act:"ledUndoTile"});
  assert.equal(P.analysis(ctx).walls[0].totals,1000);
  clean();
  const clearR=R.render(root,ctx);
  assert.match(root.innerHTML,/Rigging & point loads/);
  assert.doesNotMatch(root.innerHTML,/<img/);
  click({rgAct:"attach"});
  assert.equal(R.analyze(ctx).rigs[0].items.length,1);
  click({rgAct:"export"});
  assert.ok(rows.some(r=>r[1]==="Run total"));
  click({rgAct:"remove",rgId:"w"});
  assert.equal(R.analyze(ctx).rigs[0].items.length,0);
  assert.ok(saved>5);clearR();assert.deepEqual(events,{});
});
