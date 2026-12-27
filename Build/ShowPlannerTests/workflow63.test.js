const {test}=require('node:test');
const assert=require('node:assert/strict');
const wf=require('../ShowPlanner/workflow63');
const d=(id,x,qty=1)=>({id,x,y:0,z:0,yaw:0,key:'deck',name:'Deck',qty});
const opts={window:20,crew:2,install:10,move:6,clear:4,check:5};
test('room turn retains by position and compares movement, releases and new units',()=>{
 const room=(id,...placement)=>({id,production:{placement}});
 const result=wf.turn({stock:[]},room('a',d('a',0),d('b',1,2),d('c',2)),room('b',d('d',0),d('b',5),d('e',4)),opts);
 assert.deepEqual(result.jobs.map(x=>[x.type,x.qty]),[['Clear',1],['Clear',1],['Move',1],['Install',1],['Keep',1]]);
 assert.equal(result.duration,17);assert.equal(result.required,2);
});
test('older rooms use quantities and report impossible window',()=>{
 const a={id:'a',items:[{key:'k',qty:20}]},b={id:'b',items:[{key:'k',qty:22}]};
 const r=wf.turn({stock:[]},a,b,{...opts,window:4});assert.equal(r.required,null);assert.equal(r.space,false);assert.equal(r.effort,20);
 assert.throws(()=>wf.turn({stock:[]},a,a,opts));
});
test('lifecycle uses earlier meter limit, unique repair days and missing records',()=>{
 const a={id:'a',history:[{action:'checkout',when:'2026-02-02'}],life63:{bought:'2024-01-01',maxHours:1000,hours:900,rate:50,value:100,life:10}};
 const db={assets:[a,{id:'b',history:[]}],stock:[],tickets:['2026-01-01','2026-01-03'].map(opened=>({assetId:'a',parts:30,opened,closed:'2026-01-05'}))};
 const [row,unknown]=wf.lifecycle(db,'2026-04-05');assert.equal(row.days,5);assert.equal(row.left,2);assert.equal(row.trips,1);
 assert(row.age>2.24&&row.age<2.27);
 const [calendar]=wf.lifecycle({stock:[],assets:[{...a,life63:{...a.life63,rate:0,life:3}}]},'2026-04-05');
 assert(calendar.left>8.8&&calendar.left<9.2);assert.equal(calendar.decision,'Budget this year');
 assert.equal(row.decision,'Repair review');assert.equal(unknown.decision,'Enter meter');
});
test('company standard raises only insufficient quantities and never duplicates labor',()=>{
 global.TSAVOperations={cost:()=>{},localProduction:()=>({tasks:[]})};let i=0;
 const t={id:'s',name:'House',prefix:'S',drawing:'A3',cable:'Labels',departments:['Stage'],qty:5,hours:8,rate:30,gear:[{key:'a',qty:3},{key:'b',qty:1}]};
 const s={items:[{key:'a',qty:4}]},db={stock:t.gear,shows:[s],standards63:[t]};
 wf.applyStandard(db,s,t,()=>String(++i));assert.equal(s.items[0].qty,4);assert.equal(s.items[1].qty,1);wf.validate(db);
 t.prefix='B';assert.equal(s.spec63.prefix,'S');assert.throws(()=>wf.applyStandard(db,s,t,()=>''));assert.equal(s.budget.lines.length,1);
});
test('scorecards preserve unknowns and count each serialized unit once',()=>{
 global.TSAVBusiness={closeout:()=>({planned:{hours:8,profit:240},pay:{regular:6,ot:0},profit:null,provisional:true})};
 const row=wf.score({assets:[{id:'a',history:[1,2].map(()=>({action:'checkout',showId:'a'}))}]},{id:'a',items:[{qty:3}]});
 assert.equal(row.profit,null);assert.equal(row.units,1);assert.equal(row.demand,3);assert.equal(row.final,false);
});
