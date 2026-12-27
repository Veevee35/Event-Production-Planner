'use strict';
const test=require('node:test');
const assert=require('node:assert/strict');
const S=require('../ShowPlanner/changesheets.js');
const R=require('../ShowPlanner/roster.js');
const T=require('../ShowPlanner/thermal.js');
function sample(){
  const person={id:'al',name:'Alex',role:'Video',general:false,status:'accepted',availability:'available'};
  const other={id:'jo',name:'Jo',role:'Audio',general:false,status:'accepted',availability:'available'};
  const show={id:'day',name:'The <show>',venue:'Studio',roster:[person,other],
    events:[{id:'call',type:'call',title:'Tech',people:'Alex',start:'2027-05-01T12:00',end:'2027-05-01T12:20'},
      {id:'flight',type:'flight',title:'Private',people:'Jo',reference:'secret',start:'2027-04-30T12:00',end:'2027-04-30T15:00'}],
    items:[{key:'screen',qty:3,ordered:1}],production:{
      tasks:[{id:'one',name:'Projector',who:'Alex',department:'Video',due:'Prep'}],
      cables:[1,2,3].map(i=>({id:'V'+i,from:'Cam '+i,to:'Switch',department:'Video',packed:30,signal:'SDI'})),
      cases:[{key:'case',id:'C01',name:'Video',department:'Video',contents:[{name:'Camera',qty:1}]}]
    }};
  const db={warehouseZone:'America/Chicago',shows:[show],stock:[{key:'screen',name:'Screen',category:'Video'}]};
  const dept=(name='Video')=>S.plan(db,show).find(d=>d.department===name);
  function issue(){
    for(const d of S.plan(db,show))S.issue(show,d);
    S.validate(db);
  }
  return {show,db,person,other,dept,issue};
}
test('Department issues advance independently, retain a reprint and reject stale receipts',()=>{
  const {db,show,issue,dept}=sample();
  assert.deepEqual(S.issues(db,show),[]);
  issue();
  S.acknowledge(db,show,dept('Audio'),'Jo');
  S.acknowledge(db,show,dept('Truck'),'Pat');
  assert.equal(dept('Audio').dirty,false);
  const stale=dept();
  show.production.tasks[0].done=true;
  T.record(show,'V2','Pass','AT','Ready');
  assert.equal(dept().dirty,false);
  show.production.tasks[0].due='Tomorrow';
  assert.throws(()=>S.acknowledge(db,show,stale,'Alex'),/Issue/);
  assert.deepEqual(dept().changes.map(c=>c.kind),['Task']);
  assert.equal(dept().revision,2);
  S.issue(show,dept());
  assert.equal(dept('Audio').revision,1);
  assert.equal(dept().print.length,1);
  assert.equal(dept().record.history.length,1);
  assert.throws(()=>S.acknowledge(db,show,dept(),'    '));
  S.acknowledge(db,show,dept(),'Alex');
  assert.deepEqual(S.issues(db,show),[]);
  assert.match(S.printable(db,show,dept()),/Tomorrow/);
  const restored=JSON.parse(JSON.stringify(db));
  S.validate(restored);
  assert.deepEqual(S.issues(restored,restored.shows[0]),[]);
});
test('Repatches and changed case labels need both ends, deleted and unchanged runs never reprint',()=>{
  const {db,show,issue,dept}=sample();
  issue();
  const runs=show.production.cables;
  runs[0].toPort='B';
  runs[1].caseId='C02';
  runs.pop();
  runs.push({id:'V4',department:'Video',from:'Cam 4',to:'Mixer'});
  const d=dept();
  assert.deepEqual(d.labels.map(x=>x.id),['V1','V2','V4']);
  assert.equal(d.changes.filter(c=>c.action==='Remove').length,1);
  assert.equal(T.print(show,d.labels).match(/class="fl-label"/g).length,6);
  S.issue(show,d);
  assert.deepEqual(dept().print,d.print);
  S.validate(db);
  runs[0].route='East';
  assert.equal(dept().labels.length,0);
  assert.equal(dept().changes.length,1);
});
test('Assigned people, schedule, case contents, rentals and task moves affect the right sheets',()=>{
  const {show,db,issue,dept}=sample();
  const all=S.report(show,S.plan(db,show));
  assert.doesNotMatch(JSON.stringify(all),/secret|Private/);
  assert.match(JSON.stringify(all),/Pull 2/);
  assert.match(S.printable(db,show,dept()),/&lt;show&gt;/);
  issue();
  show.events[0].start='2027-05-01T11:45';
  show.items[0].ordered=2;
  show.production.cases[0].contents[0].qty=2;
  show.production.tasks[0].department='Audio';
  assert.deepEqual(dept('Truck').changes.map(c=>c.kind),['Case']);
  assert.deepEqual(dept().changes.map(c=>c.kind),['Schedule','Gear','Case','Task']);
  assert.equal(dept().changes.at(-1).action,'Remove');
  assert.ok(dept('Audio').changes.some(c=>c.kind==='Task'&&c.action==='Add'));
  assert.match(JSON.stringify(S.report(show,[dept()])),/Pull 1/);
});
test('An empty revision can withdraw prior assignments but cannot create an empty first issue',()=>{
  const {db,show,person,other}=sample();
  for(const m of show.roster){
    R.issue(m,R.packet(db,show,m));
    R.acknowledge(db,show,m);
  }
  show.events.shift();show.production.tasks=[];
  const p=R.packet(db,show,person);
  assert.equal(p.changed,true);
  assert.match(R.printPacket(p),/withdrawn/);
  assert.throws(()=>R.issue({...person,issued:''},p),/Assign/);
  R.issue(person,p);
  assert.equal(R.packet(db,show,person).acknowledged,false);
  assert.equal(R.packet(db,show,other).acknowledged,true);
});
test('Duplicate or malformed revision state is rejected during restore',()=>{
  const {db,show,issue}=sample();
  issue();
  const saved=show.sheets;
  for(const bad of [null,{...saved[0],revision:-1},{...saved[0],before:[['Cable']]},{...saved[0],added:['not-found']},saved[1]]){
    show.sheets=[bad,saved[1]];
    assert.throws(()=>S.validate(db),/Invalid/);
  }
});
test('Concurrent leads can issue separate departments without carrying a stale receipt into a later revision',()=>{
  const Team=require('../ShowPlanner/team.js');
  const {db,issue}=sample();
  issue();
  const copy=()=>JSON.parse(JSON.stringify(db));
  const update=(data,dept)=>{
    const s=data.shows[0];
    s.name='New name';
    S.issue(s,S.plan(data,s).find(d=>d.department===dept));
  };
  const local=copy(),remote=copy();
  update(local,'Video');update(remote,'Audio');
  const result=S.validate(Team.merge(db,local,remote));
  assert.deepEqual(result.shows[0].sheets.map(r=>r.revision).sort(),[1,2,2]);
  const pending=copy(),s=pending.shows[0];
  S.acknowledge(pending,s,S.plan(pending,s).find(d=>d.department==='Video'),'Alex');
  assert.throws(()=>S.validate(Team.merge(db,local,pending)));
});
