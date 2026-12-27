'use strict';
const {test}=require('node:test'),assert=require('node:assert/strict');
const tour=require('../ShowPlanner/tour64'),team=require('../ShowPlanner/team'),review=require('../ShowPlanner/recovery64');
const day='2027-02-01T';
const source={id:'a',name:'Opening',start:day+'10:00',end:day+'13:00',items:[{key:'m',qty:5,ordered:2}],events:[]};
const stop={id:'b',name:'Close',start:day+'15:00',end:day+'17:00',items:[{key:'m',qty:2,ordered:1},{key:'x',qty:6}],events:[]};
const db={shows:[source,stop],stock:[{name:'Microphone',category:'Audio',key:'m',owned:9}]};
test('tour comparison preserves local stock, flags impossible travel and keeps the master unchanged',()=>{
 const trip={master:'a',stops:[{id:'b',travel:150},{id:'a',travel:0}]};
 const [,s]=tour.route(db,trip);assert.equal(s.gap,-30);assert.equal(s.needs.length,1);
 const raised=tour.raise(s);assert.equal(raised[0].qty,5);assert.equal(raised[0].ordered,1);assert.equal(raised[1].qty,6);assert.equal(stop.items[0].qty,2);
 assert.throws(()=>tour.validate({...db,tours64:[{id:'t',name:'One',master:'c',stops:[]}]}));
});
test('rider import keeps departments, respects explicit totals and handles ambiguous products',()=>{
 const [a,b]=tour.parseRider('[Stage]\nClear lectern\nAudio | Hosts | 7 | Microphone',db.stock,()=>crypto.randomUUID());
 assert.equal(a.department,'Stage');assert.equal(tour.gap(source,a),null);
 assert.equal(tour.gap(source,b),2);assert.equal(tour.gap(stop,b),5);
 const [x]=tour.parseRider('Audio | Hosts | 2 | Microphone',[...db.stock,...db.stock],()=>1);
 assert.equal(x.key,'');assert.throws(()=>tour.parseRider('A | B | -3',[],()=>1));
});
test('profit options include overtime, contracted labor and schedule extension without changing price',()=>{
 const base={cost:2000,profit:1000};
 const m={people:2,rate:50,regular:3,ot:2,factor:1.5,subs:80,subHours:3,equipment:-400,transport:100,days:2,daily:300,revenue:4000};
 assert.deepEqual(tour.estimate(base,m),{costs:3140,profit:860,labor:600,change:-140,margin:21.5});
 assert.throws(()=>tour.estimate(base,{...m,equipment:-4000}));assert.equal(base.cost,2000);
});
test('booking transfer excludes other clients, credentials and live state and creates an undated copy',()=>{
 const pack=tour.bundle(db,{...source,portal:{key:'secret'}},{current:{title:'Now',departments:['Video'],phase:'Go'},cues:[]});
 assert(!JSON.stringify(pack).includes('secret'));assert.equal(pack.stock[0].owned,undefined);
 const {s,candidate}=tour.restore(db,pack,()=>'new',tour.validate);
 assert.equal(candidate.stock.length,1);assert.equal(s.start,'');assert.equal(s.queue64[0].phase,undefined);assert.equal(db.shows.length,2);
 assert.throws(()=>tour.restore(db,{...pack,format:'other'},()=>'',tour.validate));
});
test('three-way resolution chooses independent fields and preserves concurrent changes',()=>{
 const original={...db},mine=structuredClone(db),theirs=structuredClone(db);
 mine.shows[0].name='Desk one';theirs.shows[0].name='Desk two';mine.shows[0].venue='A';theirs.shows[0].venue='B';
 theirs.shows[1].name='Rehearsal';mine.shows[0].notes='Pending';
 const r=review.plan(team,original,mine,theirs);assert.equal(r.fields.length,2);assert.throws(()=>r.apply({v0:'shared'}));
 const next=r.apply({v0:'shared',v1:'local'});assert.equal(next.shows[0].name,'Desk two');assert.equal(next.shows[0].venue,'A');
 assert.equal(next.shows[0].notes,'Pending');assert.equal(next.shows[1].name,'Rehearsal');
});
test('3D merge groups rotations and allows distinct local position and remote settings',()=>{
 const m={name:'Camera',id:'cam',kind:1,family:'Camera',pose:[1,0,0,0,0,0,1,1,1,1],state:'{"zoom":5,"focus":8}'};
 const r={...m,pose:[2,0,0,0,1,0,0,1,1,1],state:'{"zoom":7,"focus":20}'};
 const plan=review.design(m,r),v=plan.apply({v0:'local',v1:'shared',v2:'local',v3:'shared'});
 assert.deepEqual(v.pose,[1,0,0,0,1,0,0,1,1,1]);assert.deepEqual(JSON.parse(v.state),{zoom:5,focus:20});
 assert.throws(()=>review.design(m,{...r,family:'Light'}));
});
test('archived cues survive an empty server, reject invalid data and strip purchase commitments',()=>{
 const cue={title:'Video',departments:['Video']};
 const pack=tour.bundle(db,source,{current:cue,cues:Array(300).fill(cue)});
 const {s}=tour.restore(db,pack,()=>'restored',tour.validate);
 assert.equal(s.items[0].ordered,0);assert.equal(source.items[0].ordered,2);
 const again=tour.bundle(db,s,{current:null,cues:[]});
 assert.equal(again.cues.length,301);
 assert.throws(()=>tour.restore(db,{...pack,cues:[{...cue,seconds:-1}]},()=>'x',tour.validate));
 assert.throws(()=>tour.restore(db,{...pack,cues:[{...cue,departments:['Unknown']}]},()=>'x',tour.validate));
});
