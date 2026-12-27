'use strict';
const test=require('node:test'),assert=require('node:assert/strict'),path=require('node:path'),fs=require('node:fs');
const {rank,shifted,modes,roles}=require('../ShowPlanner/workspace65');
const rows=[{name:'Rigging',type:'Tool',hint:'static load'},{name:'Stage load',type:'Event'},{name:'Load-in',type:'Tool'}];
test('search prioritizes name prefixes, then substrings, then metadata',()=>{
 assert.deepEqual(rank(rows,'   LOAD  '),[rows[2],rows[1],rows[0]]);
 assert.deepEqual(rank(rows,'load    tool'),[rows[2],rows[0]]);
 assert.deepEqual(rank(rows,'not-in-results'),[]);
 assert.deepEqual(rank(rows,''),rows);
});
test('search preserves ties and limits the displayed list',()=>{
 const many=Array.from({length:100},(_,n)=>({name:'Crew '+n,type:'Person'}));
 assert.deepEqual(rank(many,'crew'),many.slice(0,60));
 assert.deepEqual(rank(many,'Person 98'),[many[98]]);
});
test('widget movement respects both ends and leaves original cards intact',()=>{
 const a=Object.freeze(['loadin','ready','picking']);
 assert.deepEqual(shifted(a,0,2),['ready','picking','loadin']);
 assert.deepEqual(shifted(a,2,0),['picking','loadin','ready']);
 for(const [i,j] of [[-1,0],[0,-1],[3,0],[1,3],[0,0]])assert.deepEqual(shifted(a,i,j),a);
});
test('role and mode presets refer to available Operations and Planner tools',()=>{
 const src=f=>fs.readFileSync(path.join(__dirname,'../ShowPlanner',f),'utf8');
 const desk=src('desk.html'),app=src('app.js');
 assert.deepEqual(Object.keys(modes),['Design','Engineering','Management','Deployment','Live']);
 assert(Object.keys(roles).length>=7);
 const check=([primary,secondary])=>{
  for(const id of primary.split(' ').filter(Boolean))assert(desk.includes('id="'+id+'"'),id);
  for(const id of secondary.split(' ').filter(Boolean))assert(app.includes(id+':'),id);
 };
 for(const [mode,...pins] of Object.values(roles)){assert(Object.hasOwn(modes,mode));check(pins)}
 for(const pins of Object.values(modes))check(pins);
});
test('all five workspace lessons have a unique search match and a real illustration',()=>{
 const docs=path.resolve(__dirname,'../../Docs');
 const lessons=JSON.parse(fs.readFileSync(path.join(docs,'Tutorial/workspace65.json'),'utf8'));
 assert.deepEqual(lessons.map(l=>l.id),['search65','role65','dashboard65','layout65','guide65']);
 const records=lessons.map(l=>({name:l.title,type:'Lesson',hint:l.intro,id:l.id}));
 for(const l of lessons){
  assert.equal(rank(records,l.title)[0].id,l.id);
  assert(l.steps.length>=3&&l.check&&l.caption);
  const png=fs.readFileSync(path.join(docs,'Guide',l.image));
  assert.equal(png.toString('hex',0,8),'89504e470d0a1a0a');
  assert(png.readUInt32BE(16)>=1000&&png.readUInt32BE(20)>=600);
 }
});
