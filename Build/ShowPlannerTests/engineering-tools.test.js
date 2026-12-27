'use strict';
const test=require('node:test'),assert=require('node:assert/strict');
const E=require('../ShowPlanner/engineering-tools.js');
const Engineering=require('../ShowPlanner/engineering.js');
const close=(a,b,t=.00001)=>assert.ok(Math.abs(a-b)<t,a+' ≠ '+b);
const screen={id:'S',category:'Video',key:'screen:400',name:'Center',x:0,y:0,z:2,width:4,height:2.5};
const lens={id:'S / lens',category:'Video',key:'projector:example',x:-6,y:0,z:2};
const profile={min:1.4,max:2.3,h:30,v:67,count:1,overlap:25,aspect:1.6,lumens:10000,efficiency:90,gain:1};
const cabinet={id:'pa',key:'pa:test',speaker:true,name:'PA',cabinets:[{x:0,y:0,z:1.2,yaw:0,tilt:0}]};
const pa={id:'pa',key:'pa:test',name:'PA',kind:'Measured',source:'Example',on:true,reference:1,gain:0,delay:2,response:'1000,100,90,60,0,0\n2000,90,90,60,0,0'};
const context=()=>({scene:{devices:[screen,lens,cabinet,{seats:[-1,0,0,-2,0,0],id:'a',name:'A'}]},state:{engineering:{speakers:[pa],listening:{speed:340}}}});
test('Live inventory supplies the same rates and stock for both design alternatives',()=>{
  const inventory=[{key:'tile',available:4,rate:12.25}];
  const a=E.budget([{key:'tile',qty:2},{key:'tile',qty:3}],inventory,100);
  const b=E.budget([{key:'tile',qty:8},{key:'deck',qty:2}],inventory,150);
  close(a.total,112.25);close(b.total,199);assert.deepEqual(b.missing,['deck']);
  assert.deepEqual(E.compare(a,b)[0],['tile',5,8,3,4,49,36.75,'tile']);
  assert.throws(()=>E.budget([],[],-1),/cost/);
});
test('CSV, PTS, XYZ and reordered ASCII PLY with colors and faces',()=>{
  const expected=[[0,0,0],[4,0,0],[0,2,0]];
  for(const [ext,s] of [
    ['xyz','# xyz file\n0 0 0 255 255 255\n4 0 0\n0 2 0'],
    ['pts','3\n0 0 0 10 100\n4 0 0 1 100\n0 2 0 0 100'],
    ['csv','z,x,y\n0,0,0\n0,4,0\n0,0,2'],
    ['ply','ply\nformat ascii 1.0\nelement vertex 3\nproperty float z\nproperty float y\nproperty float x\nproperty uchar blue\nelement face 1\nproperty list uchar int vertex_index\nend_header\n0 0 0 0\n0 0 4 255\n0 2 0 255\n3 0 1 2']
  ])assert.deepEqual(E.scan(s,ext).points,expected);
  assert.throws(()=>E.scan('ply\nformat binary_little_endian 1.0','ply'),/Binary/);
  assert.throws(()=>E.scan('5\n0 0 0\n1 2 3\n2 4 5','pts'),/point count/);
  assert.throws(()=>E.scan('0 0 0\n1 0 1\n2 3 Infinity','xyz'),/line 3/);
});
test('Large scans remain bounded with extrema preserved and deterministic sampling',()=>{
  const s=Array.from({length:20000},(_,i)=>[i,i%500,i===1234?-100:0].join(' ')).join('\n');
  const sample=E.scan(s,'xyz',100);
  assert.equal(sample.count,20000);assert(sample.points.length<=100);
  assert.deepEqual(E.limits(sample.points).size,[19999,499,100]);
  assert.deepEqual(E.scan(s,'xyz',100),sample);
});
test('3D landmark registration scales, rotates, translates and reports a mismatched third point',()=>{
  const local=[[0,0,0],[1000,0,0],[0,0,2000]],room=[[2,3,4],[2,4,4],[2,3,6]];
  const projection=E.calibration(local,room);
  assert.deepEqual(projection.apply([1000,0,2000]),[2,4,6]);
  assert.deepEqual(projection.apply([0,1000,0]),[1,3,4]);
  assert.deepEqual(E.calibration(local,room,true).apply([0,1000,0]),[3,3,4]);
  close(projection.scale,.001);close(projection.error,0);
  close(E.calibration(local,[...room.slice(0,2),[2,3,7]]).error,1);
  assert.throws(()=>E.calibration(local,[[0,0,0],[1,0,0],[2,0,0]]),/different axes/);
});
test('Projection geometry, brightness and full raster lens shift on a level installation',()=>{
  const o=E.optics({screen,lens:{...lens,y:-.3,z:2.5}},profile);
  close(o.lux,900);close(o.nits,900/Math.PI);close(o.tiles[0].ratio,1.5);
  close(o.tiles[0].horizontal,7.5);close(o.tiles[0].vertical,-20);assert.equal(o.tiles[0].rear,false);
  assert(o.warnings.some(w=>w.includes('combined')));
  const rotated={...screen,rightEdge:{x:-4,y:0,z:0},upEdge:{x:0,y:0,z:2.5}};
  const rear=E.optics({screen:rotated,lens:{...lens,x:0,y:5}},profile);
  assert(rear.tiles[0].rear);assert(rear.warnings.some(x=>x.includes('throw')));
});
test('Edge blend tile width, per-projector positions and invalid lens data',()=>{
  const o=E.optics({screen:{...screen,width:7},lens},{...profile,count:2,positions:'-6 -1.5 2\n-6 1.5 2'});
  close(o.tile,4);close(o.overlap,1);close(o.tiles[1].horizontal,0);
  assert.throws(()=>E.optics({screen,lens},{...profile,count:2,positions:'-6 0 2'}),/position/);
  assert.throws(()=>E.optics({screen,lens},{...profile,count:2.5}),/whole/);
  assert.throws(()=>E.optics({screen,lens},{...profile,max:1}),/maximum throw/);
});
test('Ray grid samples scenic obstructions, excludes the receiving screen and includes optional collision traces',async()=>{
  const ctx={scene:{devices:[screen,lens]},state:{}};
  assert.equal(E.screenPair(ctx,'S').lens,lens);
  const clear=await E.projectionMap(ctx,{screen,lens},profile);close(clear.tiles[0].blocked,0);
  ctx.scene.devices.push({id:'block',name:'Backdrop',category:'Scenery',x:-3,y:0,z:0,width:1,height:4,depth:.1});
  const blocked=await E.projectionMap(ctx,{screen,lens},profile);
  assert(blocked.tiles[0].blocked>30&&blocked.tiles[0].blocked<70);
  ctx.venueTrace=async({eyes})=>({parts:1,hits:eyes.map(()=>.1)});
  const mesh=await E.projectionMap(ctx,{screen,lens},{...profile,mesh:true});
  assert.equal(mesh.tiles[0].grid.length,512);assert.equal(mesh.tiles[0].blocked,100);
  ctx.venueTrace=async()=>({parts:0});
  await assert.rejects(E.projectionMap(ctx,{screen,lens},{...profile,mesh:true}),/collision mesh/);
});
let index=0;
const uid=()=>String(++index);
test('RF CSV import, distributions, IM3, exclusion, spacing and overnight battery schedule',()=>{
  const r=E.importRF('channel name,type,Frequency (MHz),antenna,port,start,minutes\nPresenter,Mic,510.0 MHz,Rack A,1,22:00,210\nEar,IEM,511,Rack B,1,,\nCom,Intercom,512,Rack A,1,,\nGuest,Mic,512.15,Rack B,3,,',uid);
  const study=E.radioStudy(r,{reserve:30,exclude:'510.95-511.5',spacing:250,guard:50});
  assert(study.warnings.some(s=>s.startsWith('Com')&&s.includes('IM3')&&s.includes('Shares port')&&s.includes('Too near')));
  assert(study.warnings.some(s=>s.startsWith('Ear')&&s.includes('exclusion')));
  assert.equal(study.changes[0].swap,'01:00 +1d');assert.equal(study.changes[0].stop,'01:30 +1d');
  assert.equal(E.radioStudy([r[0],r[1]]).warnings.length,0);
});
test('RF worksheet rejects incomplete data, channel collisions and reversed bands',()=>{
  assert.throws(()=>E.importRF('name,mhz,start\nHello,530,99:00',uid),/start hour/);
  assert.throws(()=>E.importRF('name,mhz\nHello,',uid),/frequency/);
  const c=E.importRF('name,mhz\nHello,530',uid);
  assert.throws(()=>E.radioStudy(c,{exclude:'505-490'}),/excluded/);
  assert.throws(()=>E.radioStudy([...c,...c]),/unique/);
});
test('Field data maps listeners and microphones to measured level and first arrival at multiple bands',async()=>{
  const ctx=context(),before=JSON.stringify(ctx);
  const points=E.readings('label,x,y,z,seat,hz,spl,arrivalMs\nA,,,,1,1000,102,6\nB,-2,0,1.2,,2000,85,9');
  const analysis=await E.measure(ctx,points,{source:'pa'});
  close(analysis.result[0].level,100);close(analysis.result[0].first,1000/340+2);close(analysis.result[0].error,2);
  close(analysis.result[1].level,90-20*Math.log10(2));close(analysis.result[1].late,7-2000/340);
  assert.equal(analysis.source.id,'pa');assert.equal(JSON.stringify(ctx),before);
  await assert.rejects(E.measure(ctx,[{...points[0],hz:500}],{}),/frequency/);
  await assert.rejects(E.measure(ctx,[{...points[0],seat:9}],{}),/missing/);
  assert.throws(()=>E.readings('seat,hz,spl,arrivalMs\n1,1000,80,'),/arrival/);
});
test('Changed speaker data invalidates saved measurement references',()=>{
  const ctx=context();
  ctx.state.engineering.measurements=[{name:'Front',basis:E.audioBasis(ctx)}];
  assert.deepEqual(Engineering.issues(ctx),[]);
  ctx.state.engineering.speakers=[{...pa,delay:3}];
  assert(Engineering.issues(ctx).some(x=>x.message.includes('Front')));
});
