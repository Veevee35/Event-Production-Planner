'use strict';
const test=require('node:test'), assert=require('node:assert/strict');
const U=require('../ShowPlanner/units.js');
const I=global.TSAVInventory=require('../ShowPlanner/inventory.js');
const C=global.TSAVCable=require('../ShowPlanner/cable.js');
global.TSAVPower=require('../ShowPlanner/power.js');
const P=global.TSAVPA=require('../ShowPlanner/pa.js');
const R=require('../ShowPlanner/rigging.js'),T=require('../ShowPlanner/truck.js');
test('Arithmetic in displayed units respects precedence, signs, decimals and parentheses',()=>{
 for(const [input,expected] of [
  ['12 - 3 * 2 + 8 / 4',8],['(12 - 3) * (2 + 8) / 4',22.5],['-7.5',-7.5],
  [' -(.5 + 1.) * -2 ',3],['0.1+0.2',.3],['20÷4×2−6',4],['5e-3 + 2E2',200.005],
  ['=+2',2],['3/2',1.5],['5-3-1',1],['20/4/2',2.5]
 ])assert.equal(U.calculate(input,100),expected,input);
});
test('Relative entries operate once on the whole right hand side using the displayed value',()=>{
 for(const [input,expected] of [
  ['+=2*4',18],['-=2*4',2],['*=2+1',30],['/=(2+3)',2],
  ['+1',11],['*1.25',12.5],['/2',5],['-2',-2],['-= -5',15]
 ])assert.equal(U.calculate(input,10),expected,input);
 assert.equal(U.calculate('+=2',0),2);
 assert.equal(U.calculate('+=2',''),null);
 assert.equal(U.calculate('/=2',undefined),null);
 const u=U.forScene({scene:{imperial:true}});
 assert.equal(u.from(U.calculate('*2',u.to(3.048,'length')),'length'),6.096);
});
test('Incomplete, non-finite, malformed and executable expressions are rejected',()=>{
 for(const input of [
   ' ',null,'1 2','2(4)','3+','(',')','-','*','=', '1..2','1e','Infinity','123abc','1/0','0/0',
   '/=(3-3)','1/(0*9)','1/(1/0)','1/1e999','1e308 * 1e308','1/(1e308*2)','(2+3','2+3)','1**3','--3','1,000',
   '1+1;return 3','Math.abs(-1)','alert(1)','0xFF','1'.repeat(257),'('.repeat(30)+'1'+')'.repeat(30)
 ])assert.equal(U.calculate(input,7),null,String(input));
});
const setup=imperial=>{
 const display=U.forScene({scene:{imperial}});
 const devices=[
   {id:'x',key:'desk',name:'FOH',category:'FOH',x:0,y:0,z:0,qty:1},
   {id:'p',key:'pa:cab',name:'Main L',brand:'Maker',model:'Box',category:'Audio',qty:3,flown:true,speaker:true,massKg:4.5359237,jointAnglesDeg:[2,5],tilt:3,x:3.048,y:0,z:0},
   {id:'r',key:'f34',name:'Truss 1',category:'Truss',qty:0,x:0,y:0,z:0,rig:{length:3.048,arcDeg:0,bodyKg:1,chainKg:1,motorWLL:200,picks:[{station:0},{station:3.048}],parts:[{sku:'F34',qty:1,massKg:12}]}}
 ];
 const run={id:'c',name:'Signal',from:{id:'x'},to:{id:'p'},direct:true,via:[],slack:0,loop:0,cables:[{profile:'cat6',qty:1,kgPerM:.45359237/.3048}]};
 const ctx={uid:()=>crypto.randomUUID(),scene:{imperial,devices},state:{inventory:{list:[]},cable:{unit:'m',stock:[3.048],runs:[run]},truck:{unit:'cm',cases:[],vehicle:{length:254,payload:4.5359237}},pa:[{id:'p',hardware:4.5359237,jump:0,tail:0}]}};
 ctx.baseItems=()=>I.collect(ctx,false);ctx.items=()=>I.collect(ctx,true);
 return {ctx,display};
};
test('Units round trip at a fixed physical size in each system',()=>{
 for(const imperial of [true,false]){
  const {display:u}=setup(imperial);
  for(const [k,v] of [['mass',.45359237],['length',.3048],['detail',25.4],['size',2.54],['density',.45359237/.3048],['share',1]]){
   if(imperial)assert.equal(u.to(v,k),1);
   assert(Math.abs(v-u.from(u.to(v,k,12),k))<1e-10);
   assert.equal(u.to(null,k),'');assert.equal(u.from('',k),'');
  }
 }
});
test('Global toggle supersedes old cable and truck settings without rerouting or changing weights',()=>{
 const {ctx}=setup(true),snapshot=JSON.stringify(ctx.state);
 const t=T.analyze(ctx), p=P.loads(ctx)[0],r=R.analyze(ctx), key=C.requirements(ctx)[0].key;
 assert.equal(t.u.sizeUnit,'in'); assert.equal(C.read(ctx).unit,'ft');
 assert.equal(C.requirements(ctx)[0].name.endsWith('10 ft'),true);
 const [heading,row]=C.csvRows(ctx);
 assert.equal(row[heading.indexOf('Mass (lb/ft)')],1);assert.equal(row[heading.indexOf('Path (ft)')],10);
 assert.equal(row[heading.indexOf('Total pull mass (lb)')],10);
 assert.equal(row[heading.indexOf('Waypoints X Y Z (ft)')],'0 0 0 / 10 0 0');
 for(const table of [C.csvRows(ctx),T.manifest(t),P.schedule(ctx),R.exportRows(r)]){
  assert(!/\b(kg|m|cm)\b/.test(table[0].join(' ')),table[0]);
  assert(table.every(x=>x.length===table[0].length));
 }
 assert.equal(P.schedule(ctx)[1].at(-1),'2 / 5');
 ctx.scene.imperial=false;
 assert.equal(T.analyze(ctx).u.sizeUnit,'cm'); assert.equal(C.read(ctx).unit,'m');
 assert.equal(T.analyze(ctx).plan.mass,t.plan.mass);
 assert.equal(P.loads(ctx)[0].total,p.total);
 assert.equal(C.requirements(ctx)[0].key,key);
 assert.equal(C.paths(ctx)[0].routeM,3.048);
 assert.equal(R.analyze(ctx).rigs[0].total,r.rigs[0].total);
 for(const table of [C.csvRows(ctx),T.manifest(T.analyze(ctx)),P.schedule(ctx),R.exportRows(R.analyze(ctx))]){
  assert(!table[0].some(h=>/\b(lb|ft|in)\)?$/.test(h)),table[0]);
 }
 assert.equal(JSON.stringify(ctx.state),snapshot);
});
test('Warehouse CSV remembers its own unit regardless of the current display',()=>{
 const {ctx}=setup(true);
 assert(Math.abs(I.importRows(ctx,'key,owned,massLb\np,5,10')[0].massKg-4.5359237)<1e-8);
 assert.equal(I.importRows(ctx,'key,owned,massKg\np,5,10')[0].massKg,10);
 assert.throws(()=>I.importRows(ctx,'key,owned,massKg,massLb\np,5,10,5'),/one mass/);
 ctx.state.inventory.list=[{key:'pa:cab',owned:2,name:'Custom fleet',massKg:3}];
 let rows;
 ctx.csv=(_,report)=>rows=report;
 I.exportItems(ctx,true);
 assert(rows[0].includes('massLb'));
 ctx.scene.imperial=false;
 assert(Math.abs(I.importRows(ctx,rows.map(r=>r.join(',')).join('\n'))[0].massKg-3)<1e-6);
});
