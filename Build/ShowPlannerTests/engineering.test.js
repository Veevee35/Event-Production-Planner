'use strict';
// All responses, load rows and electrical limits here are synthetic test data.
const test=require('node:test'),assert=require('node:assert/strict');
const E=require('../ShowPlanner/engineering.js'),I=require('../ShowPlanner/inventory.js');
const P=global.TSAVPower=require('../ShowPlanner/power.js');
const C=global.TSAVCable=require('../ShowPlanner/cable.js');
global.TSAVPA=require('../ShowPlanner/pa.js');
let serial=0;
function ctx(devices=[]){
  const ctx={scene:{devices,room:{width:20,depth:20}},state:{engineering:{}},uid:()=>String(++serial)};
  ctx.baseItems=()=>I.collect(ctx,false);ctx.items=()=>I.collect(ctx,true);
  return ctx;
}
const close=(a,b)=>assert.ok(Math.abs(a-b)<1e-6,a+' vs '+b);
const origin={kind:'Measured',source:'Synthetic 2026-12-27'};
const speakers=()=>({id:'a',key:'pa:test',speaker:true,name:'Mains',qty:1,cabinets:[{x:0,y:0,z:1.2,yaw:0,tilt:0}]});
const profile=(id='a')=>({id,key:'pa:test',on:true,...origin,response:'1000,100,90,60,0,0\n2000,95,60,30,-90,0.1',delay:0,gain:0,reference:1});
const listener={eye:1.2,speed:340,threshold:75,venue:0,scenic:0,coherent:true};
const seats={id:'row',seats:[-1,0,0,-2,0,0,-1,1,0]};
const wall={id:'wall',name:'Partition',type:'Wall',x:-1.5,y:0,z:1,dx:.1,dy:3,dz:2,loss:8};
test('On-axis attenuation, frequency response and off-axis -6 dB pattern at seat height',async()=>{
  const room=ctx([speakers(),seats]);room.state.engineering.speakers=[profile()];
  const [a,b,c]=await E.sound(room,E.modelSound(room,1000,listener));
  close(a.level,100);close(b.level,100-20*Math.log10(2));close(c.level,94-20*Math.log10(Math.sqrt(2)));
  const sample=await E.sound(room,E.modelSound(room,2000,listener));
  close(sample[1].level,95-20*Math.log10(2)-.1);
  assert.throws(()=>E.modelSound(room,2500,listener),/frequency/);
});
test('Matched and delayed cabinets separate tone phase from independent SPL and count overlap',async()=>{
  const room=ctx([speakers(),{...speakers(),id:'b'},seats]);room.state.engineering.speakers=[profile(),profile('b')];
  const [a]=await E.sound(room,E.modelSound(room,1000,listener));
  close(a.tone,106.02059991);close(a.sum,103.010299956);assert.equal(a.contributors,2);
  room.state.engineering.speakers[1].delay=.5;
  const [b]=await E.sound(room,E.modelSound(room,1000,listener));
  assert.ok(b.tone<-95);close(b.sum,a.sum);
});
test('Manual wall + venue ray and scenic boxes attenuate only obstructed listeners',async()=>{
  const stage={id:'stage',category:'Stage',width:.5,depth:.1,height:2,x:-1.8,y:0,z:0};
  const room=ctx([speakers(),seats,stage]);room.state.engineering.speakers=[profile()];
  room.state.engineering.zones=[wall];
  room.venueTrace=async({eyes})=>{assert.equal(eyes.length,3);return {parts:1,hits:[1,.64,1]}};
  const model=E.modelSound(room,1000,{...listener,scenic:10,venue:5});
  const [a,b]=await E.sound(room,model,true);
  close(a.level,100);close(b.level,100-20*Math.log10(2)-23);assert.equal(b.blocked,1);
  room.venueTrace=async()=>({parts:0});
  await assert.rejects(E.sound(room,model,true),/Venue trace unavailable/);
});
test('Missing references, invalid input and changed models are distinct from estimated data',()=>{
  const room=ctx([speakers()]);
  assert.throws(()=>E.sourceProfile({...profile(),source:''}),/Identify/);
  assert.throws(()=>E.sourceProfile({...profile(),response:'1000,90,50'}),/Each response/);
  room.state.engineering.speakers=[{...profile(),key:'other'}];
  assert.match(E.issues(room)[0].message,/equipment change/);
});
test('Distributed loading, unsorted continuous supports and inset point loads balance statics',()=>{
  const udl=[{a:0,b:10,q:10}];
  const r=E.beam(10,[0,10],[],udl);
  close(r.peak,125);close(r.station,5);
  const t=E.beam(10,[10,0,5],[],udl);
  t.reactions.forEach((n,i)=>close(n,[18.75,18.75,62.5][i]));
  close(t.peak,-31.25);
  const point=E.beam(10,[1,9],[{x:3,m:80}]);close(point.reactions[0],60);close(point.peak,120);
  const uplift=E.beam(10,[2,8],[{x:0,m:60}]);close(uplift.reactions[1],-20);
  assert.throws(()=>E.beam(10,[1,1],[]),/distinct/);
});
const rig=()=>({id:'rig',key:'f34',name:'Main truss',qty:0,category:'Truss',rig:{
  parts:[{massKg:10,qty:4}],length:10,bodyKg:6,chainKg:4,extraKg:0,motorWLL:100,picks:[{station:0},{station:10}],
  start:{x:0,y:-5,z:5},end:{x:0,y:5,z:5}}});
test('Manufacturer comparison requires exact support geometry, carries leg loads and flags changed picks',()=>{
  const room=ctx([rig()]),t=require('../ShowPlanner/rigging.js').analyze(room).rigs[0];
  const config={id:'rig',name:'Main',...origin,span:10,table:'UDL',rating:9,strips:'0,10,10',angle:30,leg:75,basis:t.basis};
  const r=E.rigStudy(t,config);
  close(r.sum,140);close(r.checks[0].support,80);close(r.checks[0].leg.tension,80);
  assert.equal(r.warnings.length,3);
  assert.match(E.rigStudy(t,{...config,span:11}).comparison,/No match/);
  assert.match(E.rigStudy(t,{...config,strips:'0,5,10'}).comparison,/No match/);
  room.state.engineering.rigs=[config];
  assert.ok(E.issues(room).some(x=>x.message.includes('row exceeded')));
  room.scene.devices[0].rig.picks.push({station:5});
  assert.ok(E.issues(room).some(x=>x.message.includes('changed')));
});
const circuit={valid:true,child:null,ref:{poles:1},amps:12,volts:120,limit:20,members:[]};
const cable={...origin,run:'',length:50,resistance:3,reactance:0,pf:1,upstream:0,limit:18,connector:10,maxDrop:2.5,factor:5,duration:10,surge:55};
test('Drop includes return path, upstream loss, connector cap, inrush and balanced three-phase impedance',()=>{
  const r=E.electric(circuit,cable);
  close(r.drop,3.6);close(r.pct,3);close(r.pulse,60);assert.equal(r.warnings.length,3);
  const s=E.electric({...circuit,ref:{poles:3}},{...cable,pf:.8,reactance:1,upstream:1});
  close(s.total,1+Math.sqrt(3)*12*50*3/1000);
  const c=E.electric(circuit,{...cable,run:'AC'},[{id:'AC',requiredM:10,cables:[{profile:'true1',orderedM:20}]}]);
  close(c.length,20);
  assert.throws(()=>E.electric(circuit,{...cable,run:'disconnected'}),/removed/);
  assert.throws(()=>E.electric({...circuit,valid:false},cable),/valid final/);
});
test('Live branch and evidence inputs recheck without a catalog or source model metadata',()=>{
  const room=ctx([{id:'1',key:'light',name:'Show light',category:'Lighting',powered:true,qty:1,va:1440}]);
  const data=P.state(room,true),src=data.services[0];src.cap=100;
  const panel=P.addPanel(data,room.uid,src,'PLR-SKB13');panel.feed=60;panel.checked=true;
  const branch=panel.branches[0].id;
  data.ratings=[{key:'light',mode:'stock',input:'120'}];
  data.assignments=[{id:'assignment',key:'light',qty:1,branch}];
  const record=E.catalog(room)[0];
  room.state.engineering={circuits:[{...cable,id:branch}],notes:[{...record,...origin}]};
  const check=E.issues(room);
  assert.ok(check.some(t=>t.message.includes('Inrush')),JSON.stringify(check));
  assert.match(E.evidence(room,'light','va',1440),/^Measured/);
  room.scene.devices[0].va=1500;
  assert.match(E.evidence(room,'light','va',1500),/Changed/);
  assert.ok(E.issues(room).some(t=>t.message.includes('changed or removed')));
});
const run=()=>({id:'r',name:'FOH',from:{x:-4,y:0,z:1},to:{x:4,y:0,z:1},via:[],height:0,direct:false,cables:[{profile:'cat6',qty:1,crewIds:['VID-001']}]});
const settings={id:'r',height:0,clearance:.2,separation:0,loop:1,slack:10,turn:1,scene:false,perimeter:false};
test('Route preview avoids barriers, keeps stable identities, models drops, loops and stock',()=>{
  const room=ctx();room.state.cable={runs:[run()]};room.state.engineering.zones=[wall];
  const s=JSON.stringify(room.state),plan=E.route(room,settings);
  assert.equal(s,JSON.stringify(room.state));
  close(plan.preview.g.route,8+3.4+2);
  close(plan.preview.g.need,13.4*1.1+2);
  E.applyRoute(room,settings,plan);
  assert.deepEqual(room.state.cable.runs[0].cables,run().cables);
  assert.equal(C.paths(room)[0].points.length,plan.preview.g.points.length);
  assert.throws(()=>E.applyRoute(room,settings,plan),/changed/);
});
test('Power separation blocks a crossing until raised while an optional tray can attract a longer route',()=>{
  const room=ctx();room.state.cable={runs:[run(),{...run(),id:'ac',name:'AC',from:{x:0,y:-10,z:0},to:{x:0,y:10,z:0},cables:[{profile:'ac',qty:1}]}]};
  const cfg={...settings,separation:.5};
  assert.throws(()=>E.route(room,cfg),/No route/);
  close(E.route(room,{...cfg,height:1}).preview.g.route,8);
  room.state.engineering.zones=[{...wall,type:'Tray',x:0,y:1,dx:9,dy:.5,loss:0}];
  const p=E.route(room,{...settings,turn:.2});
  assert.ok(p.path.some(v=>v.y===1));
  room.state.engineering.zones=[{...wall,x:-4}];
  assert.throws(()=>E.route(room,settings),/drop/);
});
test('Engineering is optional on legacy room plans and rejects stale/non-finite inputs',()=>{
  const room=ctx();delete room.state.engineering;
  assert.deepEqual(E.issues(room),[]);assert.deepEqual(room.state,{});
  assert.throws(()=>E.validZone({...wall,dz:NaN}),/dimensions/);
  assert.throws(()=>E.bridle(10,0),/angle/);
});
test('Refresh checks a new power crossing against approved signal routing without mutating Operations',()=>{
  const room=ctx();room.state.cable={runs:[run()]};
  const cfg={...settings,separation:.3,name:'FOH'};
  const approved=E.applyRoute(room,cfg,E.route(room,cfg));
  const g=approved.preview.g;
  room.state.engineering.routes=[{...cfg,basis:JSON.stringify([g.points,g.need,[]])}];
  room.state.engineering.notes=[{id:'missing',name:'Light',unit:'VA',value:60,...origin}];
  const base=JSON.stringify(room.state);
  assert.equal(E.issues(room).length,1);
  assert.equal(JSON.stringify(room.state),base);
  room.state.cable.runs.push({...run(),id:'power',name:'New power',from:{x:0,y:-2,z:0},to:{x:0,y:2,z:0},cables:[{profile:'true1',qty:1}]});
  assert.ok(E.issues(room).some(t=>t.message.includes('intersects New power')));
});
