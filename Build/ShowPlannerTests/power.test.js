
"use strict";
const assert=require("node:assert/strict");
const power=require("../ShowPlanner/power.js");
const items=[{key:"spot",name:"Spot",qty:3,va:1200,category:"Lights"},{key:"speaker",name:"Speaker",qty:20,powered:false}];
function fixture(model="PLR-SKB13",type="wye",stock=items) {
  let counter=0;
  const ctx={state:{},baseItems:()=>stock,uid:()=>"p"+(++counter)};
  const d=power.state(ctx,true);
  const s=d.services[0]; s.cap=100; s.sys=type;
  const p=power.addPanel(d,ctx.uid,s,model);
  p.feed=60;
  d.ratings.push({key:"spot",input:"120"});
  return {ctx,d,p,s,analyze:()=>power.analysis(ctx),balance:()=>power.balance(d,ctx.baseItems(),ctx.uid)};
}
const link=(d,c,qty,key="spot")=>d.assignments.push({id:"a"+d.assignments.length,key,qty,branch:c.id});
const cold={state:{},baseItems:()=>items};
assert.deepEqual(power.requirements(cold),[]);
assert.ok(power.issues(cold).some(o=>o.message.includes("unassigned")));
assert.equal(power.catalog.length,25);
assert.equal(power.catalog.filter(o=>o.id.startsWith("PLR-SKB")).length,20);
let branches=0;
for(const kit of power.catalog.filter(o=>!o.custom&&!o.hub)){
  const {ctx,s,p,analyze}=fixture(kit.id,kit.systems[0]);
  p.feed=kit.limit||60;
  const x=analyze(); assert.deepEqual(x.errors,[],kit.id);
  branches+=x.branches.length;
  const item=power.requirements(ctx)[0];
  assert.equal(item.model,kit.id);assert.ok(item.massKg>0);assert.ok(item.source.startsWith("https://www.whirlwindusa.com/"));
  assert.ok(x.warnings.some(w=>w.includes("provisional")));
  for(const c of x.branches){
    assert.equal(c.ref.poles,c.phase.length);
    assert.equal(c.volts,c.ref.poles===1?120:s.sys==="split"?240:208);
  }
}
{
  const {d,s,p,ctx,analyze,balance}=fixture();
  let x=analyze();
  assert.equal(x.qty,3);assert.equal(x.unassigned,3);assert.equal(x.missing,0);
  assert.equal(x.va,3600);assert.equal(x.branches.length,18);
  assert.equal(balance().added,3);
  x=analyze();assert.equal(x.unassigned,0);
  assert.deepEqual(Object.values(x.services[0].legs).map(c=>c.amps),[10,10,10]);
  assert.equal(balance().added,0);
  p.checked=true;assert.deepEqual(power.issues(ctx),[]);
  s.prior[0]=91;assert.equal(analyze().over.length,1);
  s.prior[0]=73;assert.equal(analyze().reserve.length,1);
  s.prior[0]=0;p.feed=9;assert.equal(analyze().over.length,3);
  p.feed=60;p.branches[0].limit=21;assert.ok(analyze().errors.length>0);
  p.branches[0].limit=20;p.branches[0].phase="XY";assert.ok(analyze().errors.length>0);
  p.branches[0].phase="A";
  d.ratings[0].input="208";assert.ok(analyze().errors.some(e=>e.includes("mismatch")));
  ctx.baseItems=()=>[];assert.ok(analyze().errors.some(e=>e.includes("removed")));
}
{
  const {p,d,s,ctx,analyze,balance}=fixture("PLR-SKB19","wye",[{...items[0],qty:3,va:2080}]);
  d.ratings[0].input="208";assert.equal(balance().added,3);
  assert.deepEqual(Object.values(analyze().services[0].legs).map(c=>c.amps),[20,20,20]);
  s.cap=18;assert.equal(analyze().over.length,3);
  s.cap=100;d.assignments=[];link(d,p.branches[0],3);
  assert.equal(analyze().over.length,1);
  assert.equal(analyze().over[0].amps,30);
  assert.equal(analyze().branches.length,10);
  assert.equal(power.exportRows(analyze()).filter(row=>row[0]==="Load").length,1);
  ctx.baseItems=()=>[{...items[0],qty:1}];assert.ok(analyze().errors.some(e=>e.includes("assigned, 1 required")));
}
{
  const w={key:"amp",name:"=amp",qty:1,watts:960};
  let u=power.loadRecord(w,{input:"120"});assert.ok(u.reason);assert.equal(u.amps,0);
  u=power.loadRecord(w,{input:"120",pf:.8});assert.equal(u.amps,10);
  assert.ok(power.loadRecord(w,{input:"120",pf:1.1}).reason);
  assert.ok(power.loadRecord(w,{input:"120",pf:0}).reason);
  u=power.loadRecord(w,{mode:"VA",input:"208x3",value:Math.sqrt(3)*208*10});assert.equal(u.amps,10);
  const {d,analyze,balance}=fixture("PLR-SKB11","wye",[w]);
  d.ratings=[{key:"amp",input:"208x3",mode:"A",value:9}];
  assert.equal(balance().added,1);
  const x=analyze();assert.equal(x.assignments[0].c.phase,"ABC");
  assert.deepEqual(Object.values(x.services[0].legs).map(c=>c.amps),[9,9,9]);
  assert.ok(power.exportRows(x).some(row=>row.includes("'=amp")));
  assert.ok(power.exportRows(x).every(row=>row.length===17));
  d.ratings=[{key:"amp",input:"208x3",mode:"VA",value:950}];
  assert.ok(analyze().errors.some(message=>message.includes("below inventory")));
  d.assignments=[];d.ratings=[{key:"amp",mode:"off"}];
  assert.ok(analyze().warnings.some(message=>message.includes("excluded")));
}
{
  const {ctx,p,d,s,balance,analyze}=fixture("PLR-SKB11");
  const q=power.addPanel(d,ctx.uid,s,"PLR-SKB03");
  q.feed=30;q.parent=p.branches.find(c=>c.poles===3).id;
  link(d,q.branches[0],2);link(d,q.branches[1],1);
  let x=analyze();
  const upstream=x.branches.find(c=>c.ref.id===q.parent);
  assert.equal(upstream.amps,20);
  assert.deepEqual(Object.values(x.panels[0].legs).map(c=>c.amps),[20,10,0]);
  assert.deepEqual(Object.values(x.services[0].legs).map(c=>c.amps),[20,10,0]);
  link(d,p.branches.find(c=>c.id===q.parent),1);assert.ok(analyze().errors.some(e=>e.includes("subfeed")));
  d.assignments=[];q.feed=40;assert.ok(analyze().errors.length);q.feed=30;
  p.parent=q.branches[0].id;assert.ok(analyze().errors.length);p.parent="";
  s.hub=true;assert.equal(power.requirements(ctx).length,3);
  s.cap=401;assert.ok(analyze().errors.length);
  s.cap="";assert.equal(balance().added,0);assert.ok(analyze().warnings.some(w=>w.includes("service limit")));
  s.cap=100;q.parent="";p.feed=q.feed=0;assert.equal(balance().added,0);
  q.feed=20;s.cap=10;assert.equal(balance().added,0);
}
{
  const {ctx,p,d,s,analyze,balance}=fixture("PLR-SKB07","split");
  assert.ok(analyze().errors.length);p.feed=50;assert.deepEqual(analyze().errors,[]);
  assert.equal(power.addPanel(d,ctx.uid,s,"PLR-SKB13"),undefined);
  assert.equal(balance().added,3);
  const copy={...ctx,state:JSON.parse(JSON.stringify(ctx.state))};
  assert.deepEqual(power.exportRows(power.analysis(copy)),power.exportRows(analyze()));
  assert.deepEqual(power.requirements(copy),power.requirements(ctx));
}
{
  const inventory=require("../ShowPlanner/inventory.js");
  globalThis.TSAVCable=require("../ShowPlanner/cable.js");
  const {ctx,s,analyze,balance}=fixture();
  ctx.scene={devices:[{...items[0],qty:2},{...items[0],qty:1},items[1]]};
  ctx.state.inventory={list:[
    {key:"spot",owned:1,extra:1},
    {key:"distro:PLR-SKB13",owned:1,generated:true},
  ]};
  ctx.baseItems=()=>inventory.collect(ctx,false);
  ctx.items=()=>inventory.collect(ctx,true);
  s.hub=true;
  const rows=ctx.items();
  assert.equal(rows.find(row=>row.key==="spot").shortage,3);
  assert.equal(rows.find(row=>row.key==="distro:PLR-SKB01").shortage,1);
  assert.equal(rows.find(row=>row.key==="distro:PLR-SKB13").shortage,0);
  assert.equal(analyze().loads.length,2);
  assert.equal(analyze().qty,4);
  assert.equal(balance().added,4);
}
console.log(`PASS • Whirlwind catalog, ${branches} breaker records, cold start, AC calculations, draft and unknown data, phase limits, over-allocation, subfeeds, CSV, persistence and inventory integration.`);

