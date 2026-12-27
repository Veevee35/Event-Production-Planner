'use strict';
const test=require('node:test');
const assert=require('node:assert/strict');
const F=require('../ShowPlanner/fieldtools.js');
const T=require('../ShowPlanner/thermal.js');
const Units=require('../ShowPlanner/units.js');
const booking=require('../ShowPlanner/booking.js');
const venue=()=>({id:'event',name:'Indoor <demo>',items:[],fieldbook:{},production:{imperial:false,
  cases:[{id:'C01',dimensions:[125,85,60]}],cables:Array.from({length:6},(_,i)=>({
    id:'V'+(i+1),parent:'BND-001',media:'SDI',signal:'Video',packed:15,from:'Processor',fromId:'p',to:'Wall',toId:'w',toPort:'B'+(i+1)
  }))}});
const verify=s=>F.validate({shows:[s],stock:[]});
test('Six-leg loom has distinct tails, both end labels, two long breakouts and a stable destination swap',()=>{
  const s=venue(),lines=T.rows(s);
  const loom={id:'loom',name:'Production',trunk:10,legs:lines.map((r,i)=>({
    id:r.id,code:r.code,slot:i+1,a:.5,b:i<4?.5:2,plugA:'BNC male',plugB:'BNC female'
  }))};
  s.fieldbook.looms=[loom];verify(s);
  const before=structuredClone(loom);
  F.swap(loom,'V1',6);
  assert.deepEqual(loom.legs.slice(1,5),before.legs.slice(1,5));
  assert.deepEqual(loom.legs.map(l=>l.slot),[6,2,3,4,5,1]);
  assert.deepEqual(F.loomRows(s,loom).map(l=>l.needed),[11,11,11,11,12.5,12.5]);
  const html=F.loomDocument(s,loom,Units.forScene({}));
  assert.match(html,/10 m trunk/);
  assert.ok(!html.includes('<demo>'));
  for(const r of lines)assert.ok(html.includes(r.qrA)&&html.includes(r.qrB));
  assert.deepEqual(F.issues({},s),[]);
  s.production.cables[0].packed=8;
  assert.match(F.issues({},s)[0],/Re-patched/);
  loom.legs[0].code=T.rows(s)[0].code;
  assert.match(F.issues({},s)[0],/Short/);
  loom.legs[0].slot=2;
  assert.throws(()=>verify(s));
});
test('Printer calibration adjusts feed, keeps width and QR, retains independent stock and checks bounds',()=>{
  const s=venue(),a=T.profile({id:'a',device:'A',width:18,length:76,margin:2,measured:98}),b={...a,id:'b',device:'B',measured:100};
  const db={shows:[s],tapeProfiles:[a,b]};
  F.validate(db);
  assert.equal(T.cut(a),77.551);
  assert.equal(T.cut(b),76);
  assert.match(F.reference(a),/size:108mm 18mm/);
  assert.match(F.reference(a,true),/size:110.2041mm 18mm/);
  const list=T.rows(s),html=T.print(s,[list[0]],a);
  assert.match(html,/size:77.551mm 18mm/);
  assert.match(html,/viewBox="0 0 76 18"/);
  for(const side of ['A','B']){
    const code=list[0]['qr'+side];
    assert.ok(html.includes(code));assert.equal(T.resolve(list,code).end,side);
  }
  assert.throws(()=>T.profile({...a,width:12}));
  assert.throws(()=>T.profile({...a,length:300}));
  assert.throws(()=>T.profile({...a,measured:0}));
  assert.throws(()=>F.validate({...db,tapeProfiles:[a,{...b,device:'a'}]}));
});
test('Venue checks flag tight doors, unknown turns, tipping and undersized freight elevators',()=>{
  const s=venue();
  const door={id:'1',name:'Dock',kind:'Door',width:80,height:200,depth:null};
  const turn={id:'2',name:'Hall',kind:'Turn',width:170,depth:null,height:210};
  const lift={id:'3',name:'Lift',kind:'Elevator',width:90,height:200,depth:120};
  const box=s.production.cases[0].dimensions;
  assert.equal(F.fit(box,door),'Blocked');assert.equal(F.fit(box,door,true),'Tip required');
  assert.equal(F.fit(box,turn),'Site check');
  assert.equal(F.fit(box,{...turn,depth:140}),'Check turn envelope');
  assert.equal(F.fit(box,lift),'Blocked');
  s.fieldbook.access=[{id:'a',name:'East',steps:[door,turn,lift],tip:false}];
  assert.match(F.issues({},s,'access')[0],/C01/);
  s.fieldbook.access.push({id:'b',name:'West',tip:false,steps:[{...door,width:105},{...turn,depth:175},{...lift,depth:130}]});
  verify(s);assert.deepEqual(F.issues({},s,'access'),[]);
});
test('A 12U rack rejects double reservations, preserves cabling at a new U and shows both views',()=>{
  const s=venue();
  const receiver={id:'rx',name:'Receiver',size:2,start:5,side:'Both',device:'d:p'};
  const blank={id:'blank',name:'Blank',size:1,start:6,side:'Front',device:''};
  const rack={id:'rack',name:'Mix rack',units:12,items:[receiver,blank]};
  s.fieldbook.racks=[rack];
  assert.throws(()=>verify(s),/U6/);
  blank.start=7;verify(s);
  const initial=structuredClone(s.production.cables);
  for(const face of ['Front','Rear'])assert.deepEqual(F.rackRows(rack,face,F.graph(s).nodes).filter(t=>t.item?.id==='rx').map(t=>t.u),[6,5]);
  receiver.start=9;verify(s);
  assert.deepEqual(s.production.cables,initial);
  assert.deepEqual(F.rackRows(rack,'Rear',F.graph(s).nodes).find(t=>t.u===10).device.cables,initial.map(c=>c.id));
  receiver.start=12;assert.throws(()=>verify(s));
});
test('Power preview follows a breaker to its processor and the resulting picture loss without editing the show',()=>{
  const s=venue();
  const devices=[{id:'p',name:'LED processor',key:'processor'},{id:'w',name:'Videowall',key:'led'}];
  const power={services:[{id:'s',name:'Mains'}],panels:[{id:'d',name:'Rack',service:'s',branches:[{id:'1',label:'A'},{id:'2',label:'B'}]}],
    assignments:[{id:'a',key:'processor',branch:'1',qty:1},{id:'b',key:'led',branch:'2',qty:1}]};
  s.production.field=F.snapshot({state:{power},scene:{devices}});
  verify(s);const before=JSON.stringify(s);const model=F.graph(s);
  const preview=F.impact(model,'branch:1');
  assert.deepEqual(preview.map(r=>[r.node.name,r.effect]),[['Rack / A','Offline'],['LED processor','Power lost'],['Videowall','Signal lost']]);
  assert.equal(F.impact(model,'service:s').find(r=>r.node.name==='Videowall').effect,'Power lost');
  assert.deepEqual(F.impact(model,''),[]);assert.equal(JSON.stringify(s),before);
});
test('Only intentional custom dependencies join free points and cycles terminate',()=>{
  const s=venue();s.production.cables=[];
  s.fieldbook.outage=[
    {id:'x',name:'Screen',from:'custom:Send',to:'custom:Display',kind:'Signal'},
    {id:'y',name:'Control',from:'custom:Display',to:'custom:Send',kind:'Signal'}
  ];
  verify(s);
  assert.equal(F.impact(F.graph(s),'custom:Send').length,2);
});
test('Legacy fingerprints preserve device identity without linking unrelated cables by name',()=>{
  const s=venue();
  s.production.cables=[
    {id:'PW-1',from:'Distro',to:'Processor',media:'Edison',fingerprint:JSON.stringify(['R','source','p',null,null,[]])},
    {id:'LED-1',from:'Processor',to:'Wall',fingerprint:JSON.stringify(['S','p','wall',null,null,[]])},
    {id:'AUX-1',from:'Processor',to:'Other wall',fingerprint:'[invalid'}
  ];
  const model=F.graph(s);
  assert.deepEqual(F.impact(model,'d:source').map(r=>r.effect),['Offline','Power lost','Signal lost']);
  const free=[...model.nodes.values()].find(n=>n.cables.includes('AUX-1'));
  assert.equal(F.impact(model,free.id).length,1);
});
test('Free endpoint re-patch suspends stale rack and power references but preserves the opposite end',()=>{
  const s=venue();s.production.cables=[];
  const line={id:'AUX-1',from:'Receiver',to:'Wall',fromPort:'1',toPort:'A'};
  s.fleet={lines:[line]};
  const [source,target]=[...F.graph(s).nodes.keys()];
  s.fieldbook.racks=[{id:'rack',name:'FOH',units:8,items:[
    {id:'item',name:'Receiver',device:source,start:1,size:1,side:'Both'}
  ]}];
  s.fieldbook.outage=[{id:'dep',name:'Feed',from:'custom:Stage',to:source,kind:'Power'}];
  verify(s);
  assert.deepEqual(F.issues({},s),[]);
  assert.equal(F.impact(F.graph(s),'custom:Stage').length,2);
  line.from='Laptop';
  const changed=F.graph(s);
  assert.equal(changed.nodes.has(source),false);
  assert.equal(changed.nodes.has(target),true);
  assert.equal(F.impact(changed,'custom:Stage').length,1);
  assert.equal(F.issues({},s,'outage').length,1);
  assert.equal(F.issues({},s,'racks').length,1);
  line.from='Receiver';line.fromPort='2';
  assert.equal(F.graph(s).nodes.has(source),false);
  line.fromPort='1';line.to='Other wall';
  assert.deepEqual(F.issues({},s),[]);
  assert.equal(F.graph(s).nodes.has(target),false);
});
test('Mix-minus creates reciprocal guest sends and flags the affected guest only',()=>{
  const s=venue(),r=s.fieldbook.returns=[];
  F.guest(r,'a','Guest A');F.guest(r,'b','Guest B');
  verify(s);assert.deepEqual(r.map(t=>[t.room,t.heard]),[[true,['b']],[true,['a']]]);
  const before=structuredClone(r[1]);
  r[0].heard.push('a');
  assert.match(F.issues({},s)[0],/Guest A/);
  r[0].heard.pop();assert.deepEqual(F.issues({},s),[]);assert.deepEqual(r[1],before);
});
test('Intercom cards disclose only assigned channels and reserve a single headset per requested station',()=>{
  const s=venue(),db={shows:[s],stock:[]};
  const station=s.fieldbook.comms=['Camera 1','Camera 2','Manager'].map(name=>({
    id:name,name,role:name==='Manager'?'Stage':'Camera',headset:true,rights:[{channel:'Production',talk:true,listen:true,call:false}]
  }));
  station[2].rights.push({channel:'Backstage',talk:true,listen:true,call:true});
  F.headsetPull(db,s);F.headsetPull(db,s);
  F.validate(db);
  assert.equal(db.stock.length,1);assert.equal(booking.linesFor(s).get(db.stock[0].key).qty,3);
  assert.doesNotMatch(F.roleCards(station.slice(0,2)),/Backstage/);
  assert.match(F.roleCards(station),/Backstage/);
  s.items[0].qty=5;station[1].headset=false;F.headsetPull(db,s);
  assert.equal(s.items[0].qty,4);
});
test('Lip-sync corrections remain per destination and a clean retest does not overwrite history',()=>{
  const s=venue(),rows=s.fieldbook.lipsync=[['Screen',0,80],['Stream',20,0],['Screen',100,100]].map(([name,audio,video],i)=>({
    id:'test-'+i,name,audio,video,at:new Date().toISOString(),notes:'Meter #1'
  }));
  verify(s);
  assert.deepEqual(rows.map(r=>F.syncRow(r).correction),['Delay audio by 80 ms','Delay picture by 20 ms','No adjustment']);
  assert.deepEqual(F.issues({},s),['Stream · Audio 20 ms late. Retest after correction.']);
  assert.equal(rows.length,3);
});
test('Malformed imported data cannot disable booking review or corrupt another show',()=>{
  verify(venue());
  const s=venue();s.fieldbook.returns=[{id:'a',name:'Test',heard:['missing'],room:true}];
  assert.throws(()=>verify(s));
  s.fieldbook={comms:[{id:'a',name:'Test',role:'X',headset:true,rights:[null]}]};
  assert.throws(()=>verify(s));
  s.fieldbook={outage:[{id:'x',name:'Bad',from:'self',to:'self',kind:'Power'}]};
  assert.throws(()=>verify(s));
});
