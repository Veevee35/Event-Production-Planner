'use strict';
const test=require('node:test');
const assert=require('node:assert/strict');
const T=require('../ShowPlanner/trace.js');
const N=require('../ShowPlanner/network.js');
const H=require('../ShowPlanner/thermal.js');
const cable=(id,from,to,media='Cat6 RJ45')=>({id,media,from,to,fromPort:'Send',toPort:'Receive',packed:20,minimum:14});
function show(){
  return {id:'gig',name:'Studio',items:[],production:{cables:[
    cable('A1','Camera','FOH switch'),cable('A2','FOH switch','Stage switch','OM4 duplex LC'),cable('A3','Stage switch','Monitor')
  ]}};
}
test('Trace follows only confirmed ports, resolves both end labels and survives a loop',()=>{
  const s=show(),[a,b,c]=H.rows(s);
  assert.equal(T.chain(T.build(s),a.code).lines.length,1);
  T.connect(s,'1',a.qrB,b.qrA,'Convert');
  T.connect(s,'2','A2','A3','Break out');
  assert.deepEqual(T.chain(T.build(s),b.code).lines.map(r=>r.id),['A1','A2','A3']);
  assert.throws(()=>T.connect(s,'3','A2','A3','Alternate'));
  T.connect(s,'3',c.id,a.qrA,'Return');
  assert.equal(T.issues({},s).length,1);
  assert.equal(T.chain(T.build(s),a.code).links.length,3);
});
test('Repatch suspends joins and retires old tests and labels',()=>{
  const s=show(),a=H.rows(s)[0];
  T.connect(s,'patch','A1','A2','Rack');
  T.test(s,'t1',a.qrB,'Fault','AB','Pin');
  assert.equal(H.rows(s)[0].end,'B');
  T.test(s,'t2',a.qrA,'Pass','AB','Replaced');
  assert.equal(s.trace.log.length,2);
  assert.equal(H.rows(s)[0].status,'Pass');
  s.production.cables[0].toPort='2';
  assert.equal(T.build(s).stale.length,1);
  assert.equal(H.rows(s)[0].status,'Pending');
  assert.throws(()=>T.test(s,'t3',a.qrB,'Fault','AB',''));
  assert.equal(s.trace.log.length,2);
});
test('Failed fiber retains every port in the interrupted path, then reports failover',()=>{
  const s=show();
  s.network=N.empty();
  let seq=0;
  const sync=()=>N.importRuns(s.network,N.runs(s),()=>String(++seq));
  sync();
  const id=name=>s.network.nodes.find(n=>n.name===name).id;
  s.network.flows.push({id:'1',name:'Feed',protocol:'NDI',group:'',from:id('Camera'),to:id('Monitor'),mbps:40,vlan:1,redundant:false});
  const b=H.rows(s)[1];
  assert.equal(T.routes(s,b.code)[0].path.length,3);
  H.record(s,b.qrA,'Fault','QA','Dark');
  const [path]=T.routes(s,b.code);
  assert.equal(path.state,'Interrupted');
  assert.deepEqual(path.path.map(l=>l.cable),['A1','A2','A3']);
  assert.equal(H.rows(s)[1].status,'Fault');
  s.production.cables.push({...cable('A4','FOH switch','Stage switch','OM4 duplex LC'),fromPort:'Alt',toPort:'Other'});
  sync();
  assert.equal(T.routes(s,b.code)[0].state,'Re-routed');
});
test('Compatible stock excludes short lines, maintenance, seals, unknown counts and overlapping reservations',()=>{
  const s=show();
  const stock=[10,15,20,25,30,35,40].map(n=>({key:'cable|cat6 rj45|'+n*1e6,name:'Cat6 '+n,owned:1,location:'W'}));
  stock[6].owned=null;
  stock[2].owned=3;
  const [short,good,packed,broken,other,sealed]=stock.map(p=>p.key);
  Object.assign(s,{start:'2027-07-01T10:00',end:'2027-07-02T16:00',items:[{key:packed,qty:3}]});
  s.production.cases=[{id:'Spare case',contents:[{key:packed,qty:1}]}];
  const db={stock,shows:[s,{...s,id:'other',items:[{key:other,qty:1}]}],assets:[
    {key:good,condition:'ready',barcode:'G',location:'A1'},{key:broken,condition:'repair'},{key:sealed,condition:'ready',sealId:'K'}]};
  const result=T.spares(db,s,H.rows(s)[0]);
  assert.deepEqual(result.map(x=>x.key),[packed,good]);
  assert.equal(result[0].reserved,1);
  assert.ok(result[0].cases[0].includes('Spare case'));
  assert.ok(result[1].units[0].includes('A1'));
  assert.equal(result[1].free,1);
  assert.ok(!result.some(x=>x.key===short));
});
test('Trace validates merged data, failed checks leave no partial update',()=>{
  const s=show();
  assert.throws(()=>T.test(s,'t1','A1','Fault','',''));
  assert.equal(s.fleet,undefined);
  assert.throws(()=>T.validate({shows:[{trace:{patches:[null],log:[]}}]}));
  T.validate({shows:[s]});
});
