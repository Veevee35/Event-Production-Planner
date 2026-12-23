'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const C=require('../ShowPlanner/cable.js');
const fixture=()=>{
  let count=0;
  const ctx={
    state:{cable:{unit:'m',runs:[],stock:[5,10,20,25,50,100,150]}},
    uid:()=>String(++count),scene:{
      room:{cx:0,cy:0,width:20,depth:30},
      devices:[
        {id:'f',name:'FOH booth',category:'FOH',x:-12,y:0,z:0},
        {id:'s',name:'Main stage',category:'Stage',x:10,y:0,z:1.2},
        {id:'d',name:'Camera',category:'Video',x:5,y:-2,z:4}
      ]
    }
  };
  const r=C.newRun(ctx,C.read(ctx),false);
  ctx.state.cable.runs.push(r);
  return {ctx,r,all:()=>C.compute(C.read(ctx)),path:()=>C.paths(ctx)[0]};
};
function near(value,expect){assert.ok(Math.abs(value-expect)<1e-7,`${value} ≠ ${expect}`);}
test('No implicit pulls before the operator creates a path',()=>{
  const ctx={state:{},scene:{}};
  assert.deepEqual(C.paths(ctx),[]);
  assert.deepEqual(C.requirements(ctx),[]);
  assert.deepEqual(C.issues(ctx),[]);
  assert.deepEqual(ctx.state,{});
});
test('FOH starter follows walls. 3D view, limits and inventory see the same five pulls.',()=>{
  const {ctx}=fixture();
  ctx.state.cable.runs=[C.newRun(ctx,C.read(ctx),true)];
  const [p]=C.paths(ctx);
  assert.equal(p.fromId,'f');assert.equal(p.toId,'s');
  assert.equal(p.points.length,6);
  near(p.points[2].y,-9.55);
  near(p.routeM,.76+9.55+22+9.55+1.2);
  near(p.requiredM,p.routeM*1.1+2);
  assert.equal(C.requirements(ctx).reduce((sum,row)=>sum+row.qty,0),5);
  assert.equal(C.csvRows(ctx).length,4);
  assert.equal(p.cables.length,3);
  assert.equal(p.cables[0].orderedM,50);
  assert.equal(C.issues(ctx).length,0);
});
test('Vertical drops, sloping links, bends, loop allowance and live moves',()=>{
  const {r,all,path,ctx}=fixture();
  near(path().routeM,23.96);
  r.height=8;
  near(path().routeM,7.24+22+6.8);
  r.via=[{x:-12,y:2,z:6}];
  near(path().routeM,7.24+Math.hypot(2,2)+Math.hypot(22,2,2)+6.8);
  r.direct=true;r.via=[];
  near(path().routeM,Math.hypot(22,.44));
  const g=all()[0].g;
  C.insert(r,g,{x:3,y:3,z:1.5});
  C.insert(r,all()[0].g,{x:-6,y:1,z:1});
  assert.deepEqual(r.via.map(p=>p.x),[-6,3]);
  ctx.scene.devices[0].x-=3;
  near(path().routeM,Math.hypot(9,1,.24)+Math.hypot(9,2,.5)+Math.hypot(7,3,.3));
  assert.equal(path().points[0].x,-15);
  ctx.scene.devices[0].x-=2;
  assert.ok(C.issues(ctx).some(t=>/outside/.test(t.message)));
});
test('Moving a dual PTZ riser keeps the crossbar, floor drop and FOH turn attached in both directions',()=>{
  const {r,ctx,path}=fixture();
  const camera=ctx.scene.devices[2];
  r.direct=true;
  r.from={id:'d',dz:-.2};
  r.to={id:'f',dz:.76};
  r.via=[
    {x:5,y:-1.81,z:3.8,follow:'d',dx:0,dy:.19,dz:0},
    {x:5,y:-1.81,z:0,follow:'d',dx:0,dy:.19},
    {x:-12,y:-1.81,z:0,follow:'d',dy:.19},
    {x:-12,y:0,z:0}
  ];
  const before=path().routeM;
  camera.z+=.61;
  near(path().routeM,before+.61);
  camera.x-=1; camera.y+=.4;
  const moved=path();
  near(moved.routeM,before+.61-1-.4);
  const [socket,bar,floor,turn,desk]=moved.points;
  near(bar.z,socket.z); near(bar.y,camera.y+.19); near(bar.x,camera.x);
  near(floor.y,bar.y); near(floor.x,bar.x); near(floor.z,0);
  near(turn.y,bar.y); near(turn.x,desk.x); near(turn.z,0);
  [r.from,r.to]=[r.to,r.from]; r.via.reverse();
  assert.deepEqual(path().points,[...moved.points].reverse());
  assert.equal(r.via.at(-1).z,3.8);
});
test('Confidence display feed follows the rear panel while staying along the stage-right wall',()=>{
  const {r,ctx,path}=fixture();
  Object.assign(ctx.scene.devices[2],{name:'Confidence 1',x:3,y:2,z:0,yaw:90});
  r.direct=true;
  r.from={x:12,y:-9,z:0};
  r.to={id:'d',dx:-.2,dz:.15};
  r.via=[{x:5,y:-9,z:0,follow:'d',dx:0},{x:5,y:-2,z:0,follow:'d',dx:0,dy:0}];
  const [supply,turn,floor,socket]=path().points;
  near(turn.y,supply.y); near(turn.x,socket.x);
  near(floor.x,3); near(floor.y,1.8); near(floor.z,0); near(socket.z,.15);
  near(path().routeM,9+10.8+.15);
});
test('Aligned FOH turns separate cleanly when a tripod moves off center',()=>{
  const {r,ctx,path}=fixture();
  const camera=ctx.scene.devices[2];
  camera.y=0;
  r.direct=true;
  r.from={id:'d'};
  r.to={id:'f',dz:.76};
  r.via=[
    {x:5,y:0,z:0,follow:'d',dx:0,dy:0},
    {x:-12,y:0,z:0,follow:'d',dy:0},
    {x:-12,y:0,z:0}
  ];
  const before=path();
  assert.equal(before.points.length,4);
  camera.y=2.5;
  assert.equal(path().points.length,5);
  near(path().routeM,before.routeM+2.5);
});
test('Disconnected actors and zero-length paths do not invent a pull',()=>{
  const {r,ctx}=fixture();
  ctx.scene.devices.shift();
  assert.equal(C.paths(ctx).length,0);
  assert.deepEqual(C.requirements(ctx),[]);
  assert.match(C.issues(ctx)[0].message,/missing endpoint/);
  r.from={...r.to};
  assert.equal(C.paths(ctx).length,0);
  assert.match(C.issues(ctx)[0].message,/distinct route/);
});
test('Unknown signals, manual override, deployed length and extra leads',()=>{
  const {ctx,r,path}=fixture();
  r.cables=[{profile:'custom',media:'Blue trunk',signal:'Test',qty:4}];
  const c=r.cables[0];
  assert.equal(C.issues(ctx)[0].level,'warn');
  c.limit=45;
  assert.equal(path().cables[0].orderedM,50);
  assert.equal(C.issues(ctx)[0].level,'error');
  c.packed=32;
  assert.deepEqual(C.issues(ctx),[]);
  c.extra=14;
  assert.match(C.issues(ctx)[0].message,/Over length limit/);
  c.extra=13;
  assert.equal(C.issues(ctx)[0].level,'warn');
  c.extra=0;c.packed=20;
  assert.match(C.issues(ctx)[0].message,/Cable too short/);
  c.packed=0;ctx.state.cable.stock=[10];
  assert.match(C.issues(ctx)[0].message,/Source custom/);
  assert.ok(path().cables[0].orderedM>=path().requiredM);
});
test('Physical stock grouped by assembly and quantity, no double count, units do not change keys',()=>{
  const {ctx,r,path}=fixture();
  r.cables=[{profile:'sdi3',qty:2,kgPerM:.1},{profile:'sdihd',qty:3,kgPerM:.1}];
  const order=C.requirements(ctx);
  assert.equal(order.length,1);assert.equal(order[0].qty,5);
  assert.equal(order[0].massKg,5);
  assert.equal(path().cables[1].kgPerM,.1);
  ctx.state.cable.unit='ft';
  assert.deepEqual(C.requirements(ctx),order);
  r.cables[1].packed=60;
  assert.equal(C.requirements(ctx).length,2);
});
test('Projection, issue, CSV and inventory helpers are pure across JSON round trip',()=>{
  const {ctx,r}=fixture();
  r.name='=1+2';r.cables[0].fromPort='-A';r.cables[0].toPort='@B';
  const serialized=JSON.stringify(ctx);
  for(const f of [C.paths,C.issues,C.csvRows,C.requirements])assert.deepEqual(f(ctx),f(JSON.parse(serialized)));
  assert.equal(JSON.stringify(ctx),serialized);
  const [head,row]=C.csvRows(ctx);
  assert.equal(row.length,head.length);assert.equal(row[0],"'=1+2");assert.equal(row[3],"'-A");
  assert.equal(row[4],"'@B");
});
test('Reference profiles use model-specific thresholds and surface unrated cases',()=>{
  const {ctx,r}=fixture();
  assert.ok(C.profiles.length>=25);
  for(const p of C.profiles){
    r.cables=[{profile:p.id,qty:1,packed:p.limit+50}];
    const check=C.issues(ctx)[0];
    assert.equal(check.level,p.limit?'error':'warn',p.id);
    if(p.limit)assert.match(p.url,/^https:/);
  }
});
test('Passive linked segments include all stock lengths and tails, preserving parallel quantities',()=>{
  const {ctx,r,all}=fixture();
  r.cables=[{profile:'cat6',qty:3,channel:'V-01',packed:50}];
  const next=structuredClone(r);next.id='other';next.cables[0].channel='v-01';next.cables[0].extra=1;
  ctx.state.cable.runs.push(next);
  assert.equal(all()[0].lines[0].link,101);
  assert.equal(C.issues(ctx).filter(t=>t.level==='error').length,2);
  assert.equal(C.requirements(ctx)[0].qty,6);
  next.cables[0].packed=35;
  assert.equal(C.issues(ctx).length,0);
  next.cables[0].limit=80;
  assert.equal(C.issues(ctx).filter(t=>t.level==='error').length,2);
  next.cables[0].channel='';
  assert.equal(C.issues(ctx).length,0);
});
test('Template marks an unavailable FOH position for confirmation',()=>{
  const {ctx}=fixture();
  ctx.scene.devices.shift();
  ctx.state.cable.runs=[C.newRun(ctx,C.read(ctx),true)];
  assert.ok(C.issues(ctx).some(i=>i.message.includes('example endpoint')));
  assert.equal(C.paths(ctx)[0].fromId,'');
});

test('Map filters and stacked selection never trim exported lengths or pulls',()=>{
  const {ctx}=fixture(),s=ctx.state.cable;
  const fiber=C.trunk(ctx,C.read(ctx),'opt',8),multi=C.trunk(ctx,C.read(ctx),'loom',12);
  assert.match(multi.cables[0].media,/12-way/);
  s.runs=[fiber,multi];
  assert.deepEqual(C.hits(C.compute(C.read(ctx)),fiber.via[1],.01).map(t=>t.i),[0,1]);
  for(const [hidden,shown] of [[['Fiber'],[multi]],[['profile:loom'],[fiber]],[['Video'],[]]]){
    s.hidden=hidden;
    assert.deepEqual(s.runs.filter(r=>C.visible(r,s.hidden)),shown);
    assert.equal(C.paths(ctx).length,2);
    assert.equal(C.requirements(ctx).length,2);
  }
  ctx.scene.devices[0].y=3;
  assert(C.trunk(ctx,C.read(ctx),'opt',1).via[1].y>0);
});
test('Camera patch fills missing SDI and AC once for each head without replacing a prior lead',()=>{
  const {ctx}=fixture(),s=ctx.state.cable;
  ctx.scene.devices[2].key='camera';
  ctx.scene.devices.push({id:'ptz',key:'ptz-camera',x:-11,y:1,z:2,name:'PTZ'},
    {id:'switch',key:'switcher',x:-12,y:1,z:1,name:'Vision'});
  const existing={id:'old',from:{id:'d'},to:{id:'switch'},cables:[{profile:'sdi12'}]};
  s.runs=[existing];
  const patch=C.patchCameras(ctx,C.read(ctx));
  assert.equal(patch.newRuns.length,3);
  s.ports=patch.newPorts;s.runs.push(...patch.newRuns);
  assert.equal(C.patchCameras(ctx,C.read(ctx)).newRuns.length,0);
  assert.equal(s.runs[0],existing);
  assert.equal(C.paths(ctx).length,4);
});
test('Wall replanning preserves other walls and manually reused sockets',()=>{
  const shared={id:'a',ledWall:'left'},manual={cables:[{fromPortId:shared.id}]};
  const s={ports:[shared,{id:'b',ledWall:'left'}],runs:[manual,{ledWall:'left'},{ledWall:'right'}]};
  C.replaceWall(s,'left',{runs:[{ledWall:'left',id:'replacement'}],ports:[]});
  assert.deepEqual(s.ports,[shared]);
  assert.deepEqual(s.runs,[manual,{ledWall:'right'},{ledWall:'left',id:'replacement'}]);
});
