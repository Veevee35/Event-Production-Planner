'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const Biz=require('../ShowPlanner/business.js');
const Assets=require('../ShowPlanner/assets.js');
const Desk=require('../ShowPlanner/desk.js');
function quote(){
  const item={name:'Lighting',detail:'Four fixtures',tier:-1,qty:4,price:100,option:'included'};
  return {...Biz.blankQuote(),company:'Studio A',contact:'Staff <test>',client:'Ballroom',terms:'Thanks & welcome',lines:[
    {...item,id:'a'},{...item,id:'b',tier:1,price:25,option:'selected'},{...item,id:'c',tier:1,qty:.5,price:48,option:'optional'}
  ]};
}
function shift(overrides={}){
  return {id:'1',person:'Chris',role:'Video',note:'',zone:'America/Chicago',start:'2027-01-01T18:00',end:'2027-01-02T04:30',
    rate:45,deduct:30,threshold:8,factor:1.5,breaks:[],...overrides};
}
function request(overrides={}){
  return {id:'co',title:'Add breakout',client:'Client',request:'Move call and add radios',key:'radio',qty:2,equipment:'Radio',
    unit:20,person:'A2',hours:3,rate:50,event:'call',schedule:'Crew call',from:'2027-01-01T08:00',to:'2027-01-01T09:00',
    beforeStart:'2027-01-01T10:00',beforeEnd:'2027-01-01T11:00',other:20,price:300,status:'requested',by:'',decision:'',date:'2026-12-12T12:00:00Z',...overrides};
}
function fixture(){
  const show={name:'Public gala',id:'s',venue:'Main hall',notes:'Private booking',proposal:quote(),timecards:[shift()],
    items:[{key:'radio',qty:4,ordered:0,sourceQty:4}],changeOrders:[request()],events:[
      {id:'call',type:'call',title:'Call',start:'2027-01-01T10:00',end:'2027-01-01T11:00'}],
    budget:{revenue:1200,lines:[{id:'l1',category:'Labor',name:'Private crew',qty:1,rate:45,hours:8,ot:0,factor:1.5},
      {id:'e1',category:'Equipment',name:'Radio',qty:4,rate:20}]}};
  const db={warehouseZone:'America/Chicago',stock:[{key:'radio',name:'Radio',category:'Gear',owned:10}],shows:[show]};
  return {show,db};
}
test('Tier pricing separates shared equipment, selected upgrades and unselected options',()=>{
  const {db,show}=fixture();
  assert.equal(Desk.validate(db),db);
  assert.deepEqual(Biz.prices(show.proposal).map(x=>[x.total,x.optional]),[[400,0],[500,24],[400,0]]);
  assert.deepEqual(Biz.adopt(show,1),{revenue:500,lines:show.budget.lines});
  assert.equal(show.budget.revenue,1200);
  show.proposal.lines[0].option='optional';
  assert.throws(()=>Biz.adopt(show,0),/Include/);
  show.proposal.tiers[2]='PLUS';
  assert.throws(()=>Biz.validate(db),/distinct pricing/);
});
test('Printable proposals and approval copies include selling prices only and escape user-entered markup',()=>{
  const {show,db}=fixture();
  show.proposal.company='A & B <script>stop()</script>';
  for(const data of [Biz.proposalHtml(show),Biz.changeHtml(show,show.changeOrders[0],0)]){
    assert.match(data,/A &amp; B &lt;script&gt;/);
    assert.doesNotMatch(data,/Private|<script|\$45\.00|\$20\.00|\$50\.00/);
  }
  show.proposal.accent='red;background:url(x)';
  assert.throws(()=>Biz.proposalHtml(show),/color/);
  assert.throws(()=>Biz.validate(db));
});
test('Overnight shifts subtract breaks, price overtime, and reject negatives or excess unpaid time',()=>{
  const x=Biz.worked(shift());
  assert.equal(x.regular,8);assert.equal(x.ot,2);assert.equal(x.cost,495);
  assert.throws(()=>Biz.worked(shift({deduct:630})),/Breaks/);
  assert.throws(()=>Biz.worked(shift({rate:-1})),/rate/);
  assert.throws(()=>Biz.worked(shift({end:'2027-01-01T10:00'})),/clock-out/);
});
test('Elapsed shift hours account for daylight saving transitions and gaps',()=>{
  const part=(d,h='04')=>Biz.worked(shift({start:d+'T00:00',end:d+'T'+h+':00',deduct:0}));
  assert.equal(part('2026-03-08').regular,3);
  assert.equal(part('2026-11-01').regular,5);
  assert.throws(()=>part('2026-03-08','02'),/does not exist/);
});
test('Open shifts track pauses and are excluded from actuals until stopped',()=>{
  const start=shift({end:'',deduct:0,zone:'UTC'}),step=(s,action,t)=>Biz.clock(s,action,Date.parse('2027-01-01T'+t+'Z'),t);
  const paused=step(start,'pause','19:00');
  assert.equal(Biz.labor({timecards:[paused]}).cost,0);
  assert.equal(Biz.worked(paused).paused,true);
  assert.throws(()=>step(paused,'pause','19:01'),/already/);
  const resumed=step(paused,'resume','19:10'),next=step(resumed,'pause','20:00'),end=step(next,'stop','20:05');
  assert.equal(Biz.worked(end).unpaid,15);
  assert.equal(Biz.worked(end).cost,82.50);
  assert.equal(start.breaks.length,0);
  assert.throws(()=>step(end,'resume','21:00'),/ended/);
});
test('The same worker cannot double-book timecards across two shows or zones',()=>{
  const {db}=fixture(),other={id:'2',timecards:[shift({person:' chris ',zone:'UTC',start:'2027-01-02T00:01',end:''})]};
  db.shows.push(other);assert.throws(()=>Biz.validate(db),/overlapping/);
  other.timecards[0].start='2027-01-02T10:30';assert.equal(Biz.validate(db),db);
});
test('Change approval commits the operational edits once and freezes the original estimate',()=>{
  const {db,show}=fixture(),base=JSON.stringify(show);
  const declined=Biz.decide(db,show,'co','declined','Client');
  assert.equal(declined.originalEstimate,undefined);
  assert.equal(declined.items[0].qty,4);
  const next=Biz.decide(db,show,'co','approved','Client');
  assert.equal(JSON.stringify(show),base);
  assert.equal(next.items[0].qty,6);assert.equal(next.items[0].manual,true);
  assert.equal(next.events[0].start,'2027-01-01T08:00');
  next.budget={lines:[],revenue:0};
  const plan=Biz.estimate(db,next);
  assert.equal(plan.cost,650);assert.equal(plan.revenue,1500);assert.equal(plan.profit,850);assert.equal(plan.hours,11);
  assert.throws(()=>Biz.decide(db,next,'co','approved','Client'),/pending/);
  assert.throws(()=>Biz.adopt(next,1),/locked/);
  assert.doesNotThrow(()=>Biz.validate({...db,shows:[next]}));
});
test('Signed credits respect existing checkouts, minimum pull and concurrent appointment edits',()=>{
  const {db,show}=fixture();
  const change=request({qty:-4,price:-100});show.changeOrders=[change];
  Assets.register(db,{key:'radio',barcode:'W1'});
  Assets.scan(db,show,'W1','checkout');
  assert.throws(()=>Biz.decide(db,show,'co','approved','Client'),/already out/);
  change.qty=-3;
  const next=Biz.decide(db,show,'co','approved','Client');
  assert.equal(next.items[0].qty,1);assert.equal(Biz.estimate(db,next).revenue,1100);
  show.events[0].start='2027-01-01T09:30';
  assert.throws(()=>Biz.decide(db,show,'co','approved','Client'),/appointment changed/);
  assert.equal(show.items[0].qty,4);
});
test('Report combines incurred labor, repair parts, outstanding and damaged returns without rewriting the estimate',()=>{
  const {db,show}=fixture();
  assert.equal(Biz.closeout(db,show).profit,null);
  for(const barcode of ['A','B']){
    Assets.register(db,{key:'radio',barcode});
    Assets.scan(db,show,barcode,'checkout');
  }
  Assets.scan(db,show,'A','damaged',{note:'Crack'});
  show.incidents=[{id:'1',title:'Delay',status:'Resolved',owner:'PM',notes:'Later doors',when:'2027-01-02T00:00:00Z'}];
  db.tickets=[{title:'Shell',showId:'s',parts:10,status:'closed'},{title:'Wrong booking',showId:'z',parts:100}];
  show.actuals={prepared:'PM',revenue:1150,notes:'Wrap',costs:{Equipment:80,Transportation:25,Hotel:90,'Per diem':20,Other:5,'Cross-rental':30}};
  Biz.validate(db);
  const result=Biz.closeout(db,show);
  assert.equal(result.cost,755);assert.equal(result.profit,395);
  assert.equal(result.planned.profit,760);
  assert.deepEqual(Biz.reportRows(result).find(row=>row[0]==='Labor'),['Labor',360,360,495,135]);
  assert.equal(result.issues.length,4);
  assert.match(Biz.reportHtml(show,result),/Crack/);
  show.actuals.costs.Other=-1;
  assert.throws(()=>Biz.validate(db),/expense/);
});
test('Worker variance matches cost lines to crew names, includes approved hours once and survives budget replacement',()=>{
  const {db,show}=fixture();
  show.budget.lines[0].name='  CHRIS ';
  show.changeOrders[0].person='Chris';
  const next=Biz.decide(db,show,'co','approved','Pat');
  next.budget={lines:[],revenue:0};
  const result=Biz.closeout(db,next);
  assert.equal(result.workers.length,1);
  assert.deepEqual(result.workers[0].slice(1),[11,10,2,510,495,-15]);
  assert.match(Biz.reportHtml(next,result),/Variance USD/);
  const roundTrip=JSON.parse(JSON.stringify({...db,shows:[next]}));
  assert.doesNotThrow(()=>Desk.validate(roundTrip));
  roundTrip.shows[0].originalEstimate.workers[0].hours='eleven';
  assert.throws(()=>Biz.validate(roundTrip));
});
