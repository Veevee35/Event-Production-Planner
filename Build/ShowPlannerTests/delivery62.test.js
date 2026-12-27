'use strict';
const test=require('node:test'),assert=require('node:assert/strict');
const studio=require('../ShowPlanner/showdesk.js'),delivery=require('../ShowPlanner/delivery.js'),drawing=require('../ShowPlanner/sheets62.js');
const setup=()=>({id:'alpha',name:'Summit',end:'2027-03-11T17:00',loadPlan:{crew:3,unload:4,steps:[
 {id:'deck',label:'Decks',dept:'Stage',people:2,minutes:40,after:[],caseId:'T1',area:'',who:''},
 {id:'screen',label:'LED',dept:'Video',people:2,minutes:25,after:['deck'],caseId:'T1',area:'',who:''},
 {id:'lectern',label:'Lectern',dept:'Audio',people:1,minutes:10,after:['deck'],caseId:'T2',area:'',who:''}]}});
test('strike reverses dependencies and holds a shared case until both tasks finish',()=>{
 const show=setup(),next={id:'beta',name:'Dinner',start:'2027-03-11T18:50',production:{cases:[{id:'T1'}]}};
 const fleet={trips:[{dir:'back',event:{id:'t',vehicle:'Truck 1',start:'2027-03-11T18:00'},issues:[],manifest:['T1','T2'].map((id,i)=>({id,name:id,order:i+1,status:'Planned'}))}],free:{back:[]}};
 const p=delivery.reverse(show),{result,warnings}=delivery.schedule({shows:[show,next]},show,p,fleet);
 assert.equal(result.find(t=>t.id==='deck').start,'2027-03-11T17:25');
 const loads=result.filter(t=>t.order);
 assert.equal(loads[0].start,'2027-03-11T18:05');
 assert.equal(loads[1].start,loads[0].end);
 assert.equal(loads[0].available,'2027-03-11T19:13');
 assert(warnings.some(x=>x.includes('Dinner')));assert(warnings.some(x=>x.includes('dispatch')));
 p.crew=1;assert.throws(()=>delivery.schedule({shows:[]},show,p,fleet),/Insufficient crew/);
 p.crew=4;p.steps[1].after=['deck'];assert.throws(()=>delivery.schedule({shows:[]},show,p,fleet),/circular/);
});
test('3D views use rotated geometry and escape titles and device names',()=>{
 const scene={name:'A&B',devices:[{id:'abc',name:'Podium<script>',x:0,y:1,z:.2,width:1,depth:2,height:.6,yaw:90}]};
 const items=drawing.objects(scene),doc=drawing.documentSet(scene,items,'<script>','A','Kim',0);
 assert.equal((doc.match(/<svg/g)||[]).length,4);assert(!doc.includes('<script>'));
 assert.match(drawing.drawing(items,'Top'),/2.000 m/);assert.match(drawing.drawing(items,'Section',5),/No equipment/);
});
test('design review identifies additions, settings, cable plan and tombstones separately',()=>{
 const a={name:'Lamp',id:'a',state:'new'},b={name:'Stage',id:'b'};
 const local=studio.records({objects:[a,b]},{routes:[]});
 const diff=studio.compare(local,{a:{rev:1,value:{...a,state:'old'}},b:{rev:2,value:null},c:{rev:3,value:{name:'Chair',id:'c'}}});
 assert.deepEqual(diff.map(d=>d.diff),['settings','Removed on server','Local only','Shared only']);
});
test('verified media repairs damaged cache and refuses corrupt network blocks before activation',async()=>{
 const data=Buffer.from('show image').toString('base64'),chunks=[await studio.digest(data)];
 const info={name:'show.jpg',size:10,chunks,id:await studio.manifest(chunks)};
 let active='AAAA',partial,commits=0;
 const local=async ({op,data})=>{
  if(op==='stat')return {size:10};
  if(op==='read')return {data:active};
  if(op==='write')partial=data;
  if(op==='finish'){commits++;active=partial}
 };
 const sync=payload=>studio.transfer(info,local,async()=>({data:payload}),()=>{});
 await assert.rejects(sync('AAAA'),/Damaged/);assert.equal(commits,0);
 await sync(data);assert.equal(active,data);assert.equal(commits,1);
 await sync('corrupt');assert.equal(commits,1);
});
