const test=require('node:test'), assert=require('node:assert/strict');
const f=require('../ShowPlanner/floor.js');
const rows=(seats,id='chairs')=>({id,name:'Theatre',seats,x:0,y:0,z:0});
const room=(...devices)=>({devices,room:{width:12,depth:16},name:'Practice <hall>'});

test('a new front row and six removals preserve 114 named seats across a rebuild',()=>{
  const xyz=Array.from({length:120},(_,i)=>[Math.floor(i/12)+1,i%12,0]);
  const m=f.reconcile(room(rows(xyz.flat())));
  const csv=['Place,Guest',...m.slots.map(s=>s.id+',Guest '+s.id)].join('\r\n');
  const prior=f.importAssignments(m,csv);
  const front=Array.from({length:12},(_,i)=>[0,i,0]);
  for(const id of ['chairs','replacement']){
    const scene=room(rows([...front,...xyz.slice(6)].flat(),id));
    const n=f.reconcile(scene,JSON.parse(JSON.stringify(prior)));
    assert.equal(n.exceptions.length,6);
    assert.ok(n.slots.slice(0,12).every(s=>!s.guest));
    assert.deepEqual(n.slots.slice(12).map(s=>s.guest),m.slots.slice(6).map(s=>'Guest '+s.id));
    assert.throws(()=>f.assign(n,n.slots.at(-1).id,'Guest S0001','S0001'),/occupied/);
    const next=f.reconcile(scene,f.assign(n,n.slots[0].id,'Guest S0001','S0001'));
    assert.equal(next.exceptions.length,5);
    assert.equal(next.slots[0].guest,'Guest S0001');
    assert.match(f.exceptionSheet(scene,next),/Guest S0002/);
  }
});
test('two named tables keep their seats when a block is rotated and moved',()=>{
  const a=room({...rows([1,1,0,1,3,0,2,1,0,2,3,0]),seatsPerTable:2});
  const m=f.reconcile(a);
  const prior=f.importAssignments(m,'Place,Guest\nS0002,"Doe, Sam"\nT0005,Group A\nT0006,Group B');
  const b=room({...rows([9,1,0,7,1,0,9,2,0,7,2,0]),x:10,yaw:90,seatsPerTable:2});
  const n=f.reconcile(b,prior);
  assert.equal(n.slots[1].guest,'Doe, Sam');
  assert.equal(n.slots[1].table.guest,'Group A');
  assert.equal(n.slots[2].table.guest,'Group B');
  assert.equal(n.exceptions.length,0);
});
test('reject duplicate, missing and ambiguous places without guessing',()=>{
  const m=f.reconcile(room(rows([1,1,0])));
  assert.throws(()=>f.importAssignments(m,'Place,Guest\nS0001,One\nS0001,Two'),/repeated/);
  assert.throws(()=>f.importAssignments(m,'Place,Guest\nS0025,Never'),/Unknown/);
  const prior=f.assign(m,'S0001','<guest>');
  const scene=room(rows([1,1,0],'one'),rows([1,1,0],'two'));
  const n=f.reconcile(scene,prior);
  assert.equal(n.exceptions.length,1);
  assert.match(f.exceptionSheet(scene,n),/&lt;guest&gt;/);
  assert.ok(!f.exceptionSheet(scene,n).includes('<guest>'));
  assert.ok(!m.slots[0].guest);
});
test('a 5 m deck at 1:50 prints at 100 mm and offsets are measured from the selected origin',()=>{
  const scene=room({id:'deck',name:'Stage',key:'stage:assembly',x:1,y:2,width:5,depth:2},
    {id:'mic',name:'Microphone',x:1.5,y:1.75,z:1});
  const m=f.reconcile(scene);
  Object.assign(m.state,{scale:50,datum:'deck'});
  const g=f.geometry(scene,m);
  assert.deepEqual(g.offset(g.items[1]),['-0.25 m','0.5 m','1 m']);
  const html=f.exportPlan(scene,m,true);
  assert.match(html,/width="100" height="40"/);
  assert.match(html,/100 mm print check/);
  assert.match(html,/@page\{size:\d+mm \d+mm;margin:0/);
  assert.ok(!html.includes('<hall>'));
});
