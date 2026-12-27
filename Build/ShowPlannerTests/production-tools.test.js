'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const tools=require('../ShowPlanner/production-tools.js');
const live=require('../ShowPlanner/live-ui.js'),layout=require('../ShowPlanner/collab.js');
for(const name of ['business','office','logistics','fleet'])require('../ShowPlanner/'+name+'.js');
const specs={io:'SDI',family:'Panel',power:200,weight:5,width:500,height:500,depth:100,output:1000,cost:30,hire:80,capital:300};
function setup(){
 const show={id:'s',name:'Test',items:[{key:'a',qty:3,ordered:0}],events:[],start:'2027-03-15T10:00',end:'2027-03-16T10:00',
  production:{walls:[{id:'wall',columns:2,rows:2,key:'a',name:'Backdrop'}],tasks:[],cables:[],cases:[],power:[],routes:[],checks:{}},
  budget:{revenue:1400,lines:[{id:'crew',name:'Crew',category:'Labor',qty:1,hours:8,rate:50,ot:0,factor:1.5}]}};
 const db={stock:['a','b','c'].map(key=>({key,name:key,category:'Video',owned:key==='a'?2:5,spec:{...specs}})),shows:[show],assets:[]};
 db.stock[1].spec.cost=24;db.stock[2].spec.io='HDMI';
 return {db,show};
}
test('substitutions reject incompatible profiles and constrain replacements to dated, free stock',()=>{
 const {db,show:s}=setup();
 const r=tools.alternatives(db,s,'a');assert.equal(r[0].p.key,'b');assert.equal(r[0].missing,1);
 assert.throws(()=>tools.substitute(db,s,'a','c',1));
 db.shows.push({...s,id:'other',items:[{key:'b',qty:4,ordered:0}]});
 assert.throws(()=>tools.substitute(db,s,'a','b',2));
 tools.substitute(db,s,'a','b',1);
 assert.equal(s.substitutions[0].delta,-6);assert.deepEqual(s.items.map(i=>i.qty),[2,1]);
 tools.validate(db);
});
test('cabinet map enforces unique tags, identifies batches and quarantines damaged units',()=>{
 const {db,show:s}=setup();
 for(const serial of ['V1','V2'])global.TSAVAssets.register(db,{barcode:serial,serial,key:'a',home:'Shop'});
 tools.cabinet(db,s,'wall',1,1,'V1','B');
 assert.throws(()=>tools.cabinet(db,s,'wall',1,2,'V1','B'));
 assert.throws(()=>tools.cabinet(db,s,'wall',4,4,'V2','B'));
 tools.cabinet(db,s,'wall',1,1,'','','Bad pixel','Fault');
 assert.equal(db.assets[0].condition,'damaged');assert.equal(s.tileMap.length,0);
 tools.cabinet(db,s,'wall',1,1,'V2','A');
 assert.deepEqual(s.tileHistory.map(x=>x.action),['Installed','Failed','Installed']);
 tools.validate(db);global.TSAVAssets.validate(db);
});
test('sequence observes truck arrival, crew capacity, shared areas, lead and dependencies',()=>{
 const base={after:[],minutes:30,people:1,area:'Deck'};
 const plan={start:'2027-03-15T10:00',crew:2,steps:[{...base,id:'A'},{...base,id:'B'},{...base,id:'C',area:'FOH',caseId:'R1'},
  {...base,id:'D',people:2,after:['B','C']}]};
 const cases=[{id:'R1',available:'2027-03-15T10:15'}];
 const a=tools.sequence(plan,cases);
 assert.deepEqual(a.map(x=>x.start.slice(-5)),['10:00','10:15','10:30','11:00']);
 assert.throws(()=>tools.sequence(plan));
 plan.steps[0].after=['D'];plan.steps[1].after=['A'];assert.throws(()=>tools.sequence(plan,cases),/circular/);
});
test('clock preserves paused offsets and announces overrun',()=>{
 assert.equal(live.clock({start:4000,elapsed:0,duration:90000},96000).digits,'+00:00:02');
 assert.equal(live.clock({start:null,elapsed:12000,duration:0},96000).digits,'00:00:12');
});
test('two independent desks accept shared moves and stop on divergent local positions',()=>{
 const a=[0,0,0,0,0,0],b=[10,0,0,0,0,0],c=[20,0,0,0,0,0],shared=new Map([['actor',{base:a,pose:b}]]);
 const apply=(pose,locks={})=>layout.reconcile([{id:'actor',pose}],shared,new Map(),locks);
 assert.equal(apply(a).edits.length,1);assert.ok(apply(c).conflicts.has('actor'));
 shared.get('actor').pose=a;assert.equal(apply(b,{actor:['desk','id',true]}).send.length,1);
});
test('forecast accrues OT, distinguishes remaining expenses and reports investment returns',()=>{
 const {db,show:s}=setup();
 s.timecards=[{id:'1',person:'Avery',role:'Video',note:'',zone:'America/Chicago',start:'2027-03-15T08:00',end:'',deduct:0,breaks:[],threshold:8,rate:50,factor:1.5}];
 s.vendorBills=[{amount:200,category:'Transportation'}];
 s.forecast={reserve:10,Transportation:50};
 s.allocations=[{id:'alloc',name:'Video',revenue:500,cost:300}];
 const t=Date.parse('2027-03-15T23:00:00Z'),r=tools.forecast(db,s,t);
 assert.equal(r.ot,2);assert.equal(r.open,1);assert.equal(r.cost,904);assert.equal(r.profit,496);
 const view=tools.analytics(db,db.shows,t);assert.equal(view.crew[0].hours,10);assert.equal(view.stock[0].roi,25);
 assert.equal(view.departments[1].cost,604);tools.validate(db);
});
