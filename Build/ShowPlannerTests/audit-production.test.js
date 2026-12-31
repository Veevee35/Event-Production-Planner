'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const I=global.TSAVInventory=require('../ShowPlanner/inventory.js');
const C=global.TSAVCable=require('../ShowPlanner/cable.js');
const P=global.TSAVPower=require('../ShowPlanner/power.js');
const PA=global.TSAVPA=require('../ShowPlanner/pa.js');
const T=require('../ShowPlanner/truck.js');
const R=require('../ShowPlanner/rigging.js');
const B=require('../ShowPlanner/booking.js');
require('../ShowPlanner/crew.js');
const Ops=require('../ShowPlanner/operations.js');
const Tools=require('../ShowPlanner/production-tools.js');
const Assets=require('../ShowPlanner/assets.js');

function context(devices, state={}) {
  let seq=0;
  const ctx={scene:{devices,imperial:false},state,uid:()=>String(++seq)};
  ctx.baseItems=()=>I.collect(ctx,false);
  ctx.items=()=>I.collect(ctx,true);
  return ctx;
}
const sum=(items,fn)=>items.reduce((n,item)=>n+fn(item),0);
function close(a,b) {
  assert.ok(Math.abs(a-b)<1e-7, 'Expected '+b+', got '+a);
}

test('Truck pack respects native estimated weights and permits stacking only after a measured gross is supplied', () => {
  // Native Audio and F34 equipment expose "estimated" in the scene.
  const speaker={id:'hang',name:'Array',key:'pa:box',category:'Audio',qty:1,speaker:true,estimated:true,massKg:20};
  const base={...T.newCase(),id:'base',length:60,width:60,height:48,floor:true,top:100,accepts:'any',tare:30};
  const top={...T.newCase(),id:'loaded',length:50,width:50,height:50,tare:10,contents:[{id:speaker.key,qty:1}]};
  const vehicle={length:60,width:60,height:150,doorW:60,doorH:125,payload:500};
  const ctx=context([speaker],{truck:{custom:true,vehicle,cases:[base,top]}});
  assert.equal(ctx.items()[0].estimated,true);
  const initial=T.analyze(ctx);
  top.gross=35;
  const verified=T.analyze(ctx);
  assert.equal(verified.plan.placed.length,2);
  assert.equal(verified.unknownCases,0);
  assert.equal(verified.plan.mass,65);
  assert.deepEqual([initial.unknownCases,initial.plan.placed.length],[1,1],
    'Without a measured gross the estimated case should stay off the lid and be flagged for weighing');
});

test('Forty truck packs preserve case identity, payload, containment, non-overlap and ancestor lid weights', () => {
  let seed=4489;
  const random=n=>(seed=(Math.imul(1664525,seed)+1013904223)>>>0)%n;
  const vehicle={length:360,width:160,height:165,doorW:126,doorH:140,payload:720};
  for (let trial=0;trial<40;trial++) {
    const cases=Array.from({length:24},(_,i)=>({...T.newCase(),id:'box'+i,
      length:45+random(120),width:30+random(106),height:25+random(120),
      floor:i%7===0,rotate:i%3!==0,top:110,accepts:'any',tare:15+random(65),wave:1+random(4)}));
    const ctx=context([],{inventory:{list:[]},truck:{custom:true,vehicle,cases}});
    const snapshot=structuredClone(ctx.state);
    const {plan,full}=T.analyze(ctx);
    assert.deepEqual(ctx.state,snapshot);
    const {placed,rejected}=plan;
    assert.deepEqual([...placed,...rejected].map(c=>c.id).sort(),cases.map(c=>c.id).sort());
    assert.equal(full,sum(cases,c=>c.tare));
    assert.equal(plan.mass,sum(placed,c=>c.mass));
    assert.ok(plan.mass<=vehicle.payload);
    const above=new Map();
    for (const [i,c] of placed.entries()) {
      assert.ok(c.x>=0 && c.x+c.length<=vehicle.length && c.y>=0 && c.y+c.width<=vehicle.width);
      assert.ok(c.z>=0 && c.z+c.height<=vehicle.height && c.width<=vehicle.doorW && c.height<=vehicle.doorH);
      if (!c.base) assert.equal(c.z,0);
      else {
        assert.ok(!c.floor && c.base.order<c.order && c.base.z+c.base.height===c.z);
        assert.ok(c.x>=c.base.x && c.y>=c.base.y);
        assert.ok(c.x+c.length<=c.base.x+c.base.length && c.y+c.width<=c.base.y+c.base.width);
        for (let parent=c.base;parent;parent=parent.base) above.set(parent,(above.get(parent)||0)+c.mass);
      }
      for (const p of placed.slice(0,i)) {
        assert.ok(c.x+c.length<=p.x || p.x+p.length<=c.x || c.y+c.width<=p.y ||
          p.y+p.width<=c.y || c.z+c.height<=p.z || p.z+p.height<=c.z,'Overlap in trial '+trial);
      }
    }
    for (const c of placed) {
      assert.equal(c.above,above.get(c)||0);
      assert.ok(c.above<=c.top);
    }
  }
});

test('Room CSV import enforces the same owned, reserved and service totals as the warehouse', () => {
  const ctx=context([],{inventory:{list:[{key:'camera',name:'Camera',owned:6,reserved:3,service:2}]}});
  const snapshot=structuredClone(ctx.state);
  const csv='key,owned\ncamera,4';
  assert.throws(()=>B.readStock({stock:ctx.state.inventory.list},csv),/holds|repair/i);
  assert.throws(()=>I.importRows(ctx,csv), 'Cannot reduce owned below reserved plus service via room CSV');
  assert.deepEqual(ctx.state,snapshot);
});

test('Room CSV round trips 100 distinct products across units, quoted labels, stock codes and existing reservations', () => {
  const list=Array.from({length:100},(_,n)=>({
    key:'kit:'+n,name:'Camera, "set" '+n,stockId:String(n).padStart(5,'0'),
    massKg:(n+1)*0.0625,owned:n+5,reserved:1,service:1,extra:n+1,ordered:n,
    notes:'Location A\nShelf '+n
  }));
  const ctx=context([],{inventory:{list}});
  ctx.scene.imperial=true;
  let csv;
  ctx.csv=(_,rows)=>{csv=rows.map(row=>row.map(v=>'"'+String(v).replaceAll('"','""')+'"').join(',')).join('\r\n')};
  I.exportItems(ctx,true);
  assert.ok(csv.includes('"massLb"'));
  ctx.scene.imperial=false;
  const rows=I.importRows(ctx,csv);
  assert.equal(rows.length,list.length);
  const source=new Map(list.map(r=>[r.key,r]));
  for (const row of rows) {
    const original=source.get(row.key);
    close(row.massKg,original.massKg);
    for (const field of ['name','stockId','owned','reserved','service','extra','ordered','notes']) {
      assert.equal(row[field],original[field]);
    }
    source.delete(row.key);
  }
  assert.equal(source.size,0);
});

test('Straight truss reactions conserve mass and moment through 121 light moves and both pickup orientations', () => {
  const beam={id:'beam',key:'run',name:'Front',category:'Truss',qty:0,rig:{
    length:12,parts:[{qty:4,massKg:15}],centerM:5,bodyKg:12,chainKg:5,extraKg:8,motorWLL:200
  }};
  const fixture={id:'fixture',key:'light:1',name:'Spot',category:'Lighting',qty:6,massKg:12};
  const link={id:'fixture',rigId:'beam',extra:3};
  const ctx=context([beam,fixture],{rigging:{links:[link],points:[]}});
  for (const positions of [[1,11],[11,1]]) {
    beam.rig.picks=positions.map(station=>({station}));
    for (let n=0;n<=120;n++) {
      link.station=n/10;
      const run=R.analyze(ctx).rigs[0];
      assert.equal(run.solved,true);
      close(sum(run.picks,p=>p.reaction),60+8+75);
      close(sum(run.picks,p=>p.support),60+8+75+34);
      close(sum(run.picks,p=>p.p.station*p.reaction),60*5+8*6+75*link.station);
    }
  }
});

test('A real cable path split between PA and rigging contributes exactly once while inventory pulls the stock length', () => {
  const hang={id:'hang',key:'pa:box',name:'PA',category:'Audio',qty:4,speaker:true,flown:true,massKg:22,x:12,y:0,z:0};
  const beam={id:'beam',key:'run',name:'Truss',category:'Truss',qty:0,rig:{
    length:10,parts:[{qty:1,massKg:32}],bodyKg:12,chainKg:6,motorWLL:200,picks:[{station:0},{station:10}]
  }};
  const route={id:'feed',name:'Signal',direct:true,from:{x:0,y:0,z:0},to:{id:hang.id},
    via:[],slack:0,loop:0,cables:[{profile:'dmx',qty:2,kgPerM:0.25}]};
  const shares={feed:0}, cableLink={id:'route:feed',rigId:'beam',station:5};
  const ctx=context([hang,beam],{
    pa:[{id:hang.id,hardware:8,tail:0,jump:0,shares}],
    rigging:{points:[],links:[{id:hang.id,rigId:'beam',station:3},cableLink]},
    cable:{runs:[route],stock:[10,15,20]}
  });
  const path=C.paths(ctx)[0];
  assert.equal(path.requiredM,12);
  assert.equal(path.cables[0].orderedM,15);
  const stock=ctx.items().find(i=>i.category==='Cable');
  assert.equal(stock.qty,2);
  assert.equal(stock.massKg,15*0.25);
  for (let part=0;part<=100;part+=5) {
    shares.feed=part;
    cableLink.share=100-part;
    close(PA.loads(ctx)[0].cable,6*part/100);
    const run=R.analyze(ctx).rigs[0];
    close(run.load,32+4*22+8+6);
    close(sum(run.items,i=>i.cable),6);
  }
  cableLink.share=1;
  assert.ok(R.issues(ctx).some(i=>i.level==='error' && i.message.includes('100%')));
  ctx.scene.devices=[beam];
  assert.equal(C.paths(ctx).length,0);
  assert.equal(ctx.items().some(i=>i.category==='Cable'),false);
  assert.equal(R.analyze(ctx).orphans.length,2);
});

test('LED groups auto-patch independently and preserve total power, phase draw and inventory across 24 wall sizes', () => {
  for (let qty=1;qty<=24;qty++) {
    const wall={id:'main',key:'panel:500',name:'LED',category:'Video',qty,columns:6,rows:Math.ceil(qty/6),
      panelWatts:180,panelPowerFactor:0.9,circuitVolts:120,panelsPerCircuit:4,panelPowerConfirmed:true,
      panelGrid:Array.from({length:qty},(_,i)=>[i%6,Math.floor(i/6)])};
    const ctx=context([wall]);
    const power=P.state(ctx,true), service=power.services[0];
    service.cap=100;
    service.prior=[1,2,3];
    Object.assign(P.addPanel(power,ctx.uid,service,'PLR-SKB13'),{checked:true,feed:60});
    power.led.push({id:wall.id,limit:20});
    const before=structuredClone(ctx.items());
    const circuits=Math.ceil(qty/4);
    assert.equal(P.balance(power,P.showLoads(ctx),ctx.uid).added,circuits);
    assert.equal(P.balance(power,P.showLoads(ctx),ctx.uid).added,0);
    assert.equal(new Set(power.assignments.map(a=>a.branch)).size,circuits);
    const result=P.analysis(ctx);
    assert.deepEqual(result.errors,[]);
    assert.equal(result.unassigned,0);
    close(result.va,qty*200);
    close(sum(Object.values(result.services[0].legs),l=>l.amps),6+qty*200/120);
    assert.deepEqual(ctx.items(),before);
    assert.equal(before.find(i=>i.key===wall.key).qty,qty);
    assert.equal(before.find(i=>i.category==='Power').qty,1);
  }
});

test('Operations cabinet scan respects intentional holes in the linked wall after save and restore', () => {
  // The room's zero-based grid has no [1,1]. The warehouse uses one-based coordinates.
  const wall={key:'panel:kit',id:'w',name:'Wall',category:'Video',columns:2,rows:2,
    panelGrid:[[0,0],[1,0],[0,1]],qty:3};
  const ctx=context([wall]);
  ctx.scene.planningVersion=2;
  const production=JSON.parse(JSON.stringify(Ops.snapshot(ctx,{scene:ctx.scene})));
  const show={id:'show',name:'Test',events:[],items:[{key:wall.key,qty:3,ordered:0}],production};
  const db={shows:[show],stock:[{key:wall.key,name:'LED',category:'Video',owned:3}],
    assets:[1,2].map(n=>({id:'panel'+n,key:wall.key,barcode:'PNL-'+n,serial:'A'+n,condition:'ready',
      location:'Shop',home:'Shop',showId:'',history:[]}))};
  Tools.cabinet(db,show,'w',2,1,'PNL-1','Batch A');
  Tools.validate(db);
  Assets.validate(db);
  assert.equal(show.tileMap[0].asset,'panel1');
  const before=structuredClone(db);
  assert.throws(()=>Tools.cabinet(db,show,'w',2,2,'PNL-2','Batch A'),
    'The sparse wall omits row 2 column 2, so no cabinet can be installed there');
  assert.deepEqual(db,before);
});
