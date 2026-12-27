'use strict';
const test=require('node:test'),assert=require('node:assert/strict');
const {entries,template,conflicts,buildEntry,gearSpan,csvRows,intersects}=require('../ShowPlanner/calendar.js');
const d=time=>'2027-06-01T'+time;
const show=(id,...events)=>({id,name:'Show '+id,events});
const event=(type,start,end,details={})=>buildEntry({type,start:d(start),end:d(end),...details});

test('a single cut time stays a mark, an overnight run appears on both days, and midnight frees the next day',()=>{
  const cut=event('cut','23:00','23:00');
  const midnight='2027-06-02T00:00',later='2027-06-03T00:00';
  assert.equal(cut.start,cut.end);
  assert.ok(intersects(cut,d('00:00'),midnight));
  const ride=buildEntry({type:'truck',start:d('23:00'),end:'2027-06-02T02:00'});
  assert.ok(intersects(ride,d('00:00'),midnight));
  assert.ok(intersects(ride,midnight,later));
  assert.ok(!intersects({...ride,end:midnight},midnight,later));
  assert.throws(()=>event('truck','09:00','09:00'),/end time/);
  assert.throws(()=>event('flight','23:00','01:00'),/overnight/);
  assert.throws(()=>buildEntry({type:'cut',start:'2027-02-29T23:00'}),/valid/);
});

test('rental days are inclusive in the editor and exclusive on disk, across a leap day',()=>{
  const hire=buildEntry({type:'rental',start:'2028-02-28',end:'2028-02-29',allDay:true,vehicle:'Van 6'});
  assert.equal(hire.start,'2028-02-28T00:00');
  assert.equal(hire.end,'2028-03-01T00:00');
  assert.throws(()=>buildEntry({type:'prep',start:'2027-06-02',end:'2027-06-01',allDay:true}),/overnight/);
  const day=buildEntry({type:'prep',start:'2027-12-31',end:'2027-12-31',allDay:true});
  assert.equal(day.end,'2028-01-01T00:00');
});

test('entry and template dates must be saveable by the planning desk',()=>{
  const partial='0002-06-01';
  assert.throws(()=>buildEntry({type:'call',start:partial+'T09:00'}),/valid/);
  assert.throws(()=>buildEntry({type:'rental',start:partial,end:partial,allDay:true}),/valid/);
  assert.throws(()=>template(partial),/show day/);
  const multiDay=show('a',...template('2027-06-01'));
  assert.throws(()=>template('1000-01-01',multiDay),/date/);
});

test('an active rental may contain its own trip, but not another show’s vehicle or a second rental',()=>{
  const hire=event('rental','07:00','22:00',{people:'Jordan',vehicle:'Truck 2'});
  const run=event('truck','08:00','10:00',{people:'Jordan',vehicle:'truck  2'});
  const other=event('truck','09:30','11:00',{vehicle:'Truck 2'});
  const a=show('a',hire,run);
  assert.equal(conflicts({shows:[a]}).length,0);
  const overlap=conflicts({shows:[a,show('b',other)]});
  assert.equal(overlap.length,2);
  assert.deepEqual(overlap.map(c=>c.end),[d('11:00'),d('10:00')]);
  assert.deepEqual(overlap[0].ids,['a','b']);
  assert.equal(conflicts({shows:[show('a',hire,{...hire})]}).length,1);
  const returned=event('truck','22:00','23:00',{vehicle:'Truck 2'});
  assert.equal(conflicts({shows:[a,show('b',returned)]}).length,0);
});

test('a truck run crossing pickup or return flags just the uncovered time, including after midnight',()=>{
  const van={vehicle:'Van 3'};
  const run=buildEntry({type:'truck',start:d('20:00'),end:'2027-06-02T03:00',...van});
  const hire=buildEntry({type:'rental',start:d('21:00'),end:'2027-06-02T00:00',vehicle:'van  3'});
  const db={shows:[show('a',run,hire)]};
  const gaps=conflicts(db);
  assert.deepEqual(gaps.map(c=>[c.start,c.end]),[[run.start,hire.start],[hire.end,run.end]]);
  assert.ok(gaps.every(c=>c.outsideRental&&c.resource==='vehicle'&&c.rows[0].event===run));
  assert.match(csvRows(entries(db.shows),gaps)[1].at(-1),/outside rental/);
  const renewed={...hire,start:hire.end,end:run.end};
  db.shows[0].events.push({...hire,start:run.start,end:hire.start},renewed);
  assert.deepEqual(conflicts(db),[]);
  renewed.start='2027-06-02T00:30';
  assert.deepEqual(conflicts(db).map(c=>[c.start,c.end]),[[hire.end,renewed.start]]);
  assert.deepEqual(conflicts({shows:[show('a',run)]}),[]);
});

test('flight passengers conflict with a crew call across and within shows, once per person, ignoring empty names',()=>{
  const flight=event('flight','07:00','10:00',{people:'Sam Lee, Jo, Sam  Lee',reference:'EPP 8'});
  const early=event('call','08:05','08:05',{people:'Jo; sam lee'});
  const after=event('call','10:00','10:00',{people:'Sam Lee'});
  const a=show('a',flight,after);
  const results=conflicts({shows:[a,show('b',early)]});
  assert.deepEqual(results.map(c=>c.name),['Jo','sam lee']);
  assert.equal(results[0].start,d('08:05'));
  assert.equal(results[0].end,d('08:06'));
  assert.equal(conflicts({shows:[show('a',flight,early)]}).length,2);
  assert.equal(conflicts({shows:[a,show('b',event('meal','08:00','09:00'))]}).length,0);
});

test('different duties for one person can clash in the same show without flagging shift markers or breaks',()=>{
  const crew={people:'Jordan'};
  const live=event('show','17:00','20:00',crew);
  const strike=event('strike','19:30','21:00',crew);
  const call=event('call','16:00','21:00',crew);
  const meal=event('meal','17:30','18:00',crew);
  const cut=event('cut','21:00','21:00',crew);
  const result=conflicts({shows:[show('a',live,call,meal,cut,strike)]});
  assert.equal(result.length,1);
  assert.deepEqual(result[0].rows.map(r=>r.event),[live,strike]);
  assert.equal(result[0].start,strike.start);
  assert.equal(result[0].end,live.end);
  assert.deepEqual(conflicts({shows:[show('a',live,{...strike,start:live.end})]}),[]);
});

test('gear window covers prep through return, without including the earlier flight or shrinking an existing booking',()=>{
  const events=template('2027-06-01');
  const flight=buildEntry({type:'flight',start:'2027-05-28T19:00',end:'2027-05-28T22:00'});
  const a=show('a',flight,...events);
  const span=gearSpan(a);
  assert.deepEqual(span,{start:'2027-05-31T09:00',end:'2027-06-02T01:30'});
  assert.equal(gearSpan({...a,...span}),null);
  assert.deepEqual(gearSpan({...a,start:d('00:00'),end:'2027-06-05T13:00'}),{start:span.start,end:'2027-06-05T13:00'});
  assert.equal(gearSpan(show('b',flight)),null);
});

test('reusable schedule shifts around the first show and preserves wall times over a DST weekend without reusing IDs',()=>{
  const source=show('a',...template('2027-06-01').map((e,i)=>({...e,id:'e'+i})));
  const copy=template('2027-03-14',source);
  assert.equal(copy[0].start,'2027-03-13T09:00');
  assert.equal(copy.find(e=>e.type==='show').start,'2027-03-14T19:00');
  assert.equal(copy.at(-1).start,'2027-03-15T00:30');
  assert.ok(copy.every(e=>!Object.hasOwn(e,'id')));
  assert.equal(source.events[0].id,'e0');
  assert.equal(source.events[0].start,'2027-05-31T09:00');
});

test('export keeps sorted timestamps, route endpoints, vehicle ID, passengers, notes and overlap names',()=>{
  const route=event('truck','07:00','08:00',{people:'Pat',vehicle:'Truck 8',location:'Shop',destination:'Dock C',notes:'North gate'});
  const tick=event('call','07:30','07:30',{people:'Pat'});
  const db={shows:[show('b',tick),show('a',route)]};
  const table=csvRows(entries(db.shows),conflicts(db));
  assert.equal(table.length,3);
  assert.equal(table[1].length,table[0].length);
  assert.deepEqual(table[1].slice(7),['Pat','Truck 8','Shop','Dock C','','North gate','Pat']);
  assert.equal(table[1][4],'2027-06-01 07:00');
});
