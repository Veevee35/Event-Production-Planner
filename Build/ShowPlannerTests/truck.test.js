'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const T = require('../ShowPlanner/truck.js');
const product = (qty=4,massKg=10)=>({key:'m',name:'Monitor',qty,massKg,category:'Audio'});
const vehicle = (extras={})=>({name:'van',length:120,width:100,height:100,doorW:100,doorH:100,payload:500,...extras});
const item = (extras={})=>({...T.newCase(),name:'Trunk',length:60,width:50,height:40,tare:20,...extras});
const run = (cases=[],spec={},inventory=[])=>T.analyze({
  state:{truck:{custom:true,cases:cases.map((c,i)=>({...c,id:String(i)})),vehicle:vehicle(spec),unit:'cm'}},
  items:()=>inventory
});
const tag = qty=>[{id:'m',qty,label:'Monitor'}];

test('empty state does not require render or mutate host',()=>{
  const ctx={state:{},items:()=>[]};
  assert.deepEqual(T.issues(ctx),[]);
  assert.deepEqual(ctx.state,{});
  assert.equal(T.issues({...ctx,items:()=>[product()]})[0].level,'warn');
});
test('floor fills exactly, one more remains off',()=>{
  const {plan}=run(Array.from({length:5},()=>item()));
  assert.equal(plan.placed.length,4);
  assert.equal(plan.rejected.length,1);
  assert.equal(plan.floorArea,12000);
  assert.equal(plan.mass,80);
  assert.equal(plan.rejected[0].reason,'No compatible space');
});
test('respect door aperture, optional turning, upright orientation and height',()=>{
  const tall=item({height:101});
  const wide=item({length:45,width:110});
  const locked={...wide,rotate:false};
  const {plan}=run([wide,locked,tall,item({height:94}),item({height:0})],{doorH:90});
  assert.equal(plan.placed.length,1);
  assert.equal(plan.placed[0].turned,true);
  assert.equal(plan.placed[0].width,45);
  assert.deepEqual(plan.rejected.map(c=>c.reason).sort(),['Above ceiling','Missing case size','Too tall for door','Too wide for door']);
});
test('a lid can support multiple smaller cases inside a single footprint',()=>{
  const base=item({length:120,width:100,accepts:'list',top:80,allow:'Audio, Lighting',floor:true});
  const child=item({group:'audio'});
  const {plan}=run([base,child,child,child,child]);
  assert.equal(plan.placed.length,5);
  assert.equal(plan.placed[0].above,80);
  for(const c of plan.placed.slice(1)) {
    assert.equal(c.base,plan.placed[0]);
    assert.equal(c.z,40);
    assert.equal(c.tier,2);
  }
});
test('stack groups and floor restrictions, including blank and mismatched groups',()=>{
  const base=item({length:120,width:100,accepts:'same',group:'LED',top:60,floor:true});
  for (const change of [{group:'Audio'},{group:''},{group:'led',floor:true},{group:'led',tare:61},{group:'led',tare:null}]) {
    const {plan}=run([base,item(change)]);
    assert.equal(plan.placed.length,1);
    assert.equal(plan.placed[0].no,1);
  }
  const {plan}=run([base,item({group:' led '})]);
  assert.equal(plan.placed.length,2);
});
test('weight and height propagate through the stack',()=>{
  const boxes=[item({height:30,floor:true,accepts:'any',top:35}),item({height:30,accepts:'any',top:50}),item({height:30})];
  const spec={length:60,width:50};
  assert.equal(run(boxes,spec).plan.placed.length,2);
  boxes[0].top=40;
  assert.equal(run(boxes,spec).plan.placed.length,3);
  assert.equal(run(boxes,{...spec,height:89}).plan.placed.length,2);
});
test('mixed unit weights and measured gross override are never double counted',()=>{
  const boxes=[item({contents:tag(2)}),item({gross:54,contents:tag(1)})];
  const a=run(boxes,{},[product()]);
  assert.equal(a.cased,94);
  assert.equal(a.plan.mass,94);
  assert.equal(a.full,104);
  assert.equal(a.left,10);
  assert.equal(a.loose,1);
  assert.equal(a.unknown,0);
  assert.equal(a.margin,396);
  assert.equal(T.units('in').size(2.54),1);
  assert.equal(T.units('in').weight(0.45359237),1);
});
test('over-limit calculation includes loose units and excluded cases',()=>{
  const boxes=[item({contents:tag(2)}),item({contents:tag(1)})];
  const a=run(boxes,{payload:45},[product()]);
  assert.equal(a.full,80);
  assert.equal(a.plan.mass,40);
  assert.equal(a.left,40);
  assert.equal(a.margin,-35);
  assert.equal(a.plan.rejected[0].reason,'Payload exceeded');
  assert.ok(a.warnings.some(w=>w.level==='error'&&w.message.includes('35 kg')));
  assert.equal(a.over,true);
  assert.equal(a.reserveWarning,false);
  const b=run(boxes,{payload:90,reserve:12},[product()]);
  assert.equal(b.over,false); assert.equal(b.reserveWarning,true);
  assert.equal(b.plan.placed.length,2);
  assert.equal(b.margin,10);
});
test('missing masses remain explicit, direct weights work for a case without tagged items',()=>{
  const a=run([item({contents:tag(2)})],{payload:0},[product(3,0)]);
  assert.equal(a.unknownCases,1);
  assert.equal(a.looseMissing,1);
  assert.equal(a.unknown,2);
  assert.equal(a.plan.unknown,1);
  assert.equal(a.margin,null);
  assert.equal(a.over,false);
  assert.equal(a.full,20);
  const b=run([item({gross:86,tare:null})]);
  assert.equal(b.full,86);
  assert.equal(b.unknown,0);
});
test('missing and over-assigned items remain visible',()=>{
  const a=run([item({contents:tag(5)})],{},[product()]);
  assert.equal(a.excess,1);
  assert.equal(a.loose,0);
  assert.equal(a.full,70);
  const b=run([item({contents:tag(2)})]);
  assert.equal(b.prep.missing.size,1);
  assert.equal(b.unknown,1);
  assert.equal(b.prep.cases[0].orphan,true);
});
test('old measured weights below current inventory minimum cannot approve the load',()=>{
  const a=run([item({gross:30,contents:tag(2)})],{payload:39},[product(2,10)]);
  assert.equal(a.full,40);
  assert.equal(a.unknown,1);
  assert.equal(a.over,true);
  assert.ok(a.warnings.some(w=>w.message.includes('Reweigh')));
  assert.equal(a.plan.placed.length,0);
});
test('case labels survive deletion, both unit systems are exported',()=>{
  const a=run([item({tag:5,gross:45.359237}),item({tag:7,gross:45.359237})]);
  const csv=T.manifest(a);
  assert.equal(csv[1][9],'05');
  assert.equal(csv[2][9],'07');
  assert.equal(csv[1][csv[0].indexOf('Case lb')],100);
  assert.equal(a.truck.nextTag,8);
  assert.equal(T.manifest(run([item({tag:7})]))[1][9],'07');
});
test('export lists all cases, loose equipment, mass and negative margin without formula fields',()=>{
  const a=run([item({name:'=1+1',group:' Ask',contents:tag(1)}),item({name:'@ref'})],{payload:30},[product()]);
  const rows=T.manifest(a);
  assert.equal(rows.length,4);
  assert.ok(rows.every(r=>r.length===rows[0].length));
  assert.ok(rows.some(r=>r.includes("'=1+1")));
  assert.ok(rows.some(r=>r.includes("'@ref")));
  assert.ok(rows.some(r=>r.includes('Payload exceeded')));
  assert.equal(rows[1][rows[0].indexOf('Requested pack kg')],80);
  assert.equal(rows[1][rows[0].indexOf('Payload minus requested kg')],-50);
  assert.equal(rows[3][7],'Needs a case');
});
test('independent geometry checks flag an intentionally corrupted plan',()=>{
  const {plan,v}=run([item(),item()]);
  assert.deepEqual(T.validate(v,plan),[]);
  Object.assign(plan.placed[1],{x:0,y:0});
  assert.ok(T.validate(v,plan).some(e=>e.includes('Overlap')));
  plan.placed[1].z=1000;
  assert.ok(T.validate(v,plan).some(e=>e.includes('Bounds')));
  assert.ok(T.validate(v,plan).some(e=>e.includes('Floating')));
});
test('repeatable seeded mixed-size loads, every case accounted for, no collisions or unsupported placements',()=>{
  let seed=100737;
  const rand=n=>{seed=(1664525*seed+1013904223)>>>0;return seed%n;};
  for(let i=0;i<25;i++) {
    const boxes=Array.from({length:46},()=>item({length:rand(110)+25,width:rand(75)+27,height:rand(70)+14,
      tare:rand(35)+2,group:['A','B'][rand(2)],accepts:['any','same','list','none'][rand(4)],allow:'B',top:rand(60)+5,
      rotate:rand(3)>0,floor:rand(4)===0}));
    const v={length:290+rand(150),width:165,height:210,doorW:156,doorH:182,payload:rand(650)+175};
    const a=run(boxes,v);
    const all=[...a.plan.placed,...a.plan.rejected];
    assert.equal(all.length,boxes.length);
    assert.equal(new Set(all.map(b=>b.no)).size,boxes.length);
    assert.deepEqual(T.validate(a.v,a.plan),[]);
    assert.ok(a.plan.mass<=v.payload);
    assert.ok(Math.abs(a.plan.mass+a.left-a.full)<1e-6);
    assert.deepEqual(T.manifest(run(boxes,v)),T.manifest(a));
  }
});
