'use strict';
const test=require('node:test');
const assert=require('node:assert/strict');
const A=require('../ShowPlanner/assets.js');
const B=require('../ShowPlanner/booking.js');
const W=require('../ShowPlanner/warehouse.js');
const S=require('../ShowPlanner/seals.js');
const O=require('../ShowPlanner/operations.js');
require('../ShowPlanner/crew.js');
require('../ShowPlanner/roster.js');

const verified={by:'EC',counted:true};
function fixture(){
  const show={id:'live',name:'<Convention>',venue:'Hall',start:'2028-03-02T11:00',end:'2028-03-03T22:00',
    items:[],events:[],production:O.localProduction()};
  const db={shows:[show],stock:['rx','lead','case'].map(key=>({key,name:key,category:'Audio',owned:8})),warehouseZone:'America/Chicago'};
  const kit={id:'rx-kit',name:'Receiver rack',notes:'',packed:{dimensions:[40,50,60],mass:12},lines:[
    {key:'rx',qty:2,role:'Equipment'},{key:'lead',qty:3,role:'Cable'},{key:'case',qty:1,role:'Case'}]};
  W.upsertKit(db,kit);
  W.applyKit(db,show,kit,1);
  const box=show.fleet.extras[0];
  show.events.push({id:'truck1',title:'Dock to Hall',type:'truck',vehicle:'Van 4',start:'2028-03-02T11:20',end:'2028-03-02T12:00'});
  show.fleet.loads=[{event:'truck1',dir:'out',keys:[box.key]}];
  const assets=['A','B','C','D','X'].map(barcode=>A.register(db,{key:barcode==='X'?'case':'rx',barcode,serial:'SN-'+barcode,home:'Dock'}));
  const tags=['A','sn-b',O.equipmentCode(assets[4].id)];
  const pack=()=>S.seal(db,show,box.key,tags,verified);
  return {db,show,assets,box,tags,pack};
}
function unchanged(db,act,why){
  const original=structuredClone(db);assert.throws(act,why);assert.deepEqual(db,original);
}
test('Printed seal QR passes through the field guide camera decoder',()=>{
  const {pack}=fixture(),r=pack();
  const matrix=require('../ShowPlanner/crew-qr.js').matrix(r.code);
  const width=(matrix.length+8)*6,pixels=new Uint8ClampedArray(width*width*4).fill(255);
  for(let y=0;y<width;y++)for(let x=0;x<width;x++){
    const i=4*(y*width+x);
    if(matrix[Math.floor(y/6)-4]?.[Math.floor(x/6)-4])pixels.fill(0,i,i+3);
  }
  assert.equal(require('../ShowPlanner/jsQR.js')(pixels,width,width).data,r.code);
});
test('Pack against actual case quantities, lock serialized members and keep the pull unchanged',()=>{
  const {db,show,box,pack,assets,tags}=fixture();
  const items=structuredClone(show.items);
  for(const invalid of [['A','SN-A','X'],['A','X'],['A','B','C','X'],['A','unknown','X']])
    unchanged(db,()=>S.seal(db,show,box.key,invalid,verified));
  unchanged(db,()=>S.seal(db,show,box.key,tags,{by:'EC'}),/count/);
  const r=pack();
  assert.match(r.trip,/Van 4/);
  assert.match(r.code,/^SC-[A-Z0-9]{14}$/);
  const html=S.print(show,[r]);
  assert.match(html,/76mm 25mm/);assert.match(html,/&lt;Convention&gt;/);
  assert.ok(html.includes('Scan '+r.code));
  assert.equal(A.canRemove(db,show),false);
  unchanged(db,pack,/unsealed/);
  unchanged(db,()=>A.scan(db,show,'A','checkout'),/sealed/);
  unchanged(db,()=>A.scan(db,show,'C','checkout'),/remaining warehouse pull/);
  unchanged(db,()=>A.register(db,{...assets[0],barcode:'Z'}),/sealed/);
  unchanged(db,()=>A.register(db,{key:'case',barcode:r.code}),/seal/);
  unchanged(db,()=>W.ticket(db,{assetId:assets[0].id}),/sealed/);
  S.scan(db,show,r.code.toLowerCase(),'checkout');
  assert.deepEqual(assets.map(a=>a.showId),['live','live','','','live']);
  assert.equal(B.assetTotals(db).get('rx').checkedOut,2);
  unchanged(db,()=>A.scan(db,show,'B','return'),/sealed/);
  unchanged(db,()=>S.scan(db,show,r.code,'checkout'),/already out/);
  unchanged(db,()=>S.scan(db,show,r.code,'break'),/already out/);
  unchanged(db,()=>S.scan(db,show,r.code,'return',{exceptions:{wrong:'missing'}}),/exception/);
  S.scan(db,show,r.code,'return',{exceptions:{[assets[0].id]:'damaged',[assets[4].id]:'missing'}});
  assert.deepEqual(A.reconciliation(db,show).map(t=>t.result),['Damaged','Returned','Missing']);
  assert.equal(B.assetTotals(db).get('rx').quarantined,1);
  assert.equal(assets[1].location,'Dock');
  assert.ok(assets.every(a=>!a.showId&&!a.sealId));
  assert.equal(A.canRemove(db,show),true);
  unchanged(db,()=>S.scan(db,show,r.code,'return'),/closed/);
  assert.deepEqual(show.items,items);
  S.validate(structuredClone(db));A.validate(db);
});
test('A late capacity failure rolls back every checkout including histories',()=>{
  const {db,show,pack}=fixture();
  const r=pack();
  const other={id:'other',name:'Other',items:[{key:'case',qty:1,ordered:0}],events:[]};
  db.shows.push(other);
  A.register(db,{key:'case',barcode:'Y'});A.scan(db,other,'Y','checkout');
  db.stock.find(p=>p.key==='case').reserved=7;
  unchanged(db,()=>S.scan(db,show,r.code,'checkout'),/verified units/);
  unchanged(db,()=>S.scan(db,other,r.code,'checkout'),/booking/);
  assert.equal(A.reconciliation(db,show).length,0);
  S.scan(db,show,r.code,'break',{note:'Repack'});
  assert.ok(db.assets.every(a=>!a.sealId));
  unchanged(db,()=>S.scan(db,show,r.code,'checkout'),/closed/);
});
test('A swap retires the old label and preserves the original disposition and replacement trip',()=>{
  const {db,show,pack,assets}=fixture();
  const r=pack();
  unchanged(db,()=>S.scan(db,show,r.code,'swap',{id:assets[4].id,tag:'C',by:'EC'}),/same product/);
  const ready=S.scan(db,show,r.code,'swap',{id:assets[0].id,tag:'C',by:'EC'});
  assert.equal(assets[0].sealId,undefined);assert.equal(assets[2].showId,'');
  unchanged(db,()=>S.scan(db,show,r.code,'checkout'),/Unknown/);
  S.scan(db,show,ready.code,'checkout');
  const out=S.scan(db,show,ready.code,'swap',{id:assets[2].id,tag:'D',by:'KT',result:'missing'});
  assert.equal(out.swaps.length,2);assert.equal(assets[2].condition,'missing');assert.equal(assets[3].showId,show.id);
  unchanged(db,()=>A.register(db,{key:'rx',barcode:r.code}),/seal/);
  show.fleet.extras=[];
  S.scan(db,show,out.code,'return');
  assert.deepEqual(A.reconciliation(db,show).map(t=>t.result),['Returned','Missing','Returned','Returned']);
});
test('Stale manifests and corrupted backups cannot silently change a seal',()=>{
  const {db,show,box,pack}=fixture();
  const r=pack();
  for(const tamper of [
    d=>delete d.assets[0].sealId,
    d=>d.assets[0].showId=show.id,
    d=>d.shows[0].seals[0].units.pop(),
    d=>d.shows[0].seals.push(d.shows[0].seals[0]),
    d=>d.shows[0].seals[0].code='INVALID'
  ]){const bad=structuredClone(db);tamper(bad);assert.throws(()=>S.validate(bad))}
  box.contents[0].qty++;
  assert.ok(S.issues(db,show).some(x=>x.includes('changed')));
  unchanged(db,()=>S.scan(db,show,r.code,'checkout'),/changed/);
  S.scan(db,show,r.code,'break');
  box.contents=[];
  const free=S.seal(db,show,box.key,['A'],verified);
  assert.equal(free.units.length,1);
});
test('Phone guide hides locked members, checks in a whole case and rejects stale or damaged case batches',()=>{
  const {db,show,pack}=fixture();
  const r=pack(),packet=()=>O.mobileData(db,show);
  const p=packet();
  assert.deepEqual(p.units.map(a=>a.barcode),[r.code,'C','D']);
  const file=(unit,action)=>({id:show.id,format:'planner-field-1',initials:'QA',tasks:[],lines:[],units:[{...unit,action}]});
  const checkout=file(p.units[0],'checkout'),preview=O.reconcile(db,show,checkout);
  assert.equal(db.assets[0].showId,'');
  Object.assign(show,preview.next);db.assets=preview.assets;
  assert.equal(db.assets[0].showId,show.id);
  unchanged(db,()=>O.reconcile(db,show,checkout),/changed/);
  const out=packet().units[0];
  unchanged(db,()=>O.reconcile(db,show,file(out,'damaged')),/Inspect/);
  const reconciled=O.reconcile(db,show,file(out,'return'));
  assert.equal(reconciled.next.seals[0].status,'returned');
  assert.ok(reconciled.assets.every(a=>!a.showId&&!a.sealId));
});
