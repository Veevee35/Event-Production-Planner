'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const A=require('../ShowPlanner/coverage.js');
const d={id:'l',coverageKey:'v1',x:2,y:1,z:6,yaw:0,tilt:0,flown:true,audioKind:'Array',qty:4,cabinetHeight:.25,cabinetDepth:.5,jointAnglesDeg:[0,0,0]};
const near=(a,b,t=1e-7)=>assert(Math.abs(a-b)<t,a+' vs '+b);
test('Sideways fills stay flat, turn toward the target and use the rotated pattern',()=>{
 const fill={...d,qty:1,audioKind:'Fill',flown:false,sideways:true,key:'pa:meyer-ultrax40',jointAnglesDeg:[],z:.6,cabinetHeight:.32};
 const a=A.aim(fill,A.change(fill),{x:2,y:-2},1.2,1);
 near(a.tilt,0);near(a.yaw,90);near(A.layout(fill,a)[0].z,.76);
 assert.equal(A.validate(fill,a),'');
 assert(A.validate(fill,{...a,tilt:3}));
 const beam=A.settings(fill,{});assert.equal(beam.h,50);assert.equal(beam.v,110);
});
test('Flown hinge, ground contact, tilt, yaw and native pick offset',()=>{
 const a=A.change(d);
 const boxes=A.layout(d,a);
 near(boxes[0].x,1.75);near(boxes[3].z,5.025);near(boxes[0].z,5.775);
 const ground=A.layout({...d,flown:false},{...a,yaw:90,z:0});
 near(ground[0].z,.875);near(ground[3].z,.125);near(ground[0].x,2);near(ground[0].y,.75);
 const curved=A.layout(d,{...a,tilt:3,jointAnglesDeg:[1,2,4]});
 assert.deepEqual(curved.map(b=>b.tilt),[3,4,6,10]);
 near(curved[0].x,2-.25*Math.cos(3*Math.PI/180));
 near(A.bearing(d,{x:2,y:0}),90);
});
test('Geometry rejects stale revisions, locked arrays, out-of-range and malformed splays',()=>{
 const a=A.change(d);
 assert.equal(A.validate(d,a),'');
 for(const proposal of [{coverageKey:'old'},{tilt:75,jointAnglesDeg:[15,0,0]},{z:-1},{jointAnglesDeg:[NaN,1,2]},{jointAnglesDeg:[0,1]},{tilt:-46},{jointAnglesDeg:[16,0,0]}])assert(A.validate(d,{...a,...proposal}));
 assert(A.validate({...d,locked:true},a));assert(A.validate({...d,coverageEditable:false},a));
});
test('Ear-plane intersections honor direction, yaw and behind-plane misses',()=>{
 const p={x:0,y:0,z:4.5,tilt:45,yaw:90};
 const landing=A.landing(p,1.5);
 near(landing.range,3);near(landing.x,0);near(landing.y,-3);
 assert.equal(A.landing({...p,tilt:-30},1),null);
 assert.equal(A.landing({...p,tilt:0},1),null);
 near(A.landing({...p,z:.5,tilt:-45},1.5).range,1);
});
test('Array aiming distributes axes from far to near, without mutating the room',()=>{
 const a=A.change(d),probe={x:-14,y:1};
 const t=A.aim(d,a,probe,1.2,5);
 assert.equal(A.validate(d,t),'');
 assert.deepEqual(a,A.change(d));assert.deepEqual(d.jointAnglesDeg,[0,0,0]);
 const hits=A.layout(d,t).map(b=>A.landing(b,1.2));
 near(hits[0].x,probe.x,.025);near(hits[3].x,d.x-5,.025);
 assert.throws(()=>A.aim(d,a,{x:2,y:1},1.2,2));
});
test('Coverage grid counts source stacks, excludes subs and ignores rear listeners',()=>{
 const q={...d,cabinets:[{x:0,y:0,z:4,tilt:45,yaw:0},{x:0,y:0,z:4,tilt:45,yaw:0}]};
 const b=A.prepare(q,{}),sub=A.prepare({...q,audioKind:'Sub'},{});
 const x={x:-3,y:0,z:1};
 assert.equal(A.inspect([b],x).count,1);assert.equal(A.inspect([b,sub],x).count,1);
 assert.equal(A.inspect([b,{...b,id:'r'}],x).count,2);
 assert.equal(A.inspect([b],{...x,x:3}).count,0);assert.equal(A.inspect([b],{...x,y:7}).count,0);
 const out=A.grid([b],{lo:-6,hi:-.1,left:-3,right:3},1);
 assert.equal(out.totals.reduce((a,b)=>a+b),out.cells.length);
 assert(out.totals[0]&&out.totals[1]&&!out.totals[2]);
});
test('Room boundaries and audience box stay tied to world coordinates',()=>{
 const s={room:{width:12,depth:20,cx:3,cy:4},devices:[{key:'stage:assembly',x:10,depth:4}]};
 const a=A.zone(s,{});near(a.hi,7);assert(a.left> -2&&a.right<10);
 const box={hi:6,lo:1,left:0,right:8};
 assert.deepEqual(A.zone(s,{zone:box}),box);
 assert.deepEqual(A.zone(s,{zone:{...box,hi:99}}),a);
});

test('Nominal Meyer patterns, overrides and standard splay preview',()=>{
 const v={...d,key:'pa:meyer-leopard'};
 assert.equal(A.settings(v,{}).h,110);
 assert.equal(A.settings(v,{beams:{l:{h:76}}}).h,76);
 assert.equal(A.settings({...v,key:'pa:meyer-ultrax40'},{}).v,50);
 const trial={...A.change(v),jointAnglesDeg:[0,3.2,14.8]};
 assert.deepEqual(A.snapSplays(v,trial).jointAnglesDeg,[.5,3,10]);
 assert.deepEqual(A.snapSplays({...v,key:'pa:meyer-pantherl'},trial).jointAnglesDeg,[.5,3,9]);
 assert.deepEqual(A.snapSplays({...v,key:'pa:meyer-lina'},trial).jointAnglesDeg,[0,3,11]);
 assert.deepEqual(A.snapSplays({...v,flown:false},trial).jointAnglesDeg,[0,3.2,14.8]);
 assert.deepEqual(trial.jointAnglesDeg,[0,3.2,14.8]);
});
