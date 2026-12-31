'use strict';
// Only synthetic records. Keep the expected results independent of Planner's
// own reservation sweep, cost preview and dependency traversal.
const {test} = require('node:test');
const assert = require('node:assert/strict');
const planner = '../ShowPlanner/';
const B = global.TSAVBooking = require(planner + 'booking.js');
for (const name of ['crew','assets','calendar','roster','thermal','fleet']) require(planner + name + '.js');
const L = require(planner + 'logistics.js');
const Ops = require(planner + 'operations.js');
const Impact = require(planner + 'impact.js');
const Desk = require(planner + 'desk.js');

const time = minutes => new Date(Date.UTC(2032, 1, 29, 23, minutes)).toISOString().slice(0, 16);
const line = (qty, ordered=0) => ({key:'kit', qty, ordered});
function booking(id, qty=1, start=0, end=60) {
  return {id, name:'Show '+id, start:time(start), end:time(end), items:[line(qty)],
    production:Ops.localProduction(), events:[]};
}
const desk = (...shows) => ({shows, warehouseZone:'America/Chicago',
  stock:[{key:'kit', name:'Camera kit', category:'Video', owned:1}]});

test('Warehouse sweep agrees with per-minute demand for 100 seeded, overlapping multi-show schedules', () => {
  let seed=28371;
  const random = n => (seed = (Math.imul(seed,1664525) + 1013904223) >>> 0) % n;
  for (let trial=0; trial<100; trial++) {
    const windows=Array.from({length:10}, (_,id) => {
      const start=random(90), end=start+1+random(30), qty=random(9), ordered=random(7);
      const show=booking(String(id), qty, start, end);
      show.items[0].ordered=ordered;
      return {start,end,show,draw:Math.max(0,qty-ordered)};
    });
    const db=desk(...windows.map(w=>w.show));
    const owned=random(25), service=random(Math.min(5,owned+1)), reserved=random(owned-service+1);
    Object.assign(db.stock[0], {owned, service, reserved});
    const capacity=owned-service-reserved, snapshot=structuredClone(db);
    const probe=windows[trial%windows.length];
    const {issues,peak}=B.analyze(db, probe.show);
    let otherPeak=0;
    for (let t=0; t<120; t++) {
      const draw=windows.reduce((n,w) => n+(w.start<=t && t<w.end ? w.draw : 0), 0);
      if (probe.start<=t && t<probe.end) otherPeak=Math.max(otherPeak, draw-probe.draw);
      const now=time(t);
      const open=issues.filter(i => i.start<=now && now<i.end);
      assert.equal(open.length, Number(draw>capacity), 'trial '+trial+' at '+now);
      if (open.length) assert.equal(open[0].shortage, draw-capacity);
    }
    assert.equal(peak.get('kit')?.qty || 0, otherPeak);
    assert.deepEqual(db, snapshot);
  }
});

test('After a linked pull vanishes, re-adding that SKU starts a fresh reservation', () => {
  const s=booking('room'), db=desk(s);
  const refresh = qty => Desk.mergeGear(db,s,{products:qty ? [line(qty)] : []}, 'Room.tsav');
  refresh(1);
  L.hold(db,s,'kit','request',{owner:'Video',expires:time(-15)},time(-30));
  L.hold(db,s,'kit','release',{},time(-25));
  assert.equal(B.demandOf(B.linesFor(s).get('kit')),0);
  refresh(0);
  assert.deepEqual(s.items,[]);
  refresh(4);
  L.validate(db);
  assert.equal(s.items[0].qty,4);
  assert.equal(B.analyze(db,s,time(-10)).issues[0]?.shortage ?? 0,3,
    'A released request from the old pull must not hide three missing kits');
});

test('Manual zero and a manual spare survive a save, reopen and linked design refresh', () => {
  const s=booking('room'), db=desk(s);
  const read = qty => ({products:[line(qty)], identity:'room-01', stamp:'save'+qty});
  Desk.mergeGear(db,s,read(2),'Room.tsav');
  db.stock.push({key:'spare',name:'Spare battery',category:'Video',owned:4});
  B.setReservation(s,'kit',0,0);
  B.setReservation(s,'spare',4,1);
  const restored=Desk.validate(JSON.parse(JSON.stringify(db)));
  const next=restored.shows[0];
  Desk.mergeGear(restored,next,read(7),'Room.tsav');
  assert.deepEqual(next.items.map(i=>[i.key,i.qty,i.ordered,i.sourceQty]),[['kit',0,0,7],['spare',4,1,0]]);
  assert.equal(B.conflicts(restored).length,0);
  B.followSource(next.items[0]);
  assert.equal(B.conflicts(restored)[0].shortage,6);
  assert.equal(s.items[0].qty,0);
});

function ratedShow() {
  const s=booking('rate'), db=desk(s);
  L.setRate(db,s,'kit',1000,false);
  s.logistics.factors={show:100,prep:50,travel:0,dark:0};
  L.validate(db);
  return {s,db};
}

test('Day rates preserve fractional percentages until the final currency conversion', () => {
  const {s,db}=ratedShow();
  assert.equal(Ops.summary(db,s).cost,1000);
  s.logistics.factors.show=33.33;
  L.validate(db);
  assert.equal(Ops.summary(db,s).cost,333.30);
});

test('Changing a day percentage after review invalidates the budget and its downstream approvals', () => {
  const {s,db}=ratedShow();
  Impact.prime(db);
  const reviewed=Impact.review(db,s).now;
  Impact.approve(db,s,reviewed,'PM','Initial rate verified');
  assert.equal(Ops.summary(db,s).cost,1000);
  s.logistics.factors.show=50;
  L.validate(db);
  assert.equal(Ops.summary(db,s).cost,500);
  const result=Impact.review(db,s);
  assert.ok(result.roots.some(r=>r.key==='budget'),'Budget changed from $1,000 to $500 without a new review');
  for (const area of ['proposal','approval','invoice','actuals']) assert.ok(result.affected.has(area), area);
  assert.throws(()=>Impact.approve(db,s,reviewed,'PM','Stale review'), /changed/);
});

test('Field import reconciles reversed prerequisite chains, stale assignments and retries without mutating the original', () => {
  const s=booking('tour'), db=desk(s);
  s.production.tasks=Array.from({length:32}, (_,i)=>({
    id:String(i), name:'Cue '+i, who:'Engineer', department:'Video', due:'Prep', done:false,
    requires:i ? [String(i-1)] : []
  }));
  s.production.tasks.push({id:'independent',name:'Test talkback',who:'Audio',requires:[],done:false});
  const issued=Ops.mobileData(db,s).tasks.reverse();
  const file={format:'planner-field-1', id:s.id, initials:'QA',tasks:issued,lines:[],units:[]};
  s.production.tasks[15].who='Replacement';
  const before=structuredClone(db);
  const review=Ops.reviewField(db,s,file);
  assert.equal(review.ok.tasks.length,16);
  const {next}=Ops.reconcile(db,s,review.ok);
  assert.deepEqual(db,before);
  assert.ok(next.production.tasks.every((t,i)=>t.done===(i<15 || t.id==='independent')));
  assert.equal(Ops.reviewField({...db,shows:[next]},next,file).ok.tasks.length,0);
  Ops.setDone(next,'1',false);
  assert.deepEqual(next.production.tasks.filter(t=>t.done).map(t=>t.id),['0','independent']);
});

test('Changes to a reviewed PA hang survive a round trip and reach equipment, rigging, cost and dispatch', () => {
  const s=booking('hang'), db=desk(s);
  const ctx={state:{},scene:{devices:[{key:'pa:box',id:'hang',category:'Audio',qty:8,massKg:20}]}};
  s.production.model=Impact.room(ctx);
  Impact.approve(db,s,Impact.review(db,s).now,'Lead','Reviewed');
  ctx.scene.devices[0].qty=12;
  s.production.model=Impact.room(ctx);
  const restored=Desk.validate(JSON.parse(JSON.stringify(db)));
  const r=Impact.review(restored,restored.shows[0]);
  assert.deepEqual(r.roots.map(i=>i.key), ['sound']);
  for (const area of ['pa','rig','pull','power','cable','packing','trucks','budget','dispatch']) {
    assert.ok(r.affected.get(area)?.some(path=>path[0]==='sound' && path.at(-1)===area), area);
  }
});
