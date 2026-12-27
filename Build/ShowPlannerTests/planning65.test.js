'use strict';
const {test}=require('node:test'),assert=require('node:assert/strict');
const planning=require('../ShowPlanner/planning65'),desk=require('../ShowPlanner/desk');
const biz=require('../ShowPlanner/business'),tools=require('../ShowPlanner/production-tools');
require('../ShowPlanner/crew');require('../ShowPlanner/roster');require('../ShowPlanner/fleet');
const dbEmpty=()=>({stock:[],shows:[]}),uid=()=>crypto.randomUUID();
const brief=()=>({...planning.defaults(dbEmpty()),start:'2027-06-01T08:00',venue:'East room',lead:'Show lead'});
const product=(key,owned,cost,io='DMX',setup=4)=>({name:'Item '+key,category:'Lighting',owned,key,setup65:setup,
 spec:{family:'Wash',io,weight:6,power:140,width:300,depth:200,height:228,output:90,cost}});
const testShow=()=>({id:'a',name:'Main',items:[{key:'a',qty:4,ordered:0}],events:[],start:'2027-05-01T07:00',end:'2027-05-01T22:00'});
test('builder creates a fully editable booking from four event types without mutating source counts',()=>{
 for(const preset of ['Concert','Conference','Banquet','Worship']){
  const db=dbEmpty(),b={...brief(),preset},d=planning.draft(db,b,uid);
  assert.equal(db.shows.length,0);assert.equal(db.stock.length,0);
  assert.equal(d.show.roster[0].name,b.lead);assert.equal(d.show.events.find(e=>e.type==='show').title,b.name);
  assert.equal(d.show.roster.length,d.show.loadPlan.crew);
  assert.equal(d.show.production.tasks.length,d.show.loadPlan.steps.length);
  assert.equal(d.show.items.find(i=>i.key==='seat').qty,b.guests);
  assert.equal(d.show.items.find(i=>i.key==='camera').qty,b.cameras);
  assert.equal(d.show.items.some(i=>i.key==='round'),preset==='Banquet');
  assert(d.additions.every(p=>p.owned==null));
  db.shows.push(d.show);db.stock.push(...d.additions);desk.validate(db);
  assert.equal(biz.estimate(db,d.show).cost,d.cost);
  assert.equal(tools.sequence(d.show.loadPlan).length,d.show.production.tasks.length);
 }
});
test('brief conversion checks metric boundaries and supports a selected warehouse profile',()=>{
 const db={shows:[],stock:[product('spot',40,10)]},b=brief();
 const {rows,show}=planning.draft(db,b,uid,{'design65:wash':{key:'spot',qty:8}});
 assert.equal(show.items.find(i=>i.key==='spot').qty,8);assert.equal(rows.find(i=>i.key==='spot').rate,10);
 assert.equal(planning.nativeRequest(b).widthCm,2438.4);
 assert.throws(()=>planning.program({...b,stream:true,video:false}));
 assert.throws(()=>planning.nativeRequest({...b,guests:20001}));
 assert.throws(()=>planning.draft(db,b,uid,{'design65:wash':{key:'deleted'}}));
});
test('optimizer checks interfaces, expiry, paid orders, available stock and physical checkouts',()=>{
 const show=testShow(),stock=[product('a',7,25),product('b',2,10),product('c',9,1,'Other'),product('d',6,12)];
 const other={...testShow(),id:'other',items:[{key:'b',qty:1,ordered:0}]};
 const db={shows:[show,other],stock};
 show.items[0].ordered=1;
 db.assets=[{id:'one',key:'a',showId:'a',condition:'ready'}];
 const r=planning.optimize(db,show,'Cost');
 assert.deepEqual(r.moves.map(x=>[x.to,x.qty]),[['b',1],['d',1]]);assert.equal(r.after[0],22);
 const next=planning.applyMoves(db,show,'Cost',r.moves);
 assert.equal(show.items[0].qty,4);assert.equal(next.items[0].qty,2);assert.equal(next.items[0].ordered,1);
 assert.equal(next.substitutions.length,2);stock[1].owned=1;
 assert.throws(()=>planning.applyMoves(db,show,'Cost',r.moves));
 show.picks=[{}];assert.equal(planning.optimize(db,show).moves.length,0);
});
test('optimizer respects supply across requests and can reprioritize preparation time',()=>{
 const show=testShow(),stock=[product('a',3,16),product('b',3,14),product('c',1,7,'DMX',8),product('d',2,10,'DMX',1)];
 show.items.push({key:'b',qty:3,ordered:0});
 const db={shows:[show],stock};
 const cheap=planning.optimize(db,show,'Cost'),quick=planning.optimize(db,show,'Setup time');
 assert.equal(cheap.moves.reduce((n,x)=>n+x.qty,0),3);
 assert.equal(quick.moves.reduce((n,x)=>n+x.qty,0),2);
 assert.equal(cheap.moves.filter(x=>x.to==='c').reduce((n,x)=>n+x.qty,0),1);
 assert(cheap.after[0]<quick.after[0]);assert(quick.after[3]<cheap.after[3]);
});
test('residual assignment preserves a scarce high-output fixture for the position needing it',()=>{
 const show=testShow(),stock=[product('a',1,50),product('b',1,45),product('c',1,8),product('d',1,12)];
 show.items=[{key:'a',qty:1,ordered:0},{key:'b',qty:1,ordered:0}];
 stock[1].spec.output=110;stock[2].spec.output=120;
 const r=planning.optimize({shows:[show],stock},show,'Cost');
 assert.deepEqual(r.moves.map(x=>x.from+x.to).sort(),['ad','bc']);assert.equal(r.after[0],20);
});
test('critical path accounts for float, a controlled delay and elapsed margin to doors',()=>{
 const plan={crew:4,start:'2027-05-01T10:00',steps:[['a',80,[]],['b',55,[]],['c',20,['a','b']]].map(([id,minutes,after])=>({id,label:id,minutes,after,people:2}))};
 const targets={rehearsal:'2027-05-01T11:50',doors:'2027-05-01T12:30',rehearse:30,step:'b',delay:60};
 const {base,modified,impact,after}=planning.critical(plan,[],targets);
 assert.equal(base.schedule.find(x=>x.id==='b').float,25);assert.equal(impact,35);assert.equal(after.slip,25);assert.equal(after.risk,15);
 assert.deepEqual(modified.critical.map(t=>t.id),['b','c']);
 const s=testShow();s.events=planning.scheduleEvents(s,modified.schedule,uid);assert.equal(planning.scheduleEvents(s,base.schedule,uid).length,3);
 plan.crew=2;assert.equal(planning.analyzePath(plan).critical.length,3);
 plan.steps[0].after=['c'];assert.throws(()=>planning.analyzePath(plan),/circular/);
});
test('case availability and named operators are respected by the critical path',()=>{
 const plan={crew:4,start:'2027-05-01T10:00',steps:['a','b'].map(id=>({id,label:id,minutes:50,after:[],people:1,who:'Lee',caseId:'case'}))};
 assert.throws(()=>planning.analyzePath(plan,[]),/case/);
 const data=planning.analyzePath(plan,[{id:'case',available:'2027-05-01T10:30'}]);
 assert.equal(data.duration,130);assert.equal(data.critical.length,2);
});
test('production book embeds indexed drawings and checks while excluding financial and private fields',()=>{
 const b=brief(),d=planning.draft(dbEmpty(),b,uid),show=d.show;
 show.venue='<script>outside</script>';show.roster[0].contact='PRIVATE';show.portal={key:'SECRET'};show.budget.lines[0].name='HIDDEN PRICE';
 show.production.placement=[{id:'1',name:'Mixer 1',x:2,y:5,z:4,yaw:0,qty:1}];
 show.production.cables=[{id:'A1',from:'Podium',to:'Mixer',media:'XLR'}];
 const db={stock:d.additions,shows:[show]},book=planning.productionBook(db,show);
 assert.match(book,/Mixer 1/);assert.match(book,/Podium/);assert.match(book,/&lt;script&gt;/);assert.match(book,/Position register/);
 assert.doesNotMatch(book,/PRIVATE|SECRET|HIDDEN PRICE|<script>/);
 show.book65={contacts:true};assert.match(planning.productionBook(db,show),/PRIVATE/);
});
test('historical model excludes future data, distinguishes missing costs and flags repeated hires',()=>{
 const show=testShow(),history={...testShow(),id:'b',start:'2024-01-01T08:00',end:'2024-01-01T22:00',result63:{setup:90}};
 const future={...history,id:'c',start:'2099-01-01T08:00',end:'2099-01-01T22:00'};
 history.items[0].ordered=2;
 const db={stock:[product('a',3,16)],shows:[show,history,future]};
 const api={estimate:()=>({hours:20,revenue:1000}),closeout:()=>({pay:{regular:9,ot:2,list:[{person:'A'}]},planned:{hours:10},recorded:{revenue:500},profit:100})};
 const f=planning.predict(db,show,api);assert.equal(f.history.length,1);assert.equal(f.matched.value,22);assert.equal(f.profit,200);
 assert.equal(f.risk[0].rental,1);assert.equal(f.risk[0].missing,1);
 const partial=planning.predict(db,show,biz);assert.equal(partial.margin,null);assert.equal(partial.matched,null);assert.equal(partial.setup.value,90);
});
