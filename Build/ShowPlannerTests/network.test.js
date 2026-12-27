'use strict';
const assert=require('node:assert/strict');
const test=require('node:test');
const N=require('../ShowPlanner/network.js');
const Thermal=require('../ShowPlanner/thermal.js');
const line=(id,from,to,media='Cat6 RJ45')=>({id,from,to,media});
function show(extra=[]){
  let next=0;
  const s={id:'A',name:'Event',production:{cables:[
    line('CAM-A','Camera','FOH switch'),line('TRK','FOH switch','Stage switch','OM4 duplex LC'),
    line('RX-1','Stage switch','Monitor 1'),line('RX-2','Stage switch','Monitor 2'),...extra
  ]},network:N.empty()};
  const rows=N.runs(s);
  N.importRuns(s.network,rows,()=>String(++next));
  return s;
}
function flow(s,from='Camera',to='Monitor 1',extra={}){
  const id=String(s.network.flows.length+1),byName=name=>s.network.nodes.find(n=>n.name===name).id;
  const f={id,name:'Traffic '+id,from:byName(from),to:byName(to),protocol:'NDI',group:'',mbps:600,vlan:1,redundant:false,...extra};
  s.network.flows.push(f);
  return f;
}
const validate=s=>N.validate({shows:[s]});

test('legacy and unopened bookings have no implicit writes, planned topology or warnings',()=>{
  const s={id:'A'};
  validate(s);
  assert.deepEqual(N.issues({},s),[]);
  assert.deepEqual(N.graph(s).links,[]);
  assert.deepEqual(s,{id:'A'});
});
test('Ethernet and fiber import preserves physical IDs and permits warehouse lines without duplicating patches',()=>{
  const s=show([line('X','Other','Camera','HDBaseT Cat6'),line('Y','P','Panel','LED panel 1G Cat6'),line('Z','A','B','3G SDI')]);
  assert.equal(s.network.links.length,4);
  assert.equal(s.network.nodes.length,5);
  s.fleet={lines:[line('OUT','FOH switch','Outside','Single-mode LC')]};
  let i=0;
  assert.equal(N.importRuns(s.network,N.runs(s),()=>String(++i+400)),1);
  validate(s);
  const g=N.graph(s);
  assert.equal(g.links.find(x=>x.cable==='OUT').medium,'Fiber');
  assert.equal(g.links.find(x=>x.cable==='TRK').speed,10000);
  assert.equal(g.nodes.find(x=>x.name==='FOH switch').kind,'switch');
  assert.equal(g.warnings.length,0);
});
test('directional capacity and multicast reuse shared segments only once',()=>{
  const s=show();
  const a=flow(s),b=flow(s,'Camera','Monitor 2');
  flow(s,'Monitor 1','Camera');
  let g=N.graph(s);
  assert.deepEqual(g.links.map(l=>l.forward),[1200,1200,600,600]);
  assert.deepEqual(g.links.map(l=>l.reverse),[600,600,600,0]);
  assert.match(g.warnings.join('\n'),/CAM-A.+over capacity/);
  a.group=b.group='shared';
  g=N.graph(s);
  assert.deepEqual(g.links.map(l=>l.forward),[600,600,600,600]);
  assert.ok(!g.warnings.some(x=>x.includes('over capacity')));
  assert.ok(g.warnings.some(x=>x.includes('IGMP')));
  b.mbps=200;
  assert.throws(()=>validate(s),/one rate/);
});
test('port modes and VLANs constrain each path, end devices cannot pass traffic, switches may add tags',()=>{
  const s=show();
  flow(s,'Camera','Monitor 1',{protocol:'Dante'});
  const sw=s.network.nodes.find(x=>x.name==='FOH switch'),peer=s.network.nodes.find(x=>x.name==='Stage switch');
  const fiber=n=>n.ports.find(r=>r.medium==='Fiber');
  assert.ok(N.issues({},s).some(x=>x.includes('QoS')));
  sw.kind='device';
  assert.deepEqual(N.graph(s).flows[0].path,[]);
  sw.kind='switch';
  fiber(sw).mode='Trunk';
  assert.match(N.issues({},s).join(' '),/tagging mismatch/);
  fiber(peer).mode='Trunk';
  assert.equal(N.graph(s).flows[0].path.length,3);
  sw.kind='converter';
  assert.equal(N.graph(s).flows[0].path.length,0);
  sw.kind='switch';
  s.network.vlans.push({id:'20',name:'Video'});
  fiber(sw).vlans=[20];
  validate(s);
  assert.match(N.issues({},s).join(' '),/no common VLAN/);
  fiber(peer).vlans=[1,20];
  assert.deepEqual(N.graph(s).links[1].vlans,[20]);
  assert.equal(N.graph(s).flows[0].path.length,0);
});
test('a line fault, missing cable or route revision cannot masquerade as a working route',()=>{
  const s=show();
  flow(s);
  const line=Thermal.rows(s)[1];
  s.fleet={checks:[{code:line.code,status:'Fault'}]};
  let g=N.graph(s);
  assert.equal(g.links[1].enabled,false);
  assert.equal(g.flows[0].path.length,0);
  assert.ok(g.warnings.some(x=>x.includes('cable fault')));
  s.fleet.checks[0].status='Pass';
  assert.equal(N.graph(s).flows[0].path.length,3);
  s.production.cables[1].fingerprint='new endpoint';
  const before=JSON.stringify(s);
  assert.equal(N.graph(s).links[1].stale,true);
  assert.equal(JSON.stringify(s),before);
  s.production.cables.splice(1,1);
  validate(s);
  assert.equal(N.graph(s).links[1].enabled,false);
});
test('backup routes bypass every primary link and are not double counted',()=>{
  const s=show([line('ALT-A','Camera','Backup switch'),line('ALT-B','Backup switch','Monitor 1')]);
  flow(s,'Camera','Monitor 1',{protocol:'Art-Net',redundant:true});
  let g=N.graph(s);
  assert.equal(g.flows[0].path.length,2);
  assert.equal(g.flows[0].backup.length,3);
  assert.equal(g.links[0].forward,0);
  s.network.links[4].enabled=false;
  g=N.graph(s);
  assert.equal(g.flows[0].path.length,3);
  assert.deepEqual(g.flows[0].backup,[]);
  assert.ok(g.warnings.some(x=>x.includes('second path')));
});
test('manual patches work as plans with warnings and can be replaced with a physical line',()=>{
  const s=show();
  flow(s,'Camera','Monitor 1',{protocol:'sACN'});
  Object.assign(s.network.links[0],{cable:'',code:''});
  validate(s);
  assert.equal(N.graph(s).flows[0].path.length,3);
  assert.match(N.issues({},s).join(' '),/no cable assigned/);
});
test('configured speeds and cable profiles limit throughput independently of switch settings',()=>{
  const s=show([{...line('OPT','Dock','Receiver','Fiber trunk'),signal:'LED / optical transport'}]);
  const p=s.network;
  assert.equal(N.graph(s).links.at(-1).medium,'Fiber');
  const r=s.production.cables[1];
  r.signal='1 GbE / Dante / sACN';
  p.links[1].code=Thermal.rows(s)[1].code;
  assert.equal(N.graph(s).links[1].speed,1000);
  p.links[1].rate=100;
  flow(s);
  assert.match(N.issues({},s).join(' '),/TRK.+over capacity/);
  p.links[1].rate=2000;
  assert.match(N.issues({},s).join(' '),/rate exceeds cable profile/);
});
test('parallel switch links are flagged for loop prevention on shared VLANs',()=>{
  const s=show([line('LOOP','Stage switch','FOH switch')]);
  assert.ok(N.issues({},s).some(x=>x.includes('switch loop')));
  s.network.links.at(-1).enabled=false;
  assert.ok(!N.issues({},s).some(x=>x.includes('switch loop')));
});
test('validation rejects invalid backups, multiply occupied ports and incompatible cables',()=>{
  for(const mutate of [
    p=>p.nodes.push(p.nodes[0]),
    p=>p.nodes[0].ports[0].speed=-1,
    p=>p.nodes[0].ports[0].vlans=[1,20],
    p=>p.nodes[0].ip='999.0.0.1',
    p=>p.nodes[0].ports[0].medium='Fiber',
    p=>p.vlans.push({id:'4095',name:'Invalid'}),
    p=>p.links[1].cable=p.links[0].cable,
    p=>p.links[1].to='missing',
    p=>p.links.push({...p.links[0],id:'new',cable:'',code:''}),
    p=>p.flows[0].mbps=Infinity,
    p=>p.flows[0].to=p.flows[0].from,
    p=>p.flows[0].vlan='1'
  ]){
    const s=show();flow(s);mutate(s.network);
    assert.throws(()=>validate(s),/Network/);
  }
});
test('exports show physical labels at both ends, list stream paths and escape untrusted booking names',()=>{
  const s=show();
  s.name='<img onerror="A">';
  flow(s);
  const g=N.graph(s),rows=N.portRows(g);
  assert.equal(rows.filter(row=>row.includes('TRK')).length,2);
  assert.equal(rows.length,9);
  assert.equal(N.flowRows(g)[1][7],'CAM-A → TRK → RX-1');
  const html=N.report(s,g);
  assert.ok(html.includes('&lt;img'));
  assert.ok(!html.includes('<img'));
});
test('cable tracing shows a broken flow until the correct physical line is tested again',()=>{
  const trace=require('../ShowPlanner/trace.js');
  const s=show();flow(s);
  const r=Thermal.rows(s)[1];
  assert.equal(trace.routes(s,r.code)[0].state,'Current');
  trace.test(s,'t1',r.qrA,'Fault','QA','No signal');
  assert.equal(trace.routes(s,r.code)[0].state,'Interrupted');
  assert.equal(N.graph(s).flows[0].path.length,0);
  trace.test(s,'t2',r.qrB,'Pass','QA','Patched');
  assert.equal(trace.routes(s,r.code)[0].state,'Current');
  s.production.cables[1].toPort='Changed';
  assert.equal(trace.routes(s,r.code).length,0);
});
