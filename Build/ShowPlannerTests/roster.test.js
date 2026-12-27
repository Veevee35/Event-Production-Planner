'use strict';
const test=require('node:test'),assert=require('node:assert/strict');
const R=require('../ShowPlanner/roster.js');
const Cal=require('../ShowPlanner/calendar.js');
const Desk=require('../ShowPlanner/desk.js');
const hubs=require('../ShowPlanner/airports.js');
function sample(){
  const show={id:'1',name:'Event',venue:'Theatre',venueZone:'America/New_York',events:[],items:[],
    production:{leads:{Lighting:{lead:'Jo'}},tasks:[{id:'t1',name:'Patch',department:'Lighting',who:'Jo',due:'At load-in',done:false}]}};
  const db={shows:[show],stock:[],warehouseZone:'America/Chicago'};
  const at=time=>'2027-03-27T'+time;
  const add=(id,type,a,b,details={})=>show.events.push({id,...Cal.buildEntry({type,start:at(a),end:at(b),...details})});
  add('meal','meal','11:00','12:00');
  add('flight','flight','05:00','08:00',{people:'Jo, Sam',location:'MSP',destination:'JFK',reference:'XY102'});
  add('private','flight','06:00','09:00',{people:'Kyle',reference:'PRIVATE'});
  add('call','call','09:30','09:30',{people:'Jo'});
  add('ride','truck','08:00','09:00',{people:'Jo',vehicle:'Shuttle'});
  add('cut','cut','22:30','22:30');
  const jo={id:'person',name:'Jo',role:'Engineer',notes:'Never share',contact:'Office',status:'accepted',availability:'available'};
  show.roster=[jo];
  return {show,db,jo,at};
}
test('A personal itinerary contains the assigned work and shared meals and cuts, excluding another person’s flight and private records',()=>{
  const {db,show,jo}=sample();
  const p=R.packet(db,show,jo);
  assert.deepEqual(p.events.map(e=>e.id),['flight','ride','call','meal','cut']);
  assert.equal(p.tasks[0].name,'Patch');
  const html=R.printPacket(p);
  assert.match(html,/Shuttle/);assert.match(html,/XY102/);
  assert.doesNotMatch(html,/Sam|PRIVATE|Never share|Office/);
  assert.match(html,/09:00 America\/New_York/);
  const invite=Desk.ics(R.personalCalendar(show,jo,p),new Date(0),db);
  assert.match(invite,/UID:1-crew-person-flight@/);
  assert.match(invite,/DTSTART:20270327T100000Z/);
  assert.doesNotMatch(invite,/Sam|PRIVATE|Never share|Office/);
  assert.deepEqual(R.suggestions(show).map(m=>m.name),['Sam','Kyle']);
  jo.general=false;jo.taskIds=[];
  assert.equal(R.packet(db,show,jo).events.length,3);
  assert.equal(R.packet(db,show,jo).tasks.length,0);
});
test('Individual acknowledgment remains current across unrelated changes and is invalidated by call changes',()=>{
  const {db,show,jo,at}=sample();
  assert.throws(()=>R.acknowledge(db,show,jo),/Issue/);
  R.issue(jo,R.packet(db,show,jo));R.acknowledge(db,show,jo);
  show.events.find(e=>e.id==='private').title='Changes';
  show.production.tasks[0].done=true;
  assert.equal(R.packet(db,show,jo).acknowledged,true);
  const call=show.events.find(e=>e.id==='call');
  call.start=call.end=at('09:35');
  const p=R.packet(db,show,jo);
  assert.equal(p.acknowledged,false);assert.equal(p.revision,2);
  assert.throws(()=>R.acknowledge(db,show,jo),/Issue/);
  R.issue(jo,p);R.acknowledge(db,show,jo);
  assert.equal(R.packet(db,show,jo).revision,2);
  assert.match(jo.history[1].action,/R1/);assert.match(jo.history[3].action,/R2/);
  assert.deepEqual(R.validate(structuredClone(db)),db);
});
test('Crew changes update the calendar’s assignments, conflicts, reply history and availability checks',()=>{
  const {db,show,jo,at}=sample();
  R.assign(show,{...jo,name:'Joe',from:at('09:30'),status:'invited'},jo,new Set(['flight','ride','private']));
  assert.equal(show.events.find(e=>e.id==='flight').people,'Sam, Joe');
  assert.equal(show.events.find(e=>e.id==='call').people,'');
  assert.equal(Cal.conflicts(db).filter(c=>c.name==='Joe').length,2);
  R.assign(show,{...jo,status:'accepted'},jo,new Set(['flight','ride']));
  assert.equal(Cal.conflicts(db).length,0);
  assert.match(R.issues(db,show).join(' '),/Outside availability/);
  assert.equal(jo.history[0].action,'Invited');assert.equal(jo.history.at(-1).action,'Accepted');
  assert.throws(()=>R.assign(show,{...jo,id:'p2',name:' joe '},null,new Set()),/already/);
  R.assign(show,null,jo);
  assert.equal(show.roster.length,0);assert.equal(show.events[1].people,'Sam');
  R.assign(show,{...jo,id:'sam',name:'Sam'},null,new Set());
  assert.equal(show.events[1].people,'Sam');
});
test('Airport codes, remembered overrides, intercontinental and westbound flights preserve absolute instants',()=>{
  const {db,show}=sample();
  for(const [code,z] of Object.entries(hubs)){
    assert.match(code,/^[A-Z]{3}$/);assert.doesNotThrow(()=>R.formatter(z));
  }
  assert.equal(R.airport(db,'Minneapolis (MSP)'),'America/Chicago');
  assert.equal(R.airport(db,'San Francisco'),'');
  assert.equal(R.airport(db,'lax'),'America/Los_Angeles');
  assert.equal(R.airport(db,'JFK Terminal 4'),'America/New_York');
  const raw={type:'flight',location:'JFK',destination:'LAX',clockMode:'airports',start:'2027-03-27T11:30',end:'2027-03-27T15:00'};
  const e=Cal.entryWithZone(raw,db,show,R);
  assert.equal(e.start,'2027-03-27T10:30');assert.equal(e.end,'2027-03-27T17:00');
  assert.throws(()=>Cal.entryWithZone({...raw,location:'XXX'},db,show,R),/Time zones/);
  db.airportZones={XXX:'Asia/Tokyo'};
  const overnight=Cal.entryWithZone({...raw,location:'XXX',start:'2027-03-27T17:30',end:'2027-03-27T11:30'},db,show,R);
  assert.equal(overnight.start,'2027-03-27T03:30');assert.equal(overnight.end,'2027-03-27T13:30');
  assert.equal(Cal.entryWithZone({...raw,clockMode:'venue'},db,show,R).end,'2027-03-27T14:00');
});
test('Seasonal offsets come from the event date. Missing times are rejected, repeated times consistently use the earlier instant',()=>{
  const {db}=sample();
  assert.equal(R.utc(db,'2027-01-01T09:00'),'2027-01-01T15:00');
  assert.equal(R.utc(db,'2027-07-01T09:00'),'2027-07-01T14:00');
  assert.throws(()=>R.utc(db,'2027-03-14T02:30'),/does not exist/);
  assert.equal(R.utc(db,'2027-11-07T01:30'),'2027-11-07T06:30');
  assert.equal(R.convert('2027-01-01T00:00','UTC','Asia/Kathmandu'),'2027-01-01T05:45');
});
test('CSV includes local dates and clocks, ICS uses UTC with calendar-day exceptions',()=>{
  const {db,show}=sample();
  show.events.push({id:'a',...Cal.buildEntry({allDay:true,start:'2027-03-26',end:'2027-03-26'})});
  const csv=Cal.csvRows(Cal.entries([show]),[],db);
  assert.match(csv.find(r=>r.includes('XY102')).at(-1),/Arrive JFK/);
  const rows=Desk.ics(show,new Date(0),db);
  assert.match(rows,/DTSTART:20270327T100000Z/);
  assert.match(rows,/DTSTART;VALUE=DATE:20270326/);
});
test('Malformed backup data cannot become a new operating calendar and packet HTML is escaped',()=>{
  const {db,jo,show}=sample();
  assert.throws(()=>R.validate({...db,warehouseZone:'Nowhere/Unrecognized'}));
  assert.throws(()=>R.validate({...db,airportZones:{ABC:'Invalid'}}));
  assert.throws(()=>R.validate({...db,shows:[{...show,roster:[jo,jo]}]}));
  assert.throws(()=>R.validate({...db,shows:[{...show,roster:[{...jo,status:'bad'}]}]}));
  show.events[0].notes='<img src=x onerror=x>';
  assert.doesNotMatch(R.printPacket(R.packet(db,show,jo)),/<img/);
});
