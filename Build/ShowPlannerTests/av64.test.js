'use strict';
const test=require('node:test'),assert=require('node:assert/strict');
const av=require('../ShowPlanner/av64');
const d={id:'led',panelGrid:[[0,0],[1,0],[1,1],[0,1]],columns:2,rows:2,tileWidth:100,tileHeight:200,tilePixels:20000};
const processor={id:d.id,model:'Custom processor',width:200,height:400,groups:2,ports:2,limit:40000,card:80000,total:80000,backup:'dual',bits:'8',fps:60};
const spec={model:'Demo',prefix:'A',first:1,across:2,down:2,order:'Across',maxW:50,maxH:100,maxPx:5000,perPort:8,redundancy:'dual',serials:'A0001,001\nA0016,099',lost:'1.1.1'};
test('Receiver assignments preserve circuit direction, raster extent, serial and dual failover',()=>{
 const b=av.receivers(d,processor,spec);
 assert.equal(b.cards.length,16);assert.equal(b.chains.length,2);
 assert.equal(b.cards[0].reverse,8);assert.equal(b.cards[7].reverse,1);
 assert.deepEqual(b.cards.slice(0,4).map(t=>[t.x,t.y]),[[0,0],[50,0],[0,100],[50,100]]);
 assert.deepEqual(b.cards.map(t=>t.serial).filter(Boolean),['001','099']);
 assert.equal(b.cards.filter(c=>c.status==='Return').length,8);
 assert.equal(av.receivers(d,processor,{...spec,lost:'1'}).offline,0);
 assert.equal(av.receivers(d,processor,{...spec,lost:'1',redundancy:'loop'}).offline,16);
 assert.equal(av.receivers(d,processor,{...spec,lost:'1.1',redundancy:'loop'}).offline,0);
 assert.equal(av.receivers(d,processor,{...spec,lost:'1.1.2',redundancy:'none'}).offline,8);
 assert.equal(av.receivers(d,{...processor,model:'NovaStar test'},spec).headers[2],'Ethernet port');
});
test('Card limits and identities are checked before export',()=>{
 for(const invalid of [{across:3},{maxW:49},{maxPx:4999},{down:0},{perPort:7},{lost:'7.1'},{serials:'A0001,ABC\nA0002,abc'},{serials:'B0000,123'},{serials:'A0001,1\nA0001,2'}]){
   assert.throws(()=>av.receivers(d,processor,{...spec,...invalid}));
 }
});
const screen={width:12,height:3.75};
const b={count:2,px:1920,py:1080,seam:384,gamma:2.2,gain:1,lumens:10000,efficiency:80,trims:'100,80',match:true};
test('Seam weights are complementary in linear light with independent measured levels',()=>{
 const plan=av.blend(screen,b);assert.equal(plan.ppm,288);assert.equal(plan.activeW,3456);assert.equal(plan.top,0);
 assert.equal(plan.light[0],plan.light[1]);assert.equal(plan.tiles[1].x,1536);
 for(let x=0;x<plan.seam;x++){
   const intensity=(av.maskValue(plan,0,1536+x)/255)**b.gamma+.8*(av.maskValue(plan,1,x)/255)**b.gamma;
   assert(Math.abs(intensity-.8)<.008);
 }
});
test('Physical boundaries mask excess raster, invalid geometry or unmatched trims are rejected',()=>{
 const plan=av.blend({...screen,width:11},b);
 assert.equal(av.maskValue(plan,0,0),0);assert.equal(av.maskValue(plan,1,1919),0);
 assert.throws(()=>av.blend(screen,{...b,trims:'100'}));
 assert.throws(()=>av.blend(screen,{...b,seam:1200}));
 assert.throws(()=>av.blend(screen,{...b,count:8,trims:''}));
 assert(av.blend(screen,{...b,match:false}).warnings.some(x=>x.includes('Unequal')));
});
const cable={a:'LC',b:'LC',tx:'TRX',rx:'TRX',length:2000,strands:8,grade:'OS2',loss:.35,pairs:2,pairDb:.5,splices:2,spliceDb:.1,extra:.1,reserve:3,
  low:-8,high:-1,sensitivity:-15,overload:0,wave:1310,reach:10000,links:'Switch,1,2\nCamera,3,-'};
test('Optical budgets use worst case power, reserve and one direction per strand',()=>{
 const plan=av.fiber(cable);assert.equal(plan.loss,2);assert.equal(plan.remaining,2);assert.equal(plan.lo,-10);assert.equal(plan.hi,-3);
 assert.equal(plan.spares,5);assert.equal(plan.table[3][1],'Spare');assert.equal(plan.warnings.length,0);
 const issues=av.fiber({...cable,reach:1000,overload:-5,reserve:6}).warnings;assert.equal(issues.length,3);
 assert.throws(()=>av.fiber({...cable,links:'A,1,2\nB,3,1'}));
 assert.throws(()=>av.fiber({...cable,links:'A,1,9'}));
 assert.throws(()=>av.fiber({...cable,low:1}));
});
const signal={master:'SPG',hz:50,maxMs:80,graph:'LED,Mix,Display,SPG,50,1,0\nCam,-,Source,Free,60,3,1\nMix,Cam,Convert,SPG,50,1,2\nMonitor,Mix,Display,SPG,50,0,0'};
test('Signal graph resolves out of order links, exact timing and compensation',()=>{
 const c=av.clocks(signal);assert.equal(c.high,93);assert.equal(c.low,73);
 assert.equal(c.displays.find(n=>n.id==='Monitor').align,20);assert.equal(c.warnings.length,2);
 const issues=av.clocks({...signal,graph:signal.graph.replace('Convert','Pass')}).warnings;
 assert(issues.some(v=>v.includes('rate conversion')));assert(issues.some(v=>v.includes('domain crossing')));
 assert.throws(()=>av.clocks({...signal,graph:signal.graph.replace('Mix,Cam','Mix,LED')}),/Circular/);
 assert.throws(()=>av.clocks({...signal,graph:signal.graph.replace('Mix,Cam','Mix,Bad')}),/Unknown/);
 assert.throws(()=>av.clocks({...signal,graph:signal.graph.replace('Monitor,Mix','LED,Mix')}),/unique/);
});
const products=[{id:'vid',name:'Rack',qty:5,watts:1000}];
const heat={rise:10,reserve:20,cool:2,air:400,full:false,custom:'Display,2,100,100',loads:[{key:'vid',qty:2,watts:null,duty:50}]};
test('Thermal loads support average, full-input and multiple rooms without double counting',()=>{
 const smaller=av.available(products,[{id:'other',loads:[{key:'vid',qty:3}]}],'mine');
 assert.equal(smaller[0].qty,2);assert.equal(products[0].qty,5);
 const q=av.heat(heat,smaller);assert.equal(q.expected,1200);assert.equal(q.peak,2200);assert.equal(q.load,1440);
 assert.equal(Math.ceil(q.required),430);assert.equal(q.warnings.length,1);
 assert.equal(av.heat({...heat,full:true},smaller).load,2640);
 assert.throws(()=>av.heat({...heat,loads:heat.loads.concat(heat.loads)},smaller));
 assert.throws(()=>av.heat(heat,[]));assert.throws(()=>av.heat({...heat,rise:0},smaller));
});
test('Saved studies flag dependencies when room data changes and leave the plan untouched',()=>{
 const p={...spec,id:d.id,name:'Main LED'},ctx={scene:{devices:[d]},state:{engineering:{videoPlans:[processor],receivers64:[p]}}};
 p.basis=av.fingerprint(ctx,'receivers64',p);
 const before=JSON.stringify(ctx),warnings=[];av.review(ctx,m=>warnings.push(m));
 assert.equal(warnings.length,0);assert.equal(JSON.stringify(ctx),before);
 ctx.scene.devices=[];av.review(ctx,m=>warnings.push(m));assert(warnings.some(x=>x.includes('Linked room data changed')));
});
test('Optical module and linked cable limits are compared separately',()=>{
 const plan=av.fiber({...cable,moduleGrade:'OM3',rxWave:850},{cables:[{profile:'om3'}]});
 assert.equal(plan.warnings.length,3);
 assert.throws(()=>av.fiber({...cable,rxWave:-1}));
});
test('Reference distribution allocates feeds in signal order and detects overloaded outputs',()=>{
 const plan=av.clocks({...signal,dist:'SPG,Rack 1,2'});
 assert.deepEqual(plan.distribution[0].devices,['Mix','LED','Monitor']);
 assert(plan.warnings.some(v=>v.includes('3 reference feeds')));
 assert.throws(()=>av.clocks({...signal,dist:'SPG,A,2\nSPG,B,4'}));
 assert.throws(()=>av.clocks({...signal,dist:'Free,A,3'}));
});
test('Scaled physical screen edges determine pixel density',()=>{
 const rotated={width:6,height:2,rightEdge:{x:0,y:12,z:0},upEdge:{x:0,y:0,z:3.75}};
 assert.equal(av.blend(rotated,{...b,trims:'100, 80'}).ppm,288);
});
test('Profile worksheets include output-specific fields and local receiver offsets',()=>{
 const sx={...processor,model:'Brompton Tessera SX40 + XD'};
 const x=av.receivers(d,sx,spec);
 assert.deepEqual(x.table[3].slice(-2),[50,100]);
 assert.deepEqual(x.table[4].slice(-2),[0,0]);
 const n=av.receivers(d,{...processor,model:'NovaStar example'},spec);
 assert.deepEqual(n.table[2].slice(-3),[3,'1','1']);
 for(const out of [x,n])assert(out.table.every(row=>row.length===out.headers.length));
});
