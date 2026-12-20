const {test}=require('node:test');
const assert=require('node:assert/strict');
const C=require('../ShowPlanner/cable.js');
const P=require('../ShowPlanner/power.js');

function fixture(){
  let id=0;
  const devices=['source','a','b','c'].map((key,i)=>({id:key,key,name:key,x:i*5,y:0,z:1,qty:1}));
  const cable={runs:[],ports:[],unit:'m',stock:[5,10,20]};
  const ctx={scene:{devices},state:{cable},uid:()=>String(++id),baseItems:()=>devices.slice(1)};
  const power=P.state(ctx,true);
  devices.slice(1).forEach(({key},i)=>power.ratings.push({key,mode:'A',value:3+i,input:'120'}));
  const link=(from,to,profile='dmx')=>{
    const run={id:ctx.uid(),name:from+' to '+to,from:{id:from},to:{id:to},direct:true,via:[],slack:0,loop:0,cables:[{qty:1,profile}]};
    cable.runs.push(run);
    return run;
  };
  return {ctx,devices,cable,power,link};
}
test('Native endpoints follow local connector offsets as equipment moves and rotates',()=>{
  const {ctx,devices,link,cable}=fixture();
  const r=link('source','a'),out={id:'out',deviceId:'source',name:'=Test',type:'Hybrid',direction:'out',dx:1,dy:2,dz:.5};
  cable.ports.push(out);
  C.setPort(C.read(ctx),r,r.cables[0],'from',out);
  devices[0].yaw=90;
  devices[0].y=3;
  const p=C.paths(ctx)[0];
  assert.equal(p.points[0].x,-2);
  assert.equal(p.points[0].y,4);
  assert.equal(p.points[0].z,1.5);
  assert.equal(p.routeM,Math.hypot(7,4,.5));
  const [,row]=C.csvRows(ctx);
  assert.equal(row[3],"'=Test");
  assert.equal(row[26],'Hybrid');
  assert.deepEqual(row.slice(-5),[r.id,'source','a','out','']);
  C.setPort(C.read(ctx),r,r.cables[0],'from',null);
  assert.equal(C.paths(ctx)[0].points[0].y,3);
});
test('Port conflicts and stale IDs are flagged while a passive DMX link sums both legs',()=>{
  const {ctx,devices,link,cable}=fixture();
  const r=link('source','a');
  r.cables[0].limit=9;
  const next=C.nextRun(ctx,C.read(ctx),r,devices[2]);
  cable.runs.push(next);
  assert.match(C.compute(C.read(ctx))[0].lines[0].status,/Combined link over/);
  assert.equal(C.requirements(ctx).reduce((n,c)=>n+c.qty,0),2);
  const port={id:'p',name:'In',type:'5-pin',deviceId:'a',direction:'in'};
  cable.ports.push(port);
  C.setPort(C.read(ctx),r,r.cables[0],'to',port);
  C.setPort(C.read(ctx),next,next.cables[0],'from',port);
  const line=()=>C.compute(C.read(ctx))[1].lines[0];
  assert.match(line().status,/assigned 2/);
  assert.match(line().status,/wrong direction/);
  cable.ports=[];
  assert.match(line().status,/Reconnect from port/);
});
test('Each AC lead sees its own downstream load and entered limit without patching circuits',()=>{
  const {ctx,link,power}=fixture();
  link('source','a','pc').cables[0].maxAmps=10;
  link('a','b','ac');
  link('a','c','true1').cables[0].maxAmps=12;
  const x=P.analysis(ctx);
  assert.deepEqual(x.chains.map(c=>c.amps),[12,4,5]);
  assert.equal(x.chains[0].over,true);
  assert.match(x.chains[1].result,/Enter a verified/);
  assert.equal(x.chains[2].level,'');
  assert.ok(P.exportRows(x).some(row=>row.includes('Cable chain')));
  assert.deepEqual(power.assignments,[]);
});
test('Loops, parallel feeds, missing data and conflicting voltage cannot pass as reviewed',()=>{
  const {ctx,power,link,cable}=fixture();
  link('source','a','pc');
  link('a','b','pc');
  const first=()=>P.analysis(ctx).chains[0];
  power.ratings[1].input='208';
  assert.match(first().result,/Conflicting/);
  power.ratings.pop();
  link('b','c','pc');
  assert.equal(first().unknown,1);
  link('source','c','pc');
  assert.match(first().result,/Multiple feeds/);
  cable.runs.pop();
  link('c','a','pc');
  assert.match(first().result,/Loop/);
  assert.equal(first().amps,null);
});

test('Connectors recognize native labels and flag a different assembly while allowing adapters',()=>{
  const {ctx,cable,link}=fixture();
  const run=link('source','a','dmx');
  const p={id:'p',name:'Feed',deviceId:'source',direction:'out',type:'XLR 5-pin'};
  cable.ports.push(p);
  C.setPort(C.read(ctx),run,run.cables[0],'from',p);
  const status=()=>C.compute(C.read(ctx))[0].lines[0].status;
  assert.doesNotMatch(status(),/adapters/);
  p.type='XLR 3';
  assert.match(status(),/Check XLR 5 cable ends/);
  assert.equal(C.paths(ctx)[0].cables[0].fromPortType,'XLR 3');
});
