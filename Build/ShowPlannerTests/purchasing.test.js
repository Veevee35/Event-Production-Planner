'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const {validate,analyze,schedule}=require('../ShowPlanner/purchasing.js');
const now='2027-01-01T12:00Z';
const sku=()=>({key:'led',name:'LED',spec:{cost:10,capital:400},owned:2,
  sourcing:{rate:null,repeat:100,overhead:10,qty:1,horizon:24,opportunities:[]}});
const show=(id,day,qty)=>({id,name:id,start:day+'T08:00',end:day+'T20:00',items:[{key:'led',qty,ordered:0}]});
function model(){
 const db={warehouseZone:'UTC',stock:[sku()],shows:[show('prior','2026-09-01',3),show('next','2027-02-14',4)]};
 db.shows[0].rentals=[{key:'led',qty:1,quoteId:'one',status:'returned',quotes:[{id:'one',unit:160,fees:25}],
   pickup:'2026-08-31T08:00',returnedAt:'2026-09-02T08:00'}];
 db.assets=[{key:'led',id:'a',condition:'ready'}];
 db.tickets=[{assetId:'a',parts:40,status:'closed',closed:'2026-10-01'}];
 return db;
}
const line=db=>analyze(db,now).rows[0];
test('prior and booked demand are alternatives, fees excluded, maintenance allocated per unit',()=>{
 const db=model(),before=JSON.stringify(db);
 validate(db);
 const r=line(db);
 assert.equal(r.spend,185);
 assert.equal(r.usage,1);
 assert.equal(r.upkeep,30);
 assert.equal(r.pastSavings,150);
 assert.equal(r.futureSavings,150);
 assert.equal(r.annual,120);
 assert.equal(r.months,40);
 assert.equal(r.decision,'Retain');
 assert.equal(JSON.stringify(db),before);
});
test('lost work and pipeline use separate windows, probability and marginal quantity',()=>{
 const db=model(),s=db.stock[0].sourcing;
 const job={label:'Summit',qty:3,margin:100,kind:'Lost',date:'2026-11-01',chance:50};
 s.opportunities=[{...job,id:'past'},{...job,id:'pipeline',kind:'Pipeline',date:'2027-01-02'},
   {...job,id:'stale',date:'2024-07-12'},{...job,id:'closed',kind:'Closed'}];
 validate(db);
 assert.equal(line(db).annual,220);
 assert.equal(line(db).decision,'Buy 1');
 s.qty=2;
 assert.equal(line(db).annual,440);
 assert.equal(line(db).decision,'Buy 2');
 s.opportunities[0].chance=101;
 assert.throws(()=>validate(db));
 s.opportunities[0].chance=0;
 s.opportunities[1].id='past';
 assert.throws(()=>validate(db));
});
test('a marginal unit is never promised twice, even when the earliest overlapping job returns first',()=>{
 const jobs=[{id:'a',start:1,end:3,units:1,rate:200},{id:'b',start:2,end:5,units:1,rate:100},
   {id:'c',start:3,end:4,units:1,rate:200},{id:'d',start:5,end:7,units:2,rate:75}];
 assert.deepEqual(schedule(jobs,1,1),{peak:2,gain:175,unknown:0,units:2});
});
test('missing prices or counts cannot produce purchase advice, and service holds block retirement',()=>{
 const db=model(),p=db.stock[0];
 delete db.shows[0].rentals;
 assert.equal(line(db).decision,'Review');assert.equal(line(db).annual,null);
 p.sourcing.rate=400;p.owned=null;
 assert.equal(line(db).decision,'Review');
 p.owned=2;db.shows=[show('old','2023-12-03',2)];
 assert.equal(line(db).decision,'Retire review');
 db.assets[0].condition='damaged';assert.equal(line(db).decision,'Service review');
 db.assets[0].condition='ready';db.shows.push(show('future','2027-02-01',3));
 db.shows[1].logistics={holds:[{key:'led',status:'Queued'}]};
 assert.equal(line(db).decision,'Retain');assert.equal(line(db).watch,3);
});
