'use strict';
const test=require('node:test'),assert=require('node:assert/strict');
const I=require('../ShowPlanner/inventory.js'), P=require('../ShowPlanner/pa.js');
global.TSAVPower=require('../ShowPlanner/power.js');
global.TSAVCable=require('../ShowPlanner/cable.js');
const setup=()=>{
 const ctx={uid:()=>crypto.randomUUID(),state:{},scene:{room:{width:20,depth:30,cx:0,cy:-5},devices:[1,2].map(n=>({id:'audio'+n,key:'pa:1',name:'Hang '+n,category:'Audio',brand:'Test',model:'Array',qty:6,flown:true,speaker:true,powered:false,massKg:20,x:0,y:2,z:5}))}};
 ctx.baseItems=()=>I.collect(ctx,false);ctx.items=()=>I.collect(ctx,true);return ctx
};
test('stock counts both hangs, booked cross-rent and spares',()=>{
 const c=setup();let [r]=c.items();assert.equal(r.qty,12);
 c.state.inventory.list=[{key:r.key,owned:9,service:1,reserved:1,extra:2,ordered:3}];
 [r]=c.items();assert.equal(r.available,7);assert.equal(r.toRent,7);assert.equal(r.shortage,4);
 assert.equal(c.scene.devices[0].qty,6)
});
test('CSV handles linebreaks inside quotes and preserves show-specific reservations of additional units',()=>{
 const c=setup();c.items();c.state.inventory.list=[{key:'pa:1',extra:1,ordered:2}];
 const [r]=I.importRows(c,'name,owned,assetTag,model\r\n"Test Array",8,"01,02\n03",Array');
 assert.equal(r.extra,1);assert.equal(r.key,'pa:1');assert.equal(r.ordered,2);assert.equal(r.assetTag,'01,02\n03');
 assert.throws(()=>I.importRows(c,'name,owned\nBox,-4'));
 assert.throws(()=>I.importRows(c,'name,owned\nBox,4\nBox,4'));
});
test('loads keep separate hangs and include only assigned cable share',()=>{
 const c=setup(),src=global.TSAVCable;
 global.TSAVCable={paths:()=>[{id:'a',fromId:'desk',toId:'audio1',requiredM:40,cables:[{qty:2,kgPerM:.25}]}]};
 c.state.pa=[{id:'audio1',shares:{a:40},jump:2,density:.2,hardware:25,limit:150}];
 const [r,q]=P.loads(c);assert.equal(r.cable,8.4);assert.equal(r.total,153.4);assert.equal(q.mass,20);
 assert(P.issues(c).find(i=>i.level==='error'));global.TSAVCable=src;
});
