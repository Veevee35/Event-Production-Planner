'use strict';
const test=require('node:test'),assert=require('node:assert/strict');
const Fleet=require('../ShowPlanner/fleet.js');
const Tape=require('../ShowPlanner/thermal.js');
const Truck=require('../ShowPlanner/truck.js');
const QR=require('../ShowPlanner/crew-qr.js');
const venue=()=>({
  name:'Studio & live',id:'show',events:['e1','e2','return'].map(id=>({id,type:'truck',title:id==='return'?'Return run':'Truck run',
    vehicle:id.toUpperCase(),start:id==='return'?'2027-01-03T06:00':'2027-01-01T06:00',end:id==='return'?'2027-01-03T07:00':'2027-01-01T07:00'})),
  production:{imperial:true,cases:[1,2,3].map(n=>({key:'c'+n,id:'C-0'+n,name:'Case '+n,tag:n,mass:60,known:true,dimensions:[80,60,60],
    contents:[{name:'Unit '+n,qty:n}],destination:'Stage',wave:n})),cables:[
    {id:'VID-001',from:'FOH',to:'Projector',fromPort:'A',toPort:'B',department:'Video',fingerprint:'leg-1',signal:'SDI',packed:10},
    {id:'LGT-101',from:'Port 1',to:'Fixture 1',department:'Lighting',fingerprint:'leg-2',signal:'DMX'}]},
  fleet:{loads:['e1','e2','return'].map(event=>({event,dir:event==='return'?'back':'out',vehicle:event.toUpperCase(),keys:[],
    v:{length:180,width:100,height:110,doorW:100,doorH:105,payload:120}}))}
});
test('Distribution respects independent departure limits and one assignment per leg',()=>{
  const s=venue();
  assert.equal(Fleet.distribute(s,'out'),3);
  assert.equal(Fleet.distribute(s,'out'),0);
  let a=Fleet.analyze(s);
  assert.deepEqual(a.trips.map(t=>t.plan.placed.length),[2,1,0]);
  assert.equal(a.free.back.length,3);
  const [first]=a.trips[0].keys;
  Fleet.assign(s,[first],'e2','out');
  Fleet.assign(s,[first],'return','back');
  a=Fleet.analyze(s);
  assert.equal(a.trips[0].keys.includes(first),false);
  assert.equal(a.trips[1].keys.includes(first),true);
  assert.equal(a.trips[2].keys.includes(first),true);
  assert.throws(()=>Fleet.assign(s,[first],'return','out'));
  assert.throws(()=>Fleet.assign(s,['unknown'],'e2','out'));
  for(const t of a.trips)assert.deepEqual(Truck.validate(t.v,t.plan),[]);
  Fleet.validate({shows:[s]});
  const mirror=JSON.parse(JSON.stringify(s));
  assert.deepEqual(Fleet.mobile({},mirror),Fleet.mobile({},s));
});
test('Truck removal returns cases to their pool and changing a vehicle requires confirmation',()=>{
  const s=venue();
  s.events[1].vehicle='Replacement trailer';
  assert.equal(Fleet.distribute(s,'out'),2);
  Fleet.assign(s,['c3'],'e2','out');
  assert(Fleet.issues({},s).some(x=>x.includes('Confirm actual')));
  s.events=s.events.slice(1);
  assert.equal(Fleet.analyze(s).free.out.length,2);
  Fleet.assign(s,['c1'],'e2','out');
  Fleet.validate({shows:[s]});
  assert.equal(s.fleet.loads.some(l=>l.event==='e1'),false);
  s.production.cases=s.production.cases.filter(c=>c.key!=='c3');
  assert(Fleet.issues({},s).some(x=>x.includes('missing from the design')));
});
test('Truck sheets list only the selected departure, include blockers and identify overflow',()=>{
  const s=venue();
  s.events[0].location='<a href="bad">Trailer';
  s.production.cases[0].dimensions=[80,104,80];
  Fleet.assign(s,['c1','c2'],'e1','out');Fleet.assign(s,['c3'],'e2','out');
  const [t]=Fleet.analyze(s).trips;
  assert.equal(t.plan.rejected[0].reason,'Too wide for door');
  const html=Fleet.print(s,t);
  assert.match(html,/Case 1/);assert.match(html,/Case 2/);assert.doesNotMatch(html,/Case 3|<a href/);
  assert.match(html,/&lt;a href/);assert.match(html,/OFF · Too wide for door/);assert.match(html,/<svg/);
  const rows=Fleet.report(t);
  assert.equal(rows.length,3);assert(rows.every(r=>r.length===rows[0].length));
  assert.equal(rows[1][0],'Outbound');assert.equal(rows[1][1],'E1');
  const mobile=Fleet.mobile({},s);
  assert.equal(mobile.trips[0].cases[0].contents,'2 × Unit 2');
  assert.equal(mobile.trips[1].cases[0].id,'C-03');
  assert.match(mobile.trips[0].cases[1].status,/^OFF/);
  Fleet.assign(s,['c1','c2','c3'],'e1','out');
  s.production.cases[0].dimensions=[80,60,60];
  assert.equal(Fleet.analyze(s).trips[0].plan.rejected[0].reason,'Payload exceeded');
});
test('Truck stack limits and original case orientation survive the design snapshot',()=>{
  const s=venue();
  const v=s.fleet.loads[0].v;
  Object.assign(v,{length:80,height:140,doorH:130,doorW:60});
  s.production.truck={cases:[{id:'c1',rotate:true,length:60,width:80,accepts:'any',top:80},{id:'c2'}]};
  Fleet.assign(s,['c1','c2'],'e1','out');
  const [t]=Fleet.analyze(s).trips;
  assert.equal(t.plan.placed.length,2);assert(t.plan.placed[0].turned);
  assert.equal(t.plan.placed[1].tier,2);
  assert.match(Fleet.print(s,t),/Tier 2/);
  s.production.truck.cases[0].top=20;
  assert.equal(Fleet.analyze(s).trips[0].plan.placed.length,1);
});
test('QRs and digital checks are tied to the specific booking, cable and physical leg',()=>{
  const s=venue(),[line,other]=Tape.rows(s);
  assert.equal(QR.matrix(line.qrA).length,21);assert.notEqual(line.qrA,line.qrB);
  assert.notEqual(other.qrA,line.qrA);assert.equal(Tape.resolve([line],line.qrB.toLowerCase()).end,'B');
  assert.throws(()=>Fleet.recordTest(s,line.id,'Pass','   ',''));
  assert.throws(()=>Fleet.recordTest(s,line.id,'Green','BT',''));
  Fleet.recordTest(s,line.qrB,'Fault','BT','Broken');
  assert.match(Tape.issues(s).join(' '),/faults/);assert.equal(Tape.rows(s)[0].end,'B');
  Fleet.recordTest(s,line.id,'Pass','BT','Replaced');
  assert.equal(Tape.rows(s)[0].status,'Pass');assert.equal(s.fleet.checks.length,1);
  s.production.cables.reverse();
  assert.equal(Tape.rows(s)[1].status,'Pass');
  s.production.cables[1].fingerprint='leg-3';
  assert.throws(()=>Fleet.recordTest(s,line.qrA,'Pass','BT','Replacement'));
  assert.equal(Tape.rows(s)[1].status,'Pending');
  assert.throws(()=>Tape.resolve(Tape.rows({...venue(),id:'other'}),line.qrA));
  Fleet.validate({shows:[s]});
});
test('Physical label size, paired ends, copy count, escaped text and print limits',()=>{
  const s=venue();
  s.production.cables[0].from='<script>';
  const list=Tape.rows(s),html=Tape.print(s,list,{width:25.4,length:76.2,margin:2,copies:2});
  assert.match(html,/@page\{size:76\.2mm 25\.4mm;margin:0/);
  assert.equal((html.match(/class="fl-label"/g)||[]).length,8);
  assert.equal((html.match(/width="76.2mm" height="25.4mm"/g)||[]).length,8);
  assert.match(html,/VID-001  \/  A/);assert.match(html,/VID-001  \/  B/);
  assert(html.includes(list[0].qrA));assert(html.includes(list[0].qrB));
  assert.match(html,/&lt;script&gt;/);assert.doesNotMatch(html,/<script>/);
  assert.throws(()=>Tape.print(s,list,{length:38}));assert.throws(()=>Tape.print(s,list,{copies:1.5}));
  assert.throws(()=>Tape.print(s,list,{width:12,margin:2}));assert.throws(()=>Tape.print(s,Array(501).fill(list[0])));
  assert.equal(Tape.report(list).length,3);
});
test('Reject ambiguous saved assignments and malformed limits before replacing good data',()=>{
  let s=venue();s.fleet.loads[0].keys=['c1'];s.fleet.loads[1].keys=['c1'];assert.throws(()=>Fleet.validate({shows:[s]}));
  s=venue();s.fleet.loads[1].v.payload=0;assert.throws(()=>Fleet.validate({shows:[s]}));
  s=venue();s.fleet.loads[0].v.doorW=101;assert.throws(()=>Fleet.validate({shows:[s]}));
  s=venue();s.fleet.printer={length:'bad'};assert.throws(()=>Fleet.validate({shows:[s]}));
  s=venue();s.fleet.lines=[{id:'vid-001'}];assert.throws(()=>Fleet.validate({shows:[s]}));
});
test('A failed field batch never records a partial line check',()=>{
  const s=venue(),[a,b]=Tape.rows(s),first={input:a.qrA,status:'Pass',initials:'BT'};
  assert.throws(()=>Fleet.recordBatch(s,[first,{...first,input:'Unknown'}]));
  assert.throws(()=>Fleet.recordBatch(s,[first,{...first,input:a.qrB}]));
  assert.equal(s.fleet.checks,undefined);
  Fleet.recordBatch(s,[first,{...first,input:b.qrB,status:'Fault',notes:'Replace'}]);
  assert.deepEqual(Tape.rows(s).map(r=>[r.status,r.end]),[['Pass','A'],['Fault','B']]);
});
const axleSetup=patch=>({frontX:-40,rearX:120,emptyFront:200,emptyRear:200,limitFront:300,limitRear:300,gross:550,balance:false,...patch});
const loadRule=(key,patch)=>({key,dir:'out',group:'',allow:'',destination:'Stage',floor:false,accepts:'none',top:null,wave:1,...patch});
test('Static axle reactions include tare, signed positions, rear overhang and uniform footprint shares',()=>{
  const v={length:200,width:100,axles:axleSetup()};
  const c={length:80,width:40,height:40,x:0,y:30,z:20,known:true,mass:80};
  let d=Fleet.distribution(v,[c]);
  assert.deepEqual(d.loads,{front:240,rear:240,gross:480});
  assert.deepEqual(d.center,[40,50,40]);
  assert.deepEqual([d.nose,d.tail,d.left,d.right],[80,0,40,40]);
  d=Fleet.distribution(v,[{...c,x:120,y:60}]);
  assert.deepEqual(d.loads,{front:180,rear:300,gross:480});
  assert.deepEqual([d.nose,d.tail,d.left,d.right],[0,80,80,0]);
  assert.deepEqual(d.issues,[]);
  v.axles.gross=475;v.axles.limitRear=299;
  d=Fleet.distribution(v,[{...c,x:120}]);assert.equal(d.issues.length,2);
  d=Fleet.distribution(v,[]);assert.equal(d.center,null);assert.equal(d.loads.gross,400);
});
test('Automatic balance translates entire stacked loads within deck bounds and updates manifest, print and mobile',()=>{
  const s=venue(),v=s.fleet.loads[0].v;
  Object.assign(v,{height:140,axles:axleSetup({frontX:0,rearX:180,balance:true})});
  s.production.truck={cases:[{id:'c1',accepts:'any',top:100}]};
  s.production.cases[0].wave=3;
  Fleet.assign(s,['c1','c2'],'e1','out');
  let t=Fleet.analyze(s).trips[0];
  assert(Math.abs(t.balance.center[0]-90)<1e-6);
  assert.deepEqual(t.balance.center.slice(1),[50,60]);
  assert.deepEqual(t.balance.loads,{front:260,rear:260,gross:520});
  assert.equal(t.plan.placed[1].base,t.plan.placed[0]);
  assert.deepEqual(Truck.validate(v,t.plan),[]);
  assert.equal(t.plan.placed[1].unload,1);
  const m=Fleet.mobile({},s).trips[0].cases;
  assert.equal(m[1].unload,1);assert.match(m[0].stack,/Lid/);
  const [header,row]=Fleet.report(t);
  assert.match(row[header.indexOf('Front axle / rating')],/lb/);
  assert.match(Fleet.print(s,t),/Suggested unload sequence/);
  v.axles.balance=false;
  t=Fleet.analyze(s).trips[0];assert.deepEqual(t.balance.center,[40,30,60]);
  assert.ok(t.balance.loads.front>t.balance.loads.rear);
  s.events[0].vehicle='Changed';
  assert.equal(Fleet.analyze(s).trips[0].balance.loads,undefined);
});
test('Axle checks reject malformed measurements and keep new cases off overloaded trucks',()=>{
  for(const bad of [{rearX:-40},{emptyFront:0},{balance:'yes'},{limitRear:null},{gross:NaN}]){
    const s=venue();s.fleet.loads[0].v.axles=axleSetup(bad);
    assert.throws(()=>Fleet.validate({shows:[s]}));
  }
  const s=venue();s.fleet.loads[0].v.axles=axleSetup({gross:450});
  assert.equal(Fleet.distribute(s,'out'),2);
  assert.equal(s.fleet.loads[0].keys.length,0);
  Fleet.assign(s,['c1'],'e1','out');
  assert(Fleet.issues({},s).some(x=>x.includes('Gross weight')));
  s.production.cases[0].known=false;
  assert(Fleet.issues({},s).some(x=>x.includes('estimate incomplete')));
});
test('Unloading a rear overhang can overload the front axle between stops',()=>{
  const s=venue(),v=s.fleet.loads[0].v;
  v.axles=axleSetup({rearX:80,limitFront:210,limitRear:500});
  Fleet.assign(s,['c1','c2'],'e1','out');
  const t=Fleet.analyze(s).trips[0];
  assert.equal(t.balance.loads.front,200);
  assert.equal(t.balance.stops[0].loads.front,220);
  assert.deepEqual(t.balance.issues,[]);
  assert.match(t.issues.join(' '),/After unloading C-01 .*Front axle/);
  assert.match(Fleet.print(s,t),/Remaining axle loads between drops/);
});
test('Per-leg case rules respect a refreshed physical limit, independent return loads and wave blockers',()=>{
  const s=venue(),v=s.fleet.loads[0].v;
  Object.assign(v,{length:80,height:140});
  s.production.truck={cases:[{id:'c1',group:'Audio',accepts:'same',top:80},{id:'c2',group:'Audio'}]};
  Fleet.assign(s,['c1','c2'],'e1','out');
  s.fleet.rules=[loadRule('c1',{wave:4,accepts:'same',group:'Audio',top:120,destination:'Dock'}),loadRule('c2',{wave:2})];
  Fleet.validate({shows:[s]});
  let a=Fleet.analyze(s);
  assert.equal(a.legs.out[0].top,80);
  assert.equal(a.legs.out[0].accepts,'same');
  assert.equal(a.legs.out[0].destination,'Dock');
  assert.equal(a.legs.back[0].destination,'Stage');
  assert.equal(a.trips[0].plan.placed.length,2);
  assert.equal(a.trips[0].plan.blocks.length,0);
  s.fleet.rules[0].wave=1;
  const t=Fleet.analyze(s).trips[0];
  assert.equal(t.plan.blocks.length,1);
  assert.equal(t.manifest[0].blocked,'C-02');
  assert.equal(t.manifest[0].unload,2);
  s.production.truck.cases[0].top=50;
  assert.equal(Fleet.analyze(s).trips[0].plan.placed.length,1);
  s.production.truck.cases[0].top=80;
  s.production.truck.cases[0].accepts='any';
  assert.equal(Fleet.analyze(s).legs.out[0].accepts,'none');
  s.production.truck.cases[0].accepts='same';
  s.fleet.rules[1].floor=true;
  assert.equal(Fleet.analyze(s).trips[0].plan.placed.length,1);
  s.fleet.rules.push(loadRule('c1'));
  assert.throws(()=>Fleet.validate({shows:[s]}));
});
test('Extra cases support group allow lists and independent lid capacity',()=>{
  const s=venue();
  s.fleet.extras=s.production.cases.splice(0,2);
  const v=s.fleet.loads[0].v;
  Object.assign(v,{length:80,height:140});
  s.fleet.rules=[loadRule('c1',{accepts:'list',allow:'Rigging, Audio',top:60,wave:2}),loadRule('c2',{group:'Audio'})];
  Fleet.assign(s,['c1','c2'],'e1','out');
  Fleet.validate({shows:[s]});
  assert.equal(Fleet.analyze(s).trips[0].plan.placed.length,2);
  s.fleet.rules[0].allow='Video';
  assert.equal(Fleet.analyze(s).trips[0].plan.placed.length,1);
  s.fleet.rules[0].allow='';
  assert.throws(()=>Fleet.validate({shows:[s]}));
});
