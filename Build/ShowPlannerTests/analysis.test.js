'use strict';
// These small test scenes use fabricated coordinates and loads for numeric assertions.
// No saved show, venue mesh, customer asset or site configuration is read here.
const test=require('node:test');
const assert=require('node:assert/strict');
const A=require('../ShowPlanner/analysis.js');
const P=global.TSAVPower=require('../ShowPlanner/power.js');
global.TSAVLED=require('../ShowPlanner/led.js');
global.TSAVRigging=require('../ShowPlanner/rigging.js');
global.TSAVPA=require('../ShowPlanner/pa.js');
global.TSAVInventory=require('../ShowPlanner/inventory.js');
global.TSAVCable=require('../ShowPlanner/cable.js');
const approx=(a,b)=>assert.ok(Math.abs(a-b)<1e-6,a+' vs '+b);
function scene(devices){
  let id=0;
  const ctx={state:{},scene:{name:'Test',devices,imperial:false},uid:()=>'k'+(++id)};
  ctx.baseItems=()=>global.TSAVInventory.collect(ctx,false);
  return ctx;
}
test('Seat contacts preserve rows and custom elevations, nearest blocker follows the riser',()=>{
  const seats=A.seatList([{id:'s',name:'Terrace',seatsPerRow:2,seats:[0,0,0, 0,2,0, -2,0,1.4]}]);
  assert.deepEqual(seats.map(v=>[v.row,v.seat]),[[1,1],[1,2],[2,1]]);
  const target={id:'screen',name:'Main',key:'screen:1',x:10,y:0,z:2,width:4,depth:.2,height:2};
  const riser={id:'riser',name:'Camera riser',key:'set:riser',category:'Staging',x:3,y:0,z:0,depth:2,width:1,height:1.3};
  const objects=[riser,target];
  const view=()=>A.sightlines(seats,A.targets(objects,A.shapes(objects))[0],A.shapes(objects),1);
  assert.deepEqual(view().map(r=>r.blocker),['Camera riser','','']);
  approx(view()[0].at,2);
  riser.y=4;
  assert.deepEqual(view().map(r=>r.blocker),['','','']);
  riser.y=0;
  const mesh=A.sightlines(seats,{...target,z:1},A.shapes(objects),1,[.1,.6,1]);
  assert.equal(mesh[0].blocker,'Imported venue');
  approx(mesh[0].at,1);
  assert.equal(mesh[1].blocker,'Imported venue');
});
test('Yaw boxes correctly distinguish rotated narrow obstacles in a dense BVH',()=>{
  const objects=Array.from({length:150},(_,i)=>A.box({id:'b'+i,name:'Box '+i},{x:4+i,y:1,z:1},3,.1,.2,i===3?90:0));
  const [r]=A.sightlines([{x:0,y:0,z:0}],{id:'goal',x:20,y:0,z:1},objects,1);
  assert.equal(r.blocker,'Box 3');approx(r.at,6.95);
});
test('Continuous sweep finds a thin contact between frames and merges overlaps by actor',()=>{
  const moving=A.box({id:'lift'},{x:0,y:0,z:0},1,1,.02);
  const other=z=>A.box({id:'set',name:'Drop'},{x:.8,y:0,z},1,2,.04,30);
  const items=[moving,other(3.123),other(3.14),other(5)];
  const hits=A.sweep(items,'lift','z',0,100,0);
  assert.equal(hits.length,2);
  approx(hits[0].enter,.03093);approx(hits[0].exit,.0317);
  approx(A.sweep(items,'lift','z',100,0,0)[0].enter,.9497);
  assert.equal(A.sweep(items,'lift','z',0,3,0).length,0);
  assert.equal(A.sweep(items,'lift','z',0,3,.1).length,1);
  assert.equal(A.sweep(items,'lift','x',0,6,0).length,0);
  assert.equal(A.sweep(items,'lift','z',5,5,0)[0].exit,1);
});
test('Independent groups use nearest cabinet, path length, DSP offset and a nonnegative common delay',()=>{
  const groups=[{id:'A',name:'Main',cabinets:[{x:3,y:4,z:0},{x:0,y:3,z:0}]},{id:'B',name:'Fill',x:1,y:0,z:0},{id:'C',name:'Side',x:6,y:0,z:0}];
  const at={x:0,y:0,z:0};
  const {rows,common}=A.alignment(groups,'A',at,300,{B:2},1);
  assert.equal(rows[0].face,2);approx(rows[0].ms,10);approx(rows[1].ms,5+1/3);
  approx(rows[1].delta,11-rows[1].ms);approx(common,9);
  approx(rows[0].delay,9);approx(rows[2].delay,0);
  groups[1].x=3;
  approx(A.alignment(groups,'A',at,300).rows[1].delta,0);
  assert.throws(()=>A.alignment(groups,'A',at,0),/positive/);
});
function wired(){
  const d={id:'w',key:'panel:abc',category:'Video',name:'Wall',qty:2,panelGrid:[[0,0],[2,0]],columns:3,rows:1,
    tilePixels:20000,tileHeight:100,tileWidth:200,canvasWidth:1920,canvasHeight:1080,canvasMapped:true,canvasValid:true,
    cabinetMap:[700,20,0,-2,0,0,0,6,2, 10,88,0,2,0,0,0,6,1],panelsPerCircuit:1};
  const ctx=scene([d]);
  ctx.nova={processors:[{model:'LED',total:1e6,limit:650000,ports:8}]};
  const plan={model:'LED',mode:'stage',extender:'',units:1,ports:1,panels:2,order:[1,0],tilePixels:20000,circuits:2,
    size:1,capacity:650000,limit:0,loads:[{unit:1,port:6,pixels:40000,first:'R1 C3',last:'R1 C1'}]};
  ctx.state.cable={runs:[{ledWall:'w',wallPlan:plan},...[2,1].map((panel,i)=>({ledWall:'w',panel,pixels:(i+1)*20000,chain:'LED 1 / port 6'}))]};
  return {ctx,d};
}
test('Processor packet preserves blank slots, exact crop, custom order and separate power chain',()=>{
  const {ctx,d}=wired();
  const {tiles}=A.processor(ctx,d);
  assert.deepEqual(tiles.map(t=>[t.code,t.label,t.x,t.y,t.circuit]),[['1.6.1','R1 C3',10,88,2],['1.6.2','R1 C1',700,20,1]]);
  assert.match(A.pattern(d,tiles),/width="1920" height="1080".*x="10" y="88"/);
  assert.match(A.pattern(d,tiles,true),/width="600" height="100".*x="400" y="0"/);
});
test('Processor packet withholds stale route, crop or power grouping',()=>{
  const {ctx,d}=wired();
  d.cabinetMap[7]=4;assert.throws(()=>A.processor(ctx,d),/manual cabinet/);
  d.cabinetMap[7]=6;d.cabinetMap[0]=1880;assert.throws(()=>A.processor(ctx,d),/outside/);
  d.cabinetMap[0]=700;d.panelsPerCircuit=2;assert.throws(()=>A.processor(ctx,d),/Power/);
  d.panelsPerCircuit=1;ctx.state.cable.runs.pop();assert.throws(()=>A.processor(ctx,d),/Applied data/);
});
function assign(ctx,key){
  const data=P.state(ctx,true),src=data.services[0];src.cap=100;
  const panel=P.addPanel(data,ctx.uid,src,'PLR-SKB13');
  panel.feed=60;panel.checked=true;
  const branch=panel.branches[0];
  data.assignments.push({id:'a',key,branch:branch.id,qty:1});
  return branch;
}
test('Isolated what-if swaps recalculate feeder, circuit and two-point rig reactions',()=>{
  const d={id:'lx',key:'spot',name:'Spot',category:'Lighting',qty:1,watts:120,massKg:10};
  const truss={id:'rig',key:'truss',name:'Top',category:'Truss',qty:0,rig:{length:10,arcDeg:0,bodyKg:5,chainKg:4,knownKg:28,
    parts:[{sku:'F34',massKg:10,qty:1}],picks:[{station:0},{station:10}],motorWLL:100,start:{x:0,y:0,z:4},end:{x:0,y:10,z:4}}};
  const ctx=scene([d,truss]),branch=assign(ctx,'spot');
  ctx.state.rigging={links:[{id:'lx',rigId:'rig',station:2}],points:[]};
  ctx.state.power.ratings=[{key:d.key,mode:'stockW',input:'120',pf:1}];
  const old=JSON.stringify(ctx);
  const base=A.trial(ctx),next=A.trial(ctx,{key:'spot',name:'Larger',mass:20,watts:480,pf:.8,input:'120'});
  assert.equal(JSON.stringify(ctx),old);
  const rows=A.comparison(base,next);
  const delta=id=>rows.find(x=>x.id===id).delta;
  approx(delta('branch:'+branch.id),4);
  approx(rows.find(x=>x.id.startsWith('service:')&&x.changed).delta,4);
  approx(delta('rig:rig'),10);approx(delta('rig:rig/0'),8);approx(delta('rig:rig/1'),2);
});
test('Panel substitutions preserve breaker IDs, scope, and original panel overrides',()=>{
  const wall={id:'w',key:'panel:x',name:'Wall',qty:2,category:'Video',panelWatts:100,panelPowerFactor:1,circuitVolts:120,
    panelsPerCircuit:2,columns:2,rows:1,panelGrid:[[0,0],[1,0]],supportMode:'flown',flown:true,massKg:5};
  const ctx=scene([wall]),branch=assign(ctx,'led-run:w:1');
  ctx.state.power.led=[{id:'w',size:2,panels:[{id:'C1 R1',watts:140}]}];
  const old=JSON.stringify(ctx),before=A.trial(ctx),after=A.trial(ctx,{key:wall.key,name:'Test model',watts:240,pf:.8,input:'120',mass:6});
  assert.equal(JSON.stringify(ctx),old);
  approx(before.cells.get('branch:'+branch.id).value,2);
  approx(after.cells.get('branch:'+branch.id).value,5);
  approx(after.cells.get('assembly:w').value,12);
  assert.equal(after.state.power.led[0].panels.length,0);
  assert.equal(after.state.power.led[0].confirmed,false);
});

test('Empty room mounts before accessing any controls and can be detached cleanly',()=>{
  const card={innerHTML:''};
  const root={innerHTML:'',querySelector(sel){
    if(!this.innerHTML)return null;
    if(sel==='.dc-card')return card;
    return null;
  }};
  const dispose=A.render(root,scene([]));
  assert.match(root.innerHTML,/Design checks/i);
  assert.match(card.innerHTML,/Place seated sections/);
  assert.equal(typeof root.onclick,'function');
  dispose();assert.equal(root.onclick,null);
});
test('Lift and rotated trolley use their moving body, not the entire stroke height',()=>{
  const actor={id:'lift',key:'scenic:Lift',x:0,y:0,z:0,width:4,height:5,depth:2,
    movingBody:{lift:true,x:0,y:0,z:1.55,width:2,height:.1,depth:4,stroke:5,position:.3,yaw:0}};
  const deck=A.shapes([actor])[0];
  approx(deck.half[2],.05);
  const top=A.box({id:'wall'},{x:0,y:0,z:3},1,1,1);
  const hit=A.sweep([top,deck],'lift','z',-1.5,3.5,0)[0];
  approx(hit.enter,.48);
  const a=A.box({id:'car'},{x:0,y:0,z:0},1,1,1);
  const b=A.box({id:'post'},{x:-3,y:4,z:0},1,1,1);
  assert.equal(A.sweep([a,b],'car','x',0,5,0).length,0);
  approx(A.sweep([a,b],'car',[-.6,.8,0],0,5,0)[0].enter,.75);
});
test('A gap in manual pin numbers is distinct from a reversed or cleared patch',()=>{
  const {ctx,d}=wired();
  d.cabinetMap[8]=5;
  assert.deepEqual(A.processor(ctx,d).tiles.map(r=>r.slot),[1,5]);
  d.cabinetMap[17]=7;
  assert.throws(()=>A.processor(ctx,d),/manual cabinet/);
  d.cabinetMap[7]=d.cabinetMap[8]=d.cabinetMap[16]=d.cabinetMap[17]=0;
  assert.throws(()=>A.processor(ctx,d),/manual cabinet/);
});
