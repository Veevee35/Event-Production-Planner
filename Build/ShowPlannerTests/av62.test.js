'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const av=require('../ShowPlanner/av62');
const N=require('../ShowPlanner/network');
const d={id:'wall',columns:4,rows:2,tileWidth:300,tileHeight:300,tilePixels:90000,
  panelGrid:Array.from({length:8},(_,i)=>[i%4,Math.floor(i/4)])};
const v={...av.profiles({})[0],width:1200,height:600,bits:8,fps:60};
const fixture={name:'Key',id:'abc',mode:'Standard',universe:1,address:1,span:16};
test('SX40 nominal capacity, frame rate and low latency changes stay independent of wall wiring',()=>{
  const stored=JSON.stringify(d);
  assert.deepEqual(av.route(d,v).lines.map(l=>l.tiles.length),[5,3]);
  assert.equal(av.route(d,{...v,bits:10}).limit,420000);
  assert.equal(av.route(d,{...v,bits:12,fps:120}).limit,175000);
  assert.equal(av.route(d,{...v,bits:'10',ull:true}).limit,210000);
  assert.equal(av.route(d,{...v,bits:'10',rated:true,limit:100000}).limit,100000);
  assert.throws(()=>av.route(d,{...v,limit:800000}),/SX40/);
  assert.equal(stored,JSON.stringify(d));
});
test('Cards and chassis split chains. Mirroring reserves a separate path and reverses the return.',()=>{
  const r=av.route(d,{...v,groups:2,card:180000,ports:2,backup:'loop'});
  assert.equal(r.unit,4);
  assert.equal(r.tiles[0].primary,'1.1.1');assert.equal(r.tiles[0].backup,'1.2.1');
  assert.equal(r.tiles[0].returnSeq,2);assert.equal(r.tiles[1].returnSeq,1);
  assert.equal(r.tiles[2].primary,'2.1.1');
  const mirror=av.route(d,{...v,backup:'dual',total:270000});
  assert.equal(mirror.units,6);
  assert.equal(mirror.lines[1].backup,'B2.1.1');
  assert.throws(()=>av.route(d,{...v,groups:1,backup:'loop'}),/separate/);
});
test('Processing regions require complete and non-overlapping coverage of active panels',()=>{
  const regions='Left,1,1,2,2,600,0\nRight,3,1,4,2,0,0';
  const r=av.route(d,{...v,regions});
  assert.equal(r.tiles[0].x,600);
  assert.deepEqual(r.lines.map(l=>l.region),['Left','Right']);
  assert.throws(()=>av.route(d,{...v,regions:regions.replace('600','570')}),/overlap/);
  assert.throws(()=>av.route(d,{...v,regions:regions.replace('600','601')}),/exceeds/);
  assert.throws(()=>av.route(d,{...v,regions:regions.split('\n')[0]}),/exactly once/);
  assert.throws(()=>av.route(d,{...v,native:true}),/valid cabinet/);
  const native={...d,canvasMapped:true,canvasValid:true,cabinetMap:d.panelGrid.flatMap(([x,y])=>[(3-x)*300,y*300,0,0,0,0,0,0,0])};
  assert.equal(av.route(native,{...v,native:true}).tiles[0].x,900);
});
test('NovaStar profiles retain hardware ceilings at low frame rates',()=>{
  const m=av.profiles({nova:{processors:[{model:'Sample',ports:4,total:980000,limit:300000}]}})[1];
  const r=av.route(d,{...v,...m,fps:30});
  assert.equal(r.limit,300000);
  assert.equal(r.card,1200000);
  assert.equal(r.processor,980000);
  assert.throws(()=>av.route(d,{...v,...m,fps:240}),/One cabinet/);
});
test('Camera reads wall and sensor geometry, cadence and oblique pitch',()=>{
  const cfg={lens:50,sensor:25,samples:4000,pitch:2.5,distance:10,angle:60,maxAngle:50,hz:3840,video:60,fps:60,shutter:180};
  const r=av.camera(cfg);
  assert.equal(r.spacing,2);
  assert.ok(Math.abs(r.edge-1)<1e-6);
  assert.equal(r.frameBeat,0);assert.equal(r.cycles,32);assert.equal(r.phase,180);
  assert.equal(av.camera({...cfg,video:50}).frameBeat,10);
  assert.ok(r.warnings.some(s=>s.includes('off-axis')));
  assert.throws(()=>av.camera({...cfg,distance:0}));
  assert.deepEqual(av.angle({x:1,y:2,z:3},{x:6,y:2,z:3}),{distance:5,angle:0});
});
test('MagicQ head format round-trips address and type with aliases',()=>{
  const map=av.mappings('Standard = Demo_16');
  const csv=av.magic([fixture],map,21);
  assert.equal(csv[1][2],'1-001');
  const parsed=av.patchRows(csv.map(r=>r.join(',')).join('\r\n'));
  assert.equal(av.compare([fixture],parsed,map)[0][6],'Match');
  assert.throws(()=>av.magic([fixture],new Map(),1),/Map the room mode/);
  assert.throws(()=>av.patchRows('Name,Universe,Address\nKey,3,1.051'),/Check fixture/);
});
test('MVR fixture identity survives formatting. Conflicting patch, footprint and missing profiles are surfaced.',()=>{
  const rig={fixtures:[{...fixture,id:'{A-BC}',address:2,profile:'F'}],profiles:[{mode:'Standard',span:17,profile:'F'}]};
  const report=av.compare([fixture],av.rigRows(rig));
  assert.match(report[0][6],/Repatch.*Footprint/);
  assert.throws(()=>av.rigRows({...rig,profiles:[]}),/Missing/);
  const overlap=[fixture,{...fixture,id:'new',address:15}];
  assert.throws(()=>av.magic(overlap,av.mappings('Standard=Type'),1),/overlap/);
  assert.throws(()=>av.compare([fixture],[{...fixture,address:498}]),/crosses/);
  assert.match(av.compare(overlap,[{...fixture,id:null}])[0][6],/Ambiguous/);
});
test('Mode translator tracks offsets, byte order and removed functions',()=>{
  const pan={attribute:'Pan',offset:1,bytes:2,lsb:false};
  const a={functions:[pan,{...pan,attribute:'Tilt',offset:3}]},b={functions:[{...pan,lsb:true}]};
  assert.deepEqual(av.translate(a,b),[['Pan','1 / 2','2 / 1','Byte order'],['Tilt','3 / 4','—','Removed']]);
});
test('Switch monitor maps only reviewed management addresses, flags lower rates, errors and saturation',()=>{
  const g={nodes:[{id:'a',name:'Main',kind:'switch',ip:'10.1.2.3',ports:[{name:'Port 1',id:'p1',speed:1000}]}],
    links:[{from:'a',fromPort:'p1',speed:1000,forward:35,reverse:9,enabled:true}]};
  const data=[{address:'10.1.2.3',timestamp:5,ports:[{label:'Port 1',speed:100,link:1,rx:15,tx:85,errors:1}]}];
  assert.equal(N.monitorMap(g).switches[0].ports[0].index,null);
  assert.equal(N.observed(g,data,10)[0][9],'85%');
  assert.match(N.observed(g,data,10)[0].at(-1),/Lower link rate.*New errors.*High utilization/);
  assert.match(N.observed(g,data,60)[0][2],/Stale/);
  assert.equal(N.observed(g,data,60)[0][7],'-');
  data[0].ports[0].link=2;
  assert.match(N.observed(g,data,10)[0].at(-1),/offline/);
  g.nodes[0].ip='127.0.0.1';assert.throws(()=>N.monitorMap(g),/private/);
});
